const { contextBridge, ipcRenderer } = require('electron');

function subscribe(channel, callback) {
    const listener = (_event, ...args) => callback(...args);
    ipcRenderer.on(channel, listener);
    return () => ipcRenderer.removeListener(channel, listener);
}

contextBridge.exposeInMainWorld('factory', {
    get_state: () => ipcRenderer.invoke('hardware:get-state'),
    refresh: () => ipcRenderer.invoke('hardware:refresh'),
    read_barb_otp: () => ipcRenderer.invoke('hardware:read-barb-otp'),
    on_state_changed: callback => subscribe('hardware:state-changed', callback),
});
