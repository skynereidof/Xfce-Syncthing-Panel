#include <gtk/gtk.h>
#include <libxfce4panel/libxfce4panel.h>
#include <libsoup/soup.h>
#include <json-glib/json-glib.h>
#include <sys/stat.h>
#include "config.h"

typedef struct {
  XfcePanelPlugin *plugin;
  GtkWidget *button;
  GtkWidget *button_image;
  GtkWidget *window;
  GtkWidget *status_label;
  GtkWidget *folder_box;
  GtkWidget *pause_button;
  char *config_path;
  char *api_url;
  char *api_key;
  gboolean online;
  gboolean all_paused;
  guint refresh_id;
} SyncthingPlugin;

static char *normalize_api_url(const char *value, gboolean tls);

static void install_button_css(GtkWidget *widget) {
  static gboolean installed = FALSE;
  if (installed) return;
  GdkScreen *screen = gtk_widget_get_screen(widget);
  GtkCssProvider *provider = gtk_css_provider_new();
  const char *css =
    "button.syncthing-control { border: 1px solid #000000; border-radius: 3px; }"
    "button.syncthing-control:hover, button.syncthing-control:active { border-color: #000000; }";
  if (gtk_css_provider_load_from_data(provider, css, -1, NULL)) {
    gtk_style_context_add_provider_for_screen(screen,
      GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    installed = TRUE;
  }
  g_object_unref(provider);
}

static GtkWidget *new_control_button(const char *label) {
  GtkWidget *button = gtk_button_new_with_label(label);
  gtk_style_context_add_class(gtk_widget_get_style_context(button), "syncthing-control");
  return button;
}

static void preferences(XfcePanelPlugin *plugin, gpointer data);

static void show_preferences(GtkMenuItem *item, gpointer data) {
  (void)item;
  SyncthingPlugin *self = data;
  preferences(self->plugin, self);
}

static SoupSession *http_session(void) {
  SoupSession *session = soup_session_new_with_options("timeout", 2, NULL);
  return session;
}

static char *api_request(SyncthingPlugin *self, const char *method,
                        const char *endpoint, GError **error) {
  char *url = g_strconcat(self->api_url, endpoint, NULL);
  SoupMessage *msg = soup_message_new(method, url);
  g_free(url);
  if (!msg) {
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                        "Nieprawidłowy adres API Syncthing.");
    return NULL;
  }
  if (self->api_key && *self->api_key)
    soup_message_headers_append(msg->request_headers, "X-API-Key", self->api_key);
  SoupSession *session = http_session();
  guint status = soup_session_send_message(session, msg);
  char *body = NULL;
  if (status >= 200 && status < 300) {
    gsize length = msg->response_body->length;
    body = g_strndup(msg->response_body->data ? msg->response_body->data : "", length);
  } else if (status < 100) {
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_CONNECTION_CLOSED,
                "Nie otrzymano odpowiedzi HTTP od API Syncthing (%s). Sprawdź, czy Syncthing działa i nasłuchuje na skonfigurowanym adresie.",
                msg->reason_phrase ? msg->reason_phrase : "połączenie zostało przerwane");
  } else {
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                "API Syncthing: HTTP %u (%s)", status,
                msg->reason_phrase ? msg->reason_phrase : "błąd połączenia");
  }
  g_object_unref(session);
  g_object_unref(msg);
  return body;
}

static JsonNode *api_json(SyncthingPlugin *self, const char *endpoint) {
  GError *error = NULL;
  char *body = api_request(self, "GET", endpoint, &error);
  if (!body) {
    if (self->status_label && error)
      gtk_label_set_text(GTK_LABEL(self->status_label), error->message);
    g_clear_error(&error);
    return NULL;
  }
  JsonParser *parser = json_parser_new();
  JsonNode *node = NULL;
  if (json_parser_load_from_data(parser, body, -1, NULL))
    node = json_node_copy(json_parser_get_root(parser));
  g_object_unref(parser); g_free(body);
  return node;
}

