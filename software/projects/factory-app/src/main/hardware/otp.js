// @ts-check

const { execFile } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');

const BLOCK_3_LENGTH = 32;

/**
 * @typedef {{ command: string, prefix_args: string[], cwd?: string }} Tool_Command
 * @typedef {{ code: number, stdout: string, stderr: string }} Command_Result
 */

/** @param {string} command */
function executable_exists(command) {
    if (command.includes(path.sep)) {
        try {
            fs.accessSync(command, fs.constants.X_OK);
            return true;
        } catch {
            return false;
        }
    }

    const extensions = process.platform === 'win32'
        ? (process.env.PATHEXT ?? '.EXE;.CMD;.BAT').split(';')
        : [''];
    for (const directory of (process.env.PATH ?? '').split(path.delimiter)) {
        for (const extension of extensions) {
            try {
                fs.accessSync(path.join(directory, `${command}${extension}`), fs.constants.X_OK);
                return true;
            } catch {
                // Continue searching.
            }
        }
    }
    return false;
}

/**
 * @param {string} start
 * @returns {string | null}
 */
function find_repository_venv_tool(start) {
    const names = process.platform === 'win32'
        ? [['.venv', 'Scripts', 'espefuse.exe'], ['.venv', 'Scripts', 'espefuse.py']]
        : [['.venv', 'bin', 'espefuse'], ['.venv', 'bin', 'espefuse.py']];
    let directory = path.resolve(start);
    while (true) {
        for (const parts of names) {
            const candidate = path.join(directory, ...parts);
            if (executable_exists(candidate)) {
                return candidate;
            }
        }
        const parent = path.dirname(directory);
        if (parent === directory) {
            return null;
        }
        directory = parent;
    }
}

/**
 * @returns {Tool_Command | null}
 */
function resolve_espefuse() {
    const configured_path = process.env.RS_ESPEFUSE_PATH;
    if (configured_path) {
        if (!fs.existsSync(configured_path)) {
            throw new Error(`RS_ESPEFUSE_PATH does not exist: ${configured_path}`);
        }
        return path.extname(configured_path).toLowerCase() === '.py'
            ? {
                command: process.env.RS_PYTHON_PATH || (process.platform === 'win32' ? 'python.exe' : 'python3'),
                prefix_args: [configured_path],
                cwd: path.dirname(configured_path),
            }
            : { command: configured_path, prefix_args: [] };
    }

    const executable_name = process.platform === 'win32' ? 'espefuse.exe' : 'espefuse';
    const resources_path = /** @type {NodeJS.Process & { resourcesPath?: string }} */ (process).resourcesPath;
    if (resources_path) {
        const bundled = path.join(resources_path, 'tools', executable_name);
        if (executable_exists(bundled)) {
            return { command: bundled, prefix_args: [] };
        }
    }

    for (const command of ['espefuse.py', 'espefuse']) {
        if (executable_exists(command)) {
            return { command, prefix_args: [] };
        }
    }

    const idf_environment = process.env.IDF_PYTHON_ENV_PATH;
    if (idf_environment) {
        const candidate = process.platform === 'win32'
            ? path.join(idf_environment, 'Scripts', 'espefuse.exe')
            : path.join(idf_environment, 'bin', 'espefuse');
        if (executable_exists(candidate)) {
            return { command: candidate, prefix_args: [] };
        }
    }

    const repository_tool = find_repository_venv_tool(__dirname);
    if (repository_tool) {
        return { command: repository_tool, prefix_args: [] };
    }
    return null;
}

/**
 * @param {string} command
 * @param {string[]} args
 * @param {string | undefined} cwd
 * @returns {Promise<Command_Result>}
 */
function execute(command, args, cwd) {
    return new Promise((resolve, reject) => {
        execFile(command, args, {
            cwd,
            encoding: 'utf8',
            timeout: 30_000,
            maxBuffer: 2 * 1024 * 1024,
            windowsHide: true,
        }, (error, stdout, stderr) => {
            if (error) {
                reject(Object.assign(new Error(error.message), { code: Number(error.code) || 1, stdout, stderr }));
                return;
            }
            resolve({ code: 0, stdout, stderr });
        });
    });
}

/** @param {string} text */
function hex_text_to_bytes(text) {
    const compact = text
        .trim()
        .replace(/0x/gi, '')
        .replace(/[^0-9a-f]/gi, '');
    if (compact.length % 2 !== 0) {
        return null;
    }
    const bytes = [];
    for (let index = 0; index < compact.length; index += 2) {
        bytes.push(Number.parseInt(compact.slice(index, index + 2), 16));
    }
    return bytes;
}

