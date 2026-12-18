# Changelog

## 0.1.7

- Explain connection failures as missing API responses instead of exposing libsoup's internal status as an HTTP code.
- Display API connection errors in the main window status line.

## 0.1.6

- Load the installed SVG by its absolute install path instead of relying on the desktop icon cache.
- Show a visible “ST” fallback if the SVG cannot be decoded.

## 0.1.5

- Replace the panel text label with the supplied Syncthing SVG icon.
- Install the icon in the hicolor scalable application icon theme.
- Include attribution and the Apache-2.0 license for the third-party icon.

## 0.1.4

- Use the older panel positioning API for the GTK window, avoiding a runtime dependency on the XFCE 4.19 popup-window API.
- Declare the minimum GTK 3.22 and JSON-GLib 1.6 versions used by the source.

## 0.1.3

- Trim whitespace from API keys entered in preferences or read from Syncthing configuration.
- Fall back to Syncthing configuration when saved preferences do not contain a key.
- Respect the GUI TLS setting when discovering the API URL.

## 0.1.2

- Add black outlines to GTK buttons.
- Make the web interface button open `http://127.0.0.1:8384`.

## 0.1.1

- Replace the dropdown menu with a GTK 3 window anchored to the panel.
- Use a visible text label on the panel button so missing icon themes do not leave a blank item.
- Keep API requests out of the panel-button click path so the window appears immediately.

## 0.1.0

- Initial XFCE panel plugin with Syncthing service controls, folder scanning, device pause/resume, status display, and preferences.
