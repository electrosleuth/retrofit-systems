// @ts-check

const { ipcMain } = require('electron');

/**
 * @param {{
 *   is_trusted_url: (url: string) => boolean,
 *   hardware: import('./services/hardware-service').Hardware_Service,
 * }} deps
 */
function register_ipc_handlers({ is_trusted_url, hardware }) {
    /**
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
                console.error(`${channel} failed:`, error);
                throw error;
            }
        });
    }

    handle('hardware:get-state', () => hardware.snapshot());
    handle('hardware:refresh', () => hardware.refresh(true));
    handle('hardware:read-barb-otp', () => hardware.read_barb_otp());
}

module.exports = { register_ipc_handlers };
