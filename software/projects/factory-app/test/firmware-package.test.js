const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { inspect_firmware_package } = require('../src/main/firmware-package');

function package_dir() {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rs1-package-'));
    fs.mkdirSync(path.join(root, 'ric'));
    fs.mkdirSync(path.join(root, 'barb'));
    return root;
}

function touch(file) {
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, '');
}

test('accepts the current development and release package layout', () => {
    const root = package_dir();
    touch(path.join(root, 'ric', 'ric_fw_combined_v1.2.3.elf'));
    touch(path.join(root, 'ric', 'ric_fw_app_only_v1.2.3.bin'));
    touch(path.join(root, 'barb', 'barb_fw_app_v4.5.6.bin'));
    touch(path.join(root, 'barb', 'barb_fw_bootloader_v4.5.6.bin'));
    touch(path.join(root, 'barb', 'barb_fw_partition_table_v4.5.6.bin'));
    touch(path.join(root, 'barb', 'barb_fw_ota_data_v4.5.6.bin'));

    const result = inspect_firmware_package(root);
    assert.equal(result.valid, true);
    assert.equal(result.ric.version, '1.2.3');
    assert.equal(result.barb.version, '4.5.6');
});

test('reports missing and mismatched package assets', () => {
    const root = package_dir();
    touch(path.join(root, 'ric', 'ric_fw_combined_v1.2.3.elf'));
    touch(path.join(root, 'ric', 'ric_fw_app_only_v1.2.3.bin'));
    touch(path.join(root, 'barb', 'barb_fw_app_v4.5.6.bin'));
    touch(path.join(root, 'barb', 'barb_fw_bootloader_v4.5.5.bin'));

    const result = inspect_firmware_package(root);
    assert.equal(result.valid, false);
    assert.ok(result.errors.includes('Missing BARB partition table'));
    assert.ok(result.errors.includes('Missing BARB OTA data'));
    assert.ok(result.errors.includes('BARB bootloader version does not match BARB app 4.5.6'));
});
