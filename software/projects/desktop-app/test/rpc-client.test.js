const test = require('node:test');
const assert = require('node:assert/strict');
const { Rpc_Client, Rpc_Error } = require('../src/main/ble/rpc-client');
const { Disconnected_Error } = require('../src/main/errors');
const { Fake_Transport, NO_REPLY } = require('./helpers/fake-device');

test('returns the result of a successful call and sends an id', async () => {
    const transport = new Fake_Transport({ 'device.getInfo': () => ({ serial: 'SN1' }) });
    const rpc = new Rpc_Client(transport);
    assert.deepEqual(await rpc.call('device.getInfo'), { serial: 'SN1' });
    assert.equal(typeof transport.requests[0].id, 'number');
});

test('throws Rpc_Error with the device code and message', async () => {
    const transport = new Fake_Transport({
        'ota.start': () => { throw Object.assign(new Error('busy'), { code: 409 }); },
    });
    const rpc = new Rpc_Client(transport);
    await assert.rejects(rpc.call('ota.start'), error => {
        assert.ok(error instanceof Rpc_Error);
        assert.equal(error.code, 409);
        assert.equal(error.device_message, 'busy');
        return true;
    });
});

test('reassembles replies split across notifications', async () => {
    const transport = new Fake_Transport({ 'diag.getLog': () => NO_REPLY });
    const rpc = new Rpc_Client(transport);
    const reply = rpc.call('diag.getLog');
    await new Promise(resolve => setImmediate(resolve));
    const id = transport.requests[0].id;
    transport.emit_json({ id, result: { log: 'x'.repeat(500) + 'é' } }, 7);
    assert.equal((await reply).log.length, 501);
});

test('ignores a late reply to a timed-out request', async () => {
    const transport = new Fake_Transport({ 'slow': () => NO_REPLY, 'fast': () => NO_REPLY });
    const rpc = new Rpc_Client(transport, { response_timeout_ms: 10 });

    await assert.rejects(rpc.call('slow'), /Timed out/);
    const fast = rpc.call('fast');
    await new Promise(resolve => setImmediate(resolve));
    const [slow_req, fast_req] = transport.requests;

    transport.emit_json({ id: slow_req.id, result: 'stale' });
    transport.emit_json({ id: fast_req.id, result: 'fresh' });
    assert.equal(await fast, 'fresh');
});

test('accepts replies without an id from older firmware', async () => {
    const transport = new Fake_Transport({ 'device.getInfo': () => ({ ok: true }) });
    transport.echo_ids = false;
    const rpc = new Rpc_Client(transport);
    assert.deepEqual(await rpc.call('device.getInfo'), { ok: true });
});

test('fails the pending call on disconnect', async () => {
    const transport = new Fake_Transport({ 'slow': () => NO_REPLY });
    const rpc = new Rpc_Client(transport);
    const pending = rpc.call('slow');
    await new Promise(resolve => setImmediate(resolve));
    await transport.disconnect();
    await assert.rejects(pending, error => error instanceof Disconnected_Error);
});
