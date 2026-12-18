// @ts-check

const fs = require('fs');
const { METHOD, BINARY_DOMAIN, RCU_INSTALL_PHASE, OTA_OFFSET_UNIT } = require('../protocol');
const { encode_ota_frame } = require('../ble/binary-frames');
const { parse_rsbin, Rsbin_Error } = require('../rsbin');
const { User_Error } = require('../errors');

const RCU_INSTALL_POLL_MS = 250;
const RCU_INSTALL_TIMEOUT_MS = 5 * 60 * 1000;

const RCU_PHASE_TO_STATE = /** @type {const} */ ({
    [RCU_INSTALL_PHASE.STARTING_BOOTLOADER]: 'bootloader',
    [RCU_INSTALL_PHASE.WRITING]: 'installWriting',
    [RCU_INSTALL_PHASE.FINALIZING]: 'finalizing',
});

/** Installs .rsbin packages: RCU (RP2040) image first, then the ESP32 image. */
class Firmware_Updater {
    /** @param {import('../device-session').Device_Session} session */
    constructor(session) {
        this._session = session;
    }

    /** @param {string} file_path */
    async install(file_path) {
        const session = this._session;
        session.require_ready();

        const package_info = this._load_package(await fs.promises.readFile(file_path));
        const device_compat = session.store.state.device.info?.compat;
        if (package_info.compat !== device_compat) {
            throw new User_Error(
                `This firmware file is for "${package_info.compat}" devices, but the connected device is "${device_compat}".`
            );
        }
        console.log(`Installing firmware ${package_info.version ?? '(unknown version)'}`);

        await session.run_exclusive('firmware update', async () => {
            session.store.reset('firmware');
            try {
                for (const image of package_info.images) {
                    if (image.target === 'rcu') {
                        await this._install_rcu(image.data, /** @type {number} */ (image.crc));
                        console.log('RCU firmware update complete');
                    } else {
                        await this._install_esp(image.data, image.encrypted);
                    }
                }
                // An ESP32 image finishes via reboot + commit in Device_Session; RCU-only is done now.
                if (!package_info.images.some(image => image.target === 'esp')) {
                    session.store.update('firmware', { stage: 'complete' });
                }
            } catch (error) {
                session.store.reset('firmware');
                throw error;
            }
        }, { pause_polling: true });
    }

    /** @param {Buffer} file_bytes */
    _load_package(file_bytes) {
        try {
            return parse_rsbin(file_bytes);
        } catch (error) {
            if (error instanceof Rsbin_Error) {
                throw new User_Error(`Invalid firmware file: ${error.message}`);
            }
            throw error;
        }
    }

    /**
     * Stream `data` in device-sized chunks on the binary characteristic.
     * @param {number} domain
     * @param {Uint8Array} data
     * @param {number} chunk_size
     */
    async _send_image(domain, data, chunk_size) {
        if (!Number.isInteger(chunk_size) || chunk_size <= 0 || chunk_size % OTA_OFFSET_UNIT !== 0) {
            throw new Error(`Device reported an unusable OTA chunk size: ${chunk_size}`);
        }
        const { transport, store } = this._session;
        for (let offset = 0; offset < data.length; offset += chunk_size) {
            const frame = encode_ota_frame(domain, offset, data.subarray(offset, offset + chunk_size));
            await transport.enqueue(() => transport.write_binary(frame));
            store.update('firmware', { progress: 100 * Math.min(offset + chunk_size, data.length) / data.length });
        }
    }

    /**
     * @param {Uint8Array} data
     * @param {boolean} encrypted
     */
    async _install_esp(data, encrypted) {
        const session = this._session;
        const { rpc, store } = session;

        store.update('firmware', { stage: 'preparing', progress: 0 });
        console.log('Sending OTA start request...');
        const { chunkSize } = await rpc.call(METHOD.OTA_START, { size: data.length });
        console.log(`Starting OTA for ${data.length} bytes with chunk size ${chunkSize}`);

        store.update('firmware', { stage: 'updating' });
        await this._send_image(
            encrypted ? BINARY_DOMAIN.ESP_OTA_ENCRYPTED : BINARY_DOMAIN.ESP_OTA_PLAIN,
            data,
            chunkSize
        );

        try {
            await rpc.call(METHOD.OTA_FINISH);
        } catch (error) {
            throw new User_Error(`Firmware validation failed. The firmware file may be corrupt. (${/** @type {Error} */ (error).message})`);
        }

        // The reconnect after this reboot sends ota.commit (see Device_Session).
        store.update('firmware', { stage: 'rebooting' });
        await session.call_expecting_reboot(METHOD.OTA_REBOOT);
    }

    /**
     * @param {Uint8Array} data
     * @param {number} crc
     */
    async _install_rcu(data, crc) {
        const { rpc, store } = this._session;

        store.update('firmware', { rcu_stage: 'preparing', progress: 0 });
        const { chunkSize } = await rpc.call(METHOD.RCU_OTA_START, { size: data.length, crc });
        console.log(`Starting RCU OTA for ${data.length} bytes with chunk size ${chunkSize}`);

        store.update('firmware', { rcu_stage: 'download' });
        await this._send_image(BINARY_DOMAIN.RCU_OTA, data, chunkSize);

        try {
            await rpc.call(METHOD.RCU_OTA_INSTALL);
        } catch (error) {
            throw new User_Error(`RCU firmware validation failed. The firmware file may be corrupt. (${/** @type {Error} */ (error).message})`);
        }

        await this._wait_for_rcu_install(data.length);
        await this._refresh_device_info();
    }

    /** Re-read device info so the header shows versions from newly installed firmware. */
    async _refresh_device_info() {
        const { rpc, store } = this._session;
        try {
            const info = await rpc.call(METHOD.DEVICE_GET_INFO);
            store.update('device', { info });
            console.log(`Device now reports RCU ${info.rcuFwVer}, BTM ${info.fwversion}`);
        } catch (error) {
            console.error('Failed to refresh device info after update:', error);
        }
    }

    /** @param {number} image_length */
    async _wait_for_rcu_install(image_length) {
        const { rpc, store } = this._session;
        store.update('firmware', { rcu_stage: 'installStart', progress: 0 });

        const deadline = Date.now() + RCU_INSTALL_TIMEOUT_MS;
        while (Date.now() < deadline) {
            await new Promise(resolve => setTimeout(resolve, RCU_INSTALL_POLL_MS));

            const { bytesWritten, phase, error } = await rpc.call(METHOD.RCU_OTA_PROGRESS);
            if (phase === RCU_INSTALL_PHASE.DONE) {
                console.log('RCU OTA reported done');
                store.update('firmware', { rcu_stage: 'done' });
                return;
            }
            if (phase === RCU_INSTALL_PHASE.ERROR) {
                throw new User_Error(`RCU firmware install failed: ${error || 'unknown error'}`);
            }

            /** @type {Partial<import('../../shared/types').Firmware_Section>} */
            const changes = { progress: 100 * bytesWritten / image_length };
            const next_stage = RCU_PHASE_TO_STATE[/** @type {keyof typeof RCU_PHASE_TO_STATE} */ (phase)];
            if (next_stage) {
                changes.rcu_stage = next_stage;
            }
            store.update('firmware', changes);
        }
        throw new Error(`RCU firmware install did not finish within ${RCU_INSTALL_TIMEOUT_MS / 1000} seconds`);
    }
}

module.exports = { Firmware_Updater };
