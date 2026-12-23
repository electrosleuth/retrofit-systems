const test = require('node:test');
const assert = require('node:assert/strict');
const {
    decode_block_3,
    parse_block_3_json,
    parse_block_3_text,
    read_barb_otp,
} = require('../src/main/hardware/otp');

function sample_block() {
    const serial = Buffer.alloc(32);
    serial[0] = 'A'.charCodeAt(0);
    serial[1] = 0;
    serial[2] = 208;
    serial[3] = 'F'.charCodeAt(0);
    serial[4] = 'Z'.charCodeAt(0);
    serial[5] = 'J'.charCodeAt(0);
    serial[6] = 1;
    serial[7] = 26;
    serial[8] = 0;
    serial[9] = 1;
    serial[10] = 208;
    serial[11] = 0;
    serial[12] = 0;
    serial[13] = 0;
    return [...serial];
}

test('decodes BLOCK3 using BARB firmware field order', () => {
    assert.deepEqual(decode_block_3(sample_block()), {
        state: 'ready',
        product_id: 208,
        serial: 'A208FZJ01260001',
    });
});

test('identifies all-zero BLOCK3 as virgin', () => {
    assert.deepEqual(decode_block_3(new Array(32).fill(0)), {
        state: 'virgin',
        product_id: null,
        serial: null,
    });
});

test('rejects a nonzero malformed identity', () => {
    const block = sample_block();
    block[3] = 0;
    assert.throws(() => decode_block_3(block), /not valid product characters/);
});

test('parses JSON and text BLOCK3 summaries', () => {
    const block = sample_block();
    assert.deepEqual(parse_block_3_json(JSON.stringify({
        efuses: { BLOCK3: { value: Buffer.from(block).toString('hex') } },
    })), block);
    assert.deepEqual(parse_block_3_json(
        `espefuse.py v4.8.1\n=== Run "summary" command ===\n${JSON.stringify({ BLOCK3: { value: block } })}\n`,
    ), block);

    const bytes = block.map(byte => byte.toString(16).padStart(2, '0')).join(' ');
    assert.deepEqual(parse_block_3_text(`BLOCK3 (USER_DATA)\nPurpose: USER_DATA\nValue: ${bytes}\n`), block);
});

test('reads BARB OTP through the injected tool and port', async () => {
    const calls = [];
    const block = sample_block();
    const identity = await read_barb_otp('/dev/ttyUSB1', {
        command: { command: 'espefuse.py', prefix_args: [] },
        run: async (command, args) => {
            calls.push({ command, args });
            return { code: 0, stdout: JSON.stringify({ BLOCK3: { value: block } }), stderr: '' };
        },
    });
    assert.equal(identity.serial, 'A208FZJ01260001');
    assert.ok(calls[0].args.includes('/dev/ttyUSB1'));
    assert.deepEqual(calls[0].args.slice(-4), ['summary', '--format', 'json', 'BLOCK3']);
});

test('falls back to text output when JSON summary is unsupported', async () => {
    const block = sample_block();
    const bytes = block.map(byte => byte.toString(16).padStart(2, '0')).join(' ');
    let calls = 0;
    const identity = await read_barb_otp('COM3', {
        command: { command: 'espefuse.py', prefix_args: [] },
        run: async () => {
            calls += 1;
            if (calls === 1) {
                throw Object.assign(new Error('unrecognized argument: --format'), { stderr: 'unrecognized argument: --format' });
            }
            return { code: 0, stdout: `BLOCK3\nValue: ${bytes}`, stderr: '' };
        },
    });
    assert.equal(calls, 2);
    assert.equal(identity.product_id, 208);
});

test('executes launcher scripts from their own directory', async () => {
    const cwd_values = [];
    await read_barb_otp('COM3', {
        command: { command: 'python3', prefix_args: ['espefuse.py'], cwd: '/idf/esptool' },
        run: async (_command, _args, cwd) => {
            cwd_values.push(cwd);
            return {
                code: 0,
                stdout: JSON.stringify({ BLOCK3: { value: sample_block() } }),
                stderr: '',
            };
        },
    });
    assert.deepEqual(cwd_values, ['/idf/esptool']);
});
