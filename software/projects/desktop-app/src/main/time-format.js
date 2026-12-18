// @ts-check

/** @param {number} n */
const pad2 = n => String(n).padStart(2, '0');

/**
 * Local time as YYYYMMDDHHmmss, for file names.
 * @param {Date} [date]
 */
function compact_timestamp(date = new Date()) {
    return `${date.getFullYear()}${pad2(date.getMonth() + 1)}${pad2(date.getDate())}` +
        `${pad2(date.getHours())}${pad2(date.getMinutes())}${pad2(date.getSeconds())}`;
}

/**
 * Local time as YYYY-MM-DD HH:mm:ss.
 * @param {Date} [date]
 */
function readable_timestamp(date = new Date()) {
    return `${date.getFullYear()}-${pad2(date.getMonth() + 1)}-${pad2(date.getDate())} ` +
        `${pad2(date.getHours())}:${pad2(date.getMinutes())}:${pad2(date.getSeconds())}`;
}

module.exports = { compact_timestamp, readable_timestamp };
