// @ts-check
//
//  Created by Jay Coggin on 3/6/23.
//  Copyright © 2023 Jay Coggin. All rights reserved.
//

const { app, BrowserWindow, shell } = require('electron');
const path = require('path');
const noble_package = require('@stoprocent/noble');
const protocol = require('./protocol');
const { Ble_Transport } = require('./ble/transport');
const { Rpc_Client } = require('./ble/rpc-client');
const { State_Store } = require('./state-store');
const { Device_Session } = require('./device-session');
const { Device_Control } = require('./services/device-control');
const { Firmware_Updater } = require('./services/firmware-updater');
const { Diagnostics_Collector } = require('./services/diagnostics');
const { register_ipc_handlers, make_save_path_chooser } = require('./ipc');
const { Preferences_Store } = require('./preferences');

const SHOW_DEV_TOOLS = process.env.RS_DEV_TOOLS === '1';
// Set by `npm run dev` (scripts/dev.mjs) to load the renderer from the Vite dev server.
const RENDERER_DEV_URL = process.env.RS_RENDERER_DEV_URL || null;
const RENDERER_INDEX = path.join(__dirname, '..', '..', 'build', 'renderer', 'index.html');
const SHUTDOWN_TIMEOUT_MS = 3000;

/** @type {BrowserWindow | null} */
let _main_window = null;
/** @type {Device_Session | null} */
let _session = null;
let _shutdown_complete = false;

function get_window() {
    return _main_window && !_main_window.isDestroyed() ? _main_window : null;
}

/**
 * @param {string} channel
 * @param {...any} args
 */
function send_to_window(channel, ...args) {
    get_window()?.webContents.send(channel, ...args);
}

/** @param {string} url */
function is_trusted_url(url) {
    if (RENDERER_DEV_URL) {
        return url.startsWith(new URL(RENDERER_DEV_URL).origin);
    }
    return url.startsWith('file://');
}

function create_window() {
    _main_window = new BrowserWindow({
        width: 1200,
        height: 760,
        minWidth: 1000,
        minHeight: 660,
        backgroundColor: '#0f1013',
        show: false,
        webPreferences: {
            preload: path.join(__dirname, '..', 'preload.js'),
            contextIsolation: true,
            nodeIntegration: false,
            sandbox: true,
        },
    });
    _main_window.once('ready-to-show', () => _main_window?.show());
    if (RENDERER_DEV_URL) {
        _main_window.loadURL(RENDERER_DEV_URL);
    } else {
        _main_window.loadFile(RENDERER_INDEX);
    }
    if (SHOW_DEV_TOOLS) {
        _main_window.webContents.openDevTools({ mode: 'detach' });
    }
    // Keep navigation inside the app; open external links in the system browser.
    _main_window.webContents.setWindowOpenHandler(({ url }) => {
        if (url.startsWith('https://')) {
            shell.openExternal(url);
        }
        return { action: 'deny' };
    });
    _main_window.webContents.on('will-navigate', event => event.preventDefault());
    _session?.set_window_attached(true);
    _main_window.on('closed', () => {
        _main_window = null;
        _session?.set_window_attached(false);
    });
}

function start_device_session() {
    // noble's typings omit 'dbus', but the runtime supports it (lib/resolve-bindings.js).
    const noble = process.platform === 'linux'
        ? noble_package.withBindings(/** @type {any} */ ('dbus'))
        : noble_package;
    const store = new State_Store();
    const transport = new Ble_Transport({
        noble,
        service_uuid: protocol.SERVICE_UUID,
        json_char_uuid: protocol.JSONRPC_CHAR_UUID,
        binary_char_uuid: protocol.BINARY_CHAR_UUID,
    });
    const rpc = new Rpc_Client(transport);
    const session = new Device_Session({ transport, rpc, store });
    const diagnostics = new Diagnostics_Collector({
        session,
        choose_save_path: make_save_path_chooser(get_window),
    });

    store.on('change', state => send_to_window('state:changed', state));
    diagnostics.on('finished', () => send_to_window('diagnostics:finished'));

    const preferences = new Preferences_Store(path.join(app.getPath('userData'), 'preferences.json'));
    preferences.load();

    register_ipc_handlers({
        get_window,
        is_trusted_url,
        preferences,
        store,
        session,
        device_control: new Device_Control(session),
        firmware_updater: new Firmware_Updater(session),
        diagnostics,
    });

    transport.start();
    return session;
}

if (!app.requestSingleInstanceLock()) {
    // Another instance already owns the Bluetooth connection.
    app.quit();
} else {
    app.on('second-instance', () => {
        const window = get_window();
        if (window) {
            if (window.isMinimized()) {
                window.restore();
            }
            window.focus();
        }
    });

    app.whenReady().then(() => {
        _session = start_device_session();
        create_window();

        app.on('activate', () => {
            if (BrowserWindow.getAllWindows().length === 0) {
                create_window();
            }
        });
    });

    app.on('window-all-closed', () => {
        if (process.platform !== 'darwin') {
            app.quit();
        }
    });

    // Disconnect cleanly so the device starts advertising again right away.
    app.on('before-quit', event => {
        if (_shutdown_complete || !_session) {
            return;
        }
        event.preventDefault();
        const session = _session;
        _session = null;
        const timeout = new Promise(resolve => setTimeout(resolve, SHUTDOWN_TIMEOUT_MS));
        Promise.race([session.shutdown(), timeout])
            .catch(error => console.error('Error during shutdown:', error))
            .finally(() => {
                _shutdown_complete = true;
                app.quit();
            });
    });
}