/** @param {unknown} value */
function coerce_bytes(value) {
    if (Array.isArray(value)) {
        if (value.every(item => Number.isInteger(item) && item >= 0 && item <= 0xff)) {
            return value;
        }
        if (value.every(item => Number.isInteger(item) && item >= 0 && item <= 0xffffffff)) {
            return value.flatMap(word => [word & 0xff, (word >>> 8) & 0xff, (word >>> 16) & 0xff, (word >>> 24) & 0xff]);
        }
        return null;
    }
    if (typeof value === 'string') {
        return hex_text_to_bytes(value);
    }
    if (value && typeof value === 'object') {
        for (const key of ['value', 'raw_value', 'data', 'hex']) {
            const bytes = coerce_bytes(/** @type {Record<string, unknown>} */ (value)[key]);
            if (bytes) {
                return bytes;
            }
        }
    }
    return null;
}

/** @param {unknown} value */
function find_block_3(value) {
    if (!value || typeof value !== 'object') {
        return null;
    }
    if (Array.isArray(value)) {
        for (const item of value) {
            const bytes = find_block_3(item);
            if (bytes) {
                return bytes;
            }
        }
        return null;
    }
    const record = /** @type {Record<string, unknown>} */ (value);
    for (const [key, child] of Object.entries(record)) {
        if (key.toLowerCase().replace(/[_\-\s]/g, '') === 'block3') {
            const bytes = coerce_bytes(child);
            if (bytes) {
                return bytes;
            }
        }
        const bytes = find_block_3(child);
        if (bytes) {
            return bytes;
        }
    }
    return null;
}

/** @param {string} text */
function parse_block_3_json(text) {
    const json_start = text.indexOf('{');
    const json_end = text.lastIndexOf('}');
    if (json_start < 0 || json_end < json_start) {
        throw new Error('espefuse JSON output did not contain a JSON object');
    }
    const parsed = JSON.parse(text.slice(json_start, json_end + 1));
    const bytes = find_block_3(parsed);
    if (!bytes) {
        throw new Error('espefuse JSON output did not contain BLOCK3 data');
    }
    return bytes;
}

/** @param {string} text */
function parse_block_3_text(text) {
    const block_index = text.search(/\bBLOCK3\b/i);
    if (block_index < 0) {
        throw new Error('espefuse summary did not contain BLOCK3 data');
    }
    const snippet = text.slice(block_index, block_index + 1600);
    const patterns = [
        /\bValue\b\s*[:=]\s*((?:0x)?[0-9a-f]{2}(?:(?:[\s,:-]+|(?=[0-9a-f]))[0-9a-f]{2}){31})/i,
        /\bBLOCK3\b[^\n]*(0x[0-9a-f]{16,})/i,
        /(?:[0-9a-f]{2}[\s,:-]+){31}[0-9a-f]{2}/i,
    ];
    for (const pattern of patterns) {
        const match = snippet.match(pattern);
        if (!match) {
            continue;
        }
        const bytes = hex_text_to_bytes(match[match.length - 1]);
        if (bytes) {
            return bytes;
        }
    }
    throw new Error('Could not extract BLOCK3 bytes from espefuse summary');
}

/**
 * The byte layout is intentionally decoded exactly like BARB's Platform::getSerialNumber()
 * and Platform::getProductId(). Bytes 3 and 4 are hardware variant and revision.
 * @param {number[]} bytes
 */
function decode_block_3(bytes) {
    if (bytes.length < BLOCK_3_LENGTH) {
        throw new Error(`BLOCK3 is ${bytes.length} bytes; expected at least ${BLOCK_3_LENGTH}`);
    }
    const block = bytes.slice(0, BLOCK_3_LENGTH);
    if (block.every(byte => byte === 0)) {
        return { state: /** @type {const} */ ('virgin'), product_id: null, serial: null };
    }

    const letter_bytes = [0, 3, 4, 5].map(index => block[index]);
    if (letter_bytes.some(byte => byte < 0x41 || byte > 0x5a)) {
        throw new Error('BLOCK3 serial fields are not valid product characters');
    }

    const model_number = (block[1] << 8) | block[2];
    const week = block[6];
    const year = block[7];
    const sequence = (block[8] << 8) | block[9];
    if (model_number > 999 || week > 53 || year > 99 || sequence > 9999) {
        throw new Error('BLOCK3 serial fields contain out-of-range values');
    }

    const product_id = (block[10] | (block[11] << 8) | (block[12] << 16) | (block[13] << 24)) >>> 0;
    if (product_id === 0) {
        throw new Error('BLOCK3 contains a serial but no product ID');
    }

    return {
        state: /** @type {const} */ ('ready'),
        product_id,
        serial: `${String.fromCharCode(block[0])}${String(model_number).padStart(3, '0')}`
            + `${String.fromCharCode(block[3])}${String.fromCharCode(block[4])}${String.fromCharCode(block[5])}`
            + `${String(week).padStart(2, '0')}${String(year).padStart(2, '0')}${String(sequence).padStart(4, '0')}`,
    };
}

/**
 * Canonical on-device layout: model class/number, variant, revision, CM,
 * week, year, sequence, little-endian product ID.
 * @param {string} serial
 * @param {number} product_id
 */
