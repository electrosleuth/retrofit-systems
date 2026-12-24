// @ts-check

const { write_barb_otp } = require('../hardware/otp');
const { EventEmitter } = require('events');
const { program_barb } = require('../hardware/barb-programmer');

class Finalization_Service extends EventEmitter {
    /**
     * @param {{
     *   hardware: import('./hardware-service').Hardware_Service,
     *   preparation: import('./preparation-service').Preparation_Service,
     *   write_otp?: typeof write_barb_otp,
     *   flash_barb?: typeof program_barb,
     * }} deps
     */
    constructor({ hardware, preparation, write_otp = write_barb_otp, flash_barb = program_barb }) {
        super();
        this._hardware = hardware;
        this._preparation = preparation;
        this._write_otp = write_otp;
        this._flash_barb = flash_barb;
        this._running = false;
    }

    create_plan() {
        if (this._running) {
            throw new Error('A finalization operation is already in progress');
        }
        const state = this._hardware.snapshot();
        const port = state.programmers.barb.selected_port;
        if (!port) {
            throw new Error('BARB programmer is not connected');
        }
        const preparation = this._preparation.finalization_plan();
        if (preparation.write_otp && state.barb_otp.state !== 'virgin') {
            throw new Error(
                state.barb_otp.state === 'ready'
                    ? 'BARB already contains an OTP identity; use a virgin DUT'
                    : 'Read BARB OTP successfully and confirm it is virgin before writing',
            );
        }
        if (
            preparation.program_barb
            && state.barb_otp.state !== 'virgin'
            && state.barb_otp.state !== 'ready'
        ) {
            throw new Error('Read BARB OTP successfully before programming firmware');
        }
        return {
            ...preparation,
            port,
        };
    }

    create_otp_write_plan() {
        const plan = this.create_plan();
        if (!plan.write_otp || plan.program_barb) {
            throw new Error('Select BARB OTP writing as the only operation');
        }
        return plan;
    }

    /** @param {ReturnType<Finalization_Service['create_plan']>} plan */
    async execute(plan) {
        if (this._running) {
            throw new Error('A finalization operation is already in progress');
        }
        this._running = true;
        let preparation = this._preparation.snapshot();
        let otp_verified = !plan.write_otp;
        try {
            if (plan.write_otp) {
                this.emit('output', `\n=== Writing BARB OTP ===\nSerial: ${plan.serial}\nProduct ID: ${plan.product_id}\n`);
                await this._write_otp(plan.port, /** @type {string} */ (plan.serial), plan.product_id);
                preparation = this._preparation.complete_otp_write(/** @type {any} */ (plan));
                const hardware = await this._hardware.read_barb_otp();
                const identity = hardware.barb_otp;
                otp_verified = identity.state === 'ready'
                    && identity.product_id === plan.product_id
                    && identity.serial === plan.serial;
                if (!otp_verified) {
                    throw new Error(`OTP write completed but read-back did not match: ${identity.error ?? `${identity.serial} / ${identity.product_id}`}`);
                }
                this.emit('output', 'OTP read-back verified.\n');
            }

            if (plan.program_barb) {
                this.emit('output', `\n=== Programming BARB ===\nRelease: ${plan.firmware_release}\n`);
                if (!plan.barb_assets) {
                    throw new Error('BARB firmware assets are not available');
                }
                await this._flash_barb(plan.port, plan.barb_assets, {
                    on_output: chunk => this.emit('output', chunk),
                });
                this.emit('output', '\nBARB programming completed.\n');
            }
            return {
                serial: plan.serial,
                product_id: plan.product_id,
                verified: otp_verified,
                warning: null,
                wrote_otp: plan.write_otp,
                programmed_barb: plan.program_barb,
                preparation,
            };
        } finally {
            this._running = false;
        }
    }

    execute_otp_write(plan) {
        return this.execute(plan);
    }
}

module.exports = { Finalization_Service };
