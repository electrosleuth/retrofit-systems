const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { Factory_Database } = require('../src/main/services/factory-database');
const { Preparation_Service } = require('../src/main/services/preparation-service');

function database() {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rs1-factory-db-'));
    const db = new Factory_Database(path.join(root, 'factory.sqlite'));
    return { root, db };
}

test('starts with the forward-looking RS-1 B001 product identity', () => {
    const { db } = database();
    const preparation = new Preparation_Service(db);
    const state = preparation.snapshot();
    assert.equal(state.selected_product.product_id, 10);
    assert.equal(state.selected_product.model, 'B001');
    assert.equal(state.serial_preview, `B001ZFJ${state.serial_fields.week}${state.serial_fields.year}0001`);
    assert.equal(state.ready, false);
    assert.equal(state.otp_ready, true);
    db.close();
});

test('serial changes are validated without writing finalized-unit history', () => {
    const { db } = database();
    const preparation = new Preparation_Service(db);
    const invalid = preparation.update_serial({ hw_variant: '1', sequence: '0000' });
    assert.ok(invalid.field_errors.hw_variant);
    assert.ok(invalid.field_errors.sequence);
    assert.equal(invalid.serial_preview, null);
    assert.equal(db.serial_exists('B0011FJ01260000'), false);
    db.close();
});

test('persists only the selected product and valid package preference', () => {
    const { root, db } = database();
    const preparation = new Preparation_Service(db);
    preparation.select_product('rs1-b001');
    assert.equal(db.get_preference('product'), 'rs1-b001');
    assert.equal(db.get_preference('firmware_package'), null);
    const invalid_package = path.join(root, 'invalid-package');
    fs.mkdirSync(invalid_package);
    preparation.select_package(invalid_package);
    assert.equal(db.get_preference('firmware_package'), null);
    db.close();
});

test('records a successful OTP write and advances the default sequence', () => {
    const { db } = database();
    const preparation = new Preparation_Service(db);
    const plan = preparation.otp_write_plan();
    const next = preparation.complete_otp_write(plan);
    assert.equal(db.serial_exists(plan.serial), true);
    assert.equal(next.serial_fields.sequence, String(Number(plan.fields.sequence) + 1).padStart(4, '0'));
    db.close();
});
