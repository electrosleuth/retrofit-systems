// @ts-check

const { write_barb_otp } = require('../hardware/otp');

class Finalization_Service {
    /**
     * @param {{
     *   hardware: import('./hardware-service').Hardware_Service,
     *   preparation: import('./preparation-service').Preparation_Service,
     *   write_otp?: typeof write_barb_otp,
     * }} deps
     */
    constructor({ hardware, preparation, write_otp = write_barb_otp }) {
        this._hardware = hardware;
        this._preparation = preparation;
        this._write_otp = write_otp;
        this._running = false;
    }

    create_otp_write_plan() {
        if (this._running) {
            throw new Error('An OTP write is already in progress');
        }
        const state = this._hardware.snapshot();
        const port = state.programmers.barb.selected_port;
        if (!port) {
            throw new Error('BARB programmer is not connected');
        }
        if (state.barb_otp.state !== 'virgin') {
            throw new Error(
                state.barb_otp.state === 'ready'
                    ? 'BARB already contains an OTP identity; use a virgin DUT'
                    : 'Read BARB OTP successfully and confirm it is virgin before writing',
            );
        }
        return {
            ...this._preparation.otp_write_plan(),
            port,
        };
    }

    /** @param {ReturnType<Finalization_Service['create_otp_write_plan']>} plan */
    async execute_otp_write(plan) {
        if (this._running) {
            throw new Error('An OTP write is already in progress');
        }
        this._running = true;
        try {
            await this._write_otp(plan.port, plan.serial, plan.product_id);
            const preparation = this._preparation.complete_otp_write(plan);
            const hardware = await this._hardware.read_barb_otp();
            const identity = hardware.barb_otp;
            const verified = identity.state === 'ready'
                && identity.product_id === plan.product_id
                && identity.serial === plan.serial;
            return {
                serial: plan.serial,
                product_id: plan.product_id,
                verified,
                warning: verified
                    ? null
                    : identity.state === 'ready'
                        ? `OTP read back as ${identity.serial} / product ID ${identity.product_id}`
                        : identity.error ?? 'OTP command succeeded, but immediate read-back did not complete',
                preparation,
            };
        } finally {
            this._running = false;
        }
    }
}

module.exports = { Finalization_Service };
