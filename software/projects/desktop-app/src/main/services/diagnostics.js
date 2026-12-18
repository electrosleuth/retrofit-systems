// @ts-check

const { EventEmitter } = require('events');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { ZipArchive } = require('archiver');
const { METHOD } = require('../protocol');
const { CancelledError, UserError } = require('../errors');
const { compact_timestamp, readable_timestamp } = require('../time-format');

const PCT_AFTER_SUMMARY = 5;
const PCT_AFTER_STATUS = 20;
const PCT_AFTER_LOGS = 40;
const PCT_DONE = 100;
// Share of each crash's progress taken by crash-info; the core dump takes the rest.
const CRASH_INFO_PROGRESS_SHARE = 0.2;
const COMPLETE_DISPLAY_MS = 1500;

/**
 * @typedef {object} CustomerInfo
 * @property {string} name
 * @property {string} email
 * @property {string} notes
 */

/**
 * Collects status, logs, crash info, and core dumps into a ZIP the user saves.
 *
 * Events:
 *   'finished' collection ended (saved, cancelled, or failed)
 */
class DiagnosticsCollector extends EventEmitter {
    /**
     * @param {object} deps
     * @param {import('../device-session').DeviceSession} deps.session
     * @param {(default_path: string) => Promise<string | null>} deps.choose_save_path
     *        returns the chosen path, or null if the user cancelled
     */
    constructor({ session, choose_save_path }) {
        super();
        this._session = session;
        this._choose_save_path = choose_save_path;
        this._running = false;
        this._cancelled = false;
        /** @type {((info: CustomerInfo | null) => void) | null} */
        this._customer_info_resolve = null;
    }

    async collect() {
        const session = this._session;
        session.require_ready();

        await session.run_exclusive('diagnostics collection', async () => {
            this._running = true;
            this._cancelled = false;
            const work_dir = await fs.promises.mkdtemp(path.join(os.tmpdir(), 'rsdiag-'));
            try {
                await this._collect_into(work_dir);
            } catch (error) {
                if (!(error instanceof CancelledError)) {
                    throw error;
                }
                console.log('Diagnostics collection cancelled');
            } finally {
                this._running = false;
                this._customer_info_resolve = null;
                await fs.promises.rm(work_dir, { recursive: true, force: true });
                this._session.store.update({ diag_state: 'idle', diag_state_desc: '', diag_pct_complete: 0 });
                this.emit('finished');
            }
        });
    }

    cancel() {
        if (!this._running) {
            return;
        }
        this._cancelled = true;
        this._session.core_dump.abort(new CancelledError());
        this._customer_info_resolve?.(null);
    }

    /** @param {any} info */
    submit_customer_info(info) {
        if (!this._customer_info_resolve) {
            throw new UserError('Diagnostics are not waiting for customer information.');
        }
        const as_string = (/** @type {any} */ v) => (typeof v === 'string' ? v : '');
        this._customer_info_resolve({
            name: as_string(info?.name),
            email: as_string(info?.email),
            notes: as_string(info?.notes),
        });
    }

    _throw_if_cancelled() {
        if (this._cancelled) {
            throw new CancelledError();
        }
    }

    /** @param {Partial<import('../state-store').AppState>} changes */
    _update(changes) {
        this._session.store.update(changes);
    }

