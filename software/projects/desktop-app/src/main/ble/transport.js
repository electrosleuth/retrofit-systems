// @ts-check

const { EventEmitter } = require('events');
const { Disconnected_Error } = require('../errors');

const DEFAULT_CONNECT_TIMEOUT_MS = 15000;
const DEFAULT_WRITE_TIMEOUT_MS = 5000;
const STOP_SCAN_TIMEOUT_MS = 3000;

/** @param {string} uuid */
const normalize_uuid = uuid => uuid.toLowerCase().replaceAll('-', '');

/**
 * @template T
 * @param {Promise<T>} promise
 * @param {number} ms
 * @param {string} description
 * @returns {Promise<T>}
 */
async function with_timeout(promise, ms, description) {
    /** @type {NodeJS.Timeout | undefined} */
    let timeout;
    const timed_out = new Promise((_, reject) => {
        timeout = setTimeout(() => reject(new Error(`Timed out ${description} after ${ms} ms`)), ms);
    });
    try {
        return await Promise.race([promise, timed_out]);
    } finally {
        clearTimeout(timeout);
    }
}

/**
 * Owns the noble adapter and a single RS-1 connection: scanning, connecting, characteristic
 * discovery, and serialized GATT operations. Knows nothing about JSON-RPC or OTA.
 *
 * Events:
 *   'status'      (status: 'adapter-off' | 'scanning' | 'connecting') link-level progress
 *   'connected'   characteristics discovered and subscribed
 *   'disconnected'
 *   'json-data'   (data: Buffer) raw notification from the JSON-RPC characteristic
 *   'binary-data' (data: Buffer) raw notification from the binary characteristic
 */
class Ble_Transport extends EventEmitter {
    /**
     * @param {object} options
     * @param {any} options.noble noble instance (with platform bindings already selected)
     * @param {string} options.service_uuid
     * @param {string} options.json_char_uuid
     * @param {string} options.binary_char_uuid
     * @param {number} [options.connect_timeout_ms]
     * @param {number} [options.write_timeout_ms]
     */
    constructor(options) {
        super();
        this._noble = options.noble;
        this._service_uuid = options.service_uuid;
        this._json_char_uuid = options.json_char_uuid;
        this._binary_char_uuid = options.binary_char_uuid;
        this._connect_timeout_ms = options.connect_timeout_ms ?? DEFAULT_CONNECT_TIMEOUT_MS;
        this._write_timeout_ms = options.write_timeout_ms ?? DEFAULT_WRITE_TIMEOUT_MS;

        this._status = 'adapter-off';
        this._peripheral = null;
        /** @type {(() => void) | null} */
        this._on_peripheral_disconnect = null;
        this._json_char = null;
        this._binary_char = null;
        this._connected = false;
        // Incremented on every teardown so queued operations from an old link can be rejected.
        this._link_generation = 0;
        /** @type {Promise<unknown>} */
        this._gatt_queue = Promise.resolve();
        /** @type {Promise<unknown>} */
        this._scan_start = Promise.resolve();
        this._started = false;

        this._on_state_change = this._on_state_change.bind(this);
        this._on_discover = this._on_discover.bind(this);
    }

    start() {
        if (this._started) {
            return;
        }
        this._started = true;
        this._noble.on('stateChange', this._on_state_change);
        this._noble.on('discover', this._on_discover);
        if (this._noble.state === 'poweredOn') {
            this._start_scanning();
        }
    }

    async stop() {
        if (!this._started) {
            return;
        }
        this._started = false;
        this._noble.removeListener('stateChange', this._on_state_change);
        this._noble.removeListener('discover', this._on_discover);
        await this._noble.stopScanningAsync().catch(() => {});
        await this.disconnect();
    }

    get status() {
        return this._status;
    }

    get is_connected() {
        return this._connected;
    }

    /** Drop the current link; scanning restarts automatically unless stopped. */
    async disconnect() {
        const peripheral = this._peripheral;
        if (!peripheral) {
            return;
        }
        if (peripheral.state === 'connected' || peripheral.state === 'connecting') {
            try {
                await peripheral.disconnectAsync();
            } catch (error) {
                console.error('Failed to disconnect:', error);
            }
        }
        this._teardown(peripheral);
    }

    /**
     * Run `operation` after all previously queued GATT operations finish. The operation is
     * rejected without running if the link it was queued on has gone away.
     * @template T
     * @param {() => Promise<T>} operation
     * @returns {Promise<T>}
     */
    enqueue(operation) {
        const generation = this._link_generation;
        const queued = this._gatt_queue.then(() => {
            if (!this._connected || generation !== this._link_generation) {
                throw new Disconnected_Error('BLE connection changed before the operation could be sent');
            }
            return operation();
        });
        this._gatt_queue = queued.catch(() => {});
        return queued;
    }

    /** @param {Uint8Array} data */
    write_json(data) {
        return this._write(this._json_char, data, 'JSON-RPC request');
    }