function encode_block_3(serial, product_id) {
    if (!/^[A-Z][0-9]{3}[A-Z]{3}[0-9]{8}$/.test(serial)) {
        throw new Error(`Invalid serial layout: ${serial}`);
    }
    if (!Number.isInteger(product_id) || product_id < 1 || product_id > 0xffffffff) {
        throw new Error('Product ID must be an unsigned 32-bit integer greater than zero');
    }
    const model_number = Number(serial.slice(1, 4));
    const sequence = Number(serial.slice(11, 15));
    const week = Number(serial.slice(7, 9));
    const year = Number(serial.slice(9, 11));
    const bytes = new Array(BLOCK_3_LENGTH).fill(0);
    bytes[0] = serial.charCodeAt(0);
    bytes[1] = model_number >>> 8;
    bytes[2] = model_number & 0xff;
    bytes[3] = serial.charCodeAt(4);
    bytes[4] = serial.charCodeAt(5);
    bytes[5] = serial.charCodeAt(6);
    bytes[6] = week;
    bytes[7] = year;
    bytes[8] = sequence >>> 8;
    bytes[9] = sequence & 0xff;
    bytes[10] = product_id & 0xff;
    bytes[11] = (product_id >>> 8) & 0xff;
    bytes[12] = (product_id >>> 16) & 0xff;
    bytes[13] = (product_id >>> 24) & 0xff;
    return bytes;
}

/**
 * @param {string} port
 * @param {string} serial
 * @param {number} product_id
 * @param {{
 *   command?: Tool_Command | null,
 *   run?: (command: string, args: string[], cwd?: string) => Promise<Command_Result>,
 * }} [options]
 */
async function write_barb_otp(port, serial, product_id, options = {}) {
    const tool = options.command === undefined ? resolve_espefuse() : options.command;
    if (!tool) {
        throw new Error('espefuse is not available for BARB OTP writing');
    }
    const run = options.run ?? execute;
    const temp_directory = fs.mkdtempSync(path.join(os.tmpdir(), 'rs1-barb-otp-'));
    const data_path = path.join(temp_directory, 'block3.bin');
    fs.writeFileSync(data_path, Buffer.from(encode_block_3(serial, product_id)), { mode: 0o600 });
    try {
        const result = await run(tool.command, [
            ...tool.prefix_args,
            '--chip',
            'esp32',
            '--port',
            port,
            '--do-not-confirm',
            'burn_block_data',
            '--offset',
            '0',
            'BLOCK3',
            data_path,
        ], tool.cwd);
        return {
            serial,
            product_id,
            output: `${result.stdout}${result.stderr}`,
        };
    } catch (error) {
        /** @type {any} */
        const failure = error;
        const detail = String(failure.stderr ?? failure.stdout ?? failure.message ?? '').trim();
        throw new Error(`BARB OTP write failed: ${detail.split('\n').slice(-6).join(' ')}`, { cause: error });
    } finally {
        fs.rmSync(temp_directory, { recursive: true, force: true });
    }
}

/**
 * @param {string} port
 * @param {{
 *   command?: Tool_Command | null,
 *   run?: (command: string, args: string[], cwd?: string) => Promise<Command_Result>,
 * }} [options]
 */
async function read_barb_otp(port, options = {}) {
    const tool = options.command === undefined ? resolve_espefuse() : options.command;
    if (!tool) {
        throw new Error(
            'espefuse is not available. Install the pinned factory tools with "npm run tools:install" '
            + 'from an activated project environment, or set RS_ESPEFUSE_PATH.',
        );
    }
    const run = options.run ?? execute;
    const common = [...tool.prefix_args, '--chip', 'esp32', '--port', port];

    let bytes;
    try {
        const result = await run(
            tool.command,
            [...common, 'summary', '--format', 'json', 'BLOCK3'],
            tool.cwd,
        );
        bytes = parse_block_3_json(result.stdout);
    } catch (json_error) {
        try {
            const result = await run(
                tool.command,
                [...tool.prefix_args, '--chip', 'esp32', '--port', port, 'summary', 'BLOCK3'],
                tool.cwd,
            );
            bytes = parse_block_3_text(result.stdout);
        } catch (text_error) {
            /** @type {any} */
            const failure = text_error;
            const detail = String(failure.stderr ?? failure.message ?? '').trim();
            if (!detail) {
                throw json_error;
            }
            throw new Error(
                `espefuse could not read BLOCK3: ${detail.split('\\n').slice(-4).join(' ')}`,
                { cause: text_error },
            );
        }
    }

    return decode_block_3(bytes);
}

module.exports = {
    coerce_bytes,
    decode_block_3,
    encode_block_3,
    executable_exists,
    find_repository_venv_tool,
    find_block_3,
    hex_text_to_bytes,
    parse_block_3_json,
    parse_block_3_text,
    read_barb_otp,
    resolve_espefuse,
    write_barb_otp,
};
