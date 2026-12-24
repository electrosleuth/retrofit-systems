# RS-1 Factory App

Electron utility for resolving RS-1 factory programmers, reading BARB identity values, and eventually programming and validating complete units.

## Development

Use an isolated Python environment for the factory tooling. The repository's existing `.venv` is
the preferred option:

```bash
source .venv/bin/activate
npm install
npm run tools:install
npm run dev
```

The app automatically recognizes:

- Pico Debug Probe for RIC: USB `2e8a:000c`
- ESP-PROG for BARB: USB `0403:6010`

BARB OTP reads and firmware programming use the pinned `esptool` dependency in
`tools/requirements.txt`. The app discovers `espefuse` and `esptool` from an active ESP-IDF
environment, `PATH`, or the repository `.venv`. Override them with `RS_ESPEFUSE_PATH` and
`RS_ESPTOOL_PATH`; Python script overrides can additionally use `RS_PYTHON_PATH`.

`npm run tools:install` expects an active isolated Python environment. It does not install anything
globally.

## Packaging

Production packages do not require Python or an ESP-IDF checkout. Build the standalone helpers and
Electron distribution with:

```bash
source .venv/bin/activate
npm run tools:install-build
npm run dist
```

`npm run dist` rebuilds the bundled `espefuse` and `esptool` helpers before packaging, so it fails if
either helper cannot be created rather than silently producing an incomplete installer.

PyInstaller and serial-native binaries must be built on their target OS. Release CI should therefore
run this sequence separately on Linux, macOS, and Windows. `electron-builder` copies the generated
helpers from `tools/dist/` into the app's resources, and the runtime prefers those bundled executables.

## Finalization Data

New units use the declarative RS-1 product definition with model `B001` and product ID `10`. The
app can still read and display legacy `A208` / product ID `208` units, but does not offer that old
identity for new allocation.

Product defaults and finalized-unit history use SQLite at the platform-specific Electron `userData`
path (shown in the app). This avoids a hosted database and keeps operational factory records outside
the repository. A serial is not reserved merely by opening the app or editing fields; it should only
be committed after a successful finalization step. For multiple factory workstations, a future export
or centrally hosted database can be added without changing the product or serial model.

The preparation screen validates the current release package layout:

- `ric/ric_fw_combined_v*.elf`
- `ric/ric_fw_app_only_v*.bin`
- `barb/barb_fw_app_v*.bin`
- `barb/barb_fw_bootloader_v*.bin`
- `barb/barb_fw_partition_table_v*.bin`
- `barb/barb_fw_ota_data_v*.bin`

## Validation

```bash
npm test
npm run lint
npm run typecheck
npm run build
```

The current milestone stops after programmer detection, BARB OTP inspection, serial preparation,
firmware-package validation, BARB OTP writing, and BARB firmware programming. OTP and BARB programming
can be selected independently or run sequentially. RIC programming and DUT tests remain disabled.
Electron displays a separate operation confirmation containing the selected actions and serial port.

After a successful burn command, the app records the allocated identity in SQLite, increments the
product sequence, and immediately reads BLOCK3 back for verification. Power-cycle the DUT and reload
OTP in the app as the final physical confirmation.

BARB programming streams `esptool` output into the command console and flashes the package at the
generated ESP-IDF offsets:

- Bootloader: `0x1000`
- Partition table: `0xb000`
- OTA data: `0xc000`
- Application: `0xe0000`

Flash size is detected by `esptool`, matching the release package's generated
`flash_project_args`, rather than being hard-coded. The programming baud matches ESP-IDF's default
of 460800.

Programming is limited to five minutes and reports the captured command failure if `esptool` exits
unsuccessfully.
