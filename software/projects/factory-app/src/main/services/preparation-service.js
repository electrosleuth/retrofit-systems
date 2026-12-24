// @ts-check

const fs = require('fs');
const { PRODUCTS, get_product } = require('../config/products');
const { format_serial, validate_serial } = require('../serial');
const { inspect_firmware_package } = require('../firmware-package');

const DEFAULT_STEPS = {
    write_barb_otp: true,
    program_barb: false,
    program_ric: false,
    execute_tests: false,
};

class Preparation_Service {
    /**
     * @param {import('./factory-database').Factory_Database} database
     */
    constructor(database) {
        this._database = database;
        const preferred_product = database.get_preference('product');
        this._product = PRODUCTS.find(product => product.id === preferred_product) ?? PRODUCTS[0];
        this._serial = database.serial_defaults(this._product);
        this._package = null;
        this._steps = { ...DEFAULT_STEPS };
        const last_package = database.get_preference('firmware_package');
        if (last_package && fs.existsSync(last_package)) {
            this._package = inspect_firmware_package(last_package);
        }
    }

    snapshot() {
        const field_errors = validate_serial(this._serial, this._product.model);
        const serial = Object.keys(field_errors).length === 0
            ? format_serial(this._serial, this._product.model)
            : null;
        const duplicate = Boolean(serial && this._database.serial_exists(serial));
        if (serial && duplicate) {
            field_errors.sequence = 'Serial number is already finalized';
        }
        const unsupported_steps = this._steps.program_ric || this._steps.execute_tests;
        const identity_ready = Boolean(serial && !duplicate);
        const otp_ready = Boolean(identity_ready && this._steps.write_barb_otp);
        const barb_ready = Boolean(this._steps.program_barb && this._package?.valid);
        const operation_ready = Boolean(otp_ready || barb_ready);
        return {
            products: PRODUCTS,
            selected_product: this._product,
            serial_fields: structuredClone(this._serial),
            serial_preview: serial,
            field_errors,
            firmware_package: structuredClone(this._package),
            steps: { ...this._steps },
            ready: Boolean(operation_ready && !unsupported_steps),
            otp_ready,
            barb_ready,
            database_path: this._database.database_path(),
            execution_available: Boolean(operation_ready && !unsupported_steps),
            execution_message: unsupported_steps
                ? 'RIC programming and tests are not implemented yet. Disable those operations.'
                : this._steps.write_barb_otp && !identity_ready
                    ? 'Enter a valid, unallocated BARB serial identity.'
                    : this._steps.program_barb && !this._package?.valid
                        ? 'Select a valid RS-1 firmware package for BARB programming.'
                        : operation_ready
                            ? this._steps.write_barb_otp && this._steps.program_barb
                                ? 'Ready to write BARB OTP and program BARB firmware.'
                                : this._steps.write_barb_otp
                                    ? 'Ready to permanently write BARB BLOCK3 OTP.'
                                    : 'Ready to program BARB firmware.'
                            : 'Enable BARB OTP writing or BARB programming.',
        };
    }

    /** @param {string} product_id */
    select_product(product_id) {
        this._product = get_product(product_id);
        this._serial = this._database.serial_defaults(this._product);
        this._database.set_preference('product', this._product.id);
        return this.snapshot();
    }

    /** @param {Partial<import('../../shared/types').Serial_Fields>} fields */
    update_serial(fields) {
        this._serial = { ...this._serial, ...fields };
        return this.snapshot();
    }

    /** @param {string} package_path */
    select_package(package_path) {
        this._package = inspect_firmware_package(package_path);
        if (this._package.valid) {
            this._database.set_preference('firmware_package', this._package.path);
        }
        return this.snapshot();
    }

    /** @param {Partial<import('../../shared/types').Preparation_Steps>} steps */
    update_steps(steps) {
        this._steps = { ...this._steps, ...steps };
        return this.snapshot();
    }

    otp_write_plan() {
        const state = this.snapshot();
        if (!state.otp_ready || !state.serial_preview) {
            throw new Error(state.execution_message);
        }
        return {
            serial: state.serial_preview,
            product_id: state.selected_product.product_id,
            fields: structuredClone(state.serial_fields),
        };
    }

    finalization_plan() {
        const state = this.snapshot();
        if (!state.execution_available) {
            throw new Error(state.execution_message);
        }
        return {
            serial: state.serial_preview,
            product_id: state.selected_product.product_id,
            fields: structuredClone(state.serial_fields),
            write_otp: state.steps.write_barb_otp,
            program_barb: state.steps.program_barb,
            barb_assets: state.steps.program_barb
                ? structuredClone(state.firmware_package?.barb ?? null)
                : null,
            firmware_release: state.firmware_package?.name ?? 'OTP_ONLY',
        };
    }

    /** @param {ReturnType<Preparation_Service['otp_write_plan']>} plan */
    complete_otp_write(plan) {
        this._database.record_otp_write({
            ...plan,
            firmware_release: plan.firmware_release ?? 'OTP_ONLY',
        });
        this._serial = this._database.serial_defaults(this._product);
        return this.snapshot();
    }
}

module.exports = { DEFAULT_STEPS, Preparation_Service };
