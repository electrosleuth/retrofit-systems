const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const os = require('os');
const path = require('path');
const zlib = require('zlib');
const { Rpc_Client } = require('../src/main/ble/rpc-client');
const { State_Store } = require('../src/main/state-store');
const { Device_Session } = require('../src/main/device-session');
const { Device_Control } = require('../src/main/services/device-control');
const { Firmware_Updater } = require('../src/main/services/firmware-updater');
const { Diagnostics_Collector } = require('../src/main/services/diagnostics');
const { User_Error } = require('../src/main/errors');
const { Fake_Transport, NO_REPLY, default_device_handlers, wait_for } = require('./helpers/fake-device');

async function connected_session(extra_handlers = {}) {
    const transport = new Fake_Transport({ ...default_device_handlers(), ...extra_handlers });
    const store = new State_Store();
    const rpc = new Rpc_Client(transport);
    const session = new Device_Session({ transport, rpc, store });
    transport.emit('connected');
    await wait_for(() => store.state.device.ready);
    return { transport, store, rpc, session };
}

function reconnect(transport) {
    transport.is_connected = true;
    transport.emit('connected');
}

function write_temp_rsbin(compat, bins) {
    const header = { compat, version: 'rTEST', bins: {} };
    let offset = 0;
    for (const [name, data] of Object.entries(bins)) {
        header.bins[name] = { offset, len: data.length, crc: zlib.crc32(data) };
        offset += data.length;
    }
    const file = path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'rsbin-test-')), 'fw.rsbin');
    fs.writeFileSync(file, Buffer.concat([
        Buffer.from(JSON.stringify(header)), Buffer.from([0]), ...Object.values(bins),
    ]));
    return file;
}

test('startup exchange loads device state', async () => {
    const { store, transport } = await connected_session();
    const state = store.state;
    assert.equal(state.connection, 'connected');
    assert.equal(state.device.info.serial, 'SN1');
    assert.ok(state.device.settings['med.uisnden']);
    assert.deepEqual(state.device.supported_hosts, [[1, 'Host A'], [2, 'Host B']]);
    assert.deepEqual(transport.methods(), [
        'device.getInfo', 'settings.getAll', 'status.getAttributes', 'status.getAll', 'rs1.getSupHosts',
    ]);
});

test('disconnect resets device state', async () => {
    const { store, transport } = await connected_session();
    await transport.disconnect();
    assert.equal(store.state.device.info, null);
    assert.equal(store.state.device.ready, false);
});

test('a failed startup exchange disconnects', async () => {
    const transport = new Fake_Transport({
        ...default_device_handlers(),
        'settings.getAll': () => { throw new Error('nope'); },
    });
    const store = new State_Store();
    new Device_Session({ transport, rpc: new Rpc_Client(transport), store });
    transport.emit('connected');
    await wait_for(() => !transport.is_connected);
    assert.equal(store.state.device.ready, false);
});

test('set_setting updates stored settings after the device accepts it', async () => {
    const { store, session } = await connected_session({ 'settings.set': () => ({}) });
    await new Device_Control(session).set_setting('aud.sub.lvl', 4);
    assert.equal(store.state.device.settings['aud.sub.lvl'].value, 4);
});

const FAST_HOST_TIMEOUTS = { host_change_timeouts: { disconnect_timeout_ms: 100, reconnect_timeout_ms: 1000 } };

test('host change waits for the device to restart and verifies the new host', async () => {
    let host_id = 1;
    const ref = {};
    const { store, session } = await connected_session({
        // Like the RIC: accept, then restart the system shortly after replying.
        'rs1.setHost': params => {
            host_id = params.id;
            setTimeout(async () => {
                await ref.transport.disconnect();
                setTimeout(() => reconnect(ref.transport), 20);
            }, 10);
        },
        'device.getInfo': () => ({ serial: 'SN1', compat: 'es-rs1', hostId: host_id }),
    });
    ref.transport = session.transport;

    const stages = [];
    store.on('change', state => stages.push(state.host_change.stage));
    await new Device_Control(session, FAST_HOST_TIMEOUTS).set_host(1);

    assert.equal(store.state.device.info.hostId, 2);
    assert.equal(store.state.host_change.stage, 'done');
    assert.ok(stages.includes('rebooting'), 'reports the restart');
    assert.equal(store.state.device.ready, true);
});

test('host change reports a host the device rejected without restarting', async () => {
    const { store, session } = await connected_session({
        'rs1.setHost': () => ({}),
        'device.getInfo': () => ({ serial: 'SN1', compat: 'es-rs1', hostId: 1 }),
    });
    await assert.rejects(new Device_Control(session, FAST_HOST_TIMEOUTS).set_host(1), /did not accept Host B/);
    assert.equal(store.state.host_change.stage, 'idle');
});

