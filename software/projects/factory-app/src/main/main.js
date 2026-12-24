// @ts-check

const { app, BrowserWindow } = require('electron');
const path = require('path');
const { SerialPort } = require('serialport');
const { register_ipc_handlers } = require('./ipc');
const { Hardware_Service } = require('./services/hardware-service');
const { Factory_Database } = require('./services/factory-database');
const { Preparation_Service } = require('./services/preparation-service');
const { Finalization_Service } = require('./services/finalization-service');

const RENDERER_DEV_URL = process.env.RS_RENDERER_DEV_URL || null;
const RENDERER_INDEX = path.join(__dirname, '..', '..', 'build', 'renderer', 'index.html');

/** @type {BrowserWindow | null} */
let main_window = null;
/** @type {Factory_Database | null} */
let factory_database = null;

function get_window() {
    return main_window && !main_window.isDestroyed() ? main_window : null;
}

/** @param {string} channel @param {...any} args */
function send_to_window(channel, ...args) {
    if (main_window && !main_window.isDestroyed()) {
        main_window.webContents.send(channel, ...args);
    }
}

/** @param {string} url */
function is_trusted_url(url) {
    if (RENDERER_DEV_URL) {
        return url.startsWith(new URL(RENDERER_DEV_URL).origin);
    }
    return url.startsWith('file://');
}

function create_window() {
    main_window = new BrowserWindow({
        width: 1280,
        height: 800,
        minWidth: 1050,
        minHeight: 700,
        show: false,
        backgroundColor: '#090b0c',
        webPreferences: {
            preload: path.join(__dirname, '..', 'preload.js'),
            contextIsolation: true,
            nodeIntegration: false,
            sandbox: true,
        },
    });
    main_window.once('ready-to-show', () => main_window?.show());
    if (RENDERER_DEV_URL) {
        main_window.loadURL(RENDERER_DEV_URL);
    } else {
        main_window.loadFile(RENDERER_INDEX);
    }
    main_window.webContents.on('will-navigate', event => event.preventDefault());
    main_window.webContents.setWindowOpenHandler(() => ({ action: 'deny' }));
    main_window.on('closed', () => {
        main_window = null;
    });
}

if (!app.requestSingleInstanceLock()) {
    app.quit();
} else {
    const hardware = new Hardware_Service({ list_ports: () => SerialPort.list() });
    hardware.on('change', state => send_to_window('hardware:state-changed', state));

    app.on('second-instance', () => {
        if (main_window) {
            if (main_window.isMinimized()) {
                main_window.restore();
            }
            main_window.focus();
        }
    });

    app.whenReady().then(() => {
        factory_database = new Factory_Database(path.join(app.getPath('userData'), 'factory.sqlite'));
        const preparation = new Preparation_Service(factory_database);
        const finalization = new Finalization_Service({ hardware, preparation });
        finalization.on('output', chunk => send_to_window('finalization:output', chunk));
        register_ipc_handlers({ is_trusted_url, hardware, preparation, finalization, get_window });
        hardware.start();
        create_window();
        app.on('activate', () => {
            if (BrowserWindow.getAllWindows().length === 0) {
                create_window();
            }
        });
    });

    app.on('before-quit', () => {
        hardware.stop();
        factory_database?.close();
        factory_database = null;
    });
    app.on('window-all-closed', () => {
        if (process.platform !== 'darwin') {
            app.quit();
        }
    });
}
