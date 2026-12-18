const test = require('node:test');
const assert = require('node:assert/strict');
const { encode_ota_frame, decode_inbound_frame } = require('../src/main/ble/binary-frames');
const { Core_Dump_Receiver } = require('../src/main/ble/core-dump-receiver');

test('encodes OTA frames with domain and 16-byte offset units', () => {
    const frame = encode_ota_frame(2, 0x123450, Uint8Array.from([9, 8]));
    assert.deepEqual([...frame], [2, 0x45, 0x23, 0x01, 9, 8]);
});

test('rejects unaligned OTA offsets', () => {
    assert.throws(() => encode_ota_frame(0, 8, new Uint8Array(1)), /aligned/);
});

test('decodes inbound frames with a 32-bit byte offset', () => {
    const frame = decode_inbound_frame(Uint8Array.from([3, 0x78, 0x56, 0x34, 0x12, 0xAA]));
    assert.equal(frame.domain, 3);
    assert.equal(frame.offset, 0x12345678);
    assert.deepEqual([...frame.payload], [0xAA]);
    assert.equal(decode_inbound_frame(Uint8Array.from([3, 0])), null);
});

test('core dump receiver assembles out-of-order chunks once the size is known', async () => {
    const receiver = new Core_Dump_Receiver();
    const progress = [];
    const done = receiver.begin((received, expected) => progress.push([received, expected]));

    receiver.handle_chunk(3, Uint8Array.from([4, 5]));
    receiver.handle_chunk(0, Uint8Array.from([1, 2, 3]));
    receiver.handle_chunk(0, Uint8Array.from([1, 2, 3]));
    assert.equal(receiver.active, true);

    receiver.set_expected_size(5);
    assert.deepEqual([...await done], [1, 2, 3, 4, 5]);
    assert.equal(receiver.active, false);
    assert.deepEqual(progress, [[2, null], [5, null]]);
});

test('core dump receiver rejects chunks past the expected size', async () => {
    const receiver = new Core_Dump_Receiver();
    const done = receiver.begin();
    receiver.set_expected_size(2);
    receiver.handle_chunk(0, Uint8Array.from([1, 2, 3]));
    await assert.rejects(done, /exceeds expected size/);
});

test('core dump receiver times out', async () => {
    const receiver = new Core_Dump_Receiver({ timeout_ms: 5 });
    await assert.rejects(receiver.begin(), /Timed out/);
});