static gboolean api_post(SyncthingPlugin *self, const char *endpoint) {
  GError *error = NULL;
  char *body = api_request(self, "POST", endpoint, &error);
  gboolean ok = body != NULL;
  if (!ok) {
    GtkWidget *dialog = gtk_message_dialog_new(NULL, GTK_DIALOG_DESTROY_WITH_PARENT,
      GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "Nie udało się wykonać polecenia Syncthing");
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s",
      error ? error->message : "Brak połączenia z API.");
    g_signal_connect(dialog, "response", G_CALLBACK(gtk_widget_destroy), NULL);
    gtk_widget_show(dialog);
  }
  g_clear_error(&error); g_free(body);
  return ok;
}

static gboolean systemctl_user(const char *action) {
  char *argv[] = { "systemctl", "--user", (char *)action,
                   "syncthing.service", NULL };
  GError *error = NULL;
  gboolean spawned = g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH,
                                   NULL, NULL, NULL, &error);
  if (!spawned) {
    GtkWidget *dialog = gtk_message_dialog_new(NULL, GTK_DIALOG_DESTROY_WITH_PARENT,
      GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "Nie można wywołać systemctl --user");
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s",
      error->message);
    g_signal_connect(dialog, "response", G_CALLBACK(gtk_widget_destroy), NULL);
    gtk_widget_show(dialog); g_clear_error(&error);
  }
  return spawned;
}

static void open_gui(GtkWidget *widget, gpointer data) {
  (void)widget; (void)data;
  GError *error = NULL;
  if (!gtk_show_uri_on_window(NULL, "http://127.0.0.1:8384", GDK_CURRENT_TIME, &error)) {
    GtkWidget *dialog = gtk_message_dialog_new(NULL, GTK_DIALOG_DESTROY_WITH_PARENT,
      GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "Nie można otworzyć interfejsu Syncthing");
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s",
      error ? error->message : "Nieznany błąd.");
    g_signal_connect(dialog, "response", G_CALLBACK(gtk_widget_destroy), NULL);
    gtk_widget_show(dialog);
    g_clear_error(&error);
  }
}

static void service_action(GtkWidget *item, gpointer data) {
  SyncthingPlugin *self = data;
  const char *action = g_object_get_data(G_OBJECT(item), "action");
  if (systemctl_user(action)) {
    self->online = g_strcmp0(action, "stop") != 0;
    if (self->status_label)
      gtk_label_set_text(GTK_LABEL(self->status_label),
        "Polecenie wysłane do systemd; sprawdź status po chwili.");
  }
}

static void refresh_pause_state(SyncthingPlugin *self);

static void control_action(GtkMenuItem *item, gpointer data) {
  SyncthingPlugin *self = data;
  const char *kind = g_object_get_data(G_OBJECT(item), "kind");
  if (g_strcmp0(kind, "pause") == 0) {
    refresh_pause_state(self);
    if (api_post(self, self->all_paused ? "/rest/system/resume" : "/rest/system/pause"))
      self->all_paused = !self->all_paused;
  } else if (g_strcmp0(kind, "scan") == 0) {
    api_post(self, "/rest/db/scan");
  } else if (g_strcmp0(kind, "folder-scan") == 0) {
    const char *folder = g_object_get_data(G_OBJECT(item), "folder-id");
    char *escaped = g_uri_escape_string(folder, NULL, TRUE);
    char *endpoint = g_strdup_printf("/rest/db/scan?folder=%s", escaped);
    api_post(self, endpoint);
    g_free(endpoint); g_free(escaped);
  } else if (g_strcmp0(kind, "open-folder") == 0) {
    const char *path = g_object_get_data(G_OBJECT(item), "folder-path");
    char *expanded = path && g_str_has_prefix(path, "~")
      ? g_build_filename(g_get_home_dir(), path[1] == G_DIR_SEPARATOR ? path + 2 : path + 1, NULL)
      : g_strdup(path);
    char *uri = expanded ? g_filename_to_uri(expanded, NULL, NULL) : NULL;
    if (uri) { gtk_show_uri_on_window(NULL, uri, GDK_CURRENT_TIME, NULL); g_free(uri); }
    g_free(expanded);
  }
}

