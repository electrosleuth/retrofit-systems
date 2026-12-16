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
const axios = require('axios');
const date = require('date-and-time');

const SHOW_DEV_TOOLS = false;
const SHOW_DEVICE_ATTRIBUTES = true;
const GATT_WRITE_TIMEOUT_MS = 5000;
const JSON_RESPONSE_TIMEOUT_MS = 5000;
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

ipcMain.on('update-radio-model', (event, radio_id_list_index) => {
    ble.set_radio_id(radio_id_list_index)
    .catch(error => console.error("Failed to update radio model: ", error));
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

        this.crashUploadsFolder = `${this.appDataPath}/cr2-uploads`;
        if (!fs.existsSync(this.crashUploadsFolder)){
            fs.mkdirSync(this.crashUploadsFolder);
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

                this.binaryChar.on('data', async (data) => {

                    // get the offset of this chunk
                    const offset = data[1] | (data[2] << 8) | (data[3] << 16) | (data[4] << 24);

                    // Extract a subarray of the data payload after the header
                    const payload = data.subarray(5);

                    // Append the new value to the receiving data buffer
                    if (!this.receivingData) {
                        console.log("WTF doesn't exist");
                    }
                    const newLength = this.receivingData.length + payload.length;
                    const newReceivingData = new Uint8Array(newLength);
                    newReceivingData.set(this.receivingData);
                    newReceivingData.set(payload, this.receivingData.length);
                    this.receivingData = newReceivingData;

                    this.state.diagPctComplete += this.coreDataRxPerByteProgressPct * payload.length;
                    this.updateUI();

                    console.log("Received domain: " + data[0] + " offset: " + offset + " bin data bytes: " + data.byteLength + " total bytes received: " + this.receivingData.length);

                    if (this.receivingData.length == this.receivingCoreDumpSize) {
                        this.coreDumpRcvResolve("done");
                    }
                });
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

                const sup_radio_ids_req = {
                    method: "rs1.getSupRadIDs"
                };
                return this.sendJSONAndWaitForReply(sup_radio_ids_req);
            })
            .then( sup_rad_ids => {

                // save sup_rad_ids.result["ids"] to this.state.supported_radio_ids if it exists
                if (sup_rad_ids && sup_rad_ids.result && ("ids" in sup_rad_ids.result)) {
                    // console.log(sup_rad_ids.result["ids"]);
                    this.state.supported_radio_ids = sup_rad_ids.result["ids"];
                }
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

        this.delayRetryingUploads = false;
        if (this.state.diagPendingUploads > 0) {
            this.attemptCrashReportsUpload();
        }
    }

    recoverFromDisconnect(peripheral)
    {
        if (this.peripheral !== peripheral) {
            return;
        }

        this.stopStatusPolling();
        this.rejectPendingJSONRequest(new Error("BLE device disconnected"));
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
            supported_radio_ids: null,
            otaState: "idle",
            coproOtaState: "idle",
            radModChgState: "idle",
            otaPctComplete: 0.0,
            diagState: "idle",
            diagStateDesc: "",
            diagPctComplete: 0.0,
            diagPendingUploads: this.getNumCrashReportsToUpload(),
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
        const rootCrashFolderName = `cr2-${deviceSerial}-${deviceLifetimeCrashes}-${this.getDateTimeString()}`;
        const rootCrashFolderPath = `${this.crashUploadsFolder}/${rootCrashFolderName}`;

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
                rsp = await this.sendJSONAndWaitForReply(getCrashDataReq);
                if ("error" in rsp) {
                    console.error("Get crash data error: " + rsp["error"]["message"]);
                }
                const crashInfo = rsp["result"]["info"];
                fs.writeFileSync(crashFolderPath + '/crash-info.json', JSON.stringify(crashInfo), 'utf8');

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
                rsp = await this.sendJSONAndWaitForReply(getCoreDumpReq);
                if ("error" in rsp) {
                    console.error("Get core dump request error: " + rsp["error"]["message"]);
                    this.state.diagPctComplete += (1 - crashInfoProgressShare) * perCrashPct;
                    this.updateUI();
                    fs.writeFileSync(crashFolderPath + '/dump.core.err.txt', rsp["error"]["message"], 'utf8');
                } else {

                    this.receivingData = new Uint8Array();
                    this.receivingCoreDumpSize = rsp["result"]["size"];
                    this.coreDataRxPerByteProgressPct = (1 - crashInfoProgressShare) * perCrashPct / this.receivingCoreDumpSize;
                    console.log("Receiving core dump of size " + this.receivingCoreDumpSize);

                    this.coreDumpPromise = new Promise((resolve, reject) => {
                        this.coreDumpRcvResolve = function() { resolve() };
                        this.coreDumpRcvReject = function() { reject() };
                    })
                    .then(
                        result => console.log('Coredump promise succeeded!'),
                        error => console.log('Coredump promise FAILED')
                    );
                    await this.coreDumpPromise;

                    const coreDumpData = this.receivingData;

                    console.log(`Finished receiving crash ${crashIndicesList[i]}`);
                    fs.writeFileSync(crashFolderPath + '/dump.core', coreDumpData, 'binary');
                }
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

        // zip the crash folder
        const zipFilename = rootCrashFolderPath + '.zip';
        var output = fs.createWriteStream(zipFilename);
        var archive = archiver('zip');
        archive.pipe(output);
        archive.directory(rootCrashFolderPath, false);
        archive.finalize();

        // Wait for the zip file to be written to disk, then upload it to S3
        output.on('close', async() => {

            console.log("Wrote zip file to " + zipFilename + " of size " + fs.statSync(zipFilename).size + " bytes, uploading to S3 bucket...");

            // delete the uncompressed folder
            fs.rmSync(rootCrashFolderPath, { recursive: true, force: true });

            // have the DUT generate a signature that the server will use to verify authenticity
            const getSigReq = {
                method: "diag.genSig"
            };
            const genSigRsp = await this.sendJSONAndWaitForReply(getSigReq);
            console.log(genSigRsp);
            if ("error" in genSigRsp) {
                this.state.error = "ERROR: " + genSigRsp["error"]["msg"] + " (" + genSigRsp["error"]["code"] + ")";
                this.updateUI();
                return;
            }

            // save the signature to disk in case we are offline and will need it later
            fs.writeFileSync(rootCrashFolderPath + '.sig', JSON.stringify(genSigRsp["result"]), 'utf8');

            console.log("Resolving google to check for internet...");
            let internetAvailable = await this.internetAvailable();

            console.log("Internet connected: " + internetAvailable);

            if (!internetAvailable) {
                this.state.diagState = "offline";
                this.state.diagPendingUploads = this.getNumCrashReportsToUpload();
                this.updateUI();
                this.attemptCrashReportsUpload();
                return;
            }

            this.state.diagState = "uploading";
            this.updateUI();

            await this.attemptCrashReportsUpload();
        });
    }

    async internetAvailable()
    {
        return !!await require('dns').promises.resolve('google.com').catch(()=>{});
    }

    async uploadCR2WithSignature(cr2FilePath, challenge, signature)
    {
        const { cr2Dir, cr2ZipName } = path.parse(cr2FilePath);
        const params = {
            challenge: challenge,
            signature: signature,
            uuid: path.basename(cr2FilePath)
        };
        console.log(params);

        // hit our endpoint to generate an upload URL for our S3 bucket
        await axios.get('https://t447nh735g.execute-api.us-east-1.amazonaws.com/get-cr2-upload-url', {
            params: params
            })
            .then((response) => {
                const uploadUrl = response["data"]["url"];
                console.log("Upload URL: " + uploadUrl);

                // and do the upload
                const options = {
                    headers: {
                        'Content-Type': 'application/octet-stream',
                        'Content-Length': fs.statSync(cr2FilePath).size,
                    }
                };
                const fileStream = fs.createReadStream(cr2FilePath);
                return axios.put(uploadUrl, fileStream, options);
            })
            .then(response => {
                console.log(response.status);
                this.state.diagState = "complete";
                this.updateUI();
            })
    }

    getNumCrashReportsToUpload()
    {
        let cr2Count = 0;
        try {
            const files = fs.readdirSync(this.crashUploadsFolder);
        
            for (const file of files) {
                const filePath = path.join(this.crashUploadsFolder, file);

                if (path.extname(filePath) != '.zip') {
                    continue;
                }
                const { dir, name } = path.parse(filePath);
                const fileWithoutExt = path.join(dir, name);
                const sigFilePath = fileWithoutExt + '.sig';
                if (fs.existsSync(sigFilePath)) {
                    cr2Count++;
                }
            }
        } catch (err) {
        }
        return cr2Count;
    }

    async uploadCrashReports()
    {
        try {
            const files = fs.readdirSync(this.crashUploadsFolder);
        
            for (const file of files) {
                const filePath = path.join(this.crashUploadsFolder, file);

                if (path.extname(filePath) != '.zip') {
                    continue;
                }

                const { dir, name } = path.parse(filePath);
                const fileWithoutExt = path.join(dir, name);
                const sigFilePath = fileWithoutExt + '.sig';

                const sigExists = fs.existsSync(sigFilePath);

                if (sigExists) {
                    const sigData = JSON.parse(fs.readFileSync(sigFilePath));
                    console.log("Sig data " + sigData + "zip file path: " + filePath);
                    await this.uploadCR2WithSignature(filePath, sigData["challenge"], sigData["signature"]);

                    fs.rmSync(filePath);
                    fs.rmSync(sigFilePath);

                    this.state.diagPendingUploads = this.getNumCrashReportsToUpload();
                    this.updateUI();
                } else {
                    fs.rmSync(filePath);
                }
            }
        } catch (err) {
            console.error(err);
        }
    }

    async delayDiagIdleState()
    {
        await new Promise(resolve => setTimeout(resolve, 1500));
        this.state.diagState = "idle";
        this.updateUI();
    }

    async attemptCrashReportsUpload()
    {
        if (!this.delayRetryingUploads) {
            this.delayRetryingUploads = true;

            this.internetAvailable()
                .then(internetAvail => {
                    if (internetAvail) {
                        console.log("Internet became available, attempting uploads...");
                        return this.uploadCrashReports();
                    } else {
                        console.log("Internet unavailable, delaying upload attempt");
                        return new Promise(resolve => setTimeout(resolve, 5000));
                    }
                })
                .then( _ => {
                    this.delayRetryingUploads = false;
                    if (this.getNumCrashReportsToUpload() > 0) {
                        this.attemptCrashReportsUpload();
                    } else {
                        this.delayDiagIdleState();
                    }
                });
        }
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
            method: "ota.reboot"
        };
        await this.sendJSONAndWaitForReply(rebootReq);
    }

    async set_radio_id(id_index)
    {
        console.log("Update Radio ID triggered to index " + id_index);
        console.log("Radio ID: " + this.state.supported_radio_ids[id_index][0]);
        console.log("Model name: " + this.state.supported_radio_ids[id_index][1]);

        this.state.radModChgState = "changing";
        this.updateUI();

        const req = {
            method: "rs1.setRadID",
            params: {
                id: this.state.supported_radio_ids[id_index][0]
            }
        };
        await this.sendJSONAndWaitForReply(req);

        this.state.radModChgState = "done";
        this.updateUI();

        console.log("Radio ID set!");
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