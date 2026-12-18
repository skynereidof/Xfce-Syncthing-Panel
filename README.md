# Wtyczka Syncthing dla XFCE

Wtyczka dodaje do `xfce4-panel` widoczny przycisk „Syncthing”. Kliknięcie otwiera okno GTK 3 zakotwiczone przy panelu, z podstawowymi kontrolkami usługi i synchronizacji.

## Funkcje

- Pokazuje, czy API Syncthing jest osiągalne.
- Otwiera interfejs WWW Syncthing.
- Uruchamia, zatrzymuje i restartuje `syncthing.service` poleceniem `systemctl --user`.
- Wyświetla foldery, pozwala otworzyć ścieżkę folderu w menedżerze plików i uruchomić skanowanie wybranego folderu.
- Wstrzymuje lub wznawia wszystkie urządzenia oraz zleca skan wszystkich folderów.
- Przyciski GTK 3 mają czarne obramowanie; przycisk „Interfejs WWW” zawsze otwiera `http://127.0.0.1:8384`.
- Sprawdza status co 5 sekund.
- Odczytuje adres i klucz API z konfiguracji Syncthing albo pozwala wpisać je w preferencjach wtyczki.

## Wymagania

- XFCE 4.16 lub nowsze, GTK 3.22 lub nowszy
- Meson, Ninja i kompilator C
- `libxfce4panel-2.0`, `json-glib-1.0`, `libsoup-2.4`
- lokalna instancja Syncthing z włączonym GUI/API
- systemd dla akcji zarządzania usługą

## Budowanie i instalacja

```sh
meson setup build --prefix=/usr
meson compile -C build
sudo meson install -C build
```

Następnie dodaj „Syncthing” do panelu XFCE przez **Panel → Dodaj nowe elementy…**. Jeśli plugin nie pojawi się od razu, uruchom ponownie panel:

```sh
xfce4-panel -r
```

## API Syncthing

Domyślny adres to `http://127.0.0.1:8384`. Klucz API jest pobierany z `config.xml` w typowych katalogach konfiguracji Syncthing. Można go również podać w **Preferencje…**. Białe znaki przed i po kluczu są usuwane. Wpisane ustawienia trafiają do pliku konfiguracyjnego wtyczki z uprawnieniami tylko dla właściciela (0600).

Do użycia REST API wymagany jest klucz API. Wtyczka używa go w nagłówku `X-API-Key`, zgodnie z [dokumentacją REST Syncthing](https://docs.syncthing.net/dev/rest.html). Wtyczka nie zmienia konfiguracji Syncthing ani nie udostępnia API poza hostem.

## Ograniczenia

- Sterowanie usługą działa dla jednostki użytkownika `syncthing.service`; instalacje korzystające z innej nazwy jednostki wymagają dostosowania kodu.
- Przyciski REST wymagają dostępnego API i poprawnego klucza. Stan usługi systemd i dostępność API to osobne informacje.
- „Zamknij Syncthing” zatrzymuje usługę użytkownika systemd i może przerwać synchronizację na tym komputerze.

## Licencja

Kod wtyczki jest na licencji GPL-3.0-only; pełny tekst znajduje się w pliku [LICENSE](LICENSE). Ikona Syncthing pochodzi z [Homarr Dashboard Icons](https://github.com/homarr-labs/dashboard-icons/blob/main/svg/syncthing.svg) i jest na licencji Apache-2.0. Informacje o autorach i kopia licencji są w plikach [NOTICE](NOTICE) oraz [LICENSES/Apache-2.0.txt](LICENSES/Apache-2.0.txt).
