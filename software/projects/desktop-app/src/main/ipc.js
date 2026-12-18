// @ts-check
//
// Renderer -> main API. Channel names are mirrored in src/preload.js (sandboxed preloads
// cannot require local modules).
//

const { ipcMain, dialog, app } = require('electron');
const path = require('path');
const { Disconnected_Error } = require('./errors');

/**
 * @param {object} deps
 * @param {() => Electron.BrowserWindow | null} deps.get_window
 * @param {(url: string) => boolean} deps.is_trusted_url whether a sender frame URL is our renderer
 * @param {import('./state-store').State_Store} deps.store
 * @param {import('./device-session').Device_Session} deps.session
 * @param {import('./services/device-control').Device_Control} deps.device_control
 * @param {import('./services/firmware-updater').Firmware_Updater} deps.firmware_updater
 * @param {import('./services/diagnostics').Diagnostics_Collector} deps.diagnostics
 * @param {import('./preferences').Preferences_Store} deps.preferences
 */
function register_ipc_handlers({ get_window, is_trusted_url, store, session, device_control, firmware_updater, diagnostics, preferences }) {
    /**
     * Register a handler that only accepts calls from our own page. Errors reject the
     * renderer's promise; the renderer decides how to present them.
     * @param {string} channel
     * @param {(...args: any[]) => any} handler
     */
    function handle(channel, handler) {
        ipcMain.handle(channel, async (event, ...args) => {
            if (!event.senderFrame || !is_trusted_url(event.senderFrame.url)) {
                throw new Error(`Rejected ${channel} from unexpected sender`);
            }
            try {
                return await handler(...args);
            } catch (error) {
                if (error instanceof Disconnected_Error) {
                    console.log(`${channel} interrupted: ${error.message}`);
                } else {
                    console.error(`${channel} failed:`, error);
                }
                throw error;
            }
        });
    }

    handle('preferences:get', () => preferences.values);
    handle('preferences:set', (/** @type {any} */ changes) => {
        if (changes === null || typeof changes !== 'object') {
            throw new Error('Invalid preferences');
        }
        return preferences.update(changes);
    });

    handle('state:get', () => store.snapshot());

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
    });

    handle('device:factory-reset', () => device_control.factory_reset());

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
    });

    handle('diagnostics:collect', () => diagnostics.collect());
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
