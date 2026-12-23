# RS-1 Factory App

Electron utility for resolving RS-1 factory programmers, reading BARB identity values, and eventually programming and validating complete units.

## Development

```bash
npm install
npm run tools:install
npm run dev
```

The app automatically recognizes:

- Pico Debug Probe for RIC: USB `2e8a:000c`
- ESP-PROG for BARB: USB `0403:6010`

BARB OTP reads use the pinned `esptool` dependency in `tools/requirements.txt`. The app discovers
`espefuse` from an active ESP-IDF environment, `PATH`, or the repository `.venv`. You can override
it with `RS_ESPEFUSE_PATH`; Python script overrides can additionally use `RS_PYTHON_PATH`.

`npm run tools:install` expects an active isolated Python environment. It does not install anything
globally.

## Packaging

Production packages should not require Python or an ESP-IDF checkout. Before `npm run dist`, build
the standalone helper in an isolated environment:

```bash
npm run tools:install-build
npm run tools:bundle
npm run dist
```

PyInstaller and serial-native binaries must be built on their target OS. Release CI should therefore
run this sequence separately on Linux, macOS, and Windows. `electron-builder` copies the generated
helper from `tools/dist/` into the app's resources, and the runtime prefers that bundled executable.

## Validation

```bash
npm test
npm run lint
npm run typecheck
npm run build
```

The current milestone intentionally stops after programmer detection/port resolution and BARB OTP inspection. It does not write fuses, flash RIC/BARB, or run DUT tests.
