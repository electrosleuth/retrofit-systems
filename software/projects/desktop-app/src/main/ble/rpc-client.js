// @ts-check

const { Disconnected_Error } = require('../errors');

const DEFAULT_RESPONSE_TIMEOUT_MS = 5000;
const MAX_MESSAGE_BYTES = 1024 * 1024;

class Rpc_Error extends Error {
    /**
     * @param {string} method
     * @param {number | undefined} code
     * @param {string} message
     */
    constructor(method, code, message) {
        super(`${method} failed: ${message}${code !== undefined ? ` (${code})` : ''}`);
        this.name = 'Rpc_Error';
        this.method = method;
        this.code = code;
        this.device_message = message;
    }
}

/**
 * Reassembles a JSON message that firmware splits across several notifications. The firmware
 * sends one message at a time with no framing, so a message is complete once it parses.
 */
class Json_Reassembler {
    constructor() {
        /** @type {Buffer[]} */
        this._chunks = [];
        this._length = 0;
    }

    reset() {
        this._chunks = [];
        this._length = 0;
    }

    /**
     * @param {Uint8Array} chunk
     * @returns {any} the parsed message, or undefined if more data is needed
     */
    push(chunk) {
        this._chunks.push(Buffer.from(chunk));
        this._length += chunk.length;
        if (this._length > MAX_MESSAGE_BYTES) {
            this.reset();
            throw new Error(`JSON message exceeded ${MAX_MESSAGE_BYTES} bytes without parsing`);
        }

        const text = Buffer.concat(this._chunks, this._length).toString('utf8');
        try {
            const message = JSON.parse(text);
            this.reset();
            return message;
        } catch {
            return undefined;
        }
    }
}

/**
 * JSON-RPC client over the RS-1 JSON characteristic. One request is in flight at a time;
 * requests are serialized with other GATT traffic through the transport queue.
 */
class Rpc_Client {
    /**
     * @param {import('./transport').Ble_Transport} transport
     * @param {{response_timeout_ms?: number}} [options]
     */
    constructor(transport, options = {}) {
        this._transport = transport;
        this._response_timeout_ms = options.response_timeout_ms ?? DEFAULT_RESPONSE_TIMEOUT_MS;
        this._reassembler = new Json_Reassembler();
        this._next_id = 1;
        /** @type {{id: number, method: string, resolve: (v: any) => void, reject: (e: Error) => void} | null} */
        this._pending = null;

        transport.on('json-data', data => this._on_data(data));
        transport.on('disconnected', () => this._fail_pending(new Disconnected_Error()));
    }

    /**
     * Send a request and return its `result`. Throws Rpc_Error if the device replies with an error.
     * @param {string} method
     * @param {object} [params]
     * @param {{timeout_ms?: number}} [options]
     * @returns {Promise<any>}
     */
    call(method, params, options = {}) {
        return this._transport.enqueue(() => this._send(method, params, options.timeout_ms));
    }

    /**
     * @param {string} method
     * @param {object | undefined} params
     * @param {number | undefined} timeout_ms
     */
    async _send(method, params, timeout_ms) {
        const id = this._next_id++;
        /** @type {any} */
        const request = { id, method };
        if (params !== undefined) {
            request.params = params;
        }

        /** @type {Promise<any>} */
        const response = new Promise((resolve, reject) => {
            this._pending = { id, method, resolve, reject };
        });
        const pending = this._pending;
        this._reassembler.reset();

        const timeout = setTimeout(
            () => this._fail_pending(new Error(`Timed out waiting for response to ${method}`)),
            timeout_ms ?? this._response_timeout_ms
        );

        try {
            const write = this._transport.write_json(new TextEncoder().encode(JSON.stringify(request)));
            const [, result] = await Promise.all([write, response]);
            return result;
        } finally {
            clearTimeout(timeout);
            if (this._pending === pending) {
                this._pending = null;
                this._reassembler.reset();
            }
        }
    }

    /** @param {Error} error */
    _fail_pending(error) {
        const pending = this._pending;
        if (pending) {
            this._pending = null;
            this._reassembler.reset();
            pending.reject(error);
        }
    }

    /** @param {Uint8Array} data */
    _on_data(data) {
        const pending = this._pending;
        if (!pending) {
            console.warn('Received an unexpected JSON-RPC message');
            return;
        }

        let message;
        try {
            message = this._reassembler.push(data);
        } catch (error) {
            this._fail_pending(/** @type {Error} */ (error));
            return;
        }
        if (message === undefined) {
            return;
        }
        if (message === null || typeof message !== 'object') {
            this._fail_pending(new Error(`Malformed reply to ${pending.method}`));
            return;
        }

        // Firmware that predates request IDs replies without one; accept those as-is.
        if (message.id !== undefined && message.id !== pending.id) {
            console.warn(`Ignoring stale reply with id ${message.id} while waiting for ${pending.id}`);
            return;
        }

        this._pending = null;
        if (message.error) {
            pending.reject(new Rpc_Error(pending.method, message.error.code, message.error.message));
        } else {
            pending.resolve(message.result);
        }
    }
}

module.exports = { Rpc_Client, Rpc_Error, Json_Reassembler };
