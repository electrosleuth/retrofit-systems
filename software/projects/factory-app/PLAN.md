# RS-1 Factory App

This is going to be an electron app used for factory programming of OTA and firmware assets for the RS-1 hardware.

RS-1 contains 2 processors that we'll interact with:
* RIC: The main microcontroller responsible for integrating into the host device. This is an RP2040 microcontroller. We interact with it over SWD and UART using a Pico Debug Probe.
* BARB: The microcontroller responsible for Bluetooth audio streaming, interaction with host audio, audio DSP, OTA updates, and remote settings over BLE. This is an ESP32 WROVER module. We interact with it over UART using the ESP-PROG device from Espressif.

## High-Level Jobs
* Detect Pico Debug Probe presence by filtering for USB VID=0x2E8A (the USB VID for Raspberry Pi), PID=0x000c (the PID for Pico Debug Probe). If possible, resolve the serial port path of this device automatically using system USB enumeration tools
* For the ESP-PROG, do the same but looking for VID=0x0403 and PID=0x6010 (the PID for ESP-PROG). If possible, resolve the serial port path of this device automatically using system USB enumeration tools
* Display current product & serial number from OTP memory contents for BARB to know if a device is virgin
* Program OTP memory on BARB using esp-idf CLI tools to write product Id and serial number
* Program BARB firmware using esp-idf CLI tools over UART
* Program RIC firmware using openocd over SWD
* Display programming progress and status for both RIC and BARB in a console view (aka the CLI output as the programming is happening)
* For RIC and BARB, display their UART output in their respective status console (clearly separate the programming progress vs. DUT console output) so we can monitor them
* Executing serial commands to both RIC and BARB to execute a built-in-self-test to test the hardware and collect results (we can stub this as the testing step for now, we'll add this later)

## UI Layout And Flow

We want to make it so that if desired, the entire programming and validation process could be a one-click operation for a factory technician. That means the following need to specified up front:
* Appropriate serial ports, as discussed (only if auto-detection is not possible)
* Product ID and serial number for BARB to be programmed into OTP memory
* A path to an RS-1 firmware release package

However, sometimes we may want to skip some steps of this, so I'm thinking there should check-boxes for each major step that default ON but can be turned off before a programming operation begins:
* Write BARB OTP
* Program BARB firmware
* Program RIC firmware
* Execute Tests

I'm thinking something where we have a left bar with the high-level steps that we progress through as the programming is performed.

I'm thinking somewhere (maybe the top?) is where we would show:
* Status of ESP-PROG and Pico Debug Probe connections
* Current product & serial number for BARB (from OTP memory)

Otherwise I'm open to whatever is the most clear and useful organization for the rest of the UI and how they occupy the main area. Theme should be dark, take styling and color queues from `desktop-app` mentioned below as far as fonts and overall look and feel. But basically, it should be clear and easy to use for the user, that's the goal.

## Existing Work
* We have a desktop-app that is also and Electron app, but is for interacting with the device over BLE after deployment. However, we should stick to the same basic tech stack, code style, and organization we have there
* Previously this job was done by a script in`firmware/esp/projects/barb_fw/scripts/production/finalize.py`. Some of the asset names are old, but it shows the basic flow and how serial numbers get constructed and devices got saved in our "database". See the `firmware/scripts/build-rs1-fw-package.py` to see the current way releases are packaged. The user should just select the top level `rs1-fw-X` directory for the release they want to use. It should work with both true release packages and development (branch) builds

## Terminology

* The two processors are always referred to as **RIC** and **BARB**.
* "Copro" and "coprocessor" terminology is retained only in legacy firmware/build paths and is not used in new factory-app code or UI.

## Implementation Progress

### Milestone 1: Project setup, programmer resolution, and BARB OTP inspection

* [x] Scaffold Electron + Vite + Svelte with the same basic stack and visual language as `desktop-app`
* [x] Add a sandboxed preload bridge and main-process hardware service
* [x] Detect Pico Debug Probe for RIC at USB `2e8a:000c`
* [x] Detect ESP-PROG for BARB at USB `0403:6010`
* [x] Resolve serial-port candidates, preferring the FTDI interface 1 UART channel
* [x] Read ESP32 eFuse `BLOCK3` through `espefuse` and decode product ID and serial using BARB's firmware layout
* [x] Display programmer state and BARB's current OTP identity
* [x] Add unit coverage for USB matching, port ordering, OTP parsing, and text/JSON command fallback
* [x] Pin development tool dependencies and automatically discover `espefuse` from the repository venv or an active ESP-IDF environment
* [x] Provide a PyInstaller build for a standalone `espefuse` helper and bundle it into packaged Electron applications
* [x] Validate the read flow on physical hardware and confirm the ESP-PROG interface/OTP output on the target workstation

The physical read was validated with the attached programmers and an RS-1 DUT.

### Milestone 2: Finalization preparation

* [x] Define new RS-1 product allocations as model `B001` / product ID `10`
* [x] Continue to read legacy `A208` / product ID `208` identities without exposing them for new allocation
* [x] Add editable serial fields with live preview and validation
* [x] Store product defaults and finalized-unit history in a local SQLite database under Electron `userData`
* [x] Select and validate top-level release or development package directories
* [x] Expose operation checkboxes and a readiness summary without enabling destructive execution
* [x] Commit a serial allocation transactionally after a successful BARB OTP write

### Milestone 3: BARB OTP writing

* [x] Require a virgin, successfully read BARB before writing
* [x] Encode the displayed serial as variant then revision in BLOCK3 bytes 3 and 4
* [x] Require a native irreversible-operation confirmation with the exact serial, product ID, and port
* [x] Invoke `espefuse burn_block_data --offset 0 BLOCK3`
* [x] Read the values back and verify exact serial/product ID agreement
* [x] Allocate the serial and advance product defaults only after the burn command succeeds
* [ ] Physical validation on a virgin DUT, including power cycle and re-read

No RIC/BARB firmware programming, serial monitor, or self-test action is enabled in this milestone.

### Milestone 4: BARB firmware programming

* [x] Resolve and package standalone `esptool` alongside `espefuse`
* [x] Enable BARB programming independently or after OTP writing
* [x] Use current ESP-IDF offsets from `flasher_args.json`
* [x] Stream command output into a BARB programming console
* [x] Require a valid package and successful OTP read preflight
* [x] Keep RIC programming and tests disabled
* [ ] Physical validation of BARB programming on a DUT

The local database is intentionally single-workstation for now. Product definitions and serial formatting are independent of the storage implementation, so a future shared database can be introduced without changing the OTP or release-package workflow.

## Open Questions / Need Help
* We used to rely on a `session.json` file to set all the fields of the serial number (product ID, CM code, week and year of manufacture, sequence, etc.). Then we used a very lazy `serial_database.json` file to store info about units that had been allocated and finalized. I want to improve this system with these goals:
  * A local SQLite database is used for the current development/factory-workstation scale. It is stored in Electron `userData`, not in the repository, and does not require a hosted service.
  * The user should be able to select from a list of products to finalize, each tied to a product ID. Currently, we'd just have `RS-1`, and that maps to product ID 10. At that point, all the selectors for the various serial number in put fields (`hw_variant`, `hw_revision`, `cm_id`, `week`, `year`, and `sequence`) should auto-populate the last used values for that product, with the sequence number incremented by 1 (the next open value).
  * Each value can be changed though, since this could be a new revision, different build batch, etc. Here is roughly how things should map:
  * Product Name -> `product_id` and `fw_proj_name` (implemented as a declarative list in `src/main/config/products.js`; current RS-1 uses model `B001` and product ID `10`)
  * HW Variant -> `hw_variant` (a single character text input)
  * HW Revision -> `hw_revision` (a single character text input)
  * CM ID -> `cm_id` (a single character text input)
  * Week -> `week` (a 2-digit numeric input)
  * Year -> `year` (a 2-digit numeric input)
  * Sequence -> `sequence` (a numeric input, auto-incremented based on last used value for the product, formatted to 4 digits with leading zeros)
  * All inputs should be validated before writing
  * A live-updating preview of the full serial number should be displayed as the user fills in the fields, reflecting any changes immediately

## Other instructions
* Keep this plan updated as the project evolves and feel free to create new sections for progress, steps, etc.