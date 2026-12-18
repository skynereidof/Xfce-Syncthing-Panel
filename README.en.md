# Syncthing XFCE Panel Plugin

A GTK 3 XFCE panel plugin with a visible “Syncthing” button. Clicking it opens a GTK 3 window anchored to the panel, with service and synchronization controls.

## Features

- Shows whether the Syncthing API is reachable.
- Opens the Syncthing web interface.
- Starts, stops, or restarts `syncthing.service` through `systemctl --user`.
- Lists shared folders, opens a folder in the file manager, and requests an immediate scan for one folder.
- Pauses or resumes all devices and requests a scan of all folders.
- GTK 3 buttons have black borders; “Web UI” always opens `http://127.0.0.1:8384`.
- Refreshes status every five seconds.
- Reads the API address and key from Syncthing's configuration or accepts them in plugin preferences.

## Requirements

- XFCE 4.16 or later and GTK 3.22 or later
- Meson, Ninja, and a C compiler
- `libxfce4panel-2.0`, `json-glib-1.0`, and `libsoup-2.4`
- A local Syncthing instance with its GUI/API enabled
- systemd for service controls

## Build and install

```sh
meson setup build --prefix=/usr
meson compile -C build
sudo meson install -C build
```

Then add “Syncthing” to the panel using **Panel → Add New Items…**. If it does not appear immediately, restart the panel with `xfce4-panel -r`.

## Syncthing API

The default address is `http://127.0.0.1:8384`. The API key is read from `config.xml` in common Syncthing configuration directories, or can be entered in **Preferences…**. Leading and trailing whitespace is removed from the key. Plugin preferences are stored with owner-only permissions (0600).

REST requests send the key in the `X-API-Key` header as specified in the [Syncthing REST API documentation](https://docs.syncthing.net/dev/rest.html). The plugin does not change Syncthing configuration or expose its API beyond the local host.

## Limitations

- Service control targets the user unit `syncthing.service`. Systems using another unit name need a code change.
- REST actions require an available API and valid key. systemd service state and API availability are separate.
- “Quit Syncthing” stops the user's systemd service and can interrupt syncing on this computer.

## License

The plugin code is GPL-3.0-only; see [LICENSE](LICENSE). The Syncthing icon is from [Homarr Dashboard Icons](https://github.com/homarr-labs/dashboard-icons/blob/main/svg/syncthing.svg) and is licensed under Apache-2.0. Attribution and a copy of that license are in [NOTICE](NOTICE) and [LICENSES/Apache-2.0.txt](LICENSES/Apache-2.0.txt).
