#!/usr/bin/env bash

set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd "${script_dir}/../.." && pwd)"

package_version="${1:-rDEV}"
esp_project="${repo_root}/firmware/esp/projects/barb_fw"
pico_project="${repo_root}/firmware/pico/projects/ric_fw"
esp_bin="${esp_project}/build/barb_fw.bin"
pico_bin="${pico_project}/build/ric_fw_app.bin"
output="${repo_root}/rs1_ota_firmware_${package_version}.rsbin"

read_cmake_version() {
    local cmake_file="$1"
    local pattern="$2"

    sed -nE "$pattern" "${cmake_file}"
}

esp_version="$(read_cmake_version \
    "${esp_project}/CMakeLists.txt" \
    's/^[[:space:]]*set\(PROJECT_VER[[:space:]]+"([^"]+)".*/\1/p')"
pico_version="$(read_cmake_version \
    "${pico_project}/CMakeLists.txt" \
    's/^[[:space:]]*project\(ric_fw[[:space:]]+VERSION[[:space:]]+([^)[:space:]]+).*/\1/p')"

if [[ -z "${esp_version}" ]]; then
    echo "Could not determine ESP version from ${esp_project}/CMakeLists.txt" >&2
    exit 1
fi

if [[ -z "${pico_version}" ]]; then
    echo "Could not determine Pico version from ${pico_project}/CMakeLists.txt" >&2
    exit 1
fi

for bin in "${pico_bin}" "${esp_bin}"; do
    if [[ ! -f "${bin}" ]]; then
        echo "Missing build artifact: ${bin}" >&2
        echo "Build both ric_fw and barb_fw before creating the OTA package." >&2
        exit 1
    fi
done

python3 "${script_dir}/make-rsbin.py" \
    --ric-bin "${pico_bin}" \
    --ric-ver "${pico_version}" \
    --barb-bin "${esp_bin}" \
    --barb-ver "${esp_version}" \
    --compat "es-rs1" \
    --version "${package_version}" \
    --output "${output}"