static void refresh_pause_state(SyncthingPlugin *self) {
  JsonNode *root = api_json(self, "/rest/config/devices");
  if (!root || !JSON_NODE_HOLDS_ARRAY(root)) {
    self->all_paused = FALSE;
    if (root) json_node_unref(root);
    return;
  }
  JsonArray *devices = json_node_get_array(root);
  gboolean any = FALSE, paused = TRUE;
  for (guint i = 0; i < json_array_get_length(devices); i++) {
    JsonObject *device = json_array_get_object_element(devices, i);
    any = TRUE;
    if (!json_object_get_boolean_member_with_default(device, "paused", FALSE))
      paused = FALSE;
  }
  self->all_paused = any && paused;
  json_node_unref(root);
}

static GtkWidget *action_button(const char *label, const char *kind,
                                SyncthingPlugin *self) {
  GtkWidget *button = new_control_button(label);
  g_object_set_data_full(G_OBJECT(button), "kind", g_strdup(kind), g_free);
  g_signal_connect(button, "clicked", G_CALLBACK(control_action), self);
  return button;
}

static void clear_folder_rows(SyncthingPlugin *self) {
  GList *children = gtk_container_get_children(GTK_CONTAINER(self->folder_box));
  for (GList *it = children; it; it = it->next)
    gtk_widget_destroy(GTK_WIDGET(it->data));
  g_list_free(children);
}

static void refresh_window(GtkWidget *widget, gpointer data) {
  (void)widget;
  SyncthingPlugin *self = data;
  GError *error = NULL;
  char *health = api_request(self, "GET", "/rest/noauth/health", &error);
  self->online = health != NULL;
  g_free(health);
  if (self->online) {
    gtk_label_set_text(GTK_LABEL(self->status_label), "Syncthing API jest dostępne");
    g_clear_error(&error);
  } else if (error) {
    gtk_label_set_text(GTK_LABEL(self->status_label), error->message);
    g_clear_error(&error);
  } else {
    gtk_label_set_text(GTK_LABEL(self->status_label), "Syncthing API jest niedostępne");
  }
  gtk_widget_set_sensitive(self->pause_button, self->online);
  clear_folder_rows(self);
  if (!self->online) {
    GtkWidget *label = gtk_label_new("Uruchom usługę i sprawdź adres API.");
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(self->folder_box), label, FALSE, FALSE, 2);
    gtk_widget_show(label);
    return;
  }

  refresh_pause_state(self);
  gtk_button_set_label(GTK_BUTTON(self->pause_button), self->all_paused ?
    "Wznów wszystkie urządzenia" : "Wstrzymaj wszystkie urządzenia");
  JsonNode *root = api_json(self, "/rest/config/folders");
  if (!root || !JSON_NODE_HOLDS_ARRAY(root)) {
    GtkWidget *label = gtk_label_new("Nie udało się pobrać folderów. Sprawdź klucz API.");
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(self->folder_box), label, FALSE, FALSE, 2);
    gtk_widget_show(label);
    if (root) json_node_unref(root);
    return;
  }
  JsonArray *arr = json_node_get_array(root);
  for (guint i = 0; i < json_array_get_length(arr); i++) {
    JsonObject *obj = json_array_get_object_element(arr, i);
    const char *id = json_object_get_string_member_with_default(obj, "id", "");
    const char *folder_label = json_object_get_string_member_with_default(obj, "label", "");
    const char *path = json_object_get_string_member_with_default(obj, "path", "");
    gboolean paused = json_object_get_boolean_member_with_default(obj, "paused", FALSE);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    char *text = g_strdup_printf("%s%s", *folder_label ? folder_label : id,
                                  paused ? " (wstrzymany)" : "");
    GtkWidget *name = gtk_label_new(text); g_free(text);
    gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_set_halign(name, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(row), name, TRUE, TRUE, 0);
    if (path && *path) {
      GtkWidget *open = new_control_button("Otwórz");
      g_object_set_data_full(G_OBJECT(open), "kind", g_strdup("open-folder"), g_free);
      g_object_set_data_full(G_OBJECT(open), "folder-path", g_strdup(path), g_free);
      g_signal_connect(open, "clicked", G_CALLBACK(control_action), self);
      gtk_box_pack_start(GTK_BOX(row), open, FALSE, FALSE, 0);
    }
    GtkWidget *scan = new_control_button("Skanuj");
    g_object_set_data_full(G_OBJECT(scan), "kind", g_strdup("folder-scan"), g_free);
    g_object_set_data_full(G_OBJECT(scan), "folder-id", g_strdup(id), g_free);
    g_signal_connect(scan, "clicked", G_CALLBACK(control_action), self);
    gtk_box_pack_start(GTK_BOX(row), scan, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(self->folder_box), row, FALSE, FALSE, 2);
    gtk_widget_show_all(row);
  }
  if (json_array_get_length(arr) == 0) {
    GtkWidget *label = gtk_label_new("Brak skonfigurowanych folderów.");
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(self->folder_box), label, FALSE, FALSE, 2);
    gtk_widget_show(label);
  }
  json_node_unref(root);
}

