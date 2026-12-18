import test from 'node:test';
import assert from 'node:assert/strict';
import { design, magnitude_db, response_db, band_type, log_frequencies } from '../src/renderer/lib/eq.ts';
import { format_uptime, format_hz, snap, decimals_for_step, centi_to_celsius } from '../src/renderer/lib/format.ts';

const close = (actual, expected, tol, msg) =>
    assert.ok(Math.abs(actual - expected) <= tol, `${msg}: ${actual} not within ${tol} of ${expected}`);

test('band types follow firmware layout', () => {
    assert.deepEqual([0, 1, 2, 3, 4].map(i => band_type(i, 5)),
        ['lowshelf', 'peaking', 'peaking', 'peaking', 'highshelf']);
});

test('peaking band reaches its gain at the center frequency', () => {
    const c = design({ type: 'peaking', freq: 1400, gain: 9 });
    close(magnitude_db(c, 1400), 9, 0.01, 'center');
    assert.ok(magnitude_db(c, 700) < 6, 'half the frequency is well below the peak');
    close(magnitude_db(c, 20), 0, 0.2, 'far below');
});

test('shelves apply their gain on the correct side', () => {
    const low = design({ type: 'lowshelf', freq: 140, gain: -12 });
    close(magnitude_db(low, 20), -12, 0.5, 'low shelf bass');
    close(magnitude_db(low, 10000), 0, 0.1, 'low shelf treble');
    const high = design({ type: 'highshelf', freq: 8000, gain: 6 });
    close(magnitude_db(high, 18000), 6, 0.6, 'high shelf treble');
    close(magnitude_db(high, 50), 0, 0.05, 'high shelf bass');
});

test('flat bands give a flat combined response', () => {
    const bands = [0, 1, 2, 3, 4].map(i => ({ type: band_type(i, 5), freq: 100 * (i + 1), gain: 0 }));
    for (const db of response_db(bands, log_frequencies(20, 20000, 50))) {
        close(db, 0, 1e-9, 'flat');
    }
});

test('formatting helpers', () => {
    assert.equal(format_uptime(2270220), '00:37:50');
    assert.equal(format_uptime((2 * 86400 + 3661) * 1000), '2d 01:01:01');
    assert.equal(format_hz(140), '140');
    assert.equal(format_hz(1400), '1.4k');
    assert.equal(format_hz(12000), '12k');
    assert.equal(decimals_for_step(0.5), 1);
    assert.equal(snap(3.26, 0.5), 3.5);
    assert.equal(snap(147, 10, 20), 150);
    assert.equal(centi_to_celsius(4867), 48.67);
});

test('meter ballistics: instant attack, timed release, peak hold', async () => {
    const { new_channel, step_channel, db_to_fraction, METER_MIN_DB } = await import('../src/renderer/lib/meter.ts');
    let ch = step_channel(new_channel(), -6, 16, 0);
    assert.equal(ch.level_db, -6, 'attack is immediate');
    assert.equal(ch.peak_db, -6);
    ch = step_channel(ch, -60, 100, 100);
    close(ch.level_db, -9, 1e-9, 'releases 30 dB/s');
    assert.equal(ch.peak_db, -6, 'peak holds');
    ch = step_channel(ch, -60, 100, 2000);
    assert.ok(ch.peak_db < -6, 'peak falls after hold');
    assert.equal(db_to_fraction(0), 1);
    assert.equal(db_to_fraction(METER_MIN_DB - 20), 0);
});

test('segment readouts pad with blanks and ghost digits', async () => {
    const { segment_text } = await import('../src/renderer/lib/segment.ts');
    assert.deepEqual(segment_text('48.7', 3), { lit: '48.7', ghost: '88.8' });
    assert.deepEqual(segment_text('7.5', 3), { lit: '!7.5', ghost: '88.8' });
    assert.deepEqual(segment_text('00:59:42', 6), { lit: '00:59:42', ghost: '88:88:88' });
    assert.deepEqual(segment_text('', 2), { lit: '!!', ghost: '88' });
});

test('segment placeholder is drawn fully unlit', async () => {
    const { segment_text } = await import('../src/renderer/lib/segment.ts');
    assert.deepEqual(segment_text('', 6, '88:88:88'), { lit: '!! !! !!', ghost: '88:88:88' });
    assert.deepEqual(segment_text('', 3, '88.8'), { lit: '!! !', ghost: '88.8' });
    assert.deepEqual(segment_text('01:02:03', 6, '88:88:88'), { lit: '01:02:03', ghost: '88:88:88' });
});
