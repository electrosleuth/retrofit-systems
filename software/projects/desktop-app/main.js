//
//  Created by Jay Coggin on 3/6/23.
//  Copyright © 2023 Jay Coggin. All rights reserved.
//

const _electron = require('electron');
const { dialog: _dialog } = require('electron');
const _ipc_main = require('electron').ipcMain;
var _fs = require('fs');
const _app = _electron.app;
var _archiver = require('archiver');
const _browser_window = _electron.BrowserWindow;
const _path = require('path');
const _url = require('url');
const _noble_package = require('@stoprocent/noble');
const _noble = process.platform === 'linux'
    ? _noble_package.withBindings('dbus')
    : _noble_package;
var _main_window = null;
const _date = require('date-and-time');
let _ble = null;

const SHOW_DEV_TOOLS = false;
const SHOW_DEVICE_ATTRIBUTES = true;
const GATT_WRITE_TIMEOUT_MS = 5000;
const JSON_RESPONSE_TIMEOUT_MS = 5000;
const CORE_DUMP_TIMEOUT_MS = 60000;
const STATUS_POLL_DELAY_MS = 100;

_app.on('ready',function(){
	_main_window = new _browser_window({
        width: SHOW_DEV_TOOLS ? 1150 : 750,
        height: 800,
        webPreferences: {
            nodeIntegration: true,
            contextIsolation: false
        }
    });

	_main_window.loadURL(_url.format({
		pathname: _path.join(__dirname, 'ui-main.html'),
		protocol: 'file:',
		slashes: true
	}));

    _main_window.webContents.on('did-finish-load', () => {

        // create our app data directory if it doesn't exist
        const app_data_dir = _app.getPath("appData") + "/electrosleuth";
        if (!_fs.existsSync(app_data_dir)){
            _fs.mkdirSync(app_data_dir);
        }

        _ble = new BLECentral('a9c5887f-6dfb-4821-8a44-7c76efe3b97a',
                        'c30e58af-5e53-4050-a8b1-ccd3a13e01f0',
                        '03d0b68a-45c0-4eb6-8b12-f80e525860da',
                        app_data_dir
                        );

        if (SHOW_DEV_TOOLS) {
            _main_window.webContents.openDevTools();
        }
    })
});

_ipc_main.on('update-firmware', (event, data) => {
    console.log("Update FW triggered");

    _dialog.showOpenDialog({
        filters: [{ name: 'rsbin files', extensions: ['rsbin'] }],
        properties: ['openFile']
    }).then(result => {
        if (!result.canceled && result.filePaths.length > 0) {
            const rs_bin_file = _fs.readFileSync(result.filePaths[0]);
            _ble.handle_rs_bin_file_loaded(rs_bin_file)
            .catch(error => console.error("Failed to install firmware: ", error));
        }
    }).catch(err => {
        console.error(err);
    });
});

_ipc_main.on('update-host', (event, host_id_list_index) => {
    _ble.set_host_id(host_id_list_index)
    .catch(error => console.error("Failed to update host: ", error));
});

_ipc_main.on('collect-diagnostics', (event, data) => {
    console.log("Collect diagnostics triggered!");
    _ble.collect_diagnostics()
    .catch(error => console.error("Failed to collect diagnostics: ", error));
});

_ipc_main.on('customer-info-finished', (event, data) => {
    console.log("Customer info input complete");
    _ble.customer_info_input_finished(data);
});

_ipc_main.on('customer-info-cancelled', (event, data) => {
    console.log("Customer info input cancelled");
    _ble.customer_info_input_cancelled();
});

_ipc_main.on('setting-change', (event, key, value) => {
    console.log(`Settings key ${key} changed to value ${value}`);
    _ble.set_setting(key, value)
    .then(rsp => {
        if (rsp && rsp.error) {
            console.log(`Set setting error: ${rsp.error.message}`)
        }
    })
    .catch(error => console.error("Failed to update setting: ", error));
});

_ipc_main.on('tab-selected', (event, tab_id) => {
    _ble.tab_id_selected(tab_id);
});

_ipc_main.on('factory-reset', (event, data) => {
    console.log("Triggering factory reset...");
    _ble.factory_reset()
    .catch(error => console.error("Failed to reset device: ", error));
});