static gboolean delayed_refresh(gpointer data) {
  SyncthingPlugin *self = data;
  self->refresh_id = 0;
  if (self->window && gtk_widget_get_visible(self->window))
    refresh_window(NULL, self);
  return G_SOURCE_REMOVE;
}

static void window_hidden(GtkWidget *window, gpointer data) {
  (void)window;
  SyncthingPlugin *self = data;
  xfce_panel_plugin_block_autohide(self->plugin, FALSE);
}

static void show_window(GtkWidget *widget, gpointer data) {
  (void)widget;
  SyncthingPlugin *self = data;
  if (!self->window) return;
  if (gtk_widget_get_visible(self->window)) {
    gtk_widget_hide(self->window);
    return;
  }
  xfce_panel_plugin_block_autohide(self->plugin, TRUE);
  gtk_widget_show_all(self->window);
  gint x = 0, y = 0;
  xfce_panel_plugin_position_widget(self->plugin, self->window, self->button, &x, &y);
  gtk_window_move(GTK_WINDOW(self->window), x, y);
  gtk_window_present(GTK_WINDOW(self->window));
  if (self->refresh_id) g_source_remove(self->refresh_id);
  self->refresh_id = g_timeout_add(200, delayed_refresh, self);
}

static void create_window(SyncthingPlugin *self) {
  self->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title(GTK_WINDOW(self->window), "Syncthing");
  gtk_window_set_default_size(GTK_WINDOW(self->window), 460, 520);
  gtk_window_set_resizable(GTK_WINDOW(self->window), TRUE);
  GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
  gtk_container_set_border_width(GTK_CONTAINER(outer), 14);
  gtk_container_add(GTK_CONTAINER(self->window), outer);
  GtkWidget *heading = gtk_label_new(NULL);
  gtk_label_set_markup(GTK_LABEL(heading), "<b>Syncthing</b>");
  gtk_widget_set_halign(heading, GTK_ALIGN_START);
  gtk_box_pack_start(GTK_BOX(outer), heading, FALSE, FALSE, 0);
  self->status_label = gtk_label_new("Kliknij Odśwież, aby sprawdzić usługę.");
  gtk_widget_set_halign(self->status_label, GTK_ALIGN_START);
  gtk_box_pack_start(GTK_BOX(outer), self->status_label, FALSE, FALSE, 0);
  GtkWidget *services = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  const char *actions[] = { "start", "stop", "restart" };
  const char *labels[] = { "Uruchom", "Zatrzymaj", "Uruchom ponownie" };
  for (guint i = 0; i < G_N_ELEMENTS(actions); i++) {
    GtkWidget *button = new_control_button(labels[i]);
    g_object_set_data(G_OBJECT(button), "action", (gpointer)actions[i]);
    g_signal_connect(button, "clicked", G_CALLBACK(service_action), self);
    gtk_box_pack_start(GTK_BOX(services), button, TRUE, TRUE, 0);
  }
  gtk_box_pack_start(GTK_BOX(outer), services, FALSE, FALSE, 0);
  GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *open_gui_button = new_control_button("Interfejs WWW");
  g_signal_connect(open_gui_button, "clicked", G_CALLBACK(open_gui), self);
  gtk_box_pack_start(GTK_BOX(controls), open_gui_button, FALSE, FALSE, 0);
  self->pause_button = action_button("Wstrzymaj urządzenia", "pause", self);
  gtk_box_pack_start(GTK_BOX(controls), self->pause_button, TRUE, TRUE, 0);
  gtk_box_pack_start(GTK_BOX(outer), controls, FALSE, FALSE, 0);
  GtkWidget *folder_title = gtk_label_new(NULL);
  gtk_label_set_markup(GTK_LABEL(folder_title), "<b>Foldery</b>");
  gtk_widget_set_halign(folder_title, GTK_ALIGN_START);
  gtk_box_pack_start(GTK_BOX(outer), folder_title, FALSE, FALSE, 4);
  GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_vexpand(scroll, TRUE);
  self->folder_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  gtk_container_add(GTK_CONTAINER(scroll), self->folder_box);
  gtk_box_pack_start(GTK_BOX(outer), scroll, TRUE, TRUE, 0);
  GtkWidget *bottom = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *refresh = new_control_button("Odśwież");
  g_signal_connect(refresh, "clicked", G_CALLBACK(refresh_window), self);
  gtk_box_pack_start(GTK_BOX(bottom), refresh, FALSE, FALSE, 0);
  GtkWidget *scan = action_button("Skanuj wszystkie foldery", "scan", self);
  gtk_box_pack_start(GTK_BOX(bottom), scan, TRUE, TRUE, 0);
  GtkWidget *prefs = new_control_button("Preferencje…");
  g_signal_connect(prefs, "clicked", G_CALLBACK(show_preferences), self);
  gtk_box_pack_start(GTK_BOX(bottom), prefs, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(outer), bottom, FALSE, FALSE, 0);
  g_signal_connect(self->window, "delete-event", G_CALLBACK(gtk_widget_hide_on_delete), NULL);
  g_signal_connect(self->window, "hide", G_CALLBACK(window_hidden), self);
}

