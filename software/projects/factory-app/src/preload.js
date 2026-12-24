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
    get_preparation: () => ipcRenderer.invoke('preparation:get'),
    select_product: product_id => ipcRenderer.invoke('preparation:select-product', product_id),
    update_serial: fields => ipcRenderer.invoke('preparation:update-serial', fields),
    choose_firmware_package: () => ipcRenderer.invoke('preparation:choose-package'),
    update_steps: steps => ipcRenderer.invoke('preparation:update-steps', steps),
    write_barb_otp: () => ipcRenderer.invoke('finalization:write-barb-otp'),
    start_finalization: () => ipcRenderer.invoke('finalization:start'),
    on_finalization_output: callback => subscribe('finalization:output', callback),
    on_state_changed: callback => subscribe('hardware:state-changed', callback),
});
