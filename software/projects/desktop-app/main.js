//
//  Created by Jay Coggin on 3/6/23.
//  Copyright © 2023 Jay Coggin. All rights reserved.
//

const electron = require('electron');
const { dialog } = require('electron');
const ipcMain = require('electron').ipcMain;
var fs = require('fs');
const app = electron.app;
var archiver = require('archiver');
const BrowserWindow = electron.BrowserWindow;
const path = require('path');
const url = require('url');
const noblePackage = require('@stoprocent/noble');
const noble = process.platform === 'linux'
    ? noblePackage.withBindings('dbus')
    : noblePackage;
var mainWindow = null;
const date = require('date-and-time');

const SHOW_DEV_TOOLS = false;
const SHOW_DEVICE_ATTRIBUTES = true;
const GATT_WRITE_TIMEOUT_MS = 5000;
const JSON_RESPONSE_TIMEOUT_MS = 5000;
const CORE_DUMP_TIMEOUT_MS = 60000;
const STATUS_POLL_DELAY_MS = 100;

app.on('ready',function(){
	mainWindow = new BrowserWindow({
        width: SHOW_DEV_TOOLS ? 1150 : 750,
        height: 800,
        webPreferences: {
            nodeIntegration: true,
            contextIsolation: false
        }
    });

	mainWindow.loadURL(url.format({
		pathname: path.join(__dirname, 'ui-main.html'),
		protocol: 'file:',
		slashes: true
	}));

    mainWindow.webContents.on('did-finish-load', () => {

        // create our app data directory if it doesn't exist
        const appDataDir = app.getPath("appData") + "/electrosleuth";
        if (!fs.existsSync(appDataDir)){
            fs.mkdirSync(appDataDir);
        }

        ble = new BLECentral('a9c5887f-6dfb-4821-8a44-7c76efe3b97a',
                        'c30e58af-5e53-4050-a8b1-ccd3a13e01f0',
                        '03d0b68a-45c0-4eb6-8b12-f80e525860da',
                        appDataDir
                        );

        if (SHOW_DEV_TOOLS) {
            mainWindow.webContents.openDevTools();
        }
    })
});

ipcMain.on('update-firmware', (event, data) => {
    console.log("Update FW triggered");

    dialog.showOpenDialog({
        filters: [{ name: 'rsbin files', extensions: ['rsbin'] }],
        properties: ['openFile']
    }).then(result => {
        if (!result.canceled && result.filePaths.length > 0) {
            const rsBinFile = fs.readFileSync(result.filePaths[0]);
            ble.handleRSBinFileLoaded(rsBinFile)
            .catch(error => console.error("Failed to install firmware: ", error));
        }
    }).catch(err => {
        console.error(err);
    });
});

ipcMain.on('update-host', (event, hostIdListIndex) => {
    ble.setHostId(hostIdListIndex)
    .catch(error => console.error("Failed to update host: ", error));
});

ipcMain.on('collect-diagnostics', (event, data) => {
    console.log("Collect diagnostics triggered!");
    ble.collectDiagnostics()
    .catch(error => console.error("Failed to collect diagnostics: ", error));
});

ipcMain.on('customer-info-finished', (event, data) => {
    console.log("Customer info input complete");
    ble.customerInfoInputFinished(data);
});

ipcMain.on('customer-info-cancelled', (event, data) => {
    console.log("Customer info input cancelled");
    ble.customerInfoInputCancelled();
});

ipcMain.on('setting-change', (event, key, value) => {
    console.log(`Settings key ${key} changed to value ${value}`);
    ble.setSetting(key, value)
    .then(rsp => {
        if (rsp && rsp.error) {
            console.log(`Set setting error: ${rsp.error.message}`)
        }
    })
    .catch(error => console.error("Failed to update setting: ", error));
});

ipcMain.on('tab-selected', (event, tabId) => {
    ble.tabIdSelected(tabId);
});

ipcMain.on('factory-reset', (event, data) => {
    console.log("Triggering factory reset...");
    ble.factoryReset()
    .catch(error => console.error("Failed to reset device: ", error));
});

