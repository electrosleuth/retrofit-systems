// Formatting helpers for device values. Pure functions; covered by test/renderer-lib.test.mjs.

/** Firmware temperatures are centi-degrees Celsius. */
export function centi_to_celsius(centi: number): number {
    return centi / 100;
}

/** Firmware audio levels are dB × 100. */
export function centi_to_db(centi: number): number {
    return centi / 100;
}

const pad2 = (n: number) => String(n).padStart(2, '0');

/** "2d 04:12:09", or "04:12:09" under a day. */
export function format_uptime(ms: number): string {
    const total_s = Math.max(0, Math.floor(ms / 1000));
    const days = Math.floor(total_s / 86400);
    const h = Math.floor((total_s % 86400) / 3600);
    const m = Math.floor((total_s % 3600) / 60);
    const s = total_s % 60;
    const clock = `${pad2(h)}:${pad2(m)}:${pad2(s)}`;
    return days > 0 ? `${days}d ${clock}` : clock;
}

/** Decimal places implied by a step, e.g. 0.5 -> 1, 10 -> 0. */
export function decimals_for_step(step: number): number {
    const text = String(step);
    const dot = text.indexOf('.');
    return dot < 0 ? 0 : text.length - dot - 1;
}

/** Frequency label: 140 -> "140", 1400 -> "1.4k", 12000 -> "12k". */
export function format_hz(hz: number): string {
    if (hz < 1000) {
        return String(Math.round(hz));
    }
    const k = hz / 1000;
    return `${Number.isInteger(k) ? k : k.toFixed(1)}k`;
}

export function clamp(value: number, min: number, max: number): number {
    return Math.min(max, Math.max(min, value));
}

/** Snap to the nearest multiple of `step` from `min`, avoiding float noise. */
export function snap(value: number, step: number, min = 0): number {
    if (!step) {
        return value;
    }
    const snapped = min + Math.round((value - min) / step) * step;
    return Number(snapped.toFixed(decimals_for_step(step)));
}
