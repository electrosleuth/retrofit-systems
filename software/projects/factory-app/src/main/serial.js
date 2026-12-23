// @ts-check

/** @typedef {import('../shared/types').Serial_Fields} Serial_Fields */

const FIELD_LABELS = {
    hw_variant: 'HW variant',
    hw_revision: 'HW revision',
    cm_id: 'CM ID',
    week: 'Week',
    year: 'Year',
    sequence: 'Sequence',
};

/** @param {Serial_Fields} fields @param {string} model */
function validate_serial(fields, model) {
    /** @type {Partial<Record<keyof Serial_Fields, string>>} */
    const errors = {};
    for (const key of /** @type {Array<'hw_variant' | 'hw_revision' | 'cm_id'>} */ (['hw_variant', 'hw_revision', 'cm_id'])) {
        if (!/^[A-Z]$/.test(fields[key])) {
            errors[key] = `${FIELD_LABELS[key]} must be one uppercase letter`;
        }
    }
    if (!/^\d{1,2}$/.test(fields.week) || Number(fields.week) < 1 || Number(fields.week) > 53) {
        errors.week = 'Week must be 01 through 53';
    }
    if (!/^\d{1,2}$/.test(fields.year)) {
        errors.year = 'Year must be two digits';
    }
    if (!/^\d{1,4}$/.test(fields.sequence) || Number(fields.sequence) < 1 || Number(fields.sequence) > 9999) {
        errors.sequence = 'Sequence must be 0001 through 9999';
    }
    return errors;
}

/** @param {Serial_Fields} fields @param {string} model */
function format_serial(fields, model) {
    return `${model}${fields.hw_variant}${fields.hw_revision}${fields.cm_id}`
        + `${fields.week.padStart(2, '0')}${fields.year.padStart(2, '0')}`
        + `${fields.sequence.padStart(4, '0')}`;
}

module.exports = { format_serial, validate_serial };
