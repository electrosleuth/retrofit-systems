// The only bridge between the sandboxed renderer and the main process. Channel names must
// match src/main/ipc.js; the shape is typed as `Rs1_Bridge` in src/shared/types.ts.

const { contextBridge, ipcRenderer } = require('electron');

/**
 * @param {string} channel
 * @param {(...args: any[]) => void} callback
 * @returns {() => void} unsubscribe
 */
function subscribe(channel, callback) {
    const listener = (_event, ...args) => callback(...args);
    ipcRenderer.on(channel, listener);
    return () => ipcRenderer.removeListener(channel, listener);
}

contextBridge.exposeInMainWorld('rs1', {
    get_preferences: () => ipcRenderer.invoke('preferences:get'),
    set_preferences: changes => ipcRenderer.invoke('preferences:set', changes),

    get_state: () => ipcRenderer.invoke('state:get'),
    on_state_changed: callback => subscribe('state:changed', callback),
    on_diagnostics_finished: callback => subscribe('diagnostics:finished', callback),

    set_setting: (key, value) => ipcRenderer.invoke('settings:set', key, value),
    set_host: host_index => ipcRenderer.invoke('host:set', host_index),
    install_firmware: () => ipcRenderer.invoke('firmware:install'),
    factory_reset: () => ipcRenderer.invoke('device:factory-reset'),
    collect_diagnostics: () => ipcRenderer.invoke('diagnostics:collect'),
    submit_customer_info: info => ipcRenderer.invoke('diagnostics:submit-customer-info', info),
    cancel_diagnostics: () => ipcRenderer.invoke('diagnostics:cancel'),
});