test('host change failure returns to idle', async () => {
    const { store, session } = await connected_session({
        'rs1.setHost': () => { throw new Error('denied'); },
    });
    await assert.rejects(new Device_Control(session, FAST_HOST_TIMEOUTS).set_host(0), /denied/);
    assert.equal(store.state.host_change.stage, 'idle');
});

test('only one long-running operation runs at a time', async () => {
    let release;
    const { session } = await connected_session({
        'rs1.setHost': () => new Promise(resolve => { release = resolve; }),
        'device.getInfo': () => ({ serial: 'SN1', compat: 'es-rs1', hostId: 1 }),
    });
    const control = new Device_Control(session, FAST_HOST_TIMEOUTS);
    const first = control.set_host(0);
    await assert.rejects(control.factory_reset(), /while host change is in progress/);
    await wait_for(() => release);
    release({});
    await first;
});

test('firmware update installs RIC then BARB, refreshing versions, and commits after reboot', async () => {
    const ric = Buffer.alloc(40, 1);
    const barb = Buffer.alloc(50, 2);
    const versions = { ric: '0.2.1', barb: '0.2.0' };
    const ref = {};
    const { transport, store, session } = await connected_session({
        'device.getInfo': () => ({
            serial: 'SN1', compat: 'es-rs1', ricFwVer: versions.ric, barbFwVer: versions.barb,
        }),
        'ota.startricfwdl': () => ({ chunkSize: 16 }),
        'ota.startricfwinstall': () => ({}),
        // Firmware reports done only after the new RIC image has checked in.
        'ota.ricinstprog': () => { versions.ric = '0.3.1'; return { phase: 'done', bytesWritten: ric.length }; },
        'ota.start': () => {
            ref.ric_version_at_barb_start = ref.store.state.device.info.ricFwVer;
            return { chunkSize: 32 };
        },
        'ota.finish': () => ({}),
        // The device reboots into the new image instead of replying.
        'ota.reboot': () => {
            versions.barb = '0.3.0';
            setImmediate(() => ref.transport.disconnect());
            return NO_REPLY;
        },
        'ota.commit': () => ({}),
    });
    ref.transport = transport;
    ref.store = store;
    assert.equal(store.state.device.info.ricFwVer, '0.2.1');

    const file = write_temp_rsbin('es-rs1', { ric, barb });
    await new Firmware_Updater(session).install(file);

    assert.equal(ref.ric_version_at_barb_start, '0.3.1');
    assert.equal(store.state.firmware.stage, 'rebooting');
    const frames = transport.binary_frames;
    assert.deepEqual(frames.map(f => f[0]), [2, 2, 2, 0, 0]);
    assert.deepEqual(frames.map(f => f.length - 4), [16, 16, 8, 32, 18]);
    assert.deepEqual([...frames[4].subarray(1, 4)], [2, 0, 0]);

    reconnect(transport);
    await wait_for(() => store.state.device.ready);
    assert.equal(store.state.firmware.stage, 'complete');
    assert.equal(store.state.device.info.barbFwVer, '0.3.0');
    assert.equal(store.state.device.info.ricFwVer, '0.3.1');
    assert.ok(transport.methods().includes('ota.commit'));
});

test('a RIC install error is reported instead of waiting for the timeout', async () => {
    const { transport, store, session } = await connected_session({
        'ota.startricfwdl': () => ({ chunkSize: 16 }),
        'ota.startricfwinstall': () => ({}),
        'ota.ricinstprog': () => ({ phase: 'error', bytesWritten: 0, error: 'checkinTimeout' }),
    });
    const file = write_temp_rsbin('es-rs1', { ric: Buffer.alloc(16), barb: Buffer.alloc(16) });
    await assert.rejects(new Firmware_Updater(session).install(file), /checkinTimeout/);
    assert.ok(!transport.methods().includes('ota.start'));
    assert.equal(store.state.firmware.ric_stage, 'idle');
});

test('RIC failure stops the update before the BARB image', async () => {
    const { transport, store, session } = await connected_session({
        'ota.startricfwdl': () => { throw new Error('ric busy'); },
        'ota.start': () => ({ chunkSize: 32 }),
    });
    const file = write_temp_rsbin('es-rs1', { ric: Buffer.alloc(16), barb: Buffer.alloc(16) });
    await assert.rejects(new Firmware_Updater(session).install(file), /ric busy/);
    assert.ok(!transport.methods().includes('ota.start'));
    assert.equal(store.state.firmware.ric_stage, 'idle');
    assert.equal(store.state.firmware.stage, 'idle');
});

