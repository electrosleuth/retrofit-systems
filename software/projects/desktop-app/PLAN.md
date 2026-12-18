# Desktop App Cleanup Plan

Goal: put the model side (main process, BLE, protocol, state) on a clean, canonical Electron
footing before the UI redesign. Each phase should leave the app working end to end.

Behavior is preserved except where an item below is explicitly called out as a bug fix.

## Phase 1 — Electron lifecycle and security baseline

- [x] Create the BLE session once in `app.whenReady()` instead of on every `did-finish-load`
      (reloading the window currently creates a second BLE stack with duplicate noble listeners).
      Push the current state to the window when it finishes loading.
- [x] Guard all sends to the renderer against a missing or destroyed window.
- [x] Add `requestSingleInstanceLock()`, `window-all-closed`, `activate`, and disconnect on quit.
- [x] Use `win.loadFile()` instead of `url.format`.
- [x] Use `app.getPath('userData')` / OS temp directories instead of hand-built paths, and
      `fs.promises` instead of sync calls in async flows.
- [x] Parent dialogs to the main window.
- [x] Add `preload.js` using `contextBridge` and switch to `contextIsolation: true`,
      `nodeIntegration: false`, `sandbox: true`.
- [x] Replace fire-and-forget `ipcMain.on` / `ipcRenderer.send` with
      `ipcMain.handle` / `ipcRenderer.invoke` so errors reach the renderer.
- [x] Move the inline `init_page()` script out of the HTML so the CSP applies without exceptions.

## Phase 2 — Split `main.js` into modules and harden the protocol layer

Target layout:

```
src/main/
  main.js               app lifecycle + window only
  ipc.js                ipcMain.handle(...) -> services
  protocol.js           UUIDs, JSON-RPC method names, binary domain IDs (mirror firmware)
  ble/transport.js      noble scan/connect/discover, GATT queue, writes with timeout
  ble/rpc-client.js     call(method, params) -> result, throws RpcError
  ble/binary-frames.js  OTA frame encoding, core-dump frame decoding (pure)
  rsbin.js              .rsbin header parsing, bin slicing, validation (pure)
  device-session.js     startup exchange, reconnect, OTA commit after reboot
  services/             ota, rcu-ota, diagnostics, status-poller, settings, host, factory-reset
  state-store.js        owns state, emits change events
src/preload.js
src/renderer/           html, ui-controller, vu-meter, styles, assets
```

- [x] Extract `protocol.js`, `transport.js`, `rpc-client.js`, and `binary-frames.js`.
- [x] Make the RPC client return `result` or throw `RpcError`, and use it everywhere.
      Fixes calls that never checked for errors and the `error.msg` / `error.message` mismatch.
- [x] Add a connect timeout and handle the adapter turning off.
- [x] Extract `rsbin.js` with validation: missing header terminator, bin bounds, CRC check,
      chunk size alignment for the `offset / 16` framing.
- [x] Move each feature into a service and fix its error paths:
  - [x] RCU OTA failure must stop the update and not continue to the ESP OTA.
  - [x] OTA, diagnostics, host change, and factory reset always return to a recoverable state
        on failure and report a specific error instead of "Invalid .rsbin file".
  - [x] Host change checks the reply and refreshes `device_info`.
  - [x] Diagnostics can be cancelled from the Back button.
- [x] Enforce one long-running operation at a time in the main process.
- [x] Add JSON-RPC `id` matching so late replies cannot be attributed to the next request.
      Firmware echoes `id` (`BLEServer.cpp` `handleJSONRPCCharWrite`); the app still accepts
      replies without `id` from older firmware.

## Phase 3 — State store, settings flow, tests, and tooling

- [x] Add `state-store.js` with all state fields declared up front (typed with JSDoc) and
      coalesced change notifications that main forwards to the window. The state stays flat
      so the current renderer keeps working; regroup it into per-feature sections as part of
      the Phase 4 UI rewrite.
- [x] Update stored settings after a successful `settings.set`.
- [x] Stop slider controls from writing every setting on creation; send float settings without
      truncation.
- [x] Live slider updates while dragging via `SettingsWriter`: per-key latest-value-wins,
      at most one write in flight per key, writes start ≥150 ms apart, final value always sent.
- [x] Remove dead code: `generate_uuid`, `_cr_version_string`, `ble_supported` WebBluetooth path,
      the undefined `statusTableBody` reference.
- [x] Add unit tests with `node:test` for `rsbin`, `binary-frames`, RPC fragment reassembly, and
      core-dump assembly.
- [x] Add ESLint (flat config) and `// @ts-check` with JSDoc types for protocol and state shapes.
- [x] Dependencies: remove unused `electron-prompt`, `electron-packager`, and `date-and-time`;
      keep `dbus-next` (peer dependency of noble's dbus bindings).
- [x] Packaging: `files` whitelist, Linux target, npm `dist:*` scripts replacing `scripts/*.sh`.
      No `install-app-deps` postinstall: rebuilding noble against Electron headers crashes the
      V8 sandbox, and the Node-header N-API build already works in Electron.
- [x] Override `node-gyp` to 11.x: the 7.x pulled in by `dbus-next` -> `usocket` fails to build
      on current Node, which broke `npm ci` (pre-existing).
- [x] Update README for the new layout and commands.

## Follow-ups found during Phases 1–3

- [ ] Rebuild and flash firmware with the `id` echo, then confirm stale replies are dropped on
      hardware (the app works with both old and new firmware).
- [ ] Hardware-test firmware update (RCU + ESP), diagnostics with crashes, host change, and
      factory reset through the new services.
- [ ] Packaging: electron-builder rebuilds native modules by default (`npmRebuild`), which may
      hit the same V8 sandbox crash in packaged builds. Verify a packaged build on each
      platform; set `"npmRebuild": false` if it crashes.
- [ ] `styles/theme.css` loads `url('fonts/...')`, which resolves to `styles/fonts/` and does
      not exist, so the Michroma font probably never loads (pre-existing; fix in the redesign).
- [ ] `npm audit` reports advisories in dev/transitive dependencies, including Electron 36;
      plan an Electron upgrade.

## Phase 4 — UI redesign

Build the new UI against the preload API from Phase 1 and the state store from Phase 3.

## Verification for each phase

- `npm test` and `npm run lint` pass (once added).
- App launches, connects to RS-1, loads Settings / Monitor / Utilities.
- Change a setting, watch Monitor polling, change host, collect diagnostics.
- Firmware update with a valid `.rsbin`, and rejection of an invalid or mismatched one.
