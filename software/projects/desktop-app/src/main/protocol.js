// @ts-check
//
// RS-1 BLE protocol constants. These must stay synchronized with the firmware:
//   firmware/es-components/electrosleuth/BLEServer.cpp (transport, JSON-RPC framing)
//   firmware/esp/projects/barb_app and firmware/pico/projects/ric_app (method handlers)
//

const SERVICE_UUID = 'a9c5887f-6dfb-4821-8a44-7c76efe3b97a';
const JSONRPC_CHAR_UUID = 'c30e58af-5e53-4050-a8b1-ccd3a13e01f0';
const BINARY_CHAR_UUID = '03d0b68a-45c0-4eb6-8b12-f80e525860da';

/** First byte of every message on the binary characteristic. */
const BINARY_DOMAIN = Object.freeze({
    BARB_OTA_PLAIN: 0,
    BARB_OTA_ENCRYPTED: 1,
    RIC_OTA: 2,
    CORE_DUMP: 3,
});

const METHOD = Object.freeze({
    DEVICE_GET_INFO: 'device.getInfo',
    DEVICE_REBOOT: 'device.reboot',
    SETTINGS_GET_ALL: 'settings.getAll',
    SETTINGS_SET: 'settings.set',
    STATUS_GET_ATTRIBUTES: 'status.getAttributes',
    STATUS_GET_ALL: 'status.getAll',
    HOST_GET_SUPPORTED: 'rs1.getSupHosts',
    HOST_SET: 'rs1.setHost',
    OTA_START: 'ota.start',
    OTA_FINISH: 'ota.finish',
    OTA_REBOOT: 'ota.reboot',
    OTA_COMMIT: 'ota.commit',
    RIC_OTA_START: 'ota.startricfwdl',
    RIC_OTA_INSTALL: 'ota.startricfwinstall',
    RIC_OTA_PROGRESS: 'ota.ricinstprog',
    DIAG_SUMMARY: 'diag.summary',
    DIAG_GET_STATUS: 'diag.getStatus',
    DIAG_GET_LOG: 'diag.getLog',
    DIAG_GET_CRASH_DATA: 'diag.getCrashData',
    DIAG_GET_CRASH_CORE: 'diag.getCrashCore',
    FACTORY_RESET: 'factoryReset.trigger',
});

/** `phase` values reported by ota.ricinstprog. */
const RIC_INSTALL_PHASE = Object.freeze({
    IDLE: 'idle',
    STARTING_BOOTLOADER: 'startingBootloader',
    WRITING: 'writing',
    FINALIZING: 'finalizing',
    // Reported only after the new RIC firmware has checked in, so device.getInfo is current.
    DONE: 'done',
    ERROR: 'error',
});

/** OTA binary frames encode the byte offset in 16-byte units. */
const OTA_OFFSET_UNIT = 16;

module.exports = {
    SERVICE_UUID,
    JSONRPC_CHAR_UUID,
    BINARY_CHAR_UUID,
    BINARY_DOMAIN,
    METHOD,
    RIC_INSTALL_PHASE,
    OTA_OFFSET_UNIT,
};
