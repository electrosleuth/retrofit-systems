// @ts-check
//
// Renderer -> main API. Channel names are mirrored in src/preload.js (sandboxed preloads
// cannot require local modules).
//

const { ipcMain, dialog, app } = require('electron');
const path = require('path');

/**
 * @param {object} deps
 * @param {() => Electron.BrowserWindow | null} deps.get_window
 * @param {import('./state-store').StateStore} deps.store
 * @param {import('./device-session').DeviceSession} deps.session
 * @param {import('./services/device-control').DeviceControl} deps.device_control
 * @param {import('./services/firmware-updater').FirmwareUpdater} deps.firmware_updater
 * @param {import('./services/diagnostics').DiagnosticsCollector} deps.diagnostics
 */
function register_ipc_handlers({ get_window, store, session, device_control, firmware_updater, diagnostics }) {
    /**
     * Register a handler that only accepts calls from our own page. Errors reject the
     * renderer's promise; with `report`, they are also shown to the user.
     * @param {string} channel
     * @param {(...args: any[]) => any} handler
     * @param {{report?: string}} [options] dialog title for failures
     */
    function handle(channel, handler, options = {}) {
        ipcMain.handle(channel, async (event, ...args) => {
            if (!event.senderFrame || !event.senderFrame.url.startsWith('file://')) {
                throw new Error(`Rejected ${channel} from unexpected sender`);
            }
            try {
                return await handler(...args);
            } catch (error) {
                console.error(`${channel} failed:`, error);
                if (options.report) {
                    await show_error(options.report, /** @type {Error} */ (error));
                }
                throw error;
            }
        });
    }

    /**
     * @param {string} title
     * @param {Error} error
     */
    async function show_error(title, error) {
        const window = get_window();
        const options = { type: /** @type {const} */ ('error'), title, message: title, detail: error.message };
        if (window) {
            await dialog.showMessageBox(window, options);
        } else {
            await dialog.showMessageBox(options);
        }
    }

    handle('state:get', () => store.snapshot());

    handle('ui:tab-selected', (/** @type {string} */ tab_id) => session.set_active_tab(String(tab_id)));

    handle('settings:set', (/** @type {string} */ key, /** @type {boolean | number} */ value) => {
        if (typeof key !== 'string' || (typeof value !== 'boolean' && typeof value !== 'number')) {
            throw new Error('Invalid setting change');
        }
        console.log(`Setting ${key} = ${value}`);
        return device_control.set_setting(key, value);
    });

    handle('host:set', (/** @type {number} */ host_index) => {
        if (!Number.isInteger(host_index)) {
            throw new Error('Invalid host index');
        }
        return device_control.set_host(host_index);
    }, { report: 'Host change failed' });

    handle('device:factory-reset', () => device_control.factory_reset(), { report: 'Factory reset failed' });

    handle('firmware:install', async () => {
        session.require_ready();
        const window = get_window();
        const options = {
            filters: [{ name: 'RS-1 firmware', extensions: ['rsbin'] }],
            properties: /** @type {Array<'openFile'>} */ (['openFile']),
        };
        const result = window
            ? await dialog.showOpenDialog(window, options)
            : await dialog.showOpenDialog(options);
        if (result.canceled || result.filePaths.length === 0) {
            return;
        }
        await firmware_updater.install(result.filePaths[0]);
    }, { report: 'Firmware update failed' });

    handle('diagnostics:collect', () => diagnostics.collect(), { report: 'Diagnostics collection failed' });
    handle('diagnostics:submit-customer-info', (/** @type {any} */ info) => diagnostics.submit_customer_info(info));
    handle('diagnostics:cancel', () => diagnostics.cancel());
}

/**
 * @param {() => Electron.BrowserWindow | null} get_window
 * @returns {(default_name: string) => Promise<string | null>}
 */
function make_save_path_chooser(get_window) {
    return async default_name => {
        const options = {
            title: 'Save Diagnostic Report',
            defaultPath: path.join(app.getPath('documents'), default_name),
            filters: [{ name: 'ZIP files', extensions: ['zip'] }],
        };
        const window = get_window();
        const result = window
            ? await dialog.showSaveDialog(window, options)
            : await dialog.showSaveDialog(options);
        return result.canceled || !result.filePath ? null : result.filePath;
    };
}

module.exports = { register_ipc_handlers, make_save_path_chooser };
