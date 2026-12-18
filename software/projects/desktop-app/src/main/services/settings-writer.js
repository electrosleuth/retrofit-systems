// @ts-check

const { METHOD } = require('../protocol');
const { Disconnected_Error } = require('../errors');

const DEFAULT_MIN_INTERVAL_MS = 150;

/**
 * @typedef {object} Waiter
 * @property {() => void} resolve
 * @property {(error: Error) => void} reject
 */

/**
 * @typedef {object} Key_State
 * @property {boolean | number | undefined} pending  newest value not yet sent
 * @property {Waiter[]} pending_waiters               callers waiting on `pending`
 * @property {boolean} in_flight
 * @property {boolean | number | undefined} last_sent last value sent and not known to have failed
 * @property {number} last_send_at
 * @property {NodeJS.Timeout | null} timer
 */

/**
 * Writes settings.set with per-key coalescing so continuous controls (sliders) can send
 * values while moving without flooding a slow link:
 *   - latest value wins; superseded unsent values are dropped
 *   - at most one write in flight per key
 *   - consecutive writes for a key start at least `min_interval_ms` apart
 *   - the final value is always written once the previous write completes
 */
class Settings_Writer {
    /**
     * @param {object} deps
     * @param {import('../ble/rpc-client').Rpc_Client} deps.rpc
     * @param {import('events').EventEmitter} deps.transport emits 'disconnected'
     * @param {(key: string, value: boolean | number) => void} deps.on_written
     * @param {number} [deps.min_interval_ms]
     */
    constructor({ rpc, transport, on_written, min_interval_ms = DEFAULT_MIN_INTERVAL_MS }) {
        this._rpc = rpc;
        this._on_written = on_written;
        this._min_interval_ms = min_interval_ms;
        /** @type {Map<string, Key_State>} */
        this._keys = new Map();
        transport.on('disconnected', () => this._reset(new Disconnected_Error()));
    }

    /**
     * Request that `key` be set to `value`. Resolves once this value is written or replaced by
     * a newer request for the same key; rejects if writing it fails.
     * @param {string} key
     * @param {boolean | number} value
     * @returns {Promise<void>}
     */
    write(key, value) {
        const state = this._state_for(key);

        if (state.pending === undefined && state.last_sent === value) {
            return Promise.resolve();
        }

        // A newer value replaces the unsent one; its callers are done.
        for (const waiter of state.pending_waiters) {
            waiter.resolve();
        }
        state.pending_waiters = [];
        state.pending = value;

        const done = /** @type {Promise<void>} */ (new Promise((resolve, reject) => {
            state.pending_waiters.push({ resolve: () => resolve(undefined), reject });
        }));
        this._schedule(key, state);
        return done;
    }

    /** @param {string} key */
    _state_for(key) {
        let state = this._keys.get(key);
        if (!state) {
            state = {
                pending: undefined,
                pending_waiters: [],
                in_flight: false,
                last_sent: undefined,
                last_send_at: -Infinity,
                timer: null,
            };
            this._keys.set(key, state);
        }
        return state;
    }

    /**
     * @param {string} key
     * @param {Key_State} state
     */
    _schedule(key, state) {
        if (state.in_flight || state.timer || state.pending === undefined) {
            return;
        }
        const wait_ms = state.last_send_at + this._min_interval_ms - Date.now();
        if (wait_ms > 0) {
            state.timer = setTimeout(() => {
                state.timer = null;
                this._schedule(key, state);
            }, wait_ms);
            return;
        }
        this._send(key, state);
    }

    /**
     * @param {string} key
     * @param {Key_State} state
     */
    async _send(key, state) {
        const value = /** @type {boolean | number} */ (state.pending);
        const waiters = state.pending_waiters;
        state.pending = undefined;
        state.pending_waiters = [];
        state.in_flight = true;
        state.last_sent = value;
        state.last_send_at = Date.now();

        try {
            await this._rpc.call(METHOD.SETTINGS_SET, { key, value });
            this._on_written(key, value);
            waiters.forEach(waiter => waiter.resolve());
        } catch (error) {
            if (state.last_sent === value) {
                state.last_sent = undefined;
            }
            waiters.forEach(waiter => waiter.reject(/** @type {Error} */ (error)));
        } finally {
            state.in_flight = false;
            if (this._keys.get(key) === state) {
                this._schedule(key, state);
            }
        }
    }

    /** @param {Error} error */
    _reset(error) {
        for (const state of this._keys.values()) {
            if (state.timer) {
                clearTimeout(state.timer);
            }
            state.pending_waiters.forEach(waiter => waiter.reject(error));
        }
        this._keys.clear();
    }
}

module.exports = { Settings_Writer };