static void save_config(SyncthingPlugin *self) {
  GKeyFile *kf = g_key_file_new();
  g_key_file_set_string(kf, "Syncthing", "api-url", self->api_url);
  g_key_file_set_string(kf, "Syncthing", "api-key", self->api_key ? self->api_key : "");
  gsize len = 0; char *data = g_key_file_to_data(kf, &len, NULL);
  char *dir = g_path_get_dirname(self->config_path);
  g_mkdir_with_parents(dir, 0700);
  g_free(dir);
  g_file_set_contents(self->config_path, data, len, NULL);
  chmod(self->config_path, 0600);
  g_free(data); g_key_file_unref(kf);
}

static void preferences(XfcePanelPlugin *plugin, gpointer data) {
  SyncthingPlugin *self = data;
  GtkWidget *dialog = gtk_dialog_new_with_buttons("Preferencje Syncthing",
    GTK_WINDOW(gtk_widget_get_toplevel(GTK_WIDGET(plugin))), GTK_DIALOG_DESTROY_WITH_PARENT,
    "Anuluj", GTK_RESPONSE_CANCEL, "Zapisz", GTK_RESPONSE_OK, NULL);
  GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
  GtkWidget *grid = gtk_grid_new(); gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
  gtk_grid_set_column_spacing(GTK_GRID(grid), 10); gtk_container_set_border_width(GTK_CONTAINER(grid), 12);
  GtkWidget *url_label = gtk_label_new("Adres API:"); gtk_widget_set_halign(url_label, GTK_ALIGN_START);
  GtkWidget *url = gtk_entry_new(); gtk_entry_set_text(GTK_ENTRY(url), self->api_url);
  GtkWidget *key_label = gtk_label_new("Klucz API:"); gtk_widget_set_halign(key_label, GTK_ALIGN_START);
  GtkWidget *key = gtk_entry_new(); gtk_entry_set_visibility(GTK_ENTRY(key), FALSE);
  gtk_entry_set_text(GTK_ENTRY(key), self->api_key ? self->api_key : "");
  gtk_grid_attach(GTK_GRID(grid), url_label, 0, 0, 1, 1); gtk_grid_attach(GTK_GRID(grid), url, 1, 0, 1, 1);
  gtk_grid_attach(GTK_GRID(grid), key_label, 0, 1, 1, 1); gtk_grid_attach(GTK_GRID(grid), key, 1, 1, 1, 1);
  gtk_box_pack_start(GTK_BOX(content), grid, TRUE, TRUE, 0); gtk_widget_show_all(dialog);
  if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK) {
    const char *entered = gtk_entry_get_text(GTK_ENTRY(url));
    g_free(self->api_url); self->api_url = normalize_api_url(entered, FALSE);
    char *entered_key = g_strdup(gtk_entry_get_text(GTK_ENTRY(key)));
    g_strstrip(entered_key);
    g_free(self->api_key); self->api_key = entered_key;
    save_config(self);
    if (self->window) refresh_window(NULL, self);
  }
  gtk_widget_destroy(dialog);
}