test('firmware for another product is rejected before touching the device', async () => {
    const { transport, session } = await connected_session();
    const before = transport.requests.length;
    const file = write_temp_rsbin('other-product', { barb: Buffer.alloc(16) });
    await assert.rejects(new Firmware_Updater(session).install(file), User_Error);
    assert.equal(transport.requests.length, before);
});

function diagnostics_handlers(transport_ref, core) {
    return {
        'diag.summary': () => ({ ids: [7] }),
        'diag.getStatus': () => ({ status: { up: 1 } }),
        'diag.getLog': () => ({ log: 'log text' }),
        'diag.getCrashData': () => ({ info: { reason: 'panic' } }),
        'diag.getCrashCore': () => {
            setImmediate(() => {
                const frame = Buffer.concat([Buffer.from([3, 0, 0, 0, 0]), core]);
                transport_ref.transport.emit('binary-data', frame);
            });
            return { size: core.length };
        },
    };
}

test('diagnostics collects a report and saves it where the user chooses', async () => {
    const core = Buffer.from('core-bytes');
    const ref = {};
    const env = await connected_session(diagnostics_handlers(ref, core));
    ref.transport = env.transport;

    const out_dir = fs.mkdtempSync(path.join(os.tmpdir(), 'diag-out-'));
    const collector = new Diagnostics_Collector({
        session: env.session,
        choose_save_path: async name => path.join(out_dir, name),
    });
    let finished = false;
    collector.on('finished', () => { finished = true; });

    const done = collector.collect();
    await wait_for(() => env.store.state.diagnostics.stage === 'customerInfo');
    assert.equal(env.store.state.diagnostics.progress, 100);
    collector.submit_customer_info({ name: 'A', email: 'a@b.c', notes: 'n' });
    await done;

    const saved = fs.readdirSync(out_dir);
    assert.equal(saved.length, 1);
    assert.match(saved[0], /^rsdiag-SN1-\d{14}\.zip$/);
    assert.ok(fs.statSync(path.join(out_dir, saved[0])).size > 0);
    assert.ok(finished);
    assert.equal(env.store.state.diagnostics.stage, 'idle');
});

test('cancelling diagnostics returns to idle without saving', async () => {
    const ref = {};
    const env = await connected_session(diagnostics_handlers(ref, Buffer.from('c')));
    ref.transport = env.transport;
    let save_requested = false;
    const collector = new Diagnostics_Collector({
        session: env.session,
        choose_save_path: async () => { save_requested = true; return null; },
    });

    const done = collector.collect();
    await wait_for(() => env.store.state.diagnostics.stage === 'customerInfo');
    collector.cancel();
    await done;
    assert.equal(save_requested, false);
    assert.equal(env.store.state.diagnostics.stage, 'idle');
});

function count_status_polls(transport) {
    return transport.methods().filter(m => m === 'status.getAll').length;
}

test('status is polled while a window is attached and paused during heavy operations', async () => {
    const { transport, session } = await connected_session();
    const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

    const initial = count_status_polls(transport);
    await sleep(300);
    assert.equal(count_status_polls(transport), initial, 'no polling without a window');

    session.set_window_attached(true);
    await wait_for(() => count_status_polls(transport) >= initial + 2);

    let release;
    const op = session.run_exclusive('test op', () => new Promise(resolve => { release = resolve; }), { pause_polling: true });
    await sleep(150);
    const during = count_status_polls(transport);
    await sleep(300);
    assert.equal(count_status_polls(transport), during, 'polling continued during a heavy operation');

    release();
    await op;
    await wait_for(() => count_status_polls(transport) > during);

    session.set_window_attached(false);
    await sleep(150);
    const after_detach = count_status_polls(transport);
    await sleep(300);
    assert.equal(count_status_polls(transport), after_detach, 'polling continued after window closed');
});

test('a status poll cut short by a disconnect is not logged as an error', async () => {
    // Answer the startup exchange's status.getAll, then leave the first poll hanging.
    let calls = 0;
    const { transport, session } = await connected_session({
        'status.getAll': () => (++calls === 1 ? { status: {} } : NO_REPLY),
    });
    session.set_window_attached(true);
    await wait_for(() => calls >= 2);

    const errors = [];
    const original = console.error;
    console.error = (...args) => errors.push(args.join(' '));
    try {
        await transport.disconnect();
        await new Promise(resolve => setTimeout(resolve, 50));
    } finally {
        console.error = original;
    }
    assert.deepEqual(errors.filter(e => e.includes('poll')), []);
});
