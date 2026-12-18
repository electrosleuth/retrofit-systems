# Electrosleuth Dashboard

Desktop management app for the Electrosleuth RS-1 platform. RS-1 adds modern Bluetooth and
wireless control to older audio hardware ("hosts"), including but not limited to automotive
radios. This app connects to RS-1 over Bluetooth Low Energy (BLE) and provides a local interface
for configuring and maintaining an installation.

## Features

- Discover and connect to an RS-1 over BLE
- View device, host, RCU, and Bluetooth-module information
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
- Plain HTML, CSS, and JavaScript for the renderer
- `archiver` for diagnostic ZIP creation

`main.js` owns Electron lifecycle, BLE communication, firmware updates, diagnostics, and dialogs.
`ui-controller.js` manages the renderer UI. `ui-main.html` provides the page structure, and
`vu-meter.js` implements the stereo VU meter control.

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

Power on RS-1 and wait for the header status to change from searching/connecting to connected.
The Settings, Monitor, and Utilities tabs populate from the device after the startup exchange
completes.

On Linux, if discovery fails, first verify that the Bluetooth service is running and that the
adapter is powered:

```bash
bluetoothctl show
```

If development tooling has changed, delete no lockfile or package metadata by hand; run `npm ci`
after updating or pulling dependencies.

## Packaging

Packaging configuration is in `electron-builder.json`. To create a distributable with the
installed toolchain:

```bash
npx electron-builder
```

Generated packages are written to `dist/`.

## Style guide

For first-party JavaScript:

- Use `snake_case` for functions, methods, variables, and parameters.
- Prefix module globals and class members with `_`, for example `_main_window` and
  `_status_polling`.
- Use `ALL_CAPS_SNAKE_CASE` for constants.
- Use kebab-case for DOM IDs, `id="audio-settings-table"`.
- Keep Electron, Node, Noble, DOM, CSS, and other third-party API names exactly as their libraries
  define them.
- Keep BLE/JSON-RPC wire names compatible with the firmware. Rename protocol fields on both
  sides when deliberately changing a contract.
- Use `host` for the hardware containing RS-1 and `RCU` for the RS-1 controller unit.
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

Set `SHOW_DEV_TOOLS` in `main.js` to `true` when debugging renderer behavior.

## Scope

This app is an RS-1 device-management client, not a general-purpose Bluetooth scanner. The service
and characteristic UUIDs, command names, binary transfer formats, and `.rsbin` package format are
part of the RS-1 protocol and must remain synchronized with firmware.

## Corresponding firmware

From this directory, the other sides of the system are:

- ESP32/Bluetooth module firmware: `../../../firmware/esp/projects/rsbt_app`
- Shared Electrosleuth ESP32 components, including BLE transport and OTA:
  `../../../firmware/es-components/electrosleuth`
- RCU/RP2040 firmware: `../../../firmware/pico/projects/rs1_app`
- Firmware package and release helpers: `../../../firmware/scripts`

When changing a JSON-RPC method, BLE characteristic behavior, binary protocol, host metadata,
or `.rsbin` field, inspect and update the corresponding firmware side in the same change.