    /** @param {Uint8Array} data */
    write_binary(data) {
        return this._write(this._binary_char, data, 'binary data');
    }

    /**
     * @param {any} characteristic
     * @param {Uint8Array} data
     * @param {string} description
     * @returns {Promise<void>}
     */
    _write(characteristic, data, description) {
        if (!characteristic) {
            return Promise.reject(new Disconnected_Error(`Cannot send ${description}: not connected`));
        }
        return new Promise((resolve, reject) => {
            const timeout = setTimeout(
                () => reject(new Error(`Timed out sending ${description}`)),
                this._write_timeout_ms
            );
            characteristic.write(Buffer.from(data), false, (/** @type {any} */ error) => {
                clearTimeout(timeout);
                if (error) {
                    reject(error);
                } else {
                    resolve();
                }
            });
        });
    }

    /** @param {string} status */
    _set_status(status) {
        this._status = status;
        this.emit('status', status);
    }

    /** @param {string} state */
    _on_state_change(state) {
        console.log(`Bluetooth adapter state: ${state}`);
        if (state === 'poweredOn') {
            if (!this._peripheral) {
                this._start_scanning();
            }
            return;
        }

        if (this._peripheral) {
            this._teardown(this._peripheral);
        }
        this._set_status('adapter-off');
    }

    _start_scanning() {
        if (!this._started || this._noble.state !== 'poweredOn') {
            return;
        }
        this._set_status('scanning');
        console.log('Starting scan...');
        this._scan_start = this._noble.startScanningAsync([this._service_uuid], false)
            .catch((/** @type {any} */ error) => console.error('Failed to start scan:', error));
    }

    async _stop_scanning() {
        // BlueZ can report a cached device before the scan start completes; stopping before
        // then leaves noble's stop waiting forever, so let the start settle first.
        await this._scan_start;
        try {
            await with_timeout(this._noble.stopScanningAsync(), STOP_SCAN_TIMEOUT_MS, 'stopping scan');
        } catch (error) {
            console.warn(`${/** @type {Error} */ (error).message}; connecting anyway`);
        }
    }

    /** @param {any} peripheral */
    async _on_discover(peripheral) {
        console.log(`Found device: ${peripheral.advertisement.localName}`);
        if (this._status !== 'scanning' || this._peripheral) {
            return;
        }

        this._peripheral = peripheral;
        this._set_status('connecting');
        this._on_peripheral_disconnect = () => {
            console.log('Device disconnected');
            this._teardown(peripheral);
        };
        peripheral.once('disconnect', this._on_peripheral_disconnect);

        try {
            await this._stop_scanning();
            await this._connect_with_timeout(peripheral);
            const { characteristics } = await peripheral.discoverSomeServicesAndCharacteristicsAsync(
                [this._service_uuid],
                [this._json_char_uuid, this._binary_char_uuid]
            );

            const find_char = (/** @type {string} */ uuid) => characteristics.find(
                (/** @type {any} */ c) => normalize_uuid(c.uuid) === normalize_uuid(uuid)
            );
            const json_char = find_char(this._json_char_uuid);
            const binary_char = find_char(this._binary_char_uuid);
            if (!json_char || !binary_char) {
                throw new Error('Failed to find the expected JSON-RPC and binary characteristics');
            }

            json_char.on('data', (/** @type {Buffer} */ data) => this.emit('json-data', data));
            binary_char.on('data', (/** @type {Buffer} */ data) => this.emit('binary-data', data));
            await json_char.subscribeAsync();
            await binary_char.subscribeAsync();

            if (this._peripheral !== peripheral) {
                return;
            }
            this._json_char = json_char;
            this._binary_char = binary_char;
            this._connected = true;
            this.emit('connected');
        } catch (error) {
            console.error('Failed to connect:', error);
            if (this._peripheral === peripheral) {
                await this.disconnect();
            }
        }
    }

    /** @param {any} peripheral */
    async _connect_with_timeout(peripheral) {
        try {
            await with_timeout(peripheral.connectAsync(), this._connect_timeout_ms, 'connecting');
        } catch (error) {
            peripheral.cancelConnect();
            throw error;
        }
    }

    /** @param {any} peripheral */
    _teardown(peripheral) {
        if (this._peripheral !== peripheral) {
            return;
        }
        const was_connected = this._connected;

        this._json_char?.removeAllListeners('data');
        this._binary_char?.removeAllListeners('data');
        if (this._on_peripheral_disconnect) {
            peripheral.removeListener('disconnect', this._on_peripheral_disconnect);
            this._on_peripheral_disconnect = null;
        }
        this._peripheral = null;
        this._json_char = null;
        this._binary_char = null;
        this._connected = false;
        this._link_generation++;

        if (was_connected) {
            this.emit('disconnected');
        }
        this._start_scanning();
    }
}

module.exports = { Ble_Transport };