class BLECentral
{
    constructor(service_uuid, json_uuid, bin_char_uuid, app_data_path) {
        this._service_uuid = service_uuid;
        this._jsonrpc_char_uuid = json_uuid;
        this._binary_char_uuid = bin_char_uuid;
        this._app_data_path = app_data_path;
        this._disc_chars = [this._jsonrpc_char_uuid, this._binary_char_uuid];
        this._status_poll_timer = null;
        this._status_polling = false;
        this._status_poll_in_progress = false;
        this._gatt_operation_queue = Promise.resolve();
        this._pending_json_request = null;
        this._fragmented_json_str = null;

        this._diagnostics_temp_folder = `${this._app_data_path}/diagnostics-temp`;
        if (!_fs.existsSync(this._diagnostics_temp_folder)){
            _fs.mkdirSync(this._diagnostics_temp_folder);
        }

        this.reset_state();

        this.update_ui();

        _noble.on('stateChange', async (state) => {
            if (state === 'poweredOn') {
                console.log("Starting scan...");
                await _noble.startScanningAsync([this._service_uuid], false);
            }
        });

        _noble.on('discover', (peripheral) => {
            console.log(`Found device : ${peripheral.advertisement.localName}`);

            if (this._state.connection_state != "scanning") {
                console.log(`Already ${this._state.connection_state}, ignoring device...`);
                return;
            }

            this._state.connection_state = "connecting";
            this._peripheral = peripheral;
            this.update_ui();

            peripheral.once('disconnect', () => {
                console.log(`Device disconnected, restarting scan...`);
                this.recover_from_disconnect(peripheral);
            });

            _noble.stopScanningAsync()
            .then(() => peripheral.connectAsync())
            .then(() => {
                return peripheral.discoverSomeServicesAndCharacteristicsAsync([this._service_uuid], this._disc_chars);
            }).then(async svc_and_chars => {
                const characteristics = svc_and_chars.characteristics;

                if (characteristics.length != this._disc_chars.length) {
                    throw new Error(`Failed to discover all characteristics! Wanted ${this._disc_chars.length} but only found ${characteristics.length}`);
                }

                const normalize_uuid = uuid => uuid.toLowerCase().replaceAll("-", "");
                this._json_char = characteristics.find(characteristic =>
                    normalize_uuid(characteristic.uuid) == normalize_uuid(this._jsonrpc_char_uuid)
                );
                this._binary_char = characteristics.find(characteristic =>
                    normalize_uuid(characteristic.uuid) == normalize_uuid(this._binary_char_uuid)
                );

                if (!this._json_char || !this._binary_char) {
                    throw new Error("Failed to find the expected JSONRPC and binary characteristics");
                }

                this._state.connection_state = "initializing";
                this.update_ui();

                this._json_char.on('data', data => this.handle_json_data(data));
                await this._json_char.subscribeAsync();

                this._binary_char.on('data', data => this.handle_binary_data(data));
                await this._binary_char.subscribeAsync();

                const req = {
                    method: "device.getInfo"
                };

                return this.send_json_and_wait_for_reply(req);
            }).then( rsp => {
                this._state.device_info = rsp.result;

                const settings_req = {
                    method: "settings.getAll"
                };
                return this.send_json_and_wait_for_reply(settings_req);
            }).then( settings_rsp => {
                this._state.settings = settings_rsp.result["settings"];

                this._state.connection_state = "connected";
                if (this._state.ota_state == "rebooting") {
                    console.log("Committing OTA update...");
                    const commit_req = {
                        method: "ota.commit"
                    };
                    return this.send_json_and_wait_for_reply(commit_req);
                }
                return null;
            }).then( rsp => {
                if (rsp) {
                    this._state.ota_state = "complete";
                    console.log("OTA update complete!");
                }
                this.update_ui();

                const att_keys_req = {
                    method: "status.getAttributes"
                };
                return this.send_json_and_wait_for_reply(att_keys_req);
            }).then( att_keys_rsp => {
                this._state.status_attr_keys = att_keys_rsp.result["attributes"];

                const att_vals_req = {
                    method: "status.getAll"
                };
                return this.send_json_and_wait_for_reply(att_vals_req);

            }).then( att_vals_rsp => {
                this._state.status_attr_values = att_vals_rsp.result["status"];

                const supported_hosts_req = {
                    method: "rs1.getSupHosts"
                };
                return this.send_json_and_wait_for_reply(supported_hosts_req);
            })
            .then(supported_hosts_rsp => {
                if (supported_hosts_rsp && supported_hosts_rsp.error) {
                    throw new Error(`Failed to get supported hosts: ${supported_hosts_rsp.error.message}`);
                }

                if (!supported_hosts_rsp ||
                    !supported_hosts_rsp.result ||
                    !Array.isArray(supported_hosts_rsp.result.ids)) {
                    throw new Error("Supported hosts response did not contain an ID list");
                }
                this._state.supported_hosts = supported_hosts_rsp.result.ids;
                this._state.startup_exchange_complete = true;
                this.update_ui();

                if (this._tab_id == "tab-content-monitor") {
                    this.start_status_polling();
                }
            })
            .catch(async err => {
                console.error(`Exception thrown during connection: ${err}`);

                if (peripheral.state == "connected") {
                    try {
                        await peripheral.disconnectAsync();
                    } catch (disconnect_error) {
                        console.error(`Exception thrown while disconnecting failed connection: ${disconnect_error}`);
                    }
                }

                this.recover_from_disconnect(peripheral);
            });

        });

    }

