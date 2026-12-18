// @ts-check
//
// .rsbin firmware package parsing. Format (see firmware/scripts/make-rsbin.py):
//   [UTF-8 JSON header]['\0'][binary section]
// Newer headers have a "bins" object of named images, each with an offset (relative to the
// binary section), "len", and CRC32 "crc". Legacy headers have no "bins"; the whole binary
// section is a single encrypted ESP32 image.
//

const zlib = require('zlib');

const MAX_HEADER_BYTES = 64 * 1024;

/**
 * @typedef {object} Rsbin_Image
 * @property {'rcu' | 'esp'} target
 * @property {Uint8Array} data
 * @property {number | null} crc CRC32 from the header, null for legacy packages
 * @property {boolean} encrypted
 */

/**
 * @typedef {object} Rsbin
 * @property {string} compat
 * @property {string | undefined} version
 * @property {Rsbin_Image[]} images in install order: RCU first, then ESP32
 */

class Rsbin_Error extends Error {
    /** @param {string} message */
    constructor(message) {
        super(message);
        this.name = 'Rsbin_Error';
    }
}

/**
 * @param {Uint8Array} file_bytes
 * @returns {Rsbin}
 */
function parse_rsbin(file_bytes) {
    const search_end = Math.min(file_bytes.length, MAX_HEADER_BYTES);
    const header_end = file_bytes.subarray(0, search_end).indexOf(0);
    if (header_end < 0) {
        throw new Rsbin_Error('Not an .rsbin file: missing header terminator');
    }

    let header;
    try {
        header = JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(file_bytes.subarray(0, header_end)));
    } catch {
        throw new Rsbin_Error('Not an .rsbin file: header is not valid JSON');
    }
    if (header === null || typeof header !== 'object' || typeof header.compat !== 'string') {
        throw new Rsbin_Error('Not an .rsbin file: header is missing "compat"');
    }

    const binary_section = file_bytes.subarray(header_end + 1);

    if (!('bins' in header)) {
        if (binary_section.length === 0) {
            throw new Rsbin_Error('Firmware package contains no firmware image');
        }
        return {
            compat: header.compat,
            version: header.version,
            images: [{ target: 'esp', data: binary_section, crc: null, encrypted: true }],
        };
    }

    if (header.bins === null || typeof header.bins !== 'object') {
        throw new Rsbin_Error('Firmware package has an invalid "bins" section');
    }

    /** @type {Rsbin_Image[]} */
    const images = [];
    for (const target of /** @type {const} */ (['rcu', 'esp'])) {
        const entry = header.bins[target];
        if (entry === undefined) {
            continue;
        }
        images.push({
            target,
            data: slice_image(binary_section, target, entry),
            crc: entry.crc,
            encrypted: false,
        });
    }
    for (const name of Object.keys(header.bins)) {
        if (name !== 'rcu' && name !== 'esp') {
            console.warn(`Ignoring unknown firmware image "${name}" in .rsbin`);
        }
    }
    if (images.length === 0) {
        throw new Rsbin_Error('Firmware package contains no firmware images');
    }

    return { compat: header.compat, version: header.version, images };
}

/**
 * @param {Uint8Array} binary_section
 * @param {string} name
 * @param {any} entry
 */
function slice_image(binary_section, name, entry) {
    const { offset, len, crc } = entry ?? {};
    if (!Number.isInteger(offset) || offset < 0 || !Number.isInteger(len) || len <= 0) {
        throw new Rsbin_Error(`Firmware image "${name}" has an invalid offset or length`);
    }
    if (offset + len > binary_section.length) {
        throw new Rsbin_Error(`Firmware image "${name}" extends past the end of the file`);
    }
    if (!Number.isInteger(crc)) {
        throw new Rsbin_Error(`Firmware image "${name}" is missing its CRC`);
    }

    const data = binary_section.subarray(offset, offset + len);
    const actual_crc = zlib.crc32(data);
    if (actual_crc !== crc) {
        throw new Rsbin_Error(
            `Firmware image "${name}" is corrupt (CRC 0x${actual_crc.toString(16)}, expected 0x${crc.toString(16)})`
        );
    }
    return data;
}

module.exports = { parse_rsbin, Rsbin_Error };