class BLECentral
{
    constructor(serviceUUID, jsonUUID, binCharUUID, appDataPath) {
        this.serviceUUID = serviceUUID;
        this.jsonrpcCharUUID = jsonUUID;
        this.binaryCharUUID = binCharUUID;
        this.appDataPath = appDataPath;
        this.discChars = [this.jsonrpcCharUUID, this.binaryCharUUID];
        this.statusPollTimer = null;
        this.statusPolling = false;
        this.statusPollInProgress = false;
        this.gattOperationQueue = Promise.resolve();
        this.pendingJSONRequest = null;
        this.fragmentedJSONStr = null;

        this.diagnosticsTempFolder = `${this.appDataPath}/diagnostics-temp`;
        if (!fs.existsSync(this.diagnosticsTempFolder)){
            fs.mkdirSync(this.diagnosticsTempFolder);
        }

        this.resetState();

        this.updateUI();

        noble.on('stateChange', async (state) => {
            if (state === 'poweredOn') {
                console.log("Starting scan...");
                await noble.startScanningAsync([this.serviceUUID], false);
            }
        });

        noble.on('discover', (peripheral) => {
            console.log(`Found device : ${peripheral.advertisement.localName}`);

            if (this.state.connectionState != "scanning") {
                console.log(`Already ${this.state.connectionState}, ignoring device...`);
                return;
            }

            this.state.connectionState = "connecting";
            this.peripheral = peripheral;
            this.updateUI();

            peripheral.once('disconnect', () => {
                console.log(`Device disconnected, restarting scan...`);
                this.recoverFromDisconnect(peripheral);
            });

            noble.stopScanningAsync()
            .then(() => peripheral.connectAsync())
            .then(() => {
                return peripheral.discoverSomeServicesAndCharacteristicsAsync([this.serviceUUID], this.discChars);
            }).then(async svcAndChars => {
                const characteristics = svcAndChars.characteristics;

                if (characteristics.length != this.discChars.length) {
                    throw new Error(`Failed to discover all characteristics! Wanted ${this.discChars.length} but only found ${characteristics.length}`);
                }

                const normalizeUUID = uuid => uuid.toLowerCase().replaceAll("-", "");
                this.jsonChar = characteristics.find(characteristic =>
                    normalizeUUID(characteristic.uuid) == normalizeUUID(this.jsonrpcCharUUID)
                );
                this.binaryChar = characteristics.find(characteristic =>
                    normalizeUUID(characteristic.uuid) == normalizeUUID(this.binaryCharUUID)
                );

                if (!this.jsonChar || !this.binaryChar) {
                    throw new Error("Failed to find the expected JSONRPC and binary characteristics");
                }

                this.state.connectionState = "initializing";
                this.updateUI();

                this.jsonChar.on('data', data => this.handleJSONData(data));
                await this.jsonChar.subscribeAsync();

                this.binaryChar.on('data', data => this.handleBinaryData(data));
                await this.binaryChar.subscribeAsync();

                const req = {
                    method: "device.getInfo"
                };

                return this.sendJSONAndWaitForReply(req);
            }).then( rsp => {
                this.state.deviceInfo = rsp.result;

                const settingsReq = {
                    method: "settings.getAll"
                };
                return this.sendJSONAndWaitForReply(settingsReq);
            }).then( settingsRsp => {
                this.state.settings = settingsRsp.result["settings"];

                this.state.connectionState = "connected";
                if (this.state.otaState == "rebooting") {
                    console.log("Committing OTA update...");
                    const commitReq = {
                        method: "ota.commit"
                    };
                    return this.sendJSONAndWaitForReply(commitReq);
                }
                return null;
            }).then( rsp => {
                if (rsp) {
                    this.state.otaState = "complete";
                    console.log("OTA update complete!");
                }
                this.updateUI();

                const attKeysReq = {
                    method: "status.getAttributes"
                };
                return this.sendJSONAndWaitForReply(attKeysReq);
            }).then( attKeysRsp => {
                this.state.statusAttrKeys = attKeysRsp.result["attributes"];

                const attValsReq = {
                    method: "status.getAll"
                };
                return this.sendJSONAndWaitForReply(attValsReq);

            }).then( attValsRsp => {
                this.state.statusAttrValues = attValsRsp.result["status"];

                const supportedHostsReq = {
                    method: "rs1.getSupHosts"
                };
                return this.sendJSONAndWaitForReply(supportedHostsReq);
            })
            .then(supportedHostsRsp => {
                if (supportedHostsRsp && supportedHostsRsp.error) {
                    throw new Error(`Failed to get supported hosts: ${supportedHostsRsp.error.message}`);
                }

                if (!supportedHostsRsp ||
                    !supportedHostsRsp.result ||
                    !Array.isArray(supportedHostsRsp.result.ids)) {
                    throw new Error("Supported hosts response did not contain an ID list");
                }
                this.state.supportedHosts = supportedHostsRsp.result.ids;
                this.state.startup_exchange_complete = true;
                this.updateUI();

                if (this.tabId == "tabContentMonitor") {
                    this.startStatusPolling();
                }
            })
            .catch(async err => {
                console.error(`Exception thrown during connection: ${err}`);

                if (peripheral.state == "connected") {
                    try {
                        await peripheral.disconnectAsync();
                    } catch (disconnectError) {
                        console.error(`Exception thrown while disconnecting failed connection: ${disconnectError}`);
                    }
                }

                this.recoverFromDisconnect(peripheral);
            });

        });

    }

    recoverFromDisconnect(peripheral)
    {
        if (this.peripheral !== peripheral) {
            return;
        }

        this.stopStatusPolling();
        this.rejectPendingJSONRequest(new Error("BLE device disconnected"));
        this.abortCoreDumpTransfer(new Error("BLE device disconnected"));
        this.fragmentedJSONStr = null;

        const isOTARebootDisconnect = this.state.otaState == "rebooting";
        const preResetProgress = this.state.otaPctComplete;

        this.peripheral = null;
        this.jsonChar = null;
        this.binaryChar = null;
        this.resetState();

        if (isOTARebootDisconnect) {
            this.state.otaState = "rebooting";
            this.state.otaPctComplete = preResetProgress;
        }

        this.updateUI();
        noble.startScanningAsync([this.serviceUUID], false)
            .catch(error => console.error(`Failed to restart scan: ${error}`));
    }