static void parse_api_key(const char *text, const char *element, char **key) {
  char *open = g_strdup_printf("<%s>", element), *close = g_strdup_printf("</%s>", element);
  char *start = strstr(text, open);
  if (start) {
    start += strlen(open); char *end = strstr(start, close);
    if (end && end > start) {
      char *value = g_strndup(start, end - start);
      g_strstrip(value);
      if (*value) { g_free(*key); *key = value; }
      else g_free(value);
    }
  }
  g_free(open); g_free(close);
}

static char *normalize_api_url(const char *value, gboolean tls) {
  char *address = g_strdup(value ? value : "");
  g_strstrip(address);
  if (!*address) {
    g_free(address);
    return g_strdup("http://127.0.0.1:8384");
  }
  char *url = strstr(address, "://") ? g_strdup(address)
    : g_strconcat(tls ? "https://" : "http://", address, NULL);
  g_free(address);
  g_strstrip(url);
  while (strlen(url) > 0 && url[strlen(url) - 1] == '/')
    url[strlen(url) - 1] = '\0';
  return url;
}

static void parse_gui_config(const char *xml, char **address, gboolean *tls) {
  const char *gui = strstr(xml, "<gui");
  const char *open_end = gui ? strchr(gui, '>') : NULL;
  const char *close = open_end ? strstr(open_end, "</gui>") : NULL;
  if (!gui || !open_end || !close) return;

  char *attrs = g_strndup(gui, open_end - gui);
  *tls = strstr(attrs, "tls=\"true\"") != NULL || strstr(attrs, "tls='true'") != NULL;
  g_free(attrs);

  const char *start = strstr(open_end, "<address>");
  if (!start || start >= close) return;
  start += strlen("<address>");
  const char *end = strstr(start, "</address>");
  if (!end || end > close) return;
  char *value = g_strndup(start, end - start);
  g_strstrip(value);
  if (*value) { g_free(*address); *address = value; }
  else g_free(value);
}

