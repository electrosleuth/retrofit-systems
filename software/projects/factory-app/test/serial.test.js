const test = require('node:test');
const assert = require('node:assert/strict');
const { format_serial, validate_serial } = require('../src/main/serial');

const valid = {
    hw_variant: 'Z',
    hw_revision: 'F',
    cm_id: 'J',
    week: '01',
    year: '26',
    sequence: '0001',
};

test('formats the current RS-1 B001 serial layout', () => {
    assert.deepEqual(validate_serial(valid, 'B001'), {});
    assert.equal(format_serial(valid, 'B001'), 'B001ZFJ01260001');
});

test('rejects invalid serial fields with individual errors', () => {
    const errors = validate_serial({
        hw_variant: 'z',
        hw_revision: '1',
        cm_id: '',
        week: '54',
        year: '126',
        sequence: '0',
    }, 'B001');
    assert.deepEqual(Object.keys(errors), [
        'hw_variant',
        'hw_revision',
        'cm_id',
        'week',
        'year',
        'sequence',
    ]);
});
