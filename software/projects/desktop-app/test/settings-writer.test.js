const test = require('node:test');
const assert = require('node:assert/strict');
const { Rpc_Client } = require('../src/main/ble/rpc-client');
const { Settings_Writer } = require('../src/main/services/settings-writer');
const { Fake_Transport, wait_for } = require('./helpers/fake-device');

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

/** Fake device whose settings.set takes `latency_ms` and records concurrency. */
function setup({ latency_ms = 0, min_interval_ms = 30, fail = () => false } = {}) {
    const stats = { writes: [], in_flight: 0, max_in_flight: 0 };
    const transport = new Fake_Transport({
        'settings.set': async params => {
            stats.in_flight++;
            stats.max_in_flight = Math.max(stats.max_in_flight, stats.in_flight);
            stats.writes.push({ ...params, at: Date.now() });
            await sleep(latency_ms);
            stats.in_flight--;
            if (fail(params)) {
                throw new Error('rejected');
            }
        },
    });
    const written = [];
    const writer = new Settings_Writer({
        rpc: new Rpc_Client(transport, { response_timeout_ms: 5000 }),
        transport,
        min_interval_ms,
        on_written: (key, value) => written.push([key, value]),
    });
    return { transport, writer, stats, written };
}

test('a single change is written immediately', async () => {
    const { writer, stats, written } = setup();
    await writer.write('aud.eq.0.gain', 3);
    assert.deepEqual(stats.writes.map(w => w.value), [3]);
    assert.deepEqual(written, [['aud.eq.0.gain', 3]]);
});

test('a fast drag is throttled and always ends on the final value', async () => {
    const { writer, stats } = setup({ min_interval_ms: 40 });
    const calls = [];
    const started = Date.now();
    for (let v = 0; v <= 20; v++) {
        calls.push(writer.write('k', v));
        await sleep(5);
    }
    await Promise.all(calls);
    const elapsed = Date.now() - started;

    const values = stats.writes.map(w => w.value);
    assert.equal(values.at(-1), 20);
    assert.ok(values.length <= Math.ceil(elapsed / 40) + 1, `too many writes: ${values}`);
    assert.ok(values.length >= 2, 'should send intermediate values while moving');
    for (let i = 1; i < stats.writes.length; i++) {
        assert.ok(stats.writes[i].at - stats.writes[i - 1].at >= 35, 'writes closer than the interval');
    }
});

test('a slow link never has more than one write in flight per key', async () => {
    const { writer, stats } = setup({ latency_ms: 120, min_interval_ms: 10 });
    const calls = [];
    for (let v = 0; v < 30; v++) {
        calls.push(writer.write('k', v));
        await sleep(5);
    }
    await Promise.all(calls);

    assert.equal(stats.max_in_flight, 1);
    // ~150 ms of input at 120 ms per write: first value, then only the latest.
    assert.ok(stats.writes.length <= 3, `writes piled up: ${stats.writes.map(w => w.value)}`);
    assert.equal(stats.writes.at(-1).value, 29);
});

test('different keys are throttled independently', async () => {
    const { writer, stats } = setup({ latency_ms: 50 });
    await Promise.all([writer.write('a', 1), writer.write('b', 2)]);
    assert.deepEqual(stats.writes.map(w => [w.key, w.value]).sort(), [['a', 1], ['b', 2]]);
});

test('re-sending the last written value is skipped', async () => {
    const { writer, stats } = setup();
    await writer.write('k', 5);
    await writer.write('k', 5);
    assert.equal(stats.writes.length, 1);
});

test('a failed write rejects its caller and allows a retry of the same value', async () => {
    let fail_next = true;
    const { writer, stats } = setup({ fail: () => { const f = fail_next; fail_next = false; return f; } });
    await assert.rejects(writer.write('k', 1), /rejected/);
    await writer.write('k', 1);
    assert.equal(stats.writes.length, 2);
});

test('disconnect drops pending values', async () => {
    const { transport, writer, stats } = setup({ latency_ms: 50, min_interval_ms: 10 });
    const first = writer.write('k', 1);
    await wait_for(() => stats.in_flight === 1);
    const pending = writer.write('k', 2);
    await transport.disconnect();
    await assert.rejects(pending, /disconnected/);
    await assert.rejects(first, /disconnected/);
    assert.deepEqual(stats.writes.map(w => w.value), [1]);
});
