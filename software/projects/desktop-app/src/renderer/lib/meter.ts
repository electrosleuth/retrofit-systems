// Level-meter ballistics, independent of rendering. Covered by test/renderer-lib.test.mjs.

export const METER_MIN_DB = -60;
export const METER_TICKS_DB = [0, -6, -12, -24, -36, -48, -60];

const RELEASE_DB_PER_S = 30;
const PEAK_HOLD_MS = 1500;
const PEAK_FALL_DB_PER_S = 15;

export interface Meter_Channel {
    level_db: number;
    peak_db: number;
    peak_hold_until: number;
}

export function new_channel(): Meter_Channel {
    return { level_db: METER_MIN_DB, peak_db: METER_MIN_DB, peak_hold_until: 0 };
}

/** Advance one channel toward `target_db`: instant attack, linear release, peak hold. */
export function step_channel(ch: Meter_Channel, target_db: number, dt_ms: number, now_ms: number): Meter_Channel {
    const target = Math.max(METER_MIN_DB, Math.min(0, target_db));
    const released = ch.level_db - (RELEASE_DB_PER_S * dt_ms) / 1000;
    const level_db = Math.max(target, released, METER_MIN_DB);

    let { peak_db, peak_hold_until } = ch;
    if (level_db >= peak_db) {
        peak_db = level_db;
        peak_hold_until = now_ms + PEAK_HOLD_MS;
    } else if (now_ms > peak_hold_until) {
        peak_db = Math.max(level_db, peak_db - (PEAK_FALL_DB_PER_S * dt_ms) / 1000);
    }
    return { level_db, peak_db, peak_hold_until };
}

/** 0 at METER_MIN_DB, 1 at 0 dBFS. */
export function db_to_fraction(db: number): number {
    return Math.max(0, Math.min(1, (db - METER_MIN_DB) / -METER_MIN_DB));
}
