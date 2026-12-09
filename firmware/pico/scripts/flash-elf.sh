#!/usr/bin/env bash

set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "Usage: $0 <firmware.elf>" >&2
    exit 1
fi

ELF_PATH=$1

if [[ ! -f "$ELF_PATH" ]]; then
    echo "Firmware ELF does not exist: $ELF_PATH" >&2
    exit 1
fi

if ! command -v openocd >/dev/null 2>&1; then
    echo "openocd is not installed. Run: omarchy pkg add openocd" >&2
    exit 1
fi

serial_args=()
if [[ -n "${PICOPROBE_SERIAL:-}" ]]; then
    serial_args=(-c "adapter serial $PICOPROBE_SERIAL")
fi

openocd \
    -f interface/cmsis-dap.cfg \
    "${serial_args[@]}" \
    -c "adapter speed 5000" \
    -f target/rp2040.cfg \
    -c "program $ELF_PATH verify reset exit"
