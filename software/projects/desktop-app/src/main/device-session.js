// @ts-check

const { METHOD, BINARY_DOMAIN } = require('./protocol');
const { decode_inbound_frame } = require('./ble/binary-frames');
const { CoreDumpReceiver } = require('./ble/core-dump-receiver');
const { StatusPoller } = require('./services/status-poller');
const { UserError } = require('./errors');

const MONITOR_TAB_ID = 'tab-content-monitor';

/**
 * Connection-level orchestration: runs the startup exchange when the transport connects,
 * resets device state on disconnect, routes binary data, and serializes long-running
 * operations (firmware update, diagnostics, host change, factory reset).
 */
class DeviceSession {
    /**
     * @param {object} deps
     * @param {import('./ble/transport').BleTransport} deps.transport
     * @param {import('./ble/rpc-client').RpcClient} deps.rpc
     * @param {import('./state-store').StateStore} deps.store
     */
    constructor({ transport, rpc, store }) {
        this.transport = transport;
        this.rpc = rpc;
        this.store = store;
        this.core_dump = new CoreDumpReceiver();
        this._status_poller = new StatusPoller({ rpc, store });
        /** @type {string | null} */
        this._active_tab = null;
        /** @type {string | null} */
        this._operation = null;
        this._unexpected_binary_signature = null;

        transport.on('status', status => store.update({ connection_state: status }));
        transport.on('connected', () => this._run_startup_exchange());
        transport.on('disconnected', () => this._on_disconnected());
        transport.on('binary-data', data => this._on_binary_data(data));
    }

    get is_ready() {
        return this.store.state.startup_exchange_complete;
    }

    require_ready() {
        if (!this.is_ready) {
            throw new UserError('The device is not connected yet. Wait for the startup exchange to finish.');
        }
    }

    /**
     * Run a long-running device operation; only one may run at a time.
     * @template T
     * @param {string} name user-facing operation name
     * @param {() => Promise<T>} operation
     * @returns {Promise<T>}
     */
    async run_exclusive(name, operation) {
        if (this._operation) {
            throw new UserError(`Cannot start ${name} while ${this._operation} is in progress.`);
        }
        this._operation = name;
        try {
            return await operation();
        } finally {
            this._operation = null;
        }
    }

    /**
     * Send a request that makes the device reboot. The reply may never arrive because the
     * link drops first, so failures are logged rather than thrown.
     * @param {string} method
     */
    async call_expecting_reboot(method) {
        try {
            await this.rpc.call(method);
        } catch (error) {
            console.log(`${method} did not reply before the device rebooted: ${/** @type {Error} */ (error).message}`);
        }
    }

    /** @param {string | null} tab_id */
    set_active_tab(tab_id) {
        this._active_tab = tab_id;
        this._update_status_polling();
    }

    async shutdown() {
        this._status_poller.stop();
        await this.transport.stop();
    }

    _update_status_polling() {
        if (this._active_tab === MONITOR_TAB_ID && this.is_ready) {
            this._status_poller.start();
        } else {
            this._status_poller.stop();
        }
    }

    async _run_startup_exchange() {
        const { rpc, store } = this;
        try {
            store.update({ connection_state: 'initializing' });

            const device_info = await rpc.call(METHOD.DEVICE_GET_INFO);
            const { settings } = await rpc.call(METHOD.SETTINGS_GET_ALL);
            store.update({ device_info, settings, connection_state: 'connected' });

            if (store.state.ota_state === 'rebooting') {
                console.log('Committing OTA update...');
                await rpc.call(METHOD.OTA_COMMIT);
                store.update({ ota_state: 'complete' });
                console.log('OTA update complete!');
            }

            const { attributes } = await rpc.call(METHOD.STATUS_GET_ATTRIBUTES);
            const { status } = await rpc.call(METHOD.STATUS_GET_ALL);
            const hosts = await rpc.call(METHOD.HOST_GET_SUPPORTED);
            if (!Array.isArray(hosts?.ids)) {
                throw new Error('Supported hosts response did not contain an ID list');
            }

            store.update({
                status_attr_keys: attributes,
                status_attr_values: status,
                supported_hosts: hosts.ids,
                startup_exchange_complete: true,
            });
            console.log(`Connected to ${device_info.model} ${device_info.serial} (firmware ${device_info.fwversion})`);
            this._update_status_polling();
        } catch (error) {
            console.error('Startup exchange failed:', error);
            await this.transport.disconnect();
        }
    }

    _on_disconnected() {
        this._status_poller.stop();
        this.core_dump.abort(new Error('BLE device disconnected'));

        // An ESP32 OTA reboots the device; keep its progress so the reconnect can commit it.
        const keep = this.store.state.ota_state === 'rebooting'
            ? /** @type {const} */ (['ota_state', 'ota_pct_complete', 'display_attributes'])
            : /** @type {const} */ (['display_attributes']);
        this.store.reset_device_state([...keep]);
    }

    /** @param {Uint8Array} data */
    _on_binary_data(data) {
        const frame = decode_inbound_frame(data);
        if (frame && frame.domain === BINARY_DOMAIN.CORE_DUMP && this.core_dump.active) {
            this._unexpected_binary_signature = null;
            this.core_dump.handle_chunk(frame.offset, frame.payload);
            return;
        }

        // Log each distinct unexpected packet once rather than flooding the console.
        const signature = `${data[0]}:${frame?.offset}:${data.length}`;
        if (this._unexpected_binary_signature !== signature) {
            console.warn('Received unexpected binary data', {
                domain: data[0],
                offset: frame?.offset ?? null,
                packet_length: data.length,
                hex_prefix: Buffer.from(data.subarray(0, Math.min(data.length, 13))).toString('hex'),
            });
            this._unexpected_binary_signature = signature;
        }
    }
}

module.exports = { DeviceSession, MONITOR_TAB_ID };
