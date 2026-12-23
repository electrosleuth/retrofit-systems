const test = require('node:test');
const assert = require('node:assert/strict');
const { Hardware_Service } = require('../src/main/services/hardware-service');

function factory_ports() {
    return [
        { path: '/dev/ttyUSB0', vendorId: '0403', productId: '6010', pnpId: 'if00' },
        { path: '/dev/ttyUSB1', vendorId: '0403', productId: '6010', pnpId: 'if01' },
        { path: '/dev/ttyACM0', vendorId: '2e8a', productId: '000c' },
    ];
}

test('automatically reads BARB OTP after resolving the programmer port', async () => {
    const read_ports = [];
    const hardware = new Hardware_Service({
        list_ports: async () => factory_ports(),
        read_otp: async port => {
            read_ports.push(port);
            return { state: 'ready', product_id: 208, serial: 'A208FZJ01260001' };
        },
    });

    await hardware.refresh();
    while (hardware.snapshot().barb_otp.state === 'reading') {
        await new Promise(resolve => setImmediate(resolve));
    }
    const state = hardware.snapshot();
    assert.deepEqual(read_ports, ['/dev/ttyUSB1']);
    assert.equal(state.programmers.ric.selected_port, '/dev/ttyACM0');
    assert.equal(state.barb_otp.serial, 'A208FZJ01260001');
});

test('clears BARB identity when ESP-PROG is disconnected', async () => {
    let connected = true;
    const hardware = new Hardware_Service({
        list_ports: async () => connected ? factory_ports() : [],
        read_otp: async () => ({ state: 'ready', product_id: 208, serial: 'A208FZJ01260001' }),
    });
    await hardware.refresh();
    connected = false;

    const state = await hardware.refresh();
    assert.equal(state.barb_otp.state, 'not-detected');
    assert.equal(state.barb_otp.serial, null);
});

test('does not publish an OTP result after BARB disconnects during the read', async () => {
    /** @type {() => void} */
    let finish_read = () => {};
    let connected = true;
    const hardware = new Hardware_Service({
        list_ports: async () => connected ? factory_ports() : [],
        read_otp: () => new Promise(resolve => {
            finish_read = () => resolve({ state: 'ready', product_id: 208, serial: 'A208FZJ01260001' });
        }),
    });

    await hardware.refresh();
    while (hardware.snapshot().barb_otp.state !== 'reading') {
        await new Promise(resolve => setImmediate(resolve));
    }
    connected = false;
    await hardware.refresh();
    finish_read();
    await new Promise(resolve => setImmediate(resolve));

    assert.equal(hardware.snapshot().barb_otp.state, 'not-detected');
});
