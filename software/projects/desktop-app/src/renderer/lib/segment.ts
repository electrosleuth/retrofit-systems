// Text helpers for the DSEG7 segment font. Covered by test/renderer-lib.test.mjs.

/** DSEG renders '!' as a blank the width of a digit; a plain space is narrower. */
const BLANK = '!';

/**
 * Lit and unlit ("ghost") strings for a 7-segment readout, padded on the left to `width`
 * digit cells so the ghost segments line up under the lit ones. With empty `text`, an optional
 * `placeholder` pattern is drawn fully unlit.
 */
export function segment_text(text: string, width = 0, placeholder = ''): { lit: string; ghost: string } {
    // No value: show the placeholder (e.g. "88:88:88") entirely as unlit segments. A space is the
    // narrow blank that matches the width of '.' and ':'.
    if (text === '' && placeholder) {
        return {
            lit: placeholder.replace(/[^.:]/g, BLANK).replace(/[.:]/g, ' '),
            ghost: placeholder,
        };
    }
    const lit = text.replace(/ /g, BLANK);
    // '.' and ':' sit between digit cells, so they don't count toward the width.
    const cells = lit.replace(/[.:]/g, '').length;
    const pad = Math.max(0, width - cells);
    return {
        lit: BLANK.repeat(pad) + lit,
        ghost: '8'.repeat(pad) + lit.replace(/[^.:]/g, '8'),
    };
}
