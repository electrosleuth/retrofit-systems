// @ts-check

const { EventEmitter } = require('events');

/**
 * @typedef {'adapter-off' | 'scanning' | 'connecting' | 'initializing' | 'connected'} ConnectionState
 *
 * @typedef {object} AppState
 * @property {ConnectionState} connection_state
 * @property {boolean} startup_exchange_complete
 * @property {any} device_info              device.getInfo result
 * @property {Record<string, any> | null} settings  settings.getAll "settings"
 * @property {Record<string, any> | null} status_attr_keys    status.getAttributes "attributes"
 * @property {Record<string, any> | null} status_attr_values  status.getAll "status"
 * @property {Array<[number, string]> | null} supported_hosts [id, name] pairs
 * @property {'idle' | 'preparing' | 'updating' | 'rebooting' | 'complete'} ota_state
 * @property {'idle' | 'preparing' | 'download' | 'installStart' | 'bootloader' | 'installWriting' | 'finalizing' | 'done'} rcu_ota_state
 * @property {number} ota_pct_complete
 * @property {'idle' | 'changing' | 'done'} host_change_state
 * @property {'idle' | 'summary' | 'collecting' | 'customerInfo' | 'compressing' | 'saving' | 'complete'} diag_state
 * @property {string} diag_state_desc
 * @property {number} diag_pct_complete
 * @property {'idle' | 'resetting' | 'rebooting'} factory_reset_state
 * @property {boolean} display_attributes   show the raw status attribute table on Monitor
 */

/** @returns {AppState} */
function initial_state() {
    return {
        connection_state: 'adapter-off',
        startup_exchange_complete: false,
        device_info: null,
        settings: null,
        status_attr_keys: null,
        status_attr_values: null,
        supported_hosts: null,
        ota_state: 'idle',
        rcu_ota_state: 'idle',
        ota_pct_complete: 0,
        host_change_state: 'idle',
        diag_state: 'idle',
        diag_state_desc: '',
        diag_pct_complete: 0,
        factory_reset_state: 'idle',
        display_attributes: true,
    };
}

/**
 * Single source of truth for state shown in the renderer. Changes made in the same tick are
 * coalesced into one 'change' event carrying a snapshot.
 */
class StateStore extends EventEmitter {
    constructor() {
        super();
        this._state = initial_state();
        this._emit_scheduled = false;
    }

    /** @returns {Readonly<AppState>} */
    get state() {
        return this._state;
    }

    /** @param {Partial<AppState>} changes */
    update(changes) {
        Object.assign(this._state, changes);
        this._schedule_emit();
    }

    /**
     * Reset everything learned from the device, keeping fields listed in `keep`.
     * @param {Array<keyof AppState>} [keep]
     */
    reset_device_state(keep = []) {
        const fresh = initial_state();
        for (const key of keep) {
            /** @type {any} */ (fresh)[key] = this._state[key];
        }
        fresh.connection_state = this._state.connection_state;
        this._state = fresh;
        this._schedule_emit();
    }

    /** @returns {AppState} */
    snapshot() {
        return structuredClone(this._state);
    }

    _schedule_emit() {
        if (this._emit_scheduled) {
            return;
        }
        this._emit_scheduled = true;
        setImmediate(() => {
            this._emit_scheduled = false;
            this.emit('change', this.snapshot());
        });
    }
}

module.exports = { StateStore, initial_state };
