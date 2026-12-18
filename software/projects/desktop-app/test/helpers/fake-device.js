// Test doubles for the BLE transport and the RS-1 firmware's JSON-RPC handler.

const { EventEmitter } = require('events');

const NO_REPLY = Symbol('no reply');

/**
 * Stands in for Ble_Transport. JSON requests are answered by `handlers[method](params)`;
 * a handler may return a result, throw an Error (with optional `code`) to produce an error
 * reply, or return NO_REPLY to stay silent.
 */
class Fake_Transport extends EventEmitter {
    constructor(handlers = {}) {
        super();
        this.handlers = handlers;
        this.requests = [];
        this.binary_frames = [];
        this.is_connected = true;
        this.echo_ids = true;
        this._queue = Promise.resolve();
    }

    enqueue(operation) {
        const queued = this._queue.then(() => {
            if (!this.is_connected) {
                throw new Error('BLE connection changed before the operation could be sent');
            }
            return operation();
        });
        this._queue = queued.catch(() => {});
        return queued;
    }

    async write_json(data) {
        const request = JSON.parse(Buffer.from(data).toString('utf8'));
        this.requests.push(request);
        const handler = this.handlers[request.method];

        let reply;
        if (!handler) {
            reply = { error: { code: 400, message: `No fake handler for ${request.method}` } };
        } else {
            try {
                const result = await handler(request.params);
                if (result === NO_REPLY) {
                    return;
                }
                reply = { result: result ?? {} };
            } catch (error) {
                reply = { error: { code: error.code ?? 500, message: error.message } };
            }
        }
        if (this.echo_ids && request.id !== undefined) {
            reply.id = request.id;
        }
        setImmediate(() => this.emit_json(reply));
    }

    async write_binary(data) {
        this.binary_frames.push(Buffer.from(data));
    }

    /** Deliver a JSON message, optionally split into fragments like the firmware does. */
    emit_json(message, fragment_size = 0) {
        const bytes = Buffer.from(JSON.stringify(message));
        if (!fragment_size) {
            this.emit('json-data', bytes);
            return;
        }
        for (let i = 0; i < bytes.length; i += fragment_size) {
            this.emit('json-data', bytes.subarray(i, i + fragment_size));
        }
    }

    async disconnect() {
        if (this.is_connected) {
            this.is_connected = false;
            this.emit('disconnected');
        }
    }

    async stop() {
        await this.disconnect();
    }

    methods() {
        return this.requests.map(r => r.method);
    }
}

/** Minimal firmware responses for a connected, idle RS-1. */
function default_device_handlers() {
    return {
        'device.getInfo': () => ({ serial: 'SN1', compat: 'es-rs1', hostId: 1, hostName: 'Host A' }),
        'settings.getAll': () => ({
            settings: {
                'med.uisnden': { name: 'Sounds', type: 'bool', value: true },
                'aud.sub.lvl': { name: 'Sub', type: 'int', value: 0, min: -10, max: 10, step: 1 },
            },
        }),
        'status.getAttributes': () => ({ attributes: { 'a.x': { name: 'X' } } }),
        'status.getAll': () => ({ status: { 'a.x': { val: 1, tp: 'i' } } }),
        'rs1.getSupHosts': () => ({ ids: [[1, 'Host A'], [2, 'Host B']] }),
    };
}

/** Resolve once `predicate()` is true, polling across event-loop turns. */
async function wait_for(predicate, timeout_ms = 2000) {
    const deadline = Date.now() + timeout_ms;
    while (!predicate()) {
        if (Date.now() > deadline) {
            throw new Error('Timed out waiting for condition');
        }
        await new Promise(resolve => setTimeout(resolve, 1));
    }
}

module.exports = { Fake_Transport, NO_REPLY, default_device_handlers, wait_for };