    recover_from_disconnect(peripheral)
    {
        if (this._peripheral !== peripheral) {
            return;
        }

        this.stop_status_polling();
        this.reject_pending_json_request(new Error("BLE device disconnected"));
        this.abort_core_dump_transfer(new Error("BLE device disconnected"));
        this._fragmented_json_str = null;

        const is_ota_reboot_disconnect = this._state.ota_state == "rebooting";
        const pre_reset_progress = this._state.ota_pct_complete;

        this._peripheral = null;
        this._json_char = null;
        this._binary_char = null;
        this.reset_state();

        if (is_ota_reboot_disconnect) {
            this._state.ota_state = "rebooting";
            this._state.ota_pct_complete = pre_reset_progress;
        }

        this.update_ui();
        _noble.startScanningAsync([this._service_uuid], false)
            .catch(error => console.error(`Failed to restart scan: ${error}`));
    }

    reset_state()
    {
        this._state = {
            ble_supported: true,
            connection_state: "scanning",
            device_info: null,
            supported_hosts: null,
            ota_state: "idle",
            rcu_ota_state: "idle",
            host_change_state: "idle",
            ota_pct_complete: 0.0,
            diag_state: "idle",
            diag_state_desc: "",
            diag_pct_complete: 0.0,
            factory_reset_state: "idle",
            settings: null,
            error: null,
            display_attributes: SHOW_DEVICE_ATTRIBUTES,
        };
    }

    update_ui()
    {
        _main_window.webContents.send('update-ui', {state: this._state});
    }

    send_json_and_wait_for_reply(req) {
        const characteristic = this._json_char;
        return this.enqueue_gatt_operation(
            () => this.send_json_request(req, characteristic),
            characteristic
        );
    }

    begin_core_dump_transfer(progress_per_byte) {
        if (this._core_dump_transfer) {
            this.abort_core_dump_transfer(new Error("Another core dump transfer is already in progress"));
        }

        const transfer = {
            chunks: [],
            received_bytes: 0,
            expected_size: null,
            progress_per_byte,
            resolve: null,
            reject: null,
            timeout: null
        };
        const promise = new Promise((resolve, reject) => {
            transfer.resolve = resolve;
            transfer.reject = reject;
        });
        transfer.timeout = setTimeout(() => {
            this.abort_core_dump_transfer(new Error("Timed out waiting for core dump data"));
        }, CORE_DUMP_TIMEOUT_MS);
        this._core_dump_transfer = transfer;
        return promise;
    }

    set_core_dump_expected_size(expected_size) {
        const transfer = this._core_dump_transfer;
        if (!transfer) {
            throw new Error("No core dump transfer is in progress");
        }
        if (!Number.isInteger(expected_size) || expected_size < 0) {
            throw new Error(`Invalid core dump size: ${expected_size}`);
        }

        transfer.expected_size = expected_size;
        this.complete_core_dump_transfer_if_ready();
    }

    handle_binary_data(data) {
        const transfer = this._core_dump_transfer;
        if (!transfer) {
            const offset = data.length >= 5
                ? (data[1] | (data[2] << 8) |
                    (data[3] << 16) | (data[4] << 24)) >>> 0
                : null;
            const signature = `${data[0]}:${offset}:${data.length}`;
            if (this._unexpected_binary_signature != signature) {
                console.warn("Received unexpected binary data", {
                    domain: data[0],
                    offset,
                    packet_length: data.length,
                    payload_length: Math.max(0, data.length - 5),
                    hex_prefix: Buffer.from(data.subarray(0, Math.min(data.length, 13))).toString('hex')
                });
                this._unexpected_binary_signature = signature;
            }
            return;
        }
        this._unexpected_binary_signature = null;
        if (data.length < 5 || data[0] != 3) {
            console.warn(`Received unexpected binary data domain: ${data[0]}`);
            return;
        }

        const offset = (data[1] | (data[2] << 8) |
            (data[3] << 16) | (data[4] << 24)) >>> 0;
        const payload = new Uint8Array(data.subarray(5));
        const duplicate_offset = transfer.chunks.some(chunk => chunk.offset == offset);
        if (duplicate_offset) {
            console.warn(`Ignoring duplicate core dump chunk at offset ${offset}`);
            return;
        }
        if (transfer.expected_size !== null &&
            offset + payload.length > transfer.expected_size) {
            this.abort_core_dump_transfer(
                new Error(`Core dump chunk at offset ${offset} exceeds expected size ${transfer.expected_size}`)
            );
            return;
        }

        transfer.chunks.push({ offset, data: payload });
        transfer.chunks.sort((a, b) => a.offset - b.offset);
        transfer.received_bytes += payload.length;
        this._state.diag_pct_complete += transfer.progress_per_byte * payload.length;
        this.update_ui();

        console.log("Received domain: " + data[0] + " offset: " + offset + " bin data bytes: " + data.byteLength + " total bytes received: " + transfer.received_bytes);
        this.complete_core_dump_transfer_if_ready();
    }

    complete_core_dump_transfer_if_ready() {
        const transfer = this._core_dump_transfer;
        if (!transfer || transfer.expected_size === null ||
            transfer.received_bytes < transfer.expected_size) {
            return;
        }
        if (transfer.received_bytes > transfer.expected_size) {
            this.abort_core_dump_transfer(
                new Error(`Received ${transfer.received_bytes} bytes for a ${transfer.expected_size}-byte core dump`)
            );
            return;
        }

        const assembled_data = new Uint8Array(transfer.expected_size);
        let expected_offset = 0;
        for (const chunk of transfer.chunks) {
            if (chunk.offset != expected_offset) {
                return;
            }
            assembled_data.set(chunk.data, chunk.offset);
            expected_offset += chunk.data.length;
        }
        if (expected_offset != transfer.expected_size) {
            return;
        }

        clearTimeout(transfer.timeout);
        this._core_dump_transfer = null;
        transfer.resolve(assembled_data);
    }

