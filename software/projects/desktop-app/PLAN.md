# Desktop App Cleanup Plan

Goal: put the model side (main process, BLE, protocol, state) on a clean, canonical Electron
footing before the UI redesign. Each phase should leave the app working end to end.

Status: Phases 1–3 and redesign prep complete and hardware-tested. Phase 4 (UI redesign) is
built and in review; see its checklist.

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
  ble/rpc-client.js     call(method, params) -> result, throws Rpc_Error
  ble/binary-frames.js  OTA frame encoding, core-dump frame decoding (pure)
  rsbin.js              .rsbin header parsing, bin slicing, validation (pure)
  device-session.js     startup exchange, reconnect, OTA commit after reboot
  services/             ota, ric-ota, diagnostics, status-poller, settings, host, factory-reset
  state-store.js        owns state, emits change events
src/preload.js
src/renderer/           html, ui-controller, vu-meter, styles, assets
```

- [x] Extract `protocol.js`, `transport.js`, `rpc-client.js`, and `binary-frames.js`.
- [x] Make the RPC client return `result` or throw `Rpc_Error`, and use it everywhere.
      Fixes calls that never checked for errors and the `error.msg` / `error.message` mismatch.
- [x] Add a connect timeout and handle the adapter turning off.
- [x] Extract `rsbin.js` with validation: missing header terminator, bin bounds, CRC check,
      chunk size alignment for the `offset / 16` framing.
- [x] Move each feature into a service and fix its error paths:
  - [x] RIC OTA failure must stop the update and not continue to the BARB OTA.
  - [x] OTA, diagnostics, host change, and factory reset always return to a recoverable state
        on failure and report a specific error instead of "Invalid .rsbin file".
  - [x] Host change checks the reply and refreshes `device_info`.
  - [x] Diagnostics can be cancelled from the Back button.
  - [x] RIC install `error` phase fails the update immediately instead of waiting out the timeout.
  - [x] Device info is re-read after the RIC install reports `done` (firmware reports `done` only
        after the new RIC checks in), so the header shows the new RIC version before the BARB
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
- [x] Live slider updates while dragging via `Settings_Writer`: per-key latest-value-wins,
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
- [x] Hardware-test firmware update (RIC + BARB), diagnostics with crashes, host change, and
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

## Phase 4 — UI redesign (built; in review)

### Design brief (from Jay's notes)

- Start from scratch; the current layout wastes space (big buttons, big tables, tabs).
- One screen if it isn't cluttered. Device info always visible.
- Monitoring as widgets, not a raw table: small meters/indicators for temperatures (firmware
  reports centi-°C; convert to °C) and uptime, plus improved audio level meters.
- EQ lives next to the audio meters. Meters and EQ widgets should be programmatic, flexible,
  and look/feel better.
- Status polling runs constantly, but pauses during bandwidth-heavy work (firmware update,
  diagnostics).
- Utilities compacted, with pop-over descriptions instead of long text.
- Clear, modern, pleasant; a little tech-nerdy fun. Techy audience (open-source hardware that
  may be commercialized).
- Dark theme: dark-dark gray, not black. Inspiration: Omarchy's Tokyo Night theme.
- Brand: "Electrosleuth" wordmark in Barlow Bold with space reserved for a future logo; Barlow
  throughout. Work-in-progress palette, configurable and shared: primary `#00CC66`, secondary
  `#51A7B8`, light neutral `#EDE7E3`.
- Simple stack unless a library clearly makes it cleaner or more maintainable.

### Decisions

- Layout: single screen, no tabs, default window 1200×760, scales down to about 1000×660.
  - Header: logo slot, wordmark, connection status pill.
  - Left rail: device card (model, serial, host, BARB/RIC versions); system card with RIC and
    PCB temperature gauges and live uptime; utilities as compact icon buttons with hover
    descriptions, each opening a focused dialog.
  - Main: audio meters (stereo in/out, peak hold, dB scale) next to the 5-band EQ with a live
    response curve and draggable band handles; compact settings list generated from device
    metadata (toggles, selects, sliders, info popovers) so other hosts' settings appear
    automatically.
- EQ curve uses the firmware's real filters: band 0 low shelf, bands 1–3 peaking, band 4 high
  shelf, Q 0.707, 44.1 kHz, esp-dsp/RBJ formulas.
