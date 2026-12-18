const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const os = require('os');
const path = require('path');
const zlib = require('zlib');
const { RpcClient } = require('../src/main/ble/rpc-client');
const { StateStore } = require('../src/main/state-store');
const { DeviceSession } = require('../src/main/device-session');
const { DeviceControl } = require('../src/main/services/device-control');
const { FirmwareUpdater } = require('../src/main/services/firmware-updater');
const { DiagnosticsCollector } = require('../src/main/services/diagnostics');
const { UserError } = require('../src/main/errors');
const { FakeTransport, NO_REPLY, default_device_handlers, wait_for } = require('./helpers/fake-device');

async function connected_session(extra_handlers = {}) {
    const transport = new FakeTransport({ ...default_device_handlers(), ...extra_handlers });
    const store = new StateStore();
    const rpc = new RpcClient(transport);
    const session = new DeviceSession({ transport, rpc, store });
    transport.emit('connected');
    await wait_for(() => store.state.startup_exchange_complete);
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
    assert.equal(state.connection_state, 'connected');
    assert.equal(state.device_info.serial, 'SN1');
    assert.ok(state.settings['med.uisnden']);
    assert.deepEqual(state.supported_hosts, [[1, 'Host A'], [2, 'Host B']]);
    assert.deepEqual(transport.methods(), [
        'device.getInfo', 'settings.getAll', 'status.getAttributes', 'status.getAll', 'rs1.getSupHosts',
    ]);
});

test('disconnect resets device state', async () => {
    const { store, transport } = await connected_session();
    await transport.disconnect();
    assert.equal(store.state.device_info, null);
    assert.equal(store.state.startup_exchange_complete, false);
});

test('a failed startup exchange disconnects', async () => {
    const transport = new FakeTransport({
        ...default_device_handlers(),
        'settings.getAll': () => { throw new Error('nope'); },
    });
    const store = new StateStore();
    new DeviceSession({ transport, rpc: new RpcClient(transport), store });
    transport.emit('connected');
    await wait_for(() => !transport.is_connected);
    assert.equal(store.state.startup_exchange_complete, false);
});

test('set_setting updates stored settings after the device accepts it', async () => {
    const { store, session } = await connected_session({ 'settings.set': () => ({}) });
    await new DeviceControl(session).set_setting('aud.sub.lvl', 4);
    assert.equal(store.state.settings['aud.sub.lvl'].value, 4);
});

test('host change refreshes device info', async () => {
    let host_id = 1;
    const { store, session } = await connected_session({
        'rs1.setHost': params => { host_id = params.id; },
        'device.getInfo': () => ({ serial: 'SN1', compat: 'es-rs1', hostId: host_id }),
    });
    await new DeviceControl(session).set_host(1);
    assert.equal(store.state.device_info.hostId, 2);
    assert.equal(store.state.host_change_state, 'done');
});

test('host change failure returns to idle', async () => {
    const { store, session } = await connected_session({
        'rs1.setHost': () => { throw new Error('denied'); },
    });
    await assert.rejects(new DeviceControl(session).set_host(0), /denied/);
    assert.equal(store.state.host_change_state, 'idle');
});

test('only one long-running operation runs at a time', async () => {
    let release;
    const { session } = await connected_session({
        'rs1.setHost': () => new Promise(resolve => { release = resolve; }),
    });
    const control = new DeviceControl(session);
    const first = control.set_host(0);
    await assert.rejects(control.factory_reset(), /while host change is in progress/);
    await wait_for(() => release);
    release({});
    await first;
});

