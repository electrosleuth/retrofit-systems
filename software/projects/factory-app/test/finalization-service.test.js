const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { Factory_Database } = require('../src/main/services/factory-database');
const { Preparation_Service } = require('../src/main/services/preparation-service');
const { Finalization_Service } = require('../src/main/services/finalization-service');

function fixtures(otp) {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rs1-finalize-'));
    const database = new Factory_Database(path.join(root, 'factory.sqlite'));
    const preparation = new Preparation_Service(database);
    const hardware = {
        snapshot: () => ({
            programmers: { barb: { selected_port: '/dev/ttyUSB2' } },
            barb_otp: otp,
        }),
        read_barb_otp: async () => ({
            programmers: { barb: { selected_port: '/dev/ttyUSB2' } },
            barb_otp: {
                state: 'ready',
                product_id: 10,
                serial: 'B001ZFJ' + new Date().getUTCDate().toString().padStart(2, '0'),
            },
        }),
    };
    return { database, preparation, hardware };
}

test('rejects OTP writing unless BARB is virgin', () => {
    const { database, preparation, hardware } = fixtures({
        state: 'ready',
        product_id: 208,
        serial: 'A208FZJ01260001',
        error: null,
    });
    const finalization = new Finalization_Service({ hardware, preparation, write_otp: async () => {} });
    assert.throws(() => finalization.create_otp_write_plan(), /already contains/);
    database.close();
});

test('writes OTP, records allocation, and verifies exact read-back', async () => {
    const { database, preparation, hardware } = fixtures({
        state: 'virgin',
        product_id: null,
        serial: null,
        error: null,
    });
    const calls = [];
    const finalization = new Finalization_Service({
        hardware,
        preparation,
        write_otp: async (port, serial, product_id) => {
            calls.push({ port, serial, product_id });
        },
    });
    const plan = finalization.create_otp_write_plan();
    hardware.read_barb_otp = async () => ({
        programmers: { barb: { selected_port: plan.port } },
        barb_otp: { state: 'ready', product_id: plan.product_id, serial: plan.serial, error: null },
    });

    const result = await finalization.execute_otp_write(plan);
    assert.deepEqual(calls, [{ port: plan.port, serial: plan.serial, product_id: 10 }]);
    assert.equal(result.verified, true);
    assert.equal(database.serial_exists(plan.serial), true);
    assert.equal(result.preparation.serial_fields.sequence, String(Number(plan.fields.sequence) + 1).padStart(4, '0'));
    database.close();
});

test('rejects execution if firmware or tests were selected', () => {
    const { database, preparation, hardware } = fixtures({
        state: 'virgin',
        product_id: null,
        serial: null,
        error: null,
    });
    preparation.update_steps({ program_barb: true });
    const finalization = new Finalization_Service({ hardware, preparation, write_otp: async () => {} });
    assert.throws(() => finalization.create_otp_write_plan(), /only operation/);
    database.close();
});

test('programs BARB without rewriting an existing OTP identity', async () => {
    const { database, preparation, hardware } = fixtures({
        state: 'ready',
        product_id: 10,
        serial: 'B001ZFJ01260007',
        error: null,
    });
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rs1-package-'));
    for (const [directory, files] of Object.entries({
        ric: ['ric_fw_combined_v1.0.0.elf', 'ric_fw_app_only_v1.0.0.bin'],
        barb: [
            'barb_fw_app_v1.0.0.bin',
            'barb_fw_bootloader_v1.0.0.bin',
            'barb_fw_partition_table_v1.0.0.bin',
            'barb_fw_ota_data_v1.0.0.bin',
        ],
    })) {
        fs.mkdirSync(path.join(root, directory), { recursive: true });
        for (const file of files) fs.writeFileSync(path.join(root, directory, file), '');
    }
    preparation.select_package(root);
    preparation.update_steps({ write_barb_otp: false, program_barb: true });
    let flashed = false;
    let output = '';
    const finalization = new Finalization_Service({
        hardware,
        preparation,
        write_otp: async () => assert.fail('OTP should not be rewritten'),
        flash_barb: async (port, selected_assets, options) => {
            assert.equal(port, '/dev/ttyUSB2');
            assert.ok(selected_assets.app);
            options.on_output('flash progress\n');
            flashed = true;
        },
    });
    finalization.on('output', chunk => {
        output += chunk;
    });

    const result = await finalization.execute(finalization.create_plan());
    assert.equal(flashed, true);
    assert.equal(result.wrote_otp, false);
    assert.equal(result.programmed_barb, true);
    assert.match(output, /Programming BARB/);
    assert.match(output, /flash progress/);
    database.close();
});