    abort_core_dump_transfer(error) {
        const transfer = this._core_dump_transfer;
        if (!transfer) {
            return;
        }
        clearTimeout(transfer.timeout);
        this._core_dump_transfer = null;
        transfer.reject(error);
    }

    enqueue_gatt_operation(operation, characteristic) {
        const queued_operation = this._gatt_operation_queue.then(async () => {
            if (!characteristic ||
                (characteristic !== this._json_char && characteristic !== this._binary_char)) {
                throw new Error("BLE connection changed before the operation could be sent");
            }
            return operation();
        });
        this._gatt_operation_queue = queued_operation.catch(() => {});
        return queued_operation;
    }

    write_characteristic(characteristic, data, description) {
        return new Promise((resolve, reject) => {
            const timeout = setTimeout(
                () => reject(new Error(`Timed out sending ${description}`)),
                GATT_WRITE_TIMEOUT_MS
            );

            characteristic.write(data, false, error => {
                clearTimeout(timeout);
                if (error) {
                    reject(error);
                } else {
                    resolve();
                }
            });
        });
    }

    handle_json_data(data) {
        if (!this._pending_json_request) {
            console.warn("Received an unexpected JSON response");
            return;
        }

        const str = new TextDecoder().decode(data);
        const json_str = this._fragmented_json_str ? this._fragmented_json_str + str : str;

        try {
            const response = JSON.parse(json_str);
            this._fragmented_json_str = null;
            this._pending_json_request.resolve(response);
        } catch {
            this._fragmented_json_str = json_str;
        }
    }

    reject_pending_json_request(error) {
        if (this._pending_json_request) {
            this._pending_json_request.reject(error);
        }
    }

    async send_json_request(req, characteristic) {
        if (this._pending_json_request) {
            throw new Error("Another JSON request is already in progress");
        }

        const pending_request = {};
        const response_promise = new Promise((resolve, reject) => {
            pending_request.resolve = resolve;
            pending_request.reject = reject;
        });
        this._pending_json_request = pending_request;
        this._fragmented_json_str = null;

        const response_timeout = setTimeout(() => {
            pending_request.reject(new Error(`Timed out waiting for response to ${req.method}`));
        }, JSON_RESPONSE_TIMEOUT_MS);

        try {
            const write_promise = this.write_characteristic(
                characteristic,
                new TextEncoder().encode(JSON.stringify(req)),
                `JSON request ${req.method}`
            );
            const [, response] = await Promise.all([write_promise, response_promise]);
            return response;
        } finally {
            clearTimeout(response_timeout);
            if (this._pending_json_request === pending_request) {
                this._pending_json_request = null;
                this._fragmented_json_str = null;
            }
        }
    }

    send_binary_data(data) {
        const characteristic = this._binary_char;
        return this.enqueue_gatt_operation(
            () => this.write_characteristic(characteristic, data, "binary data"),
            characteristic
        );
    }

    async handle_rs_bin_file_loaded(file_byte_array)
    {
        try {
            // rsbin files begin with a JSON header string followed by the raw
            // encrypted binary bytes. Interpret the raw file as a string, then
            // find the newline character at the end of the string header section
            // and chop the string, then parse as JSON
            var raw_str = new TextDecoder().decode(file_byte_array);
            let str_len = raw_str.indexOf('\0');
            let json_hdr = JSON.parse(raw_str.slice(0, str_len));
            console.log(json_hdr);

            // ensure the compatibility labels match between this file and what the device reported
            if (json_hdr["compat"] != this._state.device_info["compat"]) {
                _dialog.showErrorBox('Error', 'This firmware file is not compatible with this device');
                return;
            }

            this._cr_version_string = json_hdr["version"];

            // if the header doesn't contain a "bins" field, this is an older .rsbin format. We assume
            // the singular binary is for the main ESP32
            if (!("bins" in json_hdr)) {
                // extract the binary after the header section and start the update
                this.do_ota(file_byte_array.subarray(str_len + 1), true);
            } else {
                // otherwise, this is a newer format that supports multiple named binaries, each with an
                // offset, length, and crc. Offsets are relative to the start of the binary section, not the file

                // If the bins section contains an "rcu" field, this is firmware for the RP2040 RCU.
                if ("rcu" in json_hdr["bins"]) {
                    const rcu_bin = json_hdr["bins"]["rcu"];
                    const rcu_bin_offset = rcu_bin["offset"];
                    const rcu_bin_length = rcu_bin["len"];
                    const rcu_bin_data = file_byte_array.subarray(str_len + 1 + rcu_bin_offset, str_len + 1 + rcu_bin_offset + rcu_bin_length);
                    const rcu_bin_crc = rcu_bin["crc"];

                    await this.do_rcu_ota(rcu_bin_data, rcu_bin_crc);
                    console.log("RCU firmware update complete");
                }
                if ("esp" in json_hdr["bins"]) {

                    console.log("Starting ESP firmware update...");
                    const esp_bin = json_hdr["bins"]["esp"];
                    const esp_bin_offset = esp_bin["offset"];
                    const esp_bin_length = esp_bin["len"];
                    const esp_bin_data = file_byte_array.subarray(str_len + 1 + esp_bin_offset, str_len + 1 + esp_bin_offset + esp_bin_length);
                    const esp_bin_crc = esp_bin["crc"];
                    await this.do_ota(esp_bin_data, false);
                }
            }

        } catch (e) {
            // this.state.error = "Invalid .rsbin file";
            _dialog.showErrorBox('Error', 'Invalid .rsbin file');
            this.update_ui();
        }
    }