    /** @param {string} work_dir */
    async _collect_into(work_dir) {
        const { rpc, store } = this._session;

        this._update({ diag_state: 'summary', diag_pct_complete: 0 });
        const summary = await rpc.call(METHOD.DIAG_SUMMARY);
        this._throw_if_cancelled();
        const crash_ids = Array.isArray(summary?.ids) ? summary.ids : [];

        const report_name = `rsdiag-${store.state.device_info.serial}-${compact_timestamp()}`;
        const report_dir = path.join(work_dir, report_name);
        await fs.promises.mkdir(report_dir);

        this._update({
            diag_state: 'collecting',
            diag_pct_complete: PCT_AFTER_SUMMARY,
            diag_state_desc: 'Collecting current status...',
        });
        await this._save_rpc_result(report_dir, 'status.json', METHOD.DIAG_GET_STATUS,
            result => JSON.stringify(result.status, null, 2));
        this._throw_if_cancelled();

        this._update({ diag_pct_complete: PCT_AFTER_STATUS, diag_state_desc: 'Collecting current logs...' });
        await this._save_rpc_result(report_dir, 'log.txt', METHOD.DIAG_GET_LOG, result => result.log);
        this._throw_if_cancelled();
        this._update({ diag_pct_complete: PCT_AFTER_LOGS });

        const per_crash_pct = crash_ids.length > 0 ? (PCT_DONE - PCT_AFTER_LOGS) / crash_ids.length : 0;
        for (let i = 0; i < crash_ids.length; i++) {
            const crash_start_pct = PCT_AFTER_LOGS + i * per_crash_pct;
            this._update({
                diag_pct_complete: crash_start_pct,
                diag_state_desc: `Collecting crash ${i + 1} of ${crash_ids.length}`,
            });
            await this._collect_crash(report_dir, crash_ids[i], crash_start_pct, per_crash_pct);
        }
        this._update({ diag_pct_complete: PCT_DONE });

        this._update({ diag_state: 'customerInfo' });
        const customer_info = await new Promise(resolve => {
            this._customer_info_resolve = resolve;
        });
        this._customer_info_resolve = null;
        this._throw_if_cancelled();
        if (!customer_info) {
            throw new CancelledError();
        }
        await fs.promises.writeFile(
            path.join(report_dir, 'info.json'),
            JSON.stringify({ ...customer_info, date: readable_timestamp() }),
            'utf8'
        );

        this._update({ diag_state: 'compressing' });
        const zip_path = path.join(work_dir, `${report_name}.zip`);
        await zip_directory(report_dir, zip_path);
        console.log(`Wrote ${zip_path} (${(await fs.promises.stat(zip_path)).size} bytes)`);

        this._update({ diag_state: 'saving' });
        const chosen_path = await this._choose_save_path(`${report_name}.zip`);
        if (!chosen_path) {
            console.log('Diagnostics save cancelled');
            return;
        }
        const destination = chosen_path.toLowerCase().endsWith('.zip') ? chosen_path : `${chosen_path}.zip`;
        await fs.promises.copyFile(zip_path, destination);
        console.log(`Saved diagnostics to ${destination}`);

        this._update({ diag_state: 'complete' });
        await new Promise(resolve => setTimeout(resolve, COMPLETE_DISPLAY_MS));
    }

    /**
     * Save one RPC result to a file, or `<file>.err.txt` with the error message on failure.
     * @param {string} dir
     * @param {string} file_name
     * @param {string} method
     * @param {(result: any) => string} format
     * @param {object} [params]
     */
    async _save_rpc_result(dir, file_name, method, format, params) {
        try {
            const result = await this._session.rpc.call(method, params);
            await fs.promises.writeFile(path.join(dir, file_name), format(result), 'utf8');
        } catch (error) {
            const message = /** @type {Error} */ (error).message;
            console.error(`${method} failed: ${message}`);
            await fs.promises.writeFile(path.join(dir, `${file_name}.err.txt`), message, 'utf8');
        }
    }

    /**
     * @param {string} report_dir
     * @param {number} crash_id
     * @param {number} start_pct
     * @param {number} pct_span
     */
    async _collect_crash(report_dir, crash_id, start_pct, pct_span) {
        const { rpc, core_dump } = this._session;
        const crash_dir = path.join(report_dir, `crash-${crash_id}`);
        await fs.promises.mkdir(crash_dir);

        await this._save_rpc_result(crash_dir, 'crash-info.json', METHOD.DIAG_GET_CRASH_DATA,
            result => JSON.stringify(result.info), { id: crash_id });
        this._throw_if_cancelled();

        const core_start_pct = start_pct + CRASH_INFO_PROGRESS_SHARE * pct_span;
        const core_pct_span = (1 - CRASH_INFO_PROGRESS_SHARE) * pct_span;
        this._update({ diag_pct_complete: core_start_pct });

        const dump_promise = core_dump.begin((received, expected) => {
            if (expected) {
                this._update({ diag_pct_complete: core_start_pct + core_pct_span * received / expected });
            }
        });
        try {
            const { size } = await rpc.call(METHOD.DIAG_GET_CRASH_CORE, { id: crash_id });
            console.log(`Receiving core dump ${crash_id} of size ${size}`);
            core_dump.set_expected_size(size);
            const dump = await dump_promise;
            await fs.promises.writeFile(path.join(crash_dir, 'dump.core'), dump);
            console.log(`Finished receiving crash ${crash_id}`);
        } catch (error) {
            core_dump.abort(/** @type {Error} */ (error));
            dump_promise.catch(() => {});
            if (error instanceof CancelledError) {
                throw error;
            }
            const message = /** @type {Error} */ (error).message;
            console.error(`Core dump ${crash_id} failed: ${message}`);
            await fs.promises.writeFile(path.join(crash_dir, 'dump.core.err.txt'), message, 'utf8');
        }
        this._throw_if_cancelled();
    }
}

/**
 * @param {string} source_dir
 * @param {string} zip_path
 * @returns {Promise<void>}
 */
function zip_directory(source_dir, zip_path) {
    return new Promise((resolve, reject) => {
        const output = fs.createWriteStream(zip_path);
        const archive = new ZipArchive();
        output.on('close', resolve);
        output.on('error', reject);
        archive.on('error', reject);
        archive.pipe(output);
        archive.directory(source_dir, false);
        archive.finalize().catch(reject);
    });
}

module.exports = { DiagnosticsCollector };