    resetState()
    {
        this.state = {
            bleSupported: true,
            connectionState: "scanning",
            deviceInfo: null,
            supportedHosts: null,
            otaState: "idle",
            coproOtaState: "idle",
            hostChangeState: "idle",
            otaPctComplete: 0.0,
            diagState: "idle",
            diagStateDesc: "",
            diagPctComplete: 0.0,
            factoryResetState: "idle",
            settings: null,
            error: null,
            displayAttributes: SHOW_DEVICE_ATTRIBUTES,
        };
    }

    updateUI()
    {
        mainWindow.webContents.send('update-ui', {state: this.state});
    }

    sendJSONAndWaitForReply(req) {
        const characteristic = this.jsonChar;
        return this.enqueueGattOperation(
            () => this.sendJSONRequest(req, characteristic),
            characteristic
        );
    }

    beginCoreDumpTransfer(progressPerByte) {
        if (this.coreDumpTransfer) {
            this.abortCoreDumpTransfer(new Error("Another core dump transfer is already in progress"));
        }

        const transfer = {
            chunks: [],
            receivedBytes: 0,
            expectedSize: null,
            progressPerByte,
            resolve: null,
            reject: null,
            timeout: null
        };
        const promise = new Promise((resolve, reject) => {
            transfer.resolve = resolve;
            transfer.reject = reject;
        });
        transfer.timeout = setTimeout(() => {
            this.abortCoreDumpTransfer(new Error("Timed out waiting for core dump data"));
        }, CORE_DUMP_TIMEOUT_MS);
        this.coreDumpTransfer = transfer;
        return promise;
    }

    setCoreDumpExpectedSize(expectedSize) {
        const transfer = this.coreDumpTransfer;
        if (!transfer) {
            throw new Error("No core dump transfer is in progress");
        }
        if (!Number.isInteger(expectedSize) || expectedSize < 0) {
            throw new Error(`Invalid core dump size: ${expectedSize}`);
        }

        transfer.expectedSize = expectedSize;
        this.completeCoreDumpTransferIfReady();
    }

    handleBinaryData(data) {
        const transfer = this.coreDumpTransfer;
        if (!transfer) {
            const offset = data.length >= 5
                ? (data[1] | (data[2] << 8) |
                    (data[3] << 16) | (data[4] << 24)) >>> 0
                : null;
            const signature = `${data[0]}:${offset}:${data.length}`;
            if (this.unexpectedBinarySignature != signature) {
                console.warn("Received unexpected binary data", {
                    domain: data[0],
                    offset,
                    packetLength: data.length,
                    payloadLength: Math.max(0, data.length - 5),
                    hexPrefix: Buffer.from(data.subarray(0, Math.min(data.length, 13))).toString('hex')
                });
                this.unexpectedBinarySignature = signature;
            }
            return;
        }
        this.unexpectedBinarySignature = null;
        if (data.length < 5 || data[0] != 3) {
            console.warn(`Received unexpected binary data domain: ${data[0]}`);
            return;
        }

        const offset = (data[1] | (data[2] << 8) |
            (data[3] << 16) | (data[4] << 24)) >>> 0;
        const payload = new Uint8Array(data.subarray(5));
        const duplicateOffset = transfer.chunks.some(chunk => chunk.offset == offset);
        if (duplicateOffset) {
            console.warn(`Ignoring duplicate core dump chunk at offset ${offset}`);
            return;
        }
        if (transfer.expectedSize !== null &&
            offset + payload.length > transfer.expectedSize) {
            this.abortCoreDumpTransfer(
                new Error(`Core dump chunk at offset ${offset} exceeds expected size ${transfer.expectedSize}`)
            );
            return;
        }

        transfer.chunks.push({ offset, data: payload });
        transfer.chunks.sort((a, b) => a.offset - b.offset);
        transfer.receivedBytes += payload.length;
        this.state.diagPctComplete += transfer.progressPerByte * payload.length;
        this.updateUI();

        console.log("Received domain: " + data[0] + " offset: " + offset + " bin data bytes: " + data.byteLength + " total bytes received: " + transfer.receivedBytes);
        this.completeCoreDumpTransferIfReady();
    }

    completeCoreDumpTransferIfReady() {
        const transfer = this.coreDumpTransfer;
        if (!transfer || transfer.expectedSize === null ||
            transfer.receivedBytes < transfer.expectedSize) {
            return;
        }
        if (transfer.receivedBytes > transfer.expectedSize) {
            this.abortCoreDumpTransfer(
                new Error(`Received ${transfer.receivedBytes} bytes for a ${transfer.expectedSize}-byte core dump`)
            );
            return;
        }

        const assembledData = new Uint8Array(transfer.expectedSize);
        let expectedOffset = 0;
        for (const chunk of transfer.chunks) {
            if (chunk.offset != expectedOffset) {
                return;
            }
            assembledData.set(chunk.data, chunk.offset);
            expectedOffset += chunk.data.length;
        }
        if (expectedOffset != transfer.expectedSize) {
            return;
        }

        clearTimeout(transfer.timeout);
        this.coreDumpTransfer = null;
        transfer.resolve(assembledData);
    }

