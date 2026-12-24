// @ts-check

const { dialog, ipcMain } = require('electron');

/**
 * @param {{
 *   is_trusted_url: (url: string) => boolean,
 *   hardware: import('./services/hardware-service').Hardware_Service,
 *   preparation: import('./services/preparation-service').Preparation_Service,
 *   finalization: import('./services/finalization-service').Finalization_Service,
 *   get_window: () => Electron.BrowserWindow | null,
 * }} deps
 */
function register_ipc_handlers({ is_trusted_url, hardware, preparation, finalization, get_window }) {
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
    handle('preparation:get', () => preparation.snapshot());
    handle('preparation:select-product', (/** @type {string} */ product_id) => {
        if (typeof product_id !== 'string') {
            throw new Error('Invalid product selection');
        }
        return preparation.select_product(product_id);
    });
    handle('preparation:update-serial', (/** @type {any} */ fields) => {
        if (!fields || typeof fields !== 'object') {
            throw new Error('Invalid serial fields');
        }
        return preparation.update_serial(fields);
    });
    handle('preparation:choose-package', async () => {
        const options = {
            title: 'Choose RS-1 firmware package',
            properties: /** @type {Array<'openDirectory'>} */ (['openDirectory']),
        };
        const window = get_window();
        const result = window
            ? await dialog.showOpenDialog(window, options)
            : await dialog.showOpenDialog(options);
        return result.canceled || result.filePaths.length === 0
            ? null
            : preparation.select_package(result.filePaths[0]);
    });
    handle('preparation:update-steps', (/** @type {any} */ steps) => {
        if (!steps || typeof steps !== 'object') {
            throw new Error('Invalid programming steps');
        }
        return preparation.update_steps(steps);
    });
    handle('finalization:write-barb-otp', async () => {
        const plan = finalization.create_otp_write_plan();
        const options = {
            type: /** @type {const} */ ('warning'),
            title: 'Permanently write BARB OTP',
            message: `Write ${plan.serial} with product ID ${plan.product_id}?`,
            detail: `This permanently burns BARB BLOCK3 through ${plan.port}. `
                + 'The values can only change from 0 bits to 1 bits and cannot be erased. '
                + 'Verify the serial carefully before continuing.',
            buttons: ['Cancel', 'Write BARB OTP'],
            defaultId: 0,
            cancelId: 0,
            noLink: true,
        };
        const window = get_window();
        const result = window
            ? await dialog.showMessageBox(window, options)
            : await dialog.showMessageBox(options);
        return result.response === 1
            ? finalization.execute_otp_write(plan)
            : null;
    });
}

module.exports = { register_ipc_handlers };
