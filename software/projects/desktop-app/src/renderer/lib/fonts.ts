// 7-segment font (DSEG, OFL-1.1) for live numeric readouts. Loaded via the FontFace API because the
// files come from the `dseg` package, which ships no CSS that Vite can bundle.
import dseg7_bold from 'dseg/fonts/DSEG7-Classic/DSEG7Classic-Bold.woff2?url';

const FACES: Array<[family: string, url: string, weight: string]> = [
    ['DSEG7', dseg7_bold, '700'],
];

export function load_segment_fonts() {
    for (const [family, url, weight] of FACES) {
        const face = new FontFace(family, `url(${url})`, { weight });
        document.fonts.add(face);
        face.load().catch(error => console.error(`Failed to load ${family}:`, error));
    }
}
