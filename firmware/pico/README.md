# Raspberry Pi Pico build and debug setup

This repository uses the standard RP2040 CMSIS-DAP probe interface. No custom
OpenOCD source checkout or Picoprobe OpenOCD driver is required.

## Prerequisites

On Omarchy or another Arch-based system:

```bash
omarchy pkg add openocd arm-none-eabi-gcc arm-none-eabi-newlib arm-none-eabi-gdb cmake ninja
```

Install the VS Code `Cortex-Debug` extension and clone the repository with all
of its submodules:

```bash
git clone --recurse-submodules https://github.com/electrosleuth/retrofit-systems.git
cd retrofit-systems
git submodule update --init --recursive
```

The Arch `openocd` package provides the CMSIS-DAP adapter, RP2040 target
scripts, and udev permissions for CMSIS-DAP devices. The Cortex-Debug launch
configurations use `openocd` from `PATH`.

## Debugging

Open a Pico project workspace in VS Code, build the firmware, connect a
CMSIS-DAP Picoprobe, and start the `Pico Debug` launch configuration.

The default configuration selects the first connected CMSIS-DAP probe. To
select a probe when more than one is attached, copy
`.vscode/picoprobe_serial.cfg.example` to `.vscode/picoprobe_serial.cfg`,
replace the placeholder serial, and uncomment that file in the project's
launch configuration. The real serial configuration is ignored by Git.

On Linux, find connected Picoprobe serial numbers with:

```bash
lsusb -v -d 2e8a:000c | grep iSerial
```

If the probe is not accessible after installing OpenOCD, reload udev rules
and reconnect it:

```bash
sudo udevadm control --reload-rules
sudo udevadm trigger
```

## Flashing

`scripts/flash-elf.sh` also uses the system OpenOCD installation:

```bash
./scripts/flash-elf.sh build/firmware.elf
```

Set `PICOPROBE_SERIAL` when multiple probes are connected:

```bash
PICOPROBE_SERIAL=E6616408437C2B33 ./scripts/flash-elf.sh build/firmware.elf
```
