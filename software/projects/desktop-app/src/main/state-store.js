// @ts-check

const { EventEmitter } = require('events');

/**
 * @typedef {import('../shared/types').App_State} App_State
 * @typedef {import('../shared/types').Section_Name} Section_Name
 * @typedef {import('../shared/types').Connection_State} Connection_State
 */

/** @returns {App_State} */
function initial_state() {
    return {
        connection: 'adapter-off',
        device: {
            ready: false,
            info: null,
            settings: null,
            status_attributes: null,
            status: null,
            supported_hosts: null,
        },
        firmware: { stage: 'idle', ric_stage: 'idle', progress: 0 },
        host_change: { stage: 'idle' },
        diagnostics: { stage: 'idle', description: '', progress: 0 },
        factory_reset: { stage: 'idle' },
    };
}

/**
 * Single source of truth for state shown in the renderer, grouped into per-feature sections.
 * Changes made in the same tick are coalesced into one 'change' event carrying a snapshot.
 */
class State_Store extends EventEmitter {
    constructor() {
        super();
        this._state = initial_state();
        this._emit_scheduled = false;
    }

    /** @returns {Readonly<App_State>} */
    get state() {
        return this._state;
    }

    /** @param {Connection_State} connection */
    set_connection(connection) {
        this._state.connection = connection;
        this._schedule_emit();
    }

    /**
     * Shallow-merge `changes` into one section.
     * @template {Section_Name} K
     * @param {K} section
     * @param {Partial<App_State[K]>} changes
     */
    update(section, changes) {
        this._state[section] = { ...this._state[section], ...changes };
        this._schedule_emit();
    }

    /**
     * Reset a section to its initial values.
     * @param {Section_Name} section
     */
    reset(section) {
        /** @type {any} */ (this._state)[section] = initial_state()[section];
        this._schedule_emit();
    }

    /** @returns {App_State} */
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

module.exports = { State_Store, initial_state };
