// @ts-check

const { OTA_OFFSET_UNIT } = require('../protocol');

const OTA_HEADER_SIZE = 4;
const OTA_MAX_OFFSET_UNITS = 0xFFFFFF;
const INBOUND_HEADER_SIZE = 5;

/**
 * Encode an outbound OTA frame: [domain][offset / 16 as u24 LE][payload].
 * @param {number} domain
 * @param {number} offset byte offset of payload within the image; must be 16-byte aligned
 * @param {Uint8Array} payload
 * @returns {Uint8Array}
 */
function encode_ota_frame(domain, offset, payload) {
    if (offset % OTA_OFFSET_UNIT !== 0) {
        throw new Error(`OTA offset ${offset} is not ${OTA_OFFSET_UNIT}-byte aligned`);
    }
    const offset_units = offset / OTA_OFFSET_UNIT;
    if (offset_units > OTA_MAX_OFFSET_UNITS) {
        throw new Error(`OTA offset ${offset} exceeds the frame format limit`);
    }

    const frame = new Uint8Array(OTA_HEADER_SIZE + payload.length);
    frame[0] = domain;
    frame[1] = offset_units & 0xFF;
    frame[2] = (offset_units >> 8) & 0xFF;
    frame[3] = (offset_units >> 16) & 0xFF;
    frame.set(payload, OTA_HEADER_SIZE);
    return frame;
}

/**
 * Decode an inbound binary frame: [domain][byte offset as u32 LE][payload].
 * @param {Uint8Array} data
 * @returns {{domain: number, offset: number, payload: Uint8Array} | null} null if too short
 */
function decode_inbound_frame(data) {
    if (data.length < INBOUND_HEADER_SIZE) {
        return null;
    }
    const offset = (data[1] | (data[2] << 8) | (data[3] << 16) | (data[4] << 24)) >>> 0;
    return {
        domain: data[0],
        offset,
        payload: new Uint8Array(data.subarray(INBOUND_HEADER_SIZE)),
    };
}

module.exports = { encode_ota_frame, decode_inbound_frame };