    async do_ota(bin_array_buffer, encrypted) {

        this._state.ota_state = "preparing";
        this.update_ui();

        // console.log(" ###### MARK ######    Waiting for traffic to stop...");

        // // delay 1 sec
        // await new Promise(resolve => setTimeout(resolve, 8000));

        console.log("Sending OTA start request...");

        const bin_len = bin_array_buffer.byteLength;
        const start_req = {
            method: "ota.start",
            params: {
                size: bin_len
            }
        };
        const rsp = await this.send_json_and_wait_for_reply(start_req);
        if ("error" in rsp) {
            this._state.error = "ERROR: " + rsp["error"]["msg"] + " (" + rsp["error"]["code"] + ")";
            this.update_ui();
            return;
        }

        console.log("Start OTA response: " + JSON.stringify(rsp));

        const max_chunk_size = rsp["result"]["chunkSize"];
        console.log("Starting OTA for binary of size " + bin_len + " with chunk size " + max_chunk_size + " bytes");

        this._state.ota_state = "updating";
        this.update_ui();

        let offset = 0;
        while (offset < bin_len) {

            const chunk_size = offset + max_chunk_size < bin_len ? max_chunk_size : bin_len - offset;
            const bin_fragment = bin_array_buffer.subarray(offset, offset + chunk_size);

            const bin_msg = new Uint8Array(chunk_size + 4);
            let offset16_byte = offset / 16;
            bin_msg[0] = encrypted ? 1 : 0;  // first byte is "domain": 0 for unencrypted, 1 for encrypted
            bin_msg[1] = offset16_byte & 0xFF;
            bin_msg[2] = (offset16_byte >> 8) & 0xFF;
            bin_msg[3] = (offset16_byte >> 16) & 0xFF;
            bin_msg.set(bin_fragment, 4);

            await this.send_binary_data(bin_msg);

            offset = offset + chunk_size;

            this._state.ota_pct_complete = 100 * offset / bin_len;
            this.update_ui();
        }

        const finish_req = {
            method: "ota.finish"
        };
        const finish_result = await this.send_json_and_wait_for_reply(finish_req);
        if ("error" in finish_result) {
            this._state.error = "Firmware validation failed. Corrupt firmware file?";
            this.update_ui();
            return;
        }

        this._state.ota_state = "rebooting";
        this.update_ui();

        const reboot_req = {
            method: "ota.reboot"
        };
        await this.send_json_and_wait_for_reply(reboot_req);

        // device will reboot soon, where we'll get a disconnection callback and trigger scanning again to connect and finalize update
    }

    async do_rcu_ota(bin_array_buffer, bin_crc) {

        this._state.rcu_ota_state = "preparing";
        this.update_ui();

        const bin_len = bin_array_buffer.byteLength;
        const start_req = {
            method: "ota.startrcufwdl",
            params: {
                size: bin_len,
                crc: bin_crc
            }
        };
        const rsp = await this.send_json_and_wait_for_reply(start_req);
        if ("error" in rsp) {
            this._state.error = "ERROR: " + rsp["error"]["msg"] + " (" + rsp["error"]["code"] + ")";
            this.update_ui();
            return;
        }

        const max_chunk_size = rsp["result"]["chunkSize"];
        console.log("Starting RCU OTA for binary of size " + bin_len + " with chunk size " + max_chunk_size + " bytes");

        this._state.rcu_ota_state = "download";
        this.update_ui();

        let offset = 0;
        while (offset < bin_len) {

            const chunk_size = offset + max_chunk_size < bin_len ? max_chunk_size : bin_len - offset;
            const bin_fragment = bin_array_buffer.subarray(offset, offset + chunk_size);

            const bin_msg = new Uint8Array(chunk_size + 4);
            let offset16_byte = offset / 16;
            bin_msg[0] = 2;  // Domain ID 2 is the RCU firmware update.
            bin_msg[1] = offset16_byte & 0xFF;
            bin_msg[2] = (offset16_byte >> 8) & 0xFF;
            bin_msg[3] = (offset16_byte >> 16) & 0xFF;
            bin_msg.set(bin_fragment, 4);

            await this.send_binary_data(bin_msg);

            offset = offset + chunk_size;

            this._state.ota_pct_complete = 100 * offset / bin_len;
            this.update_ui();
        }

        const finish_req = {
            method: "ota.startrcufwinstall"
        };
        const finish_result = await this.send_json_and_wait_for_reply(finish_req);
        if ("error" in finish_result) {
            this._state.error = "Firmware validation failed. Potentially corrupt firmware file.";
            this.update_ui();
            return;
        }

        // Wait for the installation to complete
        await this.await_rcu_install_completion(bin_len);
    }