static void load_config(SyncthingPlugin *self) {
  self->api_url = g_strdup("http://127.0.0.1:8384");
  self->api_key = g_strdup("");
  gboolean custom_url = FALSE;
  GKeyFile *kf = g_key_file_new();
  if (g_key_file_load_from_file(kf, self->config_path, G_KEY_FILE_NONE, NULL)) {
    char *url = g_key_file_get_string(kf, "Syncthing", "api-url", NULL);
    char *key = g_key_file_get_string(kf, "Syncthing", "api-key", NULL);
    if (url && *url) {
      g_free(self->api_url); self->api_url = normalize_api_url(url, FALSE);
      custom_url = TRUE;
    }
    else g_free(url);
    if (key) {
      g_strstrip(key);
      if (*key) { g_free(self->api_key); self->api_key = key; }
      else g_free(key);
    }
  }
  g_key_file_unref(kf);
  char *paths[] = {
    g_build_filename(g_get_user_config_dir(), "syncthing", "config.xml", NULL),
    g_build_filename(g_get_home_dir(), ".local", "state", "syncthing", "config.xml", NULL),
    g_build_filename(g_get_user_data_dir(), "syncthing", "config.xml", NULL)
  };
  for (guint i = 0; i < G_N_ELEMENTS(paths); i++) {
    char *xml = NULL;
    if ((!self->api_key || !*self->api_key || !custom_url) &&
        g_file_get_contents(paths[i], &xml, NULL, NULL)) {
      if (!self->api_key || !*self->api_key)
        parse_api_key(xml, "apikey", &self->api_key);
      char *address = NULL;
      gboolean tls = FALSE;
      if (!custom_url) parse_gui_config(xml, &address, &tls);
      if (address && *address && !custom_url) {
        char *url = normalize_api_url(address, tls);
        g_free(self->api_url); self->api_url = url;
      }
      g_free(address);
      g_free(xml);
    }
    g_free(paths[i]);
    paths[i] = NULL;
    if (self->api_key && *self->api_key && (custom_url || i == 0)) break;
  }
  for (guint i = 0; i < G_N_ELEMENTS(paths); i++) g_free(paths[i]);
}

static void plugin_free(XfcePanelPlugin *plugin, gpointer data) {
  (void)plugin; SyncthingPlugin *self = data;
  if (self->refresh_id) g_source_remove(self->refresh_id);
  if (self->window) gtk_widget_destroy(self->window);
  g_free(self->api_url); g_free(self->api_key); g_free(self->config_path); g_free(self);
}

static void plugin_construct(XfcePanelPlugin *plugin) {
  SyncthingPlugin *self = g_new0(SyncthingPlugin, 1);
  self->plugin = plugin;
  self->config_path = xfce_panel_plugin_save_location(plugin, TRUE);
  load_config(self);
  create_window(self);
  install_button_css(GTK_WIDGET(plugin));
  self->button = xfce_panel_create_button();
  gtk_style_context_add_class(gtk_widget_get_style_context(self->button), "syncthing-control");
  GError *icon_error = NULL;
  GdkPixbuf *pixbuf = gdk_pixbuf_new_from_file_at_scale(ICON_PATH, 24, 24, TRUE, &icon_error);
  if (pixbuf) {
    self->button_image = gtk_image_new_from_pixbuf(pixbuf);
    g_object_unref(pixbuf);
  } else {
    g_warning("Nie można załadować ikony Syncthing z %s: %s", ICON_PATH,
              icon_error ? icon_error->message : "nieznany błąd");
    self->button_image = gtk_label_new("ST");
    g_clear_error(&icon_error);
  }
  gtk_container_add(GTK_CONTAINER(self->button), self->button_image);
  xfce_panel_plugin_add_action_widget(plugin, self->button);
  gtk_container_add(GTK_CONTAINER(plugin), self->button);
  g_signal_connect(self->button, "clicked", G_CALLBACK(show_window), self);
  g_signal_connect(plugin, "configure-plugin", G_CALLBACK(preferences), self);
  g_signal_connect(plugin, "free-data", G_CALLBACK(plugin_free), self);
  gtk_widget_show_all(self->button);
}

XFCE_PANEL_PLUGIN_REGISTER(plugin_construct)
