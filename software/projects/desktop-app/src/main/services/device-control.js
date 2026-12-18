// @ts-check

const { METHOD } = require('../protocol');
const { SettingsWriter } = require('./settings-writer');

const FACTORY_RESET_REBOOT_DELAY_MS = 1500;

/** Settings, host selection, and factory reset. */
class DeviceControl {
    /**
     * @param {import('../device-session').DeviceSession} session
     * @param {{settings_min_interval_ms?: number}} [options]
     */
    constructor(session, options = {}) {
        this._session = session;
        this._settings_writer = new SettingsWriter({
            rpc: session.rpc,
            transport: session.transport,
            min_interval_ms: options.settings_min_interval_ms,
            on_written: (key, value) => {
                const settings = session.store.state.settings;
                if (settings && key in settings) {
                    session.store.update({ settings: { ...settings, [key]: { ...settings[key], value } } });
                }
            },
        });
    }

    /**
     * Throttled and coalesced per key; safe to call on every slider movement.
     * @param {string} key
     * @param {boolean | number} value
     */
    async set_setting(key, value) {
        const { store } = this._session;
        this._session.require_ready();
        if (!store.state.settings || !(key in store.state.settings)) {
            throw new Error(`Unknown setting "${key}"`);
        }
        await this._settings_writer.write(key, value);
    }

    /** @param {number} host_index index into supported_hosts */
    async set_host(host_index) {
        const session = this._session;
        const { rpc, store } = session;
        session.require_ready();

        const host = store.state.supported_hosts?.[host_index];
        if (!host) {
            throw new Error(`Invalid host index ${host_index}`);
        }
        const [host_id, host_name] = host;

        await session.run_exclusive('host change', async () => {
            console.log(`Setting host to ${host_name} (${host_id})`);
            store.update({ host_change_state: 'changing' });
            try {
                await rpc.call(METHOD.HOST_SET, { id: host_id });
                const device_info = await rpc.call(METHOD.DEVICE_GET_INFO);
                store.update({ device_info, host_change_state: 'done' });
            } catch (error) {
                store.update({ host_change_state: 'idle' });
                throw error;
            }
        });
    }

    async factory_reset() {
        const session = this._session;
        const { rpc, store } = session;
        session.require_ready();

        await session.run_exclusive('factory reset', async () => {
            store.update({ factory_reset_state: 'resetting' });
            try {
                await rpc.call(METHOD.FACTORY_RESET);
            } catch (error) {
                store.update({ factory_reset_state: 'idle' });
                throw error;
            }

            store.update({ factory_reset_state: 'rebooting' });
            await new Promise(resolve => setTimeout(resolve, FACTORY_RESET_REBOOT_DELAY_MS));
            await session.call_expecting_reboot(METHOD.DEVICE_REBOOT);
        });
    }
}

module.exports = { DeviceControl };