test('firmware update installs RCU then ESP, refreshing versions, and commits after reboot', async () => {
    const rcu = Buffer.alloc(40, 1);
    const esp = Buffer.alloc(50, 2);
    const versions = { rcu: '0.2.1', esp: '0.2.0' };
    const ref = {};
    const { transport, store, session } = await connected_session({
        'device.getInfo': () => ({
            serial: 'SN1', compat: 'es-rs1', rcuFwVer: versions.rcu, fwversion: versions.esp,
        }),
        'ota.startrcufwdl': () => ({ chunkSize: 16 }),
        'ota.startrcufwinstall': () => ({}),
        // Firmware reports done only after the new RCU image has checked in.
        'ota.rcuinstprog': () => { versions.rcu = '0.3.1'; return { phase: 'done', bytesWritten: rcu.length }; },
        'ota.start': () => {
            ref.rcu_version_at_esp_start = ref.store.state.device_info.rcuFwVer;
            return { chunkSize: 32 };
        },
        'ota.finish': () => ({}),
        // The device reboots into the new image instead of replying.
        'ota.reboot': () => {
            versions.esp = '0.3.0';
            setImmediate(() => ref.transport.disconnect());
            return NO_REPLY;
        },
        'ota.commit': () => ({}),
    });
    ref.transport = transport;
    ref.store = store;
    assert.equal(store.state.device_info.rcuFwVer, '0.2.1');

    const file = write_temp_rsbin('es-rs1', { rcu, esp });
    await new FirmwareUpdater(session).install(file);

    assert.equal(ref.rcu_version_at_esp_start, '0.3.1');
    assert.equal(store.state.ota_state, 'rebooting');
    const frames = transport.binary_frames;
    assert.deepEqual(frames.map(f => f[0]), [2, 2, 2, 0, 0]);
    assert.deepEqual(frames.map(f => f.length - 4), [16, 16, 8, 32, 18]);
    assert.deepEqual([...frames[4].subarray(1, 4)], [2, 0, 0]);

    reconnect(transport);
    await wait_for(() => store.state.startup_exchange_complete);
    assert.equal(store.state.ota_state, 'complete');
    assert.equal(store.state.device_info.fwversion, '0.3.0');
    assert.equal(store.state.device_info.rcuFwVer, '0.3.1');
    assert.ok(transport.methods().includes('ota.commit'));
});

test('an RCU install error is reported instead of waiting for the timeout', async () => {
    const { transport, store, session } = await connected_session({
        'ota.startrcufwdl': () => ({ chunkSize: 16 }),
        'ota.startrcufwinstall': () => ({}),
        'ota.rcuinstprog': () => ({ phase: 'error', bytesWritten: 0, error: 'checkinTimeout' }),
    });
    const file = write_temp_rsbin('es-rs1', { rcu: Buffer.alloc(16), esp: Buffer.alloc(16) });
    await assert.rejects(new FirmwareUpdater(session).install(file), /checkinTimeout/);
    assert.ok(!transport.methods().includes('ota.start'));
    assert.equal(store.state.rcu_ota_state, 'idle');
});

test('RCU failure stops the update before the ESP image', async () => {
    const { transport, store, session } = await connected_session({
        'ota.startrcufwdl': () => { throw new Error('rcu busy'); },
        'ota.start': () => ({ chunkSize: 32 }),
    });
    const file = write_temp_rsbin('es-rs1', { rcu: Buffer.alloc(16), esp: Buffer.alloc(16) });
    await assert.rejects(new FirmwareUpdater(session).install(file), /rcu busy/);
    assert.ok(!transport.methods().includes('ota.start'));
    assert.equal(store.state.rcu_ota_state, 'idle');
    assert.equal(store.state.ota_state, 'idle');
});

test('firmware for another product is rejected before touching the device', async () => {
    const { transport, session } = await connected_session();
    const before = transport.requests.length;
    const file = write_temp_rsbin('other-product', { esp: Buffer.alloc(16) });
    await assert.rejects(new FirmwareUpdater(session).install(file), UserError);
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
    const collector = new DiagnosticsCollector({
        session: env.session,
        choose_save_path: async name => path.join(out_dir, name),
    });
    let finished = false;
    collector.on('finished', () => { finished = true; });

    const done = collector.collect();
    await wait_for(() => env.store.state.diag_state === 'customerInfo');
    assert.equal(env.store.state.diag_pct_complete, 100);
    collector.submit_customer_info({ name: 'A', email: 'a@b.c', notes: 'n' });
    await done;

    const saved = fs.readdirSync(out_dir);
    assert.equal(saved.length, 1);
    assert.match(saved[0], /^rsdiag-SN1-\d{14}\.zip$/);
    assert.ok(fs.statSync(path.join(out_dir, saved[0])).size > 0);
    assert.ok(finished);
    assert.equal(env.store.state.diag_state, 'idle');
});

test('cancelling diagnostics returns to idle without saving', async () => {
    const ref = {};
    const env = await connected_session(diagnostics_handlers(ref, Buffer.from('c')));
    ref.transport = env.transport;
    let save_requested = false;
    const collector = new DiagnosticsCollector({
        session: env.session,
        choose_save_path: async () => { save_requested = true; return null; },
    });

    const done = collector.collect();
    await wait_for(() => env.store.state.diag_state === 'customerInfo');
    collector.cancel();
    await done;
    assert.equal(save_requested, false);
    assert.equal(env.store.state.diag_state, 'idle');
});
