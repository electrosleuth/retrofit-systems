const test = require('node:test');
const assert = require('node:assert/strict');
const { RpcClient, RpcError } = require('../src/main/ble/rpc-client');
const { FakeTransport, NO_REPLY } = require('./helpers/fake-device');

test('returns the result of a successful call and sends an id', async () => {
    const transport = new FakeTransport({ 'device.getInfo': () => ({ serial: 'SN1' }) });
    const rpc = new RpcClient(transport);
    assert.deepEqual(await rpc.call('device.getInfo'), { serial: 'SN1' });
    assert.equal(typeof transport.requests[0].id, 'number');
});

test('throws RpcError with the device code and message', async () => {
    const transport = new FakeTransport({
        'ota.start': () => { throw Object.assign(new Error('busy'), { code: 409 }); },
    });
    const rpc = new RpcClient(transport);
    await assert.rejects(rpc.call('ota.start'), error => {
        assert.ok(error instanceof RpcError);
        assert.equal(error.code, 409);
        assert.equal(error.device_message, 'busy');
        return true;
    });
});

test('reassembles replies split across notifications', async () => {
    const transport = new FakeTransport({ 'diag.getLog': () => NO_REPLY });
    const rpc = new RpcClient(transport);
    const reply = rpc.call('diag.getLog');
    await new Promise(resolve => setImmediate(resolve));
    const id = transport.requests[0].id;
    transport.emit_json({ id, result: { log: 'x'.repeat(500) + 'é' } }, 7);
    assert.equal((await reply).log.length, 501);
});

test('ignores a late reply to a timed-out request', async () => {
    const transport = new FakeTransport({ 'slow': () => NO_REPLY, 'fast': () => NO_REPLY });
    const rpc = new RpcClient(transport, { response_timeout_ms: 10 });

    await assert.rejects(rpc.call('slow'), /Timed out/);
    const fast = rpc.call('fast');
    await new Promise(resolve => setImmediate(resolve));
    const [slow_req, fast_req] = transport.requests;

    transport.emit_json({ id: slow_req.id, result: 'stale' });
    transport.emit_json({ id: fast_req.id, result: 'fresh' });
    assert.equal(await fast, 'fresh');
});

test('accepts replies without an id from older firmware', async () => {
    const transport = new FakeTransport({ 'device.getInfo': () => ({ ok: true }) });
    transport.echo_ids = false;
    const rpc = new RpcClient(transport);
    assert.deepEqual(await rpc.call('device.getInfo'), { ok: true });
});

test('fails the pending call on disconnect', async () => {
    const transport = new FakeTransport({ 'slow': () => NO_REPLY });
    const rpc = new RpcClient(transport);
    const pending = rpc.call('slow');
    await new Promise(resolve => setImmediate(resolve));
    await transport.disconnect();
    await assert.rejects(pending, /disconnected/);
});
