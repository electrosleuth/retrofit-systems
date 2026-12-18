// EQ response model matching the RS-1 firmware (RSBTOutputPlugin.h + Biquad.cpp + esp-dsp):
// band 0 low shelf, last band high shelf, others peaking; Q = 1/sqrt(2); 44.1 kHz.

export const EQ_SAMPLE_RATE = 44100;
export const EQ_Q = Math.SQRT1_2;

export type Band_Type = 'lowshelf' | 'peaking' | 'highshelf';

export interface Eq_Band {
    type: Band_Type;
    freq: number;
    gain: number;
}

/** Normalized biquad coefficients [b0, b1, b2, a1, a2] (a0 = 1). */
export type Coefficients = [number, number, number, number, number];

export function band_type(index: number, count: number): Band_Type {
    if (index === 0) {
        return 'lowshelf';
    }
    return index === count - 1 ? 'highshelf' : 'peaking';
}

export function design(band: Eq_Band, fs = EQ_SAMPLE_RATE, q = EQ_Q): Coefficients {
    const A = Math.pow(10, band.gain / 40);
    const w0 = (2 * Math.PI * band.freq) / fs;
    const c = Math.cos(w0);
    const alpha = Math.sin(w0) / (2 * q);
    const sqrt_a_alpha = 2 * Math.sqrt(A) * alpha;

    let b0: number, b1: number, b2: number, a0: number, a1: number, a2: number;
    if (band.type === 'peaking') {
        b0 = 1 + alpha * A;
        b1 = -2 * c;
        b2 = 1 - alpha * A;
        a0 = 1 + alpha / A;
        a1 = -2 * c;
        a2 = 1 - alpha / A;
    } else if (band.type === 'lowshelf') {
        b0 = A * ((A + 1) - (A - 1) * c + sqrt_a_alpha);
        b1 = 2 * A * ((A - 1) - (A + 1) * c);
        b2 = A * ((A + 1) - (A - 1) * c - sqrt_a_alpha);
        a0 = (A + 1) + (A - 1) * c + sqrt_a_alpha;
        a1 = -2 * ((A - 1) + (A + 1) * c);
        a2 = (A + 1) + (A - 1) * c - sqrt_a_alpha;
    } else {
        b0 = A * ((A + 1) + (A - 1) * c + sqrt_a_alpha);
        b1 = -2 * A * ((A - 1) + (A + 1) * c);
        b2 = A * ((A + 1) + (A - 1) * c - sqrt_a_alpha);
        a0 = (A + 1) - (A - 1) * c + sqrt_a_alpha;
        a1 = 2 * ((A - 1) - (A + 1) * c);
        a2 = (A + 1) - (A - 1) * c - sqrt_a_alpha;
    }
    return [b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0];
}

/** Magnitude in dB of one biquad at frequency `f`. */
export function magnitude_db(coeffs: Coefficients, f: number, fs = EQ_SAMPLE_RATE): number {
    const [b0, b1, b2, a1, a2] = coeffs;
    const w = (2 * Math.PI * f) / fs;
    const cos1 = Math.cos(w), sin1 = Math.sin(w);
    const cos2 = Math.cos(2 * w), sin2 = Math.sin(2 * w);
    const num_re = b0 + b1 * cos1 + b2 * cos2;
    const num_im = -(b1 * sin1 + b2 * sin2);
    const den_re = 1 + a1 * cos1 + a2 * cos2;
    const den_im = -(a1 * sin1 + a2 * sin2);
    const mag2 = (num_re * num_re + num_im * num_im) / (den_re * den_re + den_im * den_im);
    return 10 * Math.log10(mag2);
}

/** `count` log-spaced frequencies from `min` to `max`. */
export function log_frequencies(min = 20, max = 20000, count = 240): number[] {
    const ratio = Math.log(max / min);
    return Array.from({ length: count }, (_, i) => min * Math.exp((ratio * i) / (count - 1)));
}

/** Combined response (dB) of cascaded bands at each frequency. */
export function response_db(bands: Eq_Band[], freqs: number[]): number[] {
    const coeffs = bands.map(band => design(band));
    return freqs.map(f => coeffs.reduce((sum, c) => sum + magnitude_db(c, f), 0));
}