    abortCoreDumpTransfer(error) {
        const transfer = this.coreDumpTransfer;
        if (!transfer) {
            return;
        }
        clearTimeout(transfer.timeout);
        this.coreDumpTransfer = null;
        transfer.reject(error);
    }

    enqueueGattOperation(operation, characteristic) {
        const queuedOperation = this.gattOperationQueue.then(async () => {
            if (!characteristic ||
                (characteristic !== this.jsonChar && characteristic !== this.binaryChar)) {
                throw new Error("BLE connection changed before the operation could be sent");
            }
            return operation();
        });
        this.gattOperationQueue = queuedOperation.catch(() => {});
        return queuedOperation;
    }

    writeCharacteristic(characteristic, data, description) {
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

    handleJSONData(data) {
        if (!this.pendingJSONRequest) {
            console.warn("Received an unexpected JSON response");
            return;
        }

        const str = new TextDecoder().decode(data);
        const jsonStr = this.fragmentedJSONStr ? this.fragmentedJSONStr + str : str;

        try {
            const response = JSON.parse(jsonStr);
            this.fragmentedJSONStr = null;
            this.pendingJSONRequest.resolve(response);
        } catch {
            this.fragmentedJSONStr = jsonStr;
        }
    }

    rejectPendingJSONRequest(error) {
        if (this.pendingJSONRequest) {
            this.pendingJSONRequest.reject(error);
        }
    }

    async sendJSONRequest(req, characteristic) {
        if (this.pendingJSONRequest) {
            throw new Error("Another JSON request is already in progress");
        }

        const pendingRequest = {};
        const responsePromise = new Promise((resolve, reject) => {
            pendingRequest.resolve = resolve;
            pendingRequest.reject = reject;
        });
        this.pendingJSONRequest = pendingRequest;
        this.fragmentedJSONStr = null;

        const responseTimeout = setTimeout(() => {
            pendingRequest.reject(new Error(`Timed out waiting for response to ${req.method}`));
        }, JSON_RESPONSE_TIMEOUT_MS);

        try {
            const writePromise = this.writeCharacteristic(
                characteristic,
                new TextEncoder().encode(JSON.stringify(req)),
                `JSON request ${req.method}`
            );
            const [, response] = await Promise.all([writePromise, responsePromise]);
            return response;
        } finally {
            clearTimeout(responseTimeout);
            if (this.pendingJSONRequest === pendingRequest) {
                this.pendingJSONRequest = null;
                this.fragmentedJSONStr = null;
            }
        }
    }

    sendBinaryData(data) {
        const characteristic = this.binaryChar;
        return this.enqueueGattOperation(
            () => this.writeCharacteristic(characteristic, data, "binary data"),
            characteristic
        );
    }

    async handleRSBinFileLoaded(fileByteArray)
    {
        try {
            // rsbin files begin with a JSON header string followed by the raw
            // encrypted binary bytes. Interpret the raw file as a string, then
            // find the newline character at the end of the string header section
            // and chop the string, then parse as JSON
            var rawStr = new TextDecoder().decode(fileByteArray);
            let strLen = rawStr.indexOf('\0');
            let jsonHdr = JSON.parse(rawStr.slice(0, strLen));
            console.log(jsonHdr);

            // ensure the compatibility labels match between this file and what the device reported
            if (jsonHdr["compat"] != this.state.deviceInfo["compat"]) {
                dialog.showErrorBox('Error', 'This firmware file is not compatible with this device');
                return;
            }

            this.crVersionString = jsonHdr["version"];

            // if the header doesn't contain a "bins" field, this is an older .rsbin format. We assume
            // the singular binary is for the main ESP32
            if (!("bins" in jsonHdr)) {
                // extract the binary after the header section and start the update
                this.doOTA(fileByteArray.subarray(strLen + 1), true);
            } else {
                // otherwise, this is a newer format that supports multiple named binaries, each with an
                // offset, length, and crc. Offsets are relative to the start of the binary section, not the file

                // if the bins section contains a "copro" field, this is copro firmware for the rp2040
                if ("copro" in jsonHdr["bins"]) {
                    const coproBin = jsonHdr["bins"]["copro"];
                    const coproBinOffset = coproBin["offset"];
                    const coproBinLength = coproBin["len"];
                    const coproBinData = fileByteArray.subarray(strLen + 1 + coproBinOffset, strLen + 1 + coproBinOffset + coproBinLength);
                    const coproBinCRC = coproBin["crc"];

                    await this.doCoproOTA(coproBinData, coproBinCRC);
                    console.log("Coprocessor firmware update complete");
                }
                if ("esp" in jsonHdr["bins"]) {

                    console.log("Starting ESP firmware update...");
                    const espBin = jsonHdr["bins"]["esp"];
                    const espBinOffset = espBin["offset"];
                    const espBinLength = espBin["len"];
                    const espBinData = fileByteArray.subarray(strLen + 1 + espBinOffset, strLen + 1 + espBinOffset + espBinLength);
                    const espBinCRC = espBin["crc"];
                    await this.doOTA(espBinData, false);
                }
            }

        } catch (e) {
            // this.state.error = "Invalid .rsbin file";
            dialog.showErrorBox('Error', 'Invalid .rsbin file');
            this.updateUI();
        }
    }

    async doOTA(binArrayBuffer, encrypted) {

        this.state.otaState = "preparing";
        this.updateUI();

        // console.log(" ###### MARK ######    Waiting for traffic to stop...");

        // // delay 1 sec
        // await new Promise(resolve => setTimeout(resolve, 8000));

        console.log("Sending OTA start request...");

        const binLen = binArrayBuffer.byteLength;
        const startReq = {
            method: "ota.start",
            params: {
                size: binLen
            }
        };
        const rsp = await this.sendJSONAndWaitForReply(startReq);
        if ("error" in rsp) {
            this.state.error = "ERROR: " + rsp["error"]["msg"] + " (" + rsp["error"]["code"] + ")";
            this.updateUI();
            return;
        }

        console.log("Start OTA response: " + JSON.stringify(rsp));

        const maxChunkSize = rsp["result"]["chunkSize"];
        console.log("Starting OTA for binary of size " + binLen + " with chunk size " + maxChunkSize + " bytes");

        this.state.otaState = "updating";
        this.updateUI();

        let offset = 0;
        while (offset < binLen) {

            const chunkSize = offset + maxChunkSize < binLen ? maxChunkSize : binLen - offset;
            const binFragment = binArrayBuffer.subarray(offset, offset + chunkSize);

            const binMsg = new Uint8Array(chunkSize + 4);
            let offset16Byte = offset / 16;
            binMsg[0] = encrypted ? 1 : 0;  // first byte is "domain": 0 for unencrypted, 1 for encrypted
            binMsg[1] = offset16Byte & 0xFF;
            binMsg[2] = (offset16Byte >> 8) & 0xFF;
            binMsg[3] = (offset16Byte >> 16) & 0xFF;
            binMsg.set(binFragment, 4);

            await this.sendBinaryData(binMsg);

            offset = offset + chunkSize;

            this.state.otaPctComplete = 100 * offset / binLen;
            this.updateUI();
        }

        const finishReq = {
            method: "ota.finish"
        };
        const finishResult = await this.sendJSONAndWaitForReply(finishReq);
        if ("error" in finishResult) {
            this.state.error = "Firmware validation failed. Corrupt firmware file?";
            this.updateUI();
            return;
        }

        this.state.otaState = "rebooting";
        this.updateUI();

        const rebootReq = {
            method: "ota.reboot"
        };
        await this.sendJSONAndWaitForReply(rebootReq);

        // device will reboot soon, where we'll get a disconnection callback and trigger scanning again to connect and finalize update
    }

    async doCoproOTA(binArrayBuffer, binCRC) {

        this.state.coproOtaState = "preparing";
        this.updateUI();

        const binLen = binArrayBuffer.byteLength;
        const startReq = {
            method: "ota.startcpfwdl",
            params: {
                size: binLen,
                crc: binCRC
            }
        };
        const rsp = await this.sendJSONAndWaitForReply(startReq);
        if ("error" in rsp) {
            this.state.error = "ERROR: " + rsp["error"]["msg"] + " (" + rsp["error"]["code"] + ")";
            this.updateUI();
            return;
        }

        const maxChunkSize = rsp["result"]["chunkSize"];
        console.log("Starting coprocessor OTA for binary of size " + binLen + " with chunk size " + maxChunkSize + " bytes");

        this.state.coproOtaState = "download";
        this.updateUI();

        let offset = 0;
        while (offset < binLen) {

            const chunkSize = offset + maxChunkSize < binLen ? maxChunkSize : binLen - offset;
            const binFragment = binArrayBuffer.subarray(offset, offset + chunkSize);

            const binMsg = new Uint8Array(chunkSize + 4);
            let offset16Byte = offset / 16;
            binMsg[0] = 2;  // domain id set to 2 for coprocessor firmware update
            binMsg[1] = offset16Byte & 0xFF;
            binMsg[2] = (offset16Byte >> 8) & 0xFF;
            binMsg[3] = (offset16Byte >> 16) & 0xFF;
            binMsg.set(binFragment, 4);

            await this.sendBinaryData(binMsg);

            offset = offset + chunkSize;

            this.state.otaPctComplete = 100 * offset / binLen;
            this.updateUI();
        }

        const finishReq = {
            method: "ota.startcpfwinstall"
        };
        const finishResult = await this.sendJSONAndWaitForReply(finishReq);
        if ("error" in finishResult) {
            this.state.error = "Firmware validation failed. Potentially corrupt firmware file.";
            this.updateUI();
            return;
        }

        // Wait for the installation to complete
        await this.awaitInstallCompletion(binLen);
    }

    async awaitInstallCompletion(binLen) {
        this.state.coproOtaState = "installStart";
        this.state.otaPctComplete = 0;
        this.updateUI();

        const installStatusReq = {
            method: "ota.cpinstprog"
        };

        while (true) {
            await new Promise(resolve => setTimeout(resolve, 250));
            console.log("Requesting copro install status...");

            const installStatus = await this.sendJSONAndWaitForReply(installStatusReq);
            if ("error" in installStatus) {
                this.state.error = "Error installing firmware: " + installStatus["error"]["message"];
                this.updateUI();
                throw new Error(this.state.error);
            }

            const bytesWritten = installStatus["result"]["bytesWritten"];
            this.state.otaPctComplete = 100 * bytesWritten / binLen;
            const phase = installStatus["result"]["phase"];

            if (phase === "startingBootloader") {
                this.state.coproOtaState = "bootloader";
            } else if (phase === "writing") {
                this.state.coproOtaState = "installWriting";
            } else if (phase === "finalizing") {
                this.state.coproOtaState = "finalizing";
            } else if (phase === "done") {
                console.log("Copro OTA reported done");
                this.state.coproOtaState = "done";
                this.updateUI();
                return;
            }
            this.updateUI();
        }
    }

    generateUUID()
    {
        let uuid = '';
        for (let i = 0; i < 4; i++) {
            uuid += Math.floor((1 + Math.random()) * 0x100000000).toString(16).substring(1);
        }
        return uuid;
    }

    getDateTimeString()
    {
        const currentDate = new Date();
        const year = currentDate.getFullYear();
        const month = String(currentDate.getMonth() + 1).padStart(2, '0');
        const day = String(currentDate.getDate()).padStart(2, '0');
        const hours = String(currentDate.getHours()).padStart(2, '0');
        const minutes = String(currentDate.getMinutes()).padStart(2, '0');
        const seconds = String(currentDate.getSeconds()).padStart(2, '0');

        return `${year}${month}${day}${hours}${minutes}${seconds}`;
    }

    async collectDiagnostics()
    {
        const pctCompleteAfterSummary = 5;
        const pctCompleteAfterCurrentBootStatus = 20;
        const pctCompleteAfterCurrentBootLogs = 40;
        const pctCompleteAfterCollection = 100;

        this.state.diagState = "summary";
        this.state.diagPctComplete = 0.0;
        this.updateUI();

        // first get the crash summary to get the chronologically ordered (newest to oldest) valid crash report indices
        const crashSummaryReq = {
            method: "diag.summary"
        };
        let rsp = await this.sendJSONAndWaitForReply(crashSummaryReq);
        if ("error" in rsp) {
            console.error("Get crash data summary error: " + rsp["error"]["message"]);
            return;
        }
        this.state.diagPctComplete = pctCompleteAfterSummary;
        this.updateUI();

        const crashSummary = rsp["result"];
        const crashIndicesList = crashSummary["ids"];
        const deviceSerial = this.state.deviceInfo.serial;
        const totalCrashes = crashSummary["crashTot"];
        const deviceLifetimeCrashes = crashSummary["lifetc"];

        // create a root tmp working dir we'll create our crash directory tree inside
        const rootCrashFolderName = `rsdiag-${deviceSerial}-${this.getDateTimeString()}`;
        const rootCrashFolderPath = `${this.diagnosticsTempFolder}/${rootCrashFolderName}`;

        if (fs.existsSync(rootCrashFolderPath)){
            fs.rmSync(rootCrashFolderPath, { recursive: true, force: true });
        }
        fs.mkdirSync(rootCrashFolderPath);

        this.state.diagState = "collecting";

        this.state.diagStateDesc = `Collecting current status...`;
        this.updateUI();

        // request the current status JSON of read-only system attributes
        const getStatsReq = {
            method: "diag.getStatus"
        };
        rsp = await this.sendJSONAndWaitForReply(getStatsReq);
        if ("error" in rsp) {
            console.error("Get status error: " + rsp["error"]["message"]);
        } else {
            const statusJSON = rsp["result"]["status"];
            fs.writeFileSync(rootCrashFolderPath + '/status.json', JSON.stringify(statusJSON, null, 2), 'utf8');
        }
        this.state.diagPctComplete = pctCompleteAfterCurrentBootStatus;
        this.state.diagStateDesc = `Collecting current logs...`;
        this.updateUI();

        // request the current logs
        const getLogReq = {
            method: "diag.getLog"
        };
        rsp = await this.sendJSONAndWaitForReply(getLogReq);
        if ("error" in rsp) {
            console.error("Get log error: " + rsp["error"]["message"]);
        } else {
            const logString = rsp["result"]["log"];
            fs.writeFileSync(rootCrashFolderPath + '/log.txt', logString, 'utf8');
        }

        this.state.diagPctComplete = pctCompleteAfterCurrentBootLogs;

        if (totalCrashes) {

            this.state.diagPctComplete = pctCompleteAfterCurrentBootLogs;

            const perCrashPct = (pctCompleteAfterCollection - pctCompleteAfterCurrentBootLogs) / crashIndicesList.length;

            // loop over all the valid crash indices getthing the crash info and core dump for each
            for (let i = 0; i < crashIndicesList.length; i++) {
                const crashStartProgress = this.state.diagPctComplete;

                this.state.diagStateDesc = `Collecting crash ${i+1} of ${crashIndicesList.length}`;
                this.updateUI();

                // create the subfolder for this report
                const crashFolderPath = `${rootCrashFolderPath}/crash-${crashIndicesList[i]}`;
                fs.mkdirSync(crashFolderPath);

                // request the crash info JSON file
                const getCrashDataReq = {
                    method: "diag.getCrashData",
                    params: {
                        id: crashIndicesList[i]
                    }
                };
                try {
                    rsp = await this.sendJSONAndWaitForReply(getCrashDataReq);
                } catch (error) {
                    console.error("Get crash data error: " + error.message);
                    fs.writeFileSync(crashFolderPath + '/crash-info.err.txt', error.message, 'utf8');
                    rsp = {error: {message: error.message}};
                }
                if ("error" in rsp) {
                    if (!fs.existsSync(crashFolderPath + '/crash-info.err.txt')) {
                        console.error("Get crash data error: " + rsp["error"]["message"]);
                        fs.writeFileSync(crashFolderPath + '/crash-info.err.txt', rsp["error"]["message"], 'utf8');
                    }
                } else {
                    const crashInfo = rsp["result"]["info"];
                    fs.writeFileSync(crashFolderPath + '/crash-info.json', JSON.stringify(crashInfo), 'utf8');
                }

                const crashInfoProgressShare = 0.2;

                // crash JSON accounts for ~20% of each crashes progress
                this.state.diagPctComplete += crashInfoProgressShare * perCrashPct;

                // request the core dump
                const getCoreDumpReq = {
                    method: "diag.getCrashCore",
                    params: {
                        id: crashIndicesList[i]
                    }
                };
                const coreProgressShare = 1 - crashInfoProgressShare;
                const coreDumpPromise = this.beginCoreDumpTransfer(0);
                try {
                    rsp = await this.sendJSONAndWaitForReply(getCoreDumpReq);
                    if ("error" in rsp) {
                        throw new Error(rsp["error"]["message"]);
                    }

                    const expectedSize = rsp["result"]["size"];
                    this.coreDumpTransfer.progressPerByte = expectedSize > 0
                        ? coreProgressShare * perCrashPct / expectedSize
                        : 0;
                    this.state.diagPctComplete += this.coreDumpTransfer.progressPerByte *
                        this.coreDumpTransfer.receivedBytes;
                    console.log("Receiving core dump of size " + expectedSize);
                    this.setCoreDumpExpectedSize(expectedSize);

                    const coreDumpData = await coreDumpPromise;
                    console.log(`Finished receiving crash ${crashIndicesList[i]}`);
                    fs.writeFileSync(crashFolderPath + '/dump.core', coreDumpData, 'binary');
                } catch (error) {
                    this.abortCoreDumpTransfer(error);
                    coreDumpPromise.catch(() => {});
                    console.error("Get core dump error: " + error.message);
                    fs.writeFileSync(crashFolderPath + '/dump.core.err.txt', error.message, 'utf8');
                }

                this.state.diagPctComplete = crashStartProgress + perCrashPct;
                this.updateUI();
            }
        }
        // no crashes to collect, just current logs and info
        else {
            this.state.diagPctComplete = 100;
            this.updateUI();
        }

        this.state.diagState = "customerInfo";
        this.updateUI();

        const customerData = await new Promise((resolve, reject) => {
                this.customerInfoResolve = resolve;
                this.customerInfoReject = reject;
            })
            .catch((error) => {
            });

        if (!customerData) {
            console.log("No customer info, returning");
            fs.rmSync(rootCrashFolderPath, { recursive: true, force: true });
            this.state.diagState = "idle";
            this.updateUI();
            return;
        }

        // add any additional fields to customer data JSON then save at top level
        const now  =  new Date();
        customerData["date"] = date.format(now,'YYYY-MM-DD HH:mm:ss');
        console.log("Date: " + customerData["date"]);
        fs.writeFileSync(rootCrashFolderPath + '/info.json', JSON.stringify(customerData), 'utf8');

        this.state.diagState = "compressing";
        this.updateUI();

        // Zip the crash folder.
        const zipFilename = rootCrashFolderPath + '.zip';
        try {
            await new Promise((resolve, reject) => {
                const output = fs.createWriteStream(zipFilename);
                const archive = archiver('zip');

                output.on('close', resolve);
                output.on('error', reject);
                archive.on('error', reject);
                archive.pipe(output);
                archive.directory(rootCrashFolderPath, false);
                archive.finalize().catch(reject);
            });

            console.log("Wrote zip file to " + zipFilename + " of size " + fs.statSync(zipFilename).size + " bytes.");
            fs.rmSync(rootCrashFolderPath, { recursive: true, force: true });

            this.state.diagPctComplete = 100;
            this.state.diagState = "saving";
            this.updateUI();

            const saveResult = await dialog.showSaveDialog(mainWindow, {
                title: 'Save Diagnostic Report',
                defaultPath: path.join(app.getPath('documents'), path.basename(zipFilename)),
                filters: [{ name: 'ZIP files', extensions: ['zip'] }]
            });

            if (saveResult.canceled || !saveResult.filePath) {
                console.log("Diagnostics save cancelled");
                this.finishDiagnostics();
                return;
            }

            const destinationPath = saveResult.filePath.toLowerCase().endsWith('.zip')
                ? saveResult.filePath
                : saveResult.filePath + '.zip';
            await fs.promises.copyFile(zipFilename, destinationPath);
            console.log("Saved diagnostics to " + destinationPath);
            this.state.diagState = "complete";
            this.updateUI();

            await new Promise(resolve => setTimeout(resolve, 1500));
            this.finishDiagnostics();
        } catch (error) {
            console.error("Failed to save diagnostics: ", error);
            this.state.error = "Failed to save diagnostics: " + error.message;
            this.finishDiagnostics();
        } finally {
            fs.rmSync(rootCrashFolderPath, { recursive: true, force: true });
            fs.rmSync(zipFilename, { force: true });
        }
    }

    finishDiagnostics()
    {
        this.state.diagState = "idle";
        this.state.diagStateDesc = "";
        this.state.diagPctComplete = 0;
        this.updateUI();
        mainWindow.webContents.send('diagnostics-finished');
    }

    async customerInfoInputFinished(data)
    {
        this.customerInfoResolve(data);
    }
    async customerInfoInputCancelled(data)
    {
        if (this.customerInfoReject) {
            this.customerInfoReject(data);
        }
    }

    async setSetting(key, value)
    {
        if (!this.state.startup_exchange_complete) {
            return {error: {message: "Startup exchange not complete"}};
        }

        const req = {
            method: "settings.set",
            params: {
                key: key,
                value: value
            }
        };
        return this.sendJSONAndWaitForReply(req);
    }

    async factoryReset()
    {
        this.state.factoryResetState = "resetting";
        this.updateUI();

        const req = {
            method: "factoryReset.trigger"
        };
        await this.sendJSONAndWaitForReply(req);

        this.state.factoryResetState = "rebooting";
        this.updateUI();

        await new Promise(resolve => setTimeout(resolve, 1500));

        const rebootReq = {
            method: "device.reboot"
        };
        await this.sendJSONAndWaitForReply(rebootReq);
    }

    async setHostId(idIndex)
    {
        console.log("Update Host ID triggered for index " + idIndex);
        console.log("Host ID: " + this.state.supportedHosts[idIndex][0]);
        console.log("Host name: " + this.state.supportedHosts[idIndex][1]);

        this.state.hostChangeState = "changing";
        this.updateUI();

        const req = {
            method: "rs1.setHost",
            params: {
                id: this.state.supportedHosts[idIndex][0]
            }
        };
        await this.sendJSONAndWaitForReply(req);

        this.state.hostChangeState = "done";
        this.updateUI();

        console.log("Host ID set!");
    }

    async pollStatus() {
        const attValsReq = { method: "status.getAll" };
        const attValsRsp = await this.sendJSONAndWaitForReply(attValsReq);
        this.state.statusAttrValues = attValsRsp.result["status"];
        this.updateUI();
    }

    tabIdSelected(tabId) {
        this.tabId = tabId;
        if (tabId == "tabContentMonitor") {
            this.startStatusPolling();
        } else {
            this.stopStatusPolling();
        }
    }

    startStatusPolling() {
        if (this.statusPolling || !this.state.startup_exchange_complete) return;
        console.log("Starting status polling");
        this.statusPolling = true;
        this.scheduleStatusPoll();
    }

    scheduleStatusPoll() {
        if (!this.statusPolling || this.statusPollTimer || this.statusPollInProgress) return;
        this.statusPollTimer = setTimeout(() => this.runStatusPoll(), STATUS_POLL_DELAY_MS);
    }

    async runStatusPoll() {
        this.statusPollTimer = null;
        if (!this.statusPolling || this.statusPollInProgress) return;

        if (this.state.connectionState != "connected") {
            this.stopStatusPolling();
            return;
        }

        this.statusPollInProgress = true;
        try {
            await this.pollStatus();
        } catch (error) {
            console.error("Failed to poll status: ", error);
        } finally {
            this.statusPollInProgress = false;
            this.scheduleStatusPoll();
        }
    }

    stopStatusPolling() {
        const wasActive = this.statusPolling || this.statusPollTimer || this.statusPollInProgress;
        this.statusPolling = false;
        if (this.statusPollTimer) {
            clearTimeout(this.statusPollTimer);
            this.statusPollTimer = null;
        }
        if (wasActive) {
            console.log("Stopping status polling");
        }
    }
}