const test = require('node:test');
const assert = require('node:assert/strict');
const { detect_programmers, normalize_id, sort_ports } = require('../src/main/hardware/programmers');

test('normalizes USB identifiers', () => {
    assert.equal(normalize_id('2E8A'), '2e8a');
    assert.equal(normalize_id('c'), '000c');
});

test('detects and resolves the Pico Debug Probe and ESP-PROG', () => {
    const state = detect_programmers([
        { path: '/dev/ttyUSB0', vendorId: '0403', productId: '6010', pnpId: 'usb-0403_6010-if00', serialNumber: 'FT123' },
        { path: '/dev/ttyUSB1', vendorId: '0403', productId: '6010', pnpId: 'usb-0403_6010-if01', serialNumber: 'FT123' },
        { path: '/dev/ttyACM0', vendorId: '2E8A', productId: '000C', pnpId: 'usb-rpi', serialNumber: 'PICO1' },
        { path: '/dev/ttyUSB2', vendorId: '1234', productId: '5678' },
    ]);

    assert.equal(state.ric.connection, 'resolved');
    assert.equal(state.ric.selected_port, '/dev/ttyACM0');
    assert.equal(state.barb.connection, 'resolved');
    assert.equal(state.barb.selected_port, '/dev/ttyUSB1');
    assert.deepEqual(state.barb.candidate_ports.map(port => port.path), ['/dev/ttyUSB1', '/dev/ttyUSB0']);
});

test('falls back to USB IDs embedded in pnpId', () => {
    const state = detect_programmers([
        { path: 'COM12', pnpId: 'USB\\VID_2E8A&PID_000C\\abc' },
    ]);
    assert.equal(state.ric.selected_port, 'COM12');
});

test('reports missing programmers without a port', () => {
    const state = detect_programmers([]);
    assert.equal(state.ric.connection, 'missing');
    assert.equal(state.ric.selected_port, null);
    assert.equal(state.barb.connection, 'missing');
});

test('sorts paths naturally after interface rank', () => {
    const ports = sort_ports([
        { path: 'COM10', pnpId: 'mi_01' },
        { path: 'COM2', pnpId: 'mi_01' },
    ]);
    assert.deepEqual(ports.map(port => port.path), ['COM2', 'COM10']);
});

test('prefers the higher numbered ESP-PROG port when interface metadata is unavailable', () => {
    const state = detect_programmers([
        { path: '/dev/ttyUSB2', vendorId: '0403', productId: '6010' },
        { path: '/dev/ttyUSB3', vendorId: '0403', productId: '6010' },
    ]);
    assert.equal(state.barb.selected_port, '/dev/ttyUSB3');
});
