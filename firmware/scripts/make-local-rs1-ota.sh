#!/usr/bin/env bash

set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd "${script_dir}/../.." && pwd)"

package_version="${1:-rDEV}"
esp_project="${repo_root}/firmware/esp/projects/rsbt_app"
pico_project="${repo_root}/firmware/pico/projects/rs1_app"
esp_bin="${esp_project}/build/rsbt_app.bin"
pico_bin="${pico_project}/build/rs1_app_app.bin"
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
    's/^[[:space:]]*project\(rs1_app[[:space:]]+VERSION[[:space:]]+([^)[:space:]]+).*/\1/p')"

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
        echo "Build both rs1_app and rsbt_app before creating the OTA package." >&2
        exit 1
    fi
done

python3 "${script_dir}/make-rsbin.py" \
    --pico-bin "${pico_bin}" \
    --pico-ver "${pico_version}" \
    --esp-bin "${esp_bin}" \
    --esp-ver "${esp_version}" \
    --compat "es-rs1" \
    --version "${package_version}" \
    --output "${output}"
