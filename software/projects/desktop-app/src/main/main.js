// @ts-check
//
//  Created by Jay Coggin on 3/6/23.
//  Copyright © 2023 Jay Coggin. All rights reserved.
//

const { app, BrowserWindow } = require('electron');
const path = require('path');
const noble_package = require('@stoprocent/noble');
const protocol = require('./protocol');
const { BleTransport } = require('./ble/transport');
const { RpcClient } = require('./ble/rpc-client');
const { StateStore } = require('./state-store');
const { DeviceSession } = require('./device-session');
const { DeviceControl } = require('./services/device-control');
const { FirmwareUpdater } = require('./services/firmware-updater');
const { DiagnosticsCollector } = require('./services/diagnostics');
const { register_ipc_handlers, make_save_path_chooser } = require('./ipc');

const SHOW_DEV_TOOLS = process.env.RS_DEV_TOOLS === '1';
const SHUTDOWN_TIMEOUT_MS = 3000;

/** @type {BrowserWindow | null} */
let _main_window = null;
/** @type {DeviceSession | null} */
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

function create_window() {
    _main_window = new BrowserWindow({
        width: SHOW_DEV_TOOLS ? 1150 : 750,
        height: 800,
        webPreferences: {
            preload: path.join(__dirname, '..', 'preload.js'),
            contextIsolation: true,
            nodeIntegration: false,
            sandbox: true,
        },
    });
    _main_window.loadFile(path.join(__dirname, '..', 'renderer', 'index.html'));
    if (SHOW_DEV_TOOLS) {
        _main_window.webContents.openDevTools();
    }
    _main_window.on('closed', () => {
        _main_window = null;
        _session?.set_active_tab(null);
    });
}

function start_device_session() {
    // noble's typings omit 'dbus', but the runtime supports it (lib/resolve-bindings.js).
    const noble = process.platform === 'linux'
        ? noble_package.withBindings(/** @type {any} */ ('dbus'))
        : noble_package;
    const store = new StateStore();
    const transport = new BleTransport({
        noble,
        service_uuid: protocol.SERVICE_UUID,
        json_char_uuid: protocol.JSONRPC_CHAR_UUID,
        binary_char_uuid: protocol.BINARY_CHAR_UUID,
    });
    const rpc = new RpcClient(transport);
    const session = new DeviceSession({ transport, rpc, store });
    const diagnostics = new DiagnosticsCollector({
        session,
        choose_save_path: make_save_path_chooser(get_window),
    });

    store.on('change', state => send_to_window('state:changed', state));
    diagnostics.on('finished', () => send_to_window('diagnostics:finished'));

    register_ipc_handlers({
        get_window,
        store,
        session,
        device_control: new DeviceControl(session),
        firmware_updater: new FirmwareUpdater(session),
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