    async await_rcu_install_completion(bin_len) {
        this._state.rcu_ota_state = "installStart";
        this._state.ota_pct_complete = 0;
        this.update_ui();

        const install_status_req = {
            method: "ota.rcuinstprog"
        };

        while (true) {
            await new Promise(resolve => setTimeout(resolve, 250));
            console.log("Requesting RCU install status...");

            const install_status = await this.send_json_and_wait_for_reply(install_status_req);
            if ("error" in install_status) {
                this._state.error = "Error installing firmware: " + install_status["error"]["message"];
                this.update_ui();
                throw new Error(this._state.error);
            }

            const bytes_written = install_status["result"]["bytesWritten"];
            this._state.ota_pct_complete = 100 * bytes_written / bin_len;
            const phase = install_status["result"]["phase"];

            if (phase === "startingBootloader") {
                this._state.rcu_ota_state = "bootloader";
            } else if (phase === "writing") {
                this._state.rcu_ota_state = "installWriting";
            } else if (phase === "finalizing") {
                this._state.rcu_ota_state = "finalizing";
            } else if (phase === "done") {
                console.log("RCU OTA reported done");
                this._state.rcu_ota_state = "done";
                this.update_ui();
                return;
            }
            this.update_ui();
        }
    }

    generate_uuid()
    {
        let uuid = '';
        for (let i = 0; i < 4; i++) {
            uuid += Math.floor((1 + Math.random()) * 0x100000000).toString(16).substring(1);
        }
        return uuid;
    }

    get_date_time_string()
    {
        const current_date = new Date();
        const year = current_date.getFullYear();
        const month = String(current_date.getMonth() + 1).padStart(2, '0');
        const day = String(current_date.getDate()).padStart(2, '0');
        const hours = String(current_date.getHours()).padStart(2, '0');
        const minutes = String(current_date.getMinutes()).padStart(2, '0');
        const seconds = String(current_date.getSeconds()).padStart(2, '0');

        return `${year}${month}${day}${hours}${minutes}${seconds}`;
    }

