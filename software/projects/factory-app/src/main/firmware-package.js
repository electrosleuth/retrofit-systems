// @ts-check

const fs = require('fs');
const path = require('path');

/** @typedef {import('../shared/types').Firmware_Package} Firmware_Package */

/** @param {string} directory @param {RegExp} pattern */
function matching_file(directory, pattern) {
    if (!fs.existsSync(directory)) {
        return null;
    }
    return fs.readdirSync(directory).filter(name => pattern.test(name)).sort().at(0) ?? null;
}

/** @param {string} package_path */
function inspect_firmware_package(package_path) {
    const root = path.resolve(package_path);
    /** @type {string[]} */
    const errors = [];
    if (!fs.existsSync(root) || !fs.statSync(root).isDirectory()) {
        return {
            path: root,
            name: path.basename(root),
            valid: false,
            errors: ['Selected path is not a directory'],
            ric: { version: null, combined_elf: null },
            barb: { version: null, app: null, bootloader: null, partition_table: null, ota_data: null },
        };
    }

    const ric_dir = path.join(root, 'ric');
    const barb_dir = path.join(root, 'barb');
    const ric_elf = matching_file(ric_dir, /^ric_fw_combined_v.+\.elf$/);
    const ric_app = matching_file(ric_dir, /^ric_fw_app_only_v.+\.bin$/);
    const barb_app = matching_file(barb_dir, /^barb_fw_app_v.+\.bin$/);
    const barb_bootloader = matching_file(barb_dir, /^barb_fw_bootloader_v.+\.bin$/);
    const barb_partition = matching_file(barb_dir, /^barb_fw_partition_table_v.+\.bin$/);
    const barb_ota = matching_file(barb_dir, /^barb_fw_ota_data_v.+\.bin$/);

    if (!ric_elf) errors.push('Missing RIC combined ELF');
    if (!ric_app) errors.push('Missing RIC app firmware');
    if (!barb_app) errors.push('Missing BARB app firmware');
    if (!barb_bootloader) errors.push('Missing BARB bootloader');
    if (!barb_partition) errors.push('Missing BARB partition table');
    if (!barb_ota) errors.push('Missing BARB OTA data');

    const version_match = name => name?.match(/_v(.+)\.(?:bin|elf)$/)?.[1] ?? null;
    const ric_version = version_match(ric_elf);
    const barb_version = version_match(barb_app);

    for (const [label, file, expected_version] of [
        ['BARB bootloader', barb_bootloader, barb_version],
        ['BARB partition table', barb_partition, barb_version],
        ['BARB OTA data', barb_ota, barb_version],
    ]) {
        if (file && expected_version && version_match(file) !== expected_version) {
            errors.push(`${label} version does not match BARB app ${expected_version}`);
        }
    }

    return /** @type {Firmware_Package} */ ({
        path: root,
        name: path.basename(root),
        valid: errors.length === 0,
        errors,
        ric: {
            version: ric_version,
            combined_elf: ric_elf ? path.join(ric_dir, ric_elf) : null,
        },
        barb: {
            version: barb_version,
            app: barb_app ? path.join(barb_dir, barb_app) : null,
            bootloader: barb_bootloader ? path.join(barb_dir, barb_bootloader) : null,
            partition_table: barb_partition ? path.join(barb_dir, barb_partition) : null,
            ota_data: barb_ota ? path.join(barb_dir, barb_ota) : null,
        },
    });
}

module.exports = { inspect_firmware_package };
