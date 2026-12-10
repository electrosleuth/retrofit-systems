# RSBT application

This ESP-IDF application provides the Bluetooth and audio portion of the RS-1 retrofit
system.

## Development setup

Open `rsbt_app.code-workspace` in VS Code and initialize the repository's
submodules recursively. Use the ESP-IDF Installation Manager to register the
existing checkout at `../../esp-idf` and install or reuse its toolchain. Then run
**ESP-IDF: Select Current ESP-IDF Version** and choose that checkout.

The ESP-IDF extension stores the selected setup in `.vscode/settings.json`.
That file is machine-specific and ignored; shared project settings are stored
in `rsbt_app.code-workspace`.

## License

The project-authored files are licensed under the GNU General Public License
version 3 or later. See [`LICENSE`](LICENSE).

When linked for use on Espressif hardware, the additional permission in
[`LINKING-EXCEPTION.md`](LINKING-EXCEPTION.md) allows distribution with
Espressif's binary-only runtime libraries. ESP-IDF, its components, bundled
audio assets, and other third-party material remain subject to their own
licenses.

## Production data

Copy the sanitized examples in `scripts/production/` to create local
`session.json` and `serial_database.json` files. The local files are ignored
by Git because they contain machine-specific settings and production records.
