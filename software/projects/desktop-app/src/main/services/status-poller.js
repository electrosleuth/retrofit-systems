// @ts-check

const { METHOD } = require('../protocol');

const DEFAULT_POLL_DELAY_MS = 100;

/** Polls status.getAll back-to-back (with a short gap) while the Monitor tab is visible. */
class StatusPoller {
    /**
     * @param {object} deps
     * @param {import('../ble/rpc-client').RpcClient} deps.rpc
     * @param {import('../state-store').StateStore} deps.store
     * @param {number} [deps.delay_ms]
     */
    constructor({ rpc, store, delay_ms = DEFAULT_POLL_DELAY_MS }) {
        this._rpc = rpc;
        this._store = store;
        this._delay_ms = delay_ms;
        this._running = false;
        this._in_progress = false;
        /** @type {NodeJS.Timeout | null} */
        this._timer = null;
    }

    start() {
        if (this._running) {
            return;
        }
        console.log('Starting status polling');
        this._running = true;
        this._schedule();
    }

    stop() {
        if (!this._running) {
            return;
        }
        console.log('Stopping status polling');
        this._running = false;
        if (this._timer) {
            clearTimeout(this._timer);
            this._timer = null;
        }
    }

    _schedule() {
        if (!this._running || this._timer || this._in_progress) {
            return;
        }
        this._timer = setTimeout(() => this._poll(), this._delay_ms);
    }

    async _poll() {
        this._timer = null;
        if (!this._running) {
            return;
        }
        this._in_progress = true;
        try {
            const { status } = await this._rpc.call(METHOD.STATUS_GET_ALL);
            if (this._running) {
                this._store.update({ status_attr_values: status });
            }
        } catch (error) {
            console.error('Failed to poll status:', error);
        } finally {
            this._in_progress = false;
            this._schedule();
        }
    }
}

module.exports = { StatusPoller };
