// @ts-check

const fs = require('fs');
const path = require('path');
const { DatabaseSync } = require('node:sqlite');

function iso_week_and_year(date = new Date()) {
    const target = new Date(Date.UTC(date.getFullYear(), date.getMonth(), date.getDate()));
    const day = target.getUTCDay() || 7;
    target.setUTCDate(target.getUTCDate() + 4 - day);
    const year_start = new Date(Date.UTC(target.getUTCFullYear(), 0, 1));
    return {
        week: Math.ceil((((target.getTime() - year_start.getTime()) / 86400000) + 1) / 7),
        year: target.getUTCFullYear() % 100,
    };
}

class Factory_Database {
    /** @param {string} database_path */
    constructor(database_path) {
        this._path = path.resolve(database_path);
        fs.mkdirSync(path.dirname(this._path), { recursive: true });
        this._db = new DatabaseSync(this._path);
        this._db.exec('PRAGMA foreign_keys = ON');
        this._db.exec(`
            CREATE TABLE IF NOT EXISTS product_defaults (
                product_id INTEGER PRIMARY KEY,
                hw_variant TEXT NOT NULL CHECK(length(hw_variant) = 1),
                hw_revision TEXT NOT NULL CHECK(length(hw_revision) = 1),
                cm_id TEXT NOT NULL CHECK(length(cm_id) = 1),
                week INTEGER NOT NULL CHECK(week BETWEEN 1 AND 53),
                year INTEGER NOT NULL CHECK(year BETWEEN 0 AND 99),
                last_sequence INTEGER NOT NULL CHECK(last_sequence BETWEEN 0 AND 9999),
                updated_at TEXT NOT NULL
            );
            CREATE TABLE IF NOT EXISTS finalized_units (
                serial TEXT PRIMARY KEY,
                product_id INTEGER NOT NULL,
                hw_variant TEXT NOT NULL,
                hw_revision TEXT NOT NULL,
                cm_id TEXT NOT NULL,
                week INTEGER NOT NULL,
                year INTEGER NOT NULL,
                sequence INTEGER NOT NULL,
                firmware_release TEXT NOT NULL,
                finalized_at TEXT NOT NULL
            );
            CREATE INDEX IF NOT EXISTS finalized_units_product_id
                ON finalized_units(product_id);
            CREATE TABLE IF NOT EXISTS app_preferences (
                key TEXT PRIMARY KEY,
                value TEXT NOT NULL
            );
        `);
    }

    database_path() {
        return this._path;
    }

    /** @param {string} key */
    get_preference(key) {
        const row = this._db.prepare('SELECT value FROM app_preferences WHERE key = ?').get(key);
        return row ? String(row.value) : null;
    }

    /** @param {string} key @param {string} value */
    set_preference(key, value) {
        this._db.prepare(`
            INSERT INTO app_preferences(key, value) VALUES(?, ?)
            ON CONFLICT(key) DO UPDATE SET value = excluded.value
        `).run(key, value);
    }

    /** @param {import('../../shared/types').Product_Definition} product */
    serial_defaults(product) {
        const current = iso_week_and_year();
        const row = this._db.prepare(`
            SELECT hw_variant, hw_revision, cm_id, week, year, last_sequence
            FROM product_defaults
            WHERE product_id = ?
        `).get(product.product_id);
        const last_sequence = Number(row?.last_sequence ?? product.initial_defaults.sequence - 1);
        return {
            hw_variant: String(row?.hw_variant ?? product.initial_defaults.hw_variant),
            hw_revision: String(row?.hw_revision ?? product.initial_defaults.hw_revision),
            cm_id: String(row?.cm_id ?? product.initial_defaults.cm_id),
            week: String(row?.week ?? current.week).padStart(2, '0'),
            year: String(row?.year ?? current.year).padStart(2, '0'),
            sequence: String(Math.min(last_sequence + 1, 9999)).padStart(4, '0'),
        };
    }

    /** @param {string} serial */
    serial_exists(serial) {
        return Boolean(this._db.prepare('SELECT 1 FROM finalized_units WHERE serial = ?').get(serial));
    }

    close() {
        this._db.close();
    }
}

module.exports = { Factory_Database, iso_week_and_year };