    async collect_diagnostics()
    {
        const pct_complete_after_summary = 5;
        const pct_complete_after_current_boot_status = 20;
        const pct_complete_after_current_boot_logs = 40;
        const pct_complete_after_collection = 100;

        this._state.diag_state = "summary";
        this._state.diag_pct_complete = 0.0;
        this.update_ui();

        // first get the crash summary to get the chronologically ordered (newest to oldest) valid crash report indices
        const crash_summary_req = {
            method: "diag.summary"
        };
        let rsp = await this.send_json_and_wait_for_reply(crash_summary_req);
        if ("error" in rsp) {
            console.error("Get crash data summary error: " + rsp["error"]["message"]);
            return;
        }
        this._state.diag_pct_complete = pct_complete_after_summary;
        this.update_ui();

        const crash_summary = rsp["result"];
        const crash_indices_list = Array.isArray(crash_summary["ids"])
            ? crash_summary["ids"]
            : [];
        const device_serial = this._state.device_info.serial;

        // create a root tmp working dir we'll create our crash directory tree inside
        const root_crash_folder_name = `rsdiag-${device_serial}-${this.get_date_time_string()}`;
        const root_crash_folder_path = `${this._diagnostics_temp_folder}/${root_crash_folder_name}`;

        if (_fs.existsSync(root_crash_folder_path)){
            _fs.rmSync(root_crash_folder_path, { recursive: true, force: true });
        }
        _fs.mkdirSync(root_crash_folder_path);

        this._state.diag_state = "collecting";

        this._state.diag_state_desc = `Collecting current status...`;
        this.update_ui();

        // request the current status JSON of read-only system attributes
        const get_stats_req = {
            method: "diag.getStatus"
        };
        rsp = await this.send_json_and_wait_for_reply(get_stats_req);
        if ("error" in rsp) {
            console.error("Get status error: " + rsp["error"]["message"]);
        } else {
            const status_json = rsp["result"]["status"];
            _fs.writeFileSync(root_crash_folder_path + '/status.json', JSON.stringify(status_json, null, 2), 'utf8');
        }
        this._state.diag_pct_complete = pct_complete_after_current_boot_status;
        this._state.diag_state_desc = `Collecting current logs...`;
        this.update_ui();

        // request the current logs
        const get_log_req = {
            method: "diag.getLog"
        };
        rsp = await this.send_json_and_wait_for_reply(get_log_req);
        if ("error" in rsp) {
            console.error("Get log error: " + rsp["error"]["message"]);
        } else {
            const log_string = rsp["result"]["log"];
            _fs.writeFileSync(root_crash_folder_path + '/log.txt', log_string, 'utf8');
        }

        this._state.diag_pct_complete = pct_complete_after_current_boot_logs;

        if (crash_indices_list.length > 0) {

            this._state.diag_pct_complete = pct_complete_after_current_boot_logs;

            const per_crash_pct = (pct_complete_after_collection - pct_complete_after_current_boot_logs) / crash_indices_list.length;

            // loop over all the valid crash indices getthing the crash info and core dump for each
            for (let i = 0; i < crash_indices_list.length; i++) {
                const crash_start_progress = this._state.diag_pct_complete;

                this._state.diag_state_desc = `Collecting crash ${i+1} of ${crash_indices_list.length}`;
                this.update_ui();

                // create the subfolder for this report
                const crash_folder_path = `${root_crash_folder_path}/crash-${crash_indices_list[i]}`;
                _fs.mkdirSync(crash_folder_path);

                // request the crash info JSON file
                const get_crash_data_req = {
                    method: "diag.getCrashData",
                    params: {
                        id: crash_indices_list[i]
                    }
                };
                try {
                    rsp = await this.send_json_and_wait_for_reply(get_crash_data_req);
                } catch (error) {
                    console.error("Get crash data error: " + error.message);
                    _fs.writeFileSync(crash_folder_path + '/crash-info.err.txt', error.message, 'utf8');
                    rsp = {error: {message: error.message}};
                }
                if ("error" in rsp) {
                    if (!_fs.existsSync(crash_folder_path + '/crash-info.err.txt')) {
                        console.error("Get crash data error: " + rsp["error"]["message"]);
                        _fs.writeFileSync(crash_folder_path + '/crash-info.err.txt', rsp["error"]["message"], 'utf8');
                    }
                } else {
                    const crash_info = rsp["result"]["info"];
                    _fs.writeFileSync(crash_folder_path + '/crash-info.json', JSON.stringify(crash_info), 'utf8');
                }

                const crash_info_progress_share = 0.2;

                // crash JSON accounts for ~20% of each crashes progress
                this._state.diag_pct_complete += crash_info_progress_share * per_crash_pct;

                // request the core dump
                const get_core_dump_req = {
                    method: "diag.getCrashCore",
                    params: {
                        id: crash_indices_list[i]
                    }
                };
                const core_progress_share = 1 - crash_info_progress_share;
                const core_dump_promise = this.begin_core_dump_transfer(0);
                try {
                    rsp = await this.send_json_and_wait_for_reply(get_core_dump_req);
                    if ("error" in rsp) {
                        throw new Error(rsp["error"]["message"]);
                    }

                    const expected_size = rsp["result"]["size"];
                    this._core_dump_transfer.progress_per_byte = expected_size > 0
                        ? core_progress_share * per_crash_pct / expected_size
                        : 0;
                    this._state.diag_pct_complete += this._core_dump_transfer.progress_per_byte *
                        this._core_dump_transfer.received_bytes;
                    console.log("Receiving core dump of size " + expected_size);
                    this.set_core_dump_expected_size(expected_size);

                    const core_dump_data = await core_dump_promise;
                    console.log(`Finished receiving crash ${crash_indices_list[i]}`);
                    _fs.writeFileSync(crash_folder_path + '/dump.core', core_dump_data, 'binary');
                } catch (error) {
                    this.abort_core_dump_transfer(error);
                    core_dump_promise.catch(() => {});
                    console.error("Get core dump error: " + error.message);
                    _fs.writeFileSync(crash_folder_path + '/dump.core.err.txt', error.message, 'utf8');
                }

                this._state.diag_pct_complete = crash_start_progress + per_crash_pct;
                this.update_ui();
            }
        }
        // no crashes to collect, just current logs and info
        else {
            this._state.diag_pct_complete = 100;
            this.update_ui();
        }

        this._state.diag_state = "customerInfo";
        this.update_ui();

        const customer_data = await new Promise((resolve, reject) => {
                this._customer_info_resolve = resolve;
                this._customer_info_reject = reject;
            })
            .catch((error) => {
            });

        if (!customer_data) {
            console.log("No customer info, returning");
            _fs.rmSync(root_crash_folder_path, { recursive: true, force: true });
            this._state.diag_state = "idle";
            this.update_ui();
            return;
        }

        // add any additional fields to customer data JSON then save at top level
        const now  =  new Date();
        customer_data["date"] = _date.format(now,'YYYY-MM-DD HH:mm:ss');
        console.log("Date: " + customer_data["date"]);
        _fs.writeFileSync(root_crash_folder_path + '/info.json', JSON.stringify(customer_data), 'utf8');

        this._state.diag_state = "compressing";
        this.update_ui();

        // Zip the crash folder.
        const zip_filename = root_crash_folder_path + '.zip';
        try {
            await new Promise((resolve, reject) => {
                const output = _fs.createWriteStream(zip_filename);
                const archive = _archiver('zip');

                output.on('close', resolve);
                output.on('error', reject);
                archive.on('error', reject);
                archive.pipe(output);
                archive.directory(root_crash_folder_path, false);
                archive.finalize().catch(reject);
            });

            console.log("Wrote zip file to " + zip_filename + " of size " + _fs.statSync(zip_filename).size + " bytes.");
            _fs.rmSync(root_crash_folder_path, { recursive: true, force: true });

            this._state.diag_pct_complete = 100;
            this._state.diag_state = "saving";
            this.update_ui();

            const save_result = await _dialog.showSaveDialog(_main_window, {
                title: 'Save Diagnostic Report',
                defaultPath: _path.join(_app.getPath('documents'), _path.basename(zip_filename)),
                filters: [{ name: 'ZIP files', extensions: ['zip'] }]
            });

            if (save_result.canceled || !save_result.filePath) {
                console.log("Diagnostics save cancelled");
                this.finish_diagnostics();
                return;
            }

            const destination_path = save_result.filePath.toLowerCase().endsWith('.zip')
                ? save_result.filePath
                : save_result.filePath + '.zip';
            await _fs.promises.copyFile(zip_filename, destination_path);
            console.log("Saved diagnostics to " + destination_path);
            this._state.diag_state = "complete";
            this.update_ui();

            await new Promise(resolve => setTimeout(resolve, 1500));
            this.finish_diagnostics();
        } catch (error) {
            console.error("Failed to save diagnostics: ", error);
            this._state.error = "Failed to save diagnostics: " + error.message;
            this.finish_diagnostics();
        } finally {
            _fs.rmSync(root_crash_folder_path, { recursive: true, force: true });
            _fs.rmSync(zip_filename, { force: true });
        }
    }

