// @ts-check

const { EventEmitter } = require('events');
const { detect_programmers } = require('../hardware/programmers');
const { read_barb_otp } = require('../hardware/otp');

/** @type {import('../../shared/types').Factory_State} */
const INITIAL_STATE = {
    programmers: {
        ric: {
            id: 'ric',
            name: 'RIC programmer',
            usb_id: '2e8a:000c',
            connection: 'missing',
            selected_port: null,
            serial_number: null,
            candidate_ports: [],
        },
        barb: {
            id: 'barb',
            name: 'BARB programmer',
            usb_id: '0403:6010',
            connection: 'missing',
            selected_port: null,
            serial_number: null,
            candidate_ports: [],
        },
    },
    barb_otp: {
        state: 'not-detected',
        product_id: null,
        serial: null,
        error: null,
        read_at: null,
    },
    scanning: true,
    discovery_error: null,
    updated_at: null,
};

class Hardware_Service extends EventEmitter {
    /**
     * @param {{
     *   list_ports: () => Promise<import('../../shared/types').Serial_Port_Info[]>,
     *   read_otp?: typeof read_barb_otp,
     *   poll_interval_ms?: number,
     * }} deps
     */
    constructor({ list_ports, read_otp = read_barb_otp, poll_interval_ms = 2000 }) {
        super();
        this._list_ports = list_ports;
        this._read_otp = read_otp;
        this._poll_interval_ms = poll_interval_ms;
        this._state = structuredClone(INITIAL_STATE);
        /** @type {NodeJS.Timeout | null} */
        this._timer = null;
        this._refreshing = false;
        this._otp_reading = false;
        /** @type {string | null} */
        this._last_barb_port = null;
        this._last_barb_attempted = false;
    }

    snapshot() {
        return structuredClone(this._state);
    }

    start() {
        if (this._timer) {
            return;
        }
        void this.refresh();
        this._timer = setInterval(() => void this.refresh(), this._poll_interval_ms);
        this._timer.unref();
    }

    stop() {
        if (this._timer) {
            clearInterval(this._timer);
            this._timer = null;
        }
    }

    /** @param {import('../../shared/types').Factory_State} next */
    _publish(next) {
        this._state = next;
        this.emit('change', this.snapshot());
    }

    /** @param {boolean} force_otp */
    async refresh(force_otp = false) {
        if (this._refreshing) {
            return this.snapshot();
        }
        this._refreshing = true;
        this._publish({ ...this._state, scanning: true });
        try {
            const programmers = detect_programmers(await this._list_ports());
            const barb_port = programmers.barb.selected_port;
            const disconnected = !barb_port;
            const new_port = barb_port !== this._last_barb_port;
            let otp = this._state.barb_otp;

            if (disconnected) {
                this._last_barb_attempted = false;
                otp = {
                    state: 'not-detected',
                    product_id: null,
                    serial: null,
                    error: null,
                    read_at: null,
                };
            }

            this._publish({
                ...this._state,
                programmers,
                barb_otp: otp,
                scanning: false,
                discovery_error: null,
                updated_at: new Date().toISOString(),
            });
            this._last_barb_port = barb_port;

            if (barb_port && (force_otp || new_port || !this._last_barb_attempted)) {
                void this.read_barb_otp();
            }
            return this.snapshot();
        } catch (error) {
            this._publish({
                ...this._state,
                scanning: false,
                discovery_error: error instanceof Error ? error.message : String(error),
                updated_at: new Date().toISOString(),
            });
            return this.snapshot();
        } finally {
            this._refreshing = false;
        }
    }

    async read_barb_otp() {
        const port = this._state.programmers.barb.selected_port;
        if (!port) {
            return this.snapshot();
        }
        if (this._otp_reading) {
            return this.snapshot();
        }

        this._otp_reading = true;
        this._last_barb_attempted = true;
        this._publish({
            ...this._state,
            barb_otp: {
                state: 'reading',
                product_id: null,
                serial: null,
                error: null,
                read_at: null,
            },
        });
        try {
            const identity = await this._read_otp(port);
            if (this._state.programmers.barb.selected_port !== port) {
                return this.snapshot();
            }
            this._publish({
                ...this._state,
                barb_otp: {
                    ...identity,
                    error: null,
                    read_at: new Date().toISOString(),
                },
            });
        } catch (error) {
            if (this._state.programmers.barb.selected_port !== port) {
                return this.snapshot();
            }
            this._publish({
                ...this._state,
                barb_otp: {
                    state: 'error',
                    product_id: null,
                    serial: null,
                    error: error instanceof Error ? error.message : String(error),
                    read_at: new Date().toISOString(),
                },
            });
        } finally {
            this._otp_reading = false;
        }
        return this.snapshot();
    }
}

module.exports = { Hardware_Service, INITIAL_STATE };
