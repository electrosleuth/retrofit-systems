// @ts-check

const fs = require('fs');
const path = require('path');
const THEMES = require('../shared/themes.json');

/** @typedef {import('../shared/types').Preferences} Preferences */

const THEME_IDS = new Set(THEMES.map((/** @type {{id: string}} */ t) => t.id));

/** @returns {Preferences} */
function default_preferences() {
    return { theme: THEMES[0].id };
}

/**
 * Keep only known keys with valid values; anything else falls back to the default.
 * @param {any} raw
 * @returns {Preferences}
 */
function sanitize(raw) {
    const defaults = default_preferences();
    return {
        theme: typeof raw?.theme === 'string' && THEME_IDS.has(raw.theme) ? raw.theme : defaults.theme,
    };
}

/**
 * App preferences (not device settings), persisted as JSON. Loaded once at startup; writes
 * are atomic and serialized.
 */
class Preferences_Store {
    /** @param {string} file_path */
    constructor(file_path) {
        this._file_path = file_path;
        this._values = default_preferences();
        /** @type {Promise<void>} */
        this._write_queue = Promise.resolve();
    }

    /** Read the file if it exists; a missing or corrupt file leaves the defaults. */
    load() {
        try {
            this._values = sanitize(JSON.parse(fs.readFileSync(this._file_path, 'utf8')));
        } catch (error) {
            if (/** @type {NodeJS.ErrnoException} */ (error).code !== 'ENOENT') {
                console.error(`Ignoring unreadable preferences at ${this._file_path}:`, error);
            }
            this._values = default_preferences();
        }
        return this.values;
    }

    /** @returns {Preferences} */
    get values() {
        return { ...this._values };
    }

    /**
     * @param {Partial<Preferences>} changes
     * @returns {Promise<Preferences>}
     */
    async update(changes) {
        if (changes.theme !== undefined && !THEME_IDS.has(changes.theme)) {
            throw new Error(`Unknown theme "${changes.theme}"`);
        }
        this._values = sanitize({ ...this._values, ...changes });
        const snapshot = JSON.stringify(this._values, null, 2);
        this._write_queue = this._write_queue
            .catch(() => {})
            .then(() => write_atomically(this._file_path, snapshot));
        await this._write_queue;
        return this.values;
    }
}

/**
 * @param {string} file_path
 * @param {string} contents
 */
async function write_atomically(file_path, contents) {
    await fs.promises.mkdir(path.dirname(file_path), { recursive: true });
    const temp_path = `${file_path}.tmp`;
    await fs.promises.writeFile(temp_path, contents, 'utf8');
    await fs.promises.rename(temp_path, file_path);
}

module.exports = { Preferences_Store, default_preferences };