    finish_diagnostics()
    {
        this._state.diag_state = "idle";
        this._state.diag_state_desc = "";
        this._state.diag_pct_complete = 0;
        this.update_ui();
        _main_window.webContents.send('diagnostics-finished');
    }

    async customer_info_input_finished(data)
    {
        this._customer_info_resolve(data);
    }
    async customer_info_input_cancelled(data)
    {
        if (this._customer_info_reject) {
            this._customer_info_reject(data);
        }
    }

    async set_setting(key, value)
    {
        if (!this._state.startup_exchange_complete) {
            return {error: {message: "Startup exchange not complete"}};
        }

        const req = {
            method: "settings.set",
            params: {
                key: key,
                value: value
            }
        };
        return this.send_json_and_wait_for_reply(req);
    }

    async factory_reset()
    {
        this._state.factory_reset_state = "resetting";
        this.update_ui();

        const req = {
            method: "factoryReset.trigger"
        };
        await this.send_json_and_wait_for_reply(req);

        this._state.factory_reset_state = "rebooting";
        this.update_ui();

        await new Promise(resolve => setTimeout(resolve, 1500));

        const reboot_req = {
            method: "device.reboot"
        };
        await this.send_json_and_wait_for_reply(reboot_req);
    }

    async set_host_id(id_index)
    {
        console.log("Update Host ID triggered for index " + id_index);
        console.log("Host ID: " + this._state.supported_hosts[id_index][0]);
        console.log("Host name: " + this._state.supported_hosts[id_index][1]);

        this._state.host_change_state = "changing";
        this.update_ui();

        const req = {
            method: "rs1.setHost",
            params: {
                id: this._state.supported_hosts[id_index][0]
            }
        };
        await this.send_json_and_wait_for_reply(req);

        this._state.host_change_state = "done";
        this.update_ui();

        console.log("Host ID set!");
    }

    async poll_status() {
        const att_vals_req = { method: "status.getAll" };
        const att_vals_rsp = await this.send_json_and_wait_for_reply(att_vals_req);
        this._state.status_attr_values = att_vals_rsp.result["status"];
        this.update_ui();
    }

    tab_id_selected(tab_id) {
        this._tab_id = tab_id;
        if (tab_id == "tab-content-monitor") {
            this.start_status_polling();
        } else {
            this.stop_status_polling();
        }
    }

    start_status_polling() {
        if (this._status_polling || !this._state.startup_exchange_complete) return;
        console.log("Starting status polling");
        this._status_polling = true;
        this.schedule_status_poll();
    }

    schedule_status_poll() {
        if (!this._status_polling || this._status_poll_timer || this._status_poll_in_progress) return;
        this._status_poll_timer = setTimeout(() => this.run_status_poll(), STATUS_POLL_DELAY_MS);
    }

    async run_status_poll() {
        this._status_poll_timer = null;
        if (!this._status_polling || this._status_poll_in_progress) return;

        if (this._state.connection_state != "connected") {
            this.stop_status_polling();
            return;
        }

        this._status_poll_in_progress = true;
        try {
            await this.poll_status();
        } catch (error) {
            console.error("Failed to poll status: ", error);
        } finally {
            this._status_poll_in_progress = false;
            this.schedule_status_poll();
        }
    }

    stop_status_polling() {
        const was_active = this._status_polling || this._status_poll_timer || this._status_poll_in_progress;
        this._status_polling = false;
        if (this._status_poll_timer) {
            clearTimeout(this._status_poll_timer);
            this._status_poll_timer = null;
        }
        if (was_active) {
            console.log("Stopping status polling");
        }
    }
}