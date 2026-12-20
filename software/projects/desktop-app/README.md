# Electrosleuth Dashboard

Desktop management app for the Electrosleuth RS-1 platform. RS-1 adds modern Bluetooth and
wireless control to older audio hardware ("hosts"), including but not limited to automotive
radios. This app connects to RS-1 over Bluetooth Low Energy (BLE) and provides a local interface
for configuring and maintaining an installation.

## Features

- Discover and connect to an RS-1 over BLE
- View device, host, RIC, and BARB information
- Monitor live status and telemetry
- Read and change supported device settings
- Configure the equalizer and audio settings
- Select the host into which RS-1 is installed
- Install `.rsbin` firmware packages over BLE
- Factory reset the device
- Collect status, logs, crash information, and core dumps into a local ZIP report

## Technology

- [Electron](https://www.electronjs.org/) for the desktop application shell and renderer UI
- [`@stoprocent/noble`](https://www.npmjs.com/package/@stoprocent/noble) for BLE communication
- JSON-RPC over a BLE characteristic for commands and status
- A second BLE characteristic for binary firmware and core-dump transfers
- [Svelte 5](https://svelte.dev/) + TypeScript for the renderer, built with [Vite](https://vite.dev/)
- [Barlow](https://fonts.google.com/specimen/Barlow) and Barlow Semi Condensed (bundled via
  `@fontsource`), [DSEG7](https://www.keshikan.net/fonts-e.html) for 7-segment readouts,
  [Doto](https://fonts.google.com/specimen/Doto) for dot-matrix display lettering, and
  [Lucide](https://lucide.dev/) icons
- `archiver` for diagnostic ZIP creation

## Layout

```
src/main/main.js              Electron lifecycle and window
src/main/ipc.js               ipcMain.handle API used by the renderer
src/main/protocol.js          UUIDs, JSON-RPC methods, binary domains (mirror firmware)
src/main/ble/transport.js     noble scan/connect, serialized GATT operations
src/main/ble/rpc-client.js    JSON-RPC calls; returns result or throws Rpc_Error
src/main/ble/*.js             binary frame encoding, core-dump reassembly
src/main/rsbin.js             .rsbin parsing and validation
src/main/device-session.js    startup exchange, reconnect, one-operation-at-a-time lock
src/main/state-store.js       app state; changes are pushed to the renderer
src/main/services/            firmware update, diagnostics, settings/host/reset, status polling
src/shared/types.ts           App_State and window.rs1 types shared by main (JSDoc) and renderer
src/preload.js                contextBridge API exposed to the renderer as window.rs1
src/renderer/App.svelte       single-screen layout
src/renderer/theme.css        shared styles and theme-independent tokens (brand colors live here)
src/renderer/themes/          one CSS file per theme (skin); see themes/README.md
src/shared/themes.json        theme registry (id, display name); first entry is the default
src/main/preferences.js       app preferences (theme) persisted to userData/preferences.json
src/renderer/components/      cards, meters, EQ, settings, utility dialogs, ui/ primitives
src/renderer/lib/             state sync, setting edits, EQ/meter math, formatting
scripts/dev.mjs               `npm run dev`: Vite dev server + Electron with hot reload
test/                         node:test unit tests, including a fake RS-1 for session flows
```

The renderer runs sandboxed with context isolation and no Node access. It talks to the main
process only through `window.rs1` (see `src/preload.js`); the main process owns all device state
and pushes snapshots to the renderer, which renders them as a function of that state.

The theme (skin) is chosen in the header and saved to `preferences.json` in Electron's
`userData` folder. Themes change the display look and feel (readout color, display glass, EQ
curve and bands, meters, panel material); brand colors and layout stay the same. To add one,
follow `src/renderer/themes/README.md`.

Settings are generated from the device's `settings.getAll` metadata, so new firmware settings
appear without UI changes; add friendlier names and descriptions in
`src/renderer/lib/setting-text.ts`. The EQ curve models the firmware's filters
(`src/renderer/lib/eq.ts`); keep it in sync with `BARBOutputPlugin.h` and `Biquad.cpp`.

## Requirements

- A BLE-capable computer
- Node.js and npm
- A powered RS-1 device advertising nearby
- On Linux: a running BlueZ/D-Bus Bluetooth stack and permission for the local user to access it

Keep Node.js on a current LTS release and use the committed lockfile for reproducible installs.

## Install and run

From a fresh checkout:

```bash
cd software/projects/desktop-app
npm ci
npm start
```

`npm start` builds the renderer and launches the app. Power on RS-1 and wait for the header
status to change to Connected; the dashboard fills in after the startup exchange completes.

For UI work, `npm run dev` serves the renderer from Vite with hot reload. Main-process changes
still need a restart.

On Linux, if discovery fails, first verify that the Bluetooth service is running and that the
adapter is powered:

```bash
bluetoothctl show
```

If development tooling has changed, delete no lockfile or package metadata by hand; run `npm ci`
after updating or pulling dependencies.

## Development checks

```bash
npm test           # unit tests (no hardware required)
npm run lint       # ESLint (main process, preload, tests, tooling)
npm run typecheck  # tsc for main-process JSDoc types + svelte-check for the renderer
```

CI (`.github/workflows/desktop-app.yml`) runs `npm ci`, `lint`, `typecheck`, `test`, `build`,
and an unpacked Linux package on Node 24 LTS for every change under this directory.
`package.json` `allowScripts` lists the dependencies allowed to run install scripts (npm 11+);
approve new ones with `npm install-scripts approve <pkg>` after reviewing them.

## Packaging

Packaging configuration is in `electron-builder.json`:

```bash
npm run dist:mac    # or dist:win, dist:linux
```

Generated packages are written to `dist/`.

Native modules (`@stoprocent/noble` has no Linux prebuild) compile at install time and are
rebuilt for Electron during packaging; both builds work with the current Electron. Packaging on
Linux needs a C/C++ toolchain, Python 3, and the libudev headers (`libudev-dev` on
Debian/Ubuntu, `systemd-libs` on Arch) for the `usb` module.

`package.json` overrides a few transitive dependencies of the unmaintained `dbus-next`
(Linux BLE): `usocket` 1.x builds on current Node, and `xml2js` 0.6 fixes a security advisory.
Inside Electron, `dbus-next` falls back to Node's `net` socket when `usocket` cannot load, which
is expected. A scoped `minimatch` override clears an advisory in `archiver`'s glob helper.

## Style guide

For first-party JavaScript, TypeScript, and Svelte:

- Use `Capital_Snake_Case` for classes, enum classes, interfaces, type aliases, and JSDoc
  typedefs, for example `Factory_Reset_Section`, `Rpc_Client`, and `User_Error`. Single-word
  names stay as-is (`Setting`, `Toast`).
- Use `snake_case` for functions, methods, variables, and parameters.
- Prefix module globals and class members with `_`, for example `_main_window` and
  `_status_polling`.
- Use `ALL_CAPS_SNAKE_CASE` for constants.
- Use kebab-case for DOM IDs, `id="audio-settings-table"`.
- Svelte component files and their imports use `PascalCase` (`EqPanel.svelte`), per Svelte
  convention.
- Keep Electron, Node, Noble, DOM, CSS, and other third-party API names exactly as their libraries
  define them.
- Keep BLE/JSON-RPC wire names compatible with the firmware. Rename protocol fields on both
  sides when deliberately changing a contract.
- Use `host` for the hardware containing RS-1, `RIC` for the integration controller, and `BARB` for the Bluetooth audio processor.
- Keep user-facing firmware, status, and error messages specific and actionable.

When renaming a DOM ID or protocol method, update every declaration, lookup, and caller in the
same change.

## Troubleshooting

- **No device found:** confirm RS-1 is powered and advertising, Bluetooth is enabled, and no other
  process or computer is actively connected to it.
- **Startup exchange incomplete:** wait for device information, settings, status, and host support
  to finish loading before sending changes.
- **No crash folders in a diagnostic ZIP:** RS-1 is likely reporting no stored crash reports.
  The report will still contain current status and logs.
- **Firmware update fails:** confirm the `.rsbin` package matches the connected product and that
  power/BLE remain uninterrupted.

Run `RS_DEV_TOOLS=1 npm start` to open DevTools when debugging renderer behavior.

## Scope

This app is an RS-1 device-management client, not a general-purpose Bluetooth scanner. The service
and characteristic UUIDs, command names, binary transfer formats, and `.rsbin` package format are
part of the RS-1 protocol and must remain synchronized with firmware.

## Corresponding firmware

From this directory, the other sides of the system are:

- BARB firmware: `../../../firmware/esp/projects/barb_app`
- Shared Electrosleuth ESP32 components, including BLE transport and OTA:
  `../../../firmware/es-components/electrosleuth`
- RIC firmware: `../../../firmware/pico/projects/ric_app`
- Firmware package and release helpers: `../../../firmware/scripts`

When changing a JSON-RPC method, BLE characteristic behavior, binary protocol, host metadata,
or `.rsbin` field, inspect and update the corresponding firmware side in the same change.
