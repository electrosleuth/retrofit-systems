// @ts-check

const { EventEmitter } = require('events');
const { METHOD, BINARY_DOMAIN } = require('./protocol');
const { decode_inbound_frame } = require('./ble/binary-frames');
const { Core_Dump_Receiver } = require('./ble/core-dump-receiver');
const { Status_Poller } = require('./services/status-poller');
const { User_Error, Disconnected_Error } = require('./errors');

/**
 * Connection-level orchestration: runs the startup exchange when the transport connects,
 * resets device state on disconnect, routes binary data, and serializes long-running
 * operations (firmware update, diagnostics, host change, factory reset).
 *
 * Events:
 *   'ready'        startup exchange finished; device state is populated
 *   'disconnected' device state was reset after the link dropped
 */
class Device_Session extends EventEmitter {
    /**
     * @param {object} deps
     * @param {import('./ble/transport').Ble_Transport} deps.transport
     * @param {import('./ble/rpc-client').Rpc_Client} deps.rpc
     * @param {import('./state-store').State_Store} deps.store
     */
    constructor({ transport, rpc, store }) {
        super();
        this.transport = transport;
        this.rpc = rpc;
        this.store = store;
        this.core_dump = new Core_Dump_Receiver();
        this._status_poller = new Status_Poller({ rpc, store });
        this._window_attached = false;
        /** @type {string | null} */
        this._operation = null;
        this._polling_paused = false;
        this._unexpected_binary_signature = null;

        transport.on('status', status => store.set_connection(status));
        transport.on('connected', () => this._run_startup_exchange());
        transport.on('disconnected', () => this._on_disconnected());
        transport.on('binary-data', data => this._on_binary_data(data));
    }

    get is_ready() {
        return this.store.state.device.ready;
    }

    require_ready() {
        if (!this.is_ready) {
            throw new User_Error('The device is not connected yet. Wait for the startup exchange to finish.');
        }
    }

    /**
     * Run a long-running device operation; only one may run at a time.
     * @template T
     * @param {string} name user-facing operation name
     * @param {() => Promise<T>} operation
     * @param {{pause_polling?: boolean}} [options] pause status polling for bandwidth-heavy work
     * @returns {Promise<T>}
     */
    async run_exclusive(name, operation, options = {}) {
        if (this._operation) {
            throw new User_Error(`Cannot start ${name} while ${this._operation} is in progress.`);
        }
        this._operation = name;
        this._polling_paused = Boolean(options.pause_polling);
        this._update_status_polling();
        try {
            return await operation();
        } finally {
            this._operation = null;
            this._polling_paused = false;
            this._update_status_polling();
        }
    }

    /**
     * Wait for the device to drop the link and finish reconnecting, e.g. after a command that
     * makes it restart. Resolves 'rebooted', or 'no-reboot' if the link never dropped within
     * `disconnect_timeout_ms`. Call before sending the command so a fast reboot isn't missed.
     * @param {{disconnect_timeout_ms: number, reconnect_timeout_ms: number}} timeouts
     * @returns {Promise<'rebooted' | 'no-reboot'>}
     */
    wait_for_reboot({ disconnect_timeout_ms, reconnect_timeout_ms }) {
        return new Promise((resolve, reject) => {
            let timer = setTimeout(() => finish(() => resolve('no-reboot')), disconnect_timeout_ms);
            const on_disconnected = () => {
                clearTimeout(timer);
                timer = setTimeout(
                    () => finish(() => reject(new User_Error('The device restarted but did not reconnect.'))),
                    reconnect_timeout_ms
                );
                this.once('ready', on_ready);
            };
            const on_ready = () => finish(() => resolve('rebooted'));
            const finish = (/** @type {() => void} */ settle) => {
                clearTimeout(timer);
                this.removeListener('disconnected', on_disconnected);
                this.removeListener('ready', on_ready);
                settle();
            };
            this.once('disconnected', on_disconnected);
        });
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

    /**
     * Status is polled only while a window is open to show it.
     * @param {boolean} attached
     */
    set_window_attached(attached) {
        this._window_attached = attached;
        this._update_status_polling();
    }

    async shutdown() {
        this._status_poller.stop();
        await this.transport.stop();
    }

    _update_status_polling() {
        if (this._window_attached && this.is_ready && !this._polling_paused) {
            this._status_poller.start();
        } else {
            this._status_poller.stop();
        }
    }

    async _run_startup_exchange() {
        const { rpc, store } = this;
        try {
            store.set_connection('initializing');

            const info = await rpc.call(METHOD.DEVICE_GET_INFO);
            const { settings } = await rpc.call(METHOD.SETTINGS_GET_ALL);
            store.update('device', { info, settings });
            store.set_connection('connected');

            if (store.state.firmware.stage === 'rebooting') {
                console.log('Committing OTA update...');
                await rpc.call(METHOD.OTA_COMMIT);
                store.update('firmware', { stage: 'complete' });
                console.log('OTA update complete!');
            }

            const { attributes } = await rpc.call(METHOD.STATUS_GET_ATTRIBUTES);
            const { status } = await rpc.call(METHOD.STATUS_GET_ALL);
            const hosts = await rpc.call(METHOD.HOST_GET_SUPPORTED);
            if (!Array.isArray(hosts?.ids)) {
                throw new Error('Supported hosts response did not contain an ID list');
            }

            store.update('device', {
                status_attributes: attributes,
                status,
                supported_hosts: hosts.ids,
                ready: true,
            });
            console.log(`Connected to ${info.model} ${info.serial} (BARB firmware ${info.barbFwVer})`);
            this._update_status_polling();
            this.emit('ready');
        } catch (error) {
            console.error('Startup exchange failed:', error);
            await this.transport.disconnect();
        }
    }

    _on_disconnected() {
        this._status_poller.stop();
        this.core_dump.abort(new Disconnected_Error());

        const { store } = this;
        store.reset('device');
        store.reset('factory_reset');
        // A host change reboots the device; it completes after the reconnect.
        if (store.state.host_change.stage !== 'rebooting') {
            store.reset('host_change');
        }
        // An ESP32 OTA reboots the device; keep its progress so the reconnect can commit it.
        if (store.state.firmware.stage !== 'rebooting') {
            store.reset('firmware');
        }
        // Diagnostics resets its own section when the collection ends (it may still be saving).
        this._update_status_polling();
        this.emit('disconnected');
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

module.exports = { Device_Session };