- Firmware fix: `Biquad.cpp` parametric used `omega = π·f/fs` (bands 1–3 peaked at half their
  set frequency); corrected to `2π·f/fs`.
- Diagnostics always available (logs and status help even without crashes); show crash count.
- Factory reset requires confirmation.
- Stack: Svelte 5 + Vite + TypeScript renderer; Barlow bundled via `@fontsource/barlow` so it
  works offline. Main process and preload stay CommonJS. `npm start` builds and runs;
  `npm run dev` adds hot reload.
- Theme tokens in CSS variables (brand colors plus Tokyo Night-inspired surfaces/accents).
- App state regrouped into per-feature sections, with types shared by main (JSDoc) and the
  renderer (TypeScript).

### Build-out

- [x] Firmware: fix parametric EQ center frequency (`Biquad.cpp`).
- [x] Regroup app state per feature (`src/shared/types.ts`); update store, services, tests.
- [x] Polling policy: poll while connected and a window is open; pause during firmware update
      and diagnostics; remove the tab-selection IPC.
- [x] Svelte 5 + Vite + TypeScript build: config, dev script with hot reload, main loads the
      built renderer (or dev server), packaging includes the build output.
- [x] Renderer core: typed bridge, reactive app state, theme tokens, fonts, layout shell, header.
- [x] Widgets: device card, temperature gauges, uptime, stereo meters, EQ curve + band
      controls, settings rows with popovers.
- [x] Utility dialogs: firmware update, host change, diagnostics (with customer info form),
      factory reset confirmation.
- [x] Remove the old renderer (`ui-controller.js`, `vu-meter.js`, noUiSlider, old CSS/assets).
- [x] Tests (EQ math, meter ballistics, formatting, polling policy), lint, typecheck, live
      check on RS-1 (drag-to-device EQ, dialogs, tooltips), `npm run dev`, packaged AppImage;
      README updated.

- [x] Review fixes: host dialog selection reset by status polls (also in reset/diagnostics
      dialogs); host change now waits for the automatic restart, verifies the new host after
      reconnect, and reports hosts the RIC rejects (it rejects without restarting).

- [x] Styling pass: subtle vintage audio/tech feel. Beveled, lightly brushed panels with
      engraved title rules; recessed display windows; 7-segment readouts for temperatures and
      uptime; segmented LED level meters and temperature arcs; knob-cap EQ handles; switches
      with indicator LEDs; warm neutral text with amber accents. Deliberately no literal
      car-radio motifs.

- [x] Themes (skins): token schema in `src/renderer/themes/README.md`, registry in
      `src/shared/themes.json`, header picker, choice persisted by the main process to
      `userData/preferences.json` (atomic writes, validated, loaded before first paint).
      Themes: **Aqua VFD** (default; the original look), **Amber Glow** (late-80s/90s BMW:
      matte black, orange-amber LCD readouts with visible unlit segments, dot-matrix lettering),
      and **Minty Green** (early-90s Ford/Alpine/Toyota: green VFD readouts, chunky rounded
      rubber keys, mint accents, yellow warnings).
- [x] CI: `.github/workflows/desktop-app.yml` runs lint, typecheck, tests, renderer build, and an
      unpacked Linux package on Node 24 (no hardware); badge in the root README.
- [ ] Future: pick a default theme from the connected host (manual selection only for now).

### Notes for review

- Temperature gauge scale is 0–100 °C with warning at 70 °C and critical at 85 °C
  (`TempGauge.svelte` props); tune to real limits.
- The EQ handle number badges, band colors, and meter thresholds are all theme-driven
  (`theme.css`).
- The RS-1 must run firmware with the `Biquad.cpp` fix for bands 1–3 to peak where the curve
  shows; older firmware peaks at half the shown frequency.

### Next (after review)

- [ ] Hardware-test the full utility flows in the new UI (firmware update, host change,
      diagnostics with a save, factory reset).
- [ ] Iterate on look and feel with Jay.

## Verification for each phase

- `npm test`, `npm run lint`, and `npm run typecheck` pass.
- App launches, connects to RS-1, and fills in the dashboard.
- Change a setting and EQ band, watch live meters and temperatures, change host, collect
  diagnostics.
- Firmware update with a valid `.rsbin`, and rejection of an invalid or mismatched one.
