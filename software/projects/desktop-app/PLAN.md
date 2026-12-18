# Desktop App Cleanup Plan

Goal: put the model side (main process, BLE, protocol, state) on a clean, canonical Electron
footing before the UI redesign. Each phase should leave the app working end to end.

Status: Phases 1–3 and redesign prep complete and hardware-tested. Phase 4 (UI redesign) is next,
pending design discussion.

Behavior is preserved except where an item below is explicitly called out as a bug fix.

## Phase 1 — Electron lifecycle and security baseline ✅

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

## Phase 2 — Split `main.js` into modules and harden the protocol layer ✅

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
  - [x] RCU install `error` phase fails the update immediately instead of waiting out the timeout.
  - [x] Device info is re-read after the RCU install reports `done` (firmware reports `done` only
        after the new RCU checks in), so the header shows the new RCU version before the ESP32
        update starts. The ESP32 version refreshes through the startup exchange after reboot.
- [x] Enforce one long-running operation at a time in the main process.
- [x] Add JSON-RPC `id` matching so late replies cannot be attributed to the next request.
      Firmware echoes `id` (`BLEServer.cpp` `handleJSONRPCCharWrite`); the app still accepts
      replies without `id` from older firmware.

## Phase 3 — State store, settings flow, tests, and tooling ✅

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
- [x] Fix `npm ci` on current Node (pre-existing break): the `node-gyp` 7 pulled in by
      `dbus-next` -> `usocket` 0.3 cannot run there. Resolved by overriding `usocket` to the
      API-compatible 1.1.0 (see Prep below).
- [x] Update README for the new layout and commands.

## Follow-ups found during Phases 1–3 ✅

- [x] Rebuild and flash firmware with the `id` echo (verified on RS-1 firmware 0.2.2).
- [x] Hardware-test firmware update (RCU + ESP), diagnostics with crashes, host change, and
      factory reset through the new services.
- [x] Packaging: built and ran a Linux AppImage (`npm run dist:linux`) with electron-builder's
      default native rebuild; it connects to RS-1. The V8 sandbox crash from rebuilding noble
      for Electron only happened on Electron 36. Packaged macOS and Windows builds still need a
      check on those machines.
- [x] Font path: `theme.css` now loads `../fonts/Michroma-Regular.ttf`. The font was declared
      but never used, so there is no visual change until the redesign uses it.
- [x] Dependency health: production `npm audit` is clean.

## Prep for the redesign ✅

- [x] Electron 36 → 45.8.2 (bundles Node 24); electron-builder → 26.18. Reviewed breaking
      changes: the Electron 45 sandboxed-preload changes don't affect `src/preload.js`.
- [x] `archiver` 7 → 8 (ESM-only; loaded with Node 24's `require(esm)`; `new ZipArchive()`).
- [x] Overrides: `usocket` ^1.1.0, `xml2js` ^0.6.2, `readdir-glob` → `minimatch` ^11; removed the
      temporary `node-gyp` override.
- [x] Remaining `npm audit` findings are dev-only (electron-builder's build tooling).

Open, low priority:

- [ ] Verify packaged macOS (`npm run dist:mac`) and Windows (`npm run dist:win`) builds.
- [ ] Packaging polish: app icon (currently Electron's default) and `desktopName` for Linux.

## Phase 4 — UI redesign

Not started. Design direction to be discussed first.

Build the new UI against the preload API (`window.rs1`) from Phase 1 and the state store from
Phase 3. Decisions to make with the design:

- Renderer stack. Leading option: Svelte 5 + Vite, with TypeScript in the renderer. Adopting it
  replaces the hand-written DOM updates in `ui-controller.js`, so it belongs with the redesign
  rather than before it.
- Regroup the flat app state into per-feature sections to match the new UI.

## Verification for each phase

- `npm test`, `npm run lint`, and `npm run typecheck` pass.
- App launches, connects to RS-1, loads Settings / Monitor / Utilities.
- Change a setting, watch Monitor polling, change host, collect diagnostics.
- Firmware update with a valid `.rsbin`, and rejection of an invalid or mismatched one.
