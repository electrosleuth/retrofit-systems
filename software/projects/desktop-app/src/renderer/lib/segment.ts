// Text helpers for the DSEG7 segment font. Covered by test/renderer-lib.test.mjs.

/** DSEG renders '!' as a blank the width of a digit; a plain space is narrower. */
const BLANK = '!';

/**
 * Lit and unlit ("ghost") strings for a 7-segment readout, padded on the left to `width`
 * digit cells so the ghost segments line up under the lit ones.
 */
export function segment_text(text: string, width = 0): { lit: string; ghost: string } {
    const lit = text.replace(/ /g, BLANK);
    // '.' and ':' sit between digit cells, so they don't count toward the width.
    const cells = lit.replace(/[.:]/g, '').length;
    const pad = Math.max(0, width - cells);
    return {
        lit: BLANK.repeat(pad) + lit,
        ghost: '8'.repeat(pad) + lit.replace(/[^.:]/g, '8'),
    };
}
