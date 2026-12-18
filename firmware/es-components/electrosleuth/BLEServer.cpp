//
//  Created by Jay Coggin on 11/3/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "bluetooth/BLEServer.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_gatt_common_api.h"
#include "esp_gap_ble_api.h"
#include "esp_gatts_api.h"
#include "esp_mac.h"
#include "utility/Timer.h"

#include "electrosleuth/LogTags.h"

#include <memory>
#include <string>

namespace es {
namespace ble {

using namespace std;

static constexpr uint8_t kProfileIndex_Main = 0;
static constexpr uint8_t kServiceInstanceId = 0;

static constexpr uint16_t kGATTTablePrimaryServiceUUID  = ESP_GATT_UUID_PRI_SERVICE;
static constexpr uint16_t kGATTTableCharDeclUUID        = ESP_GATT_UUID_CHAR_DECLARE;
static constexpr uint16_t kGATTTableCharClientConfUUID  = ESP_GATT_UUID_CHAR_CLIENT_CONFIG;
static constexpr uint8_t  kGATTTableCharPropWN          = ESP_GATT_CHAR_PROP_BIT_WRITE | ESP_GATT_CHAR_PROP_BIT_INDICATE;
static constexpr uint16_t kRequestedMTUBytes            = 512;

class Server;

std::unique_ptr<Server> sServer = nullptr;


/* Attributes State Machine */
enum
{
    IDX_SVC,
    IDX_CHAR_A,
    IDX_CHAR_VAL_A,
    IDX_CHAR_CFG_A,

    IDX_CHAR_B,
    IDX_CHAR_VAL_B,
    IDX_CHAR_CFG_B,

    HRS_IDX_NB,
};

class Server
{
public:
    Server(Config const& conf)
    : mConfig(conf)
    {
        mState.maxMessageSize = 0;
    }

    void start()
    {
        elogi(kBLELogTag, "BLE server starting");

        esp_bd_addr_t bleAddress;
        ESP_ERROR_CHECK(esp_read_mac(bleAddress, ESP_MAC_BT));
        bleAddress[0] = (bleAddress[0] & 0x3f) | 0xc0;
        ESP_ERROR_CHECK(esp_ble_gap_set_rand_addr(bleAddress));
        elogi(kBLELogTag, "Using static random BLE address {:02X}:{:02X}:{:02X}:{:02X}:{:02X}:{:02X}",
            bleAddress[0], bleAddress[1], bleAddress[2], bleAddress[3], bleAddress[4], bleAddress[5]);

        ESP_ERROR_CHECK(esp_ble_gatts_register_callback([](esp_gatts_cb_event_t event, esp_gatt_if_t gatts_if, esp_ble_gatts_cb_param_t *param) {
            sServer->onGATTServerEvent(event, gatts_if, param);
        }));

        ESP_ERROR_CHECK(esp_ble_gap_register_callback([](esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param) {
            sServer->onGAPEvent(event, param);
        }));

        ESP_ERROR_CHECK(esp_ble_gatts_app_register(kProfileIndex_Main));
        ESP_ERROR_CHECK(esp_ble_gatt_set_local_mtu(kRequestedMTUBytes));
    }

    void startAdvertising()
    {
        elogi(kBLELogTag, "Starting advertising");
        esp_ble_adv_params_t advParams = {
            // advertising intervals in units of 0.625ms. Setting too low causes audible coex issues to the downlink audio
            // (distortion) when running BT classic in an HFP session

            // HFP safe
            // .adv_int_min         = 80,      // 50ms
            // .adv_int_max         = 160,     // 100ms

            // faster-connecting if not using HFP
            .adv_int_min         = 40,     // 25ms
            .adv_int_max         = 80,     // 50ms
            .adv_type            = ADV_TYPE_IND,
            .own_addr_type       = BLE_ADDR_TYPE_RANDOM,
            .peer_addr           = {0},
            .peer_addr_type      = BLE_ADDR_TYPE_PUBLIC,
            .channel_map         = ADV_CHNL_ALL,
            .adv_filter_policy   = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY,
        };
        ESP_ERROR_CHECK(esp_ble_gap_start_advertising(&advParams));
    }

    void onGAPEvent(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param)
    {
        elogt(kBLELogTag, "BLE GAP event: {}", (int32_t)event);

        switch (event) {
            case ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT:
            {
                startAdvertising();
                break;
            }
            case ESP_GAP_BLE_ADV_START_COMPLETE_EVT:
                /* advertising start complete event to indicate advertising start successfully or failed */
                if (param->adv_start_cmpl.status != ESP_BT_STATUS_SUCCESS) {
                    eloge(kBLELogTag, "Advertising start failed: {}", (int32_t)param->adv_start_cmpl.status);
                }else{
                    elogi(kBLELogTag, "Advertising started successfully");
                }
                break;
            case ESP_GAP_BLE_UPDATE_CONN_PARAMS_EVT:
                elogi(kBLELogTag, "Connection params update: status={} min_int={} max_int={} conn_int={} latency={} timeout={}",
                    (int32_t)param->update_conn_params.status,
                    param->update_conn_params.min_int,
                    param->update_conn_params.max_int,
                    param->update_conn_params.conn_int,
                    param->update_conn_params.latency,
                    param->update_conn_params.timeout);
                break;
            default:
                break;
        }
    }

    void onGATTServerEvent(esp_gatts_cb_event_t event, esp_gatt_if_t gatts_if, esp_ble_gatts_cb_param_t *param)
    {
        // elogd(kBLELogTag, "GATT event: {} if: {}", (int32_t)event, (int32_t)gatts_if);
        switch (event) {
            case ESP_GATTS_REG_EVT:
            {   
                ESP_ERROR_CHECK(esp_ble_gap_set_device_name(mConfig.deviceName.c_str()));

                // declare our advertising data
                static esp_ble_adv_data_t advData = {
                    .set_scan_rsp        = false,
                    .include_name        = false,
                    .include_txpower     = false,
                    .min_interval        = 0x0006, //slave connection min interval, Time = min_interval * 1.25 msec
                    .max_interval        = 0x0020, //slave connection max interval, Time = max_interval * 1.25 msec
                    .appearance          = 0x00,
                    .manufacturer_len    = 0,    //TEST_MANUFACTURER_DATA_LEN,
                    .p_manufacturer_data = NULL, //test_manufacturer,
                    .service_data_len    = 0,
                    .p_service_data      = NULL,
                    .service_uuid_len    = sizeof(mConfig.serviceUUID),
                    .p_service_uuid      = mConfig.serviceUUID,
                    .flag = (ESP_BLE_ADV_FLAG_GEN_DISC),
                };

                // register the advertising data
                ESP_ERROR_CHECK(esp_ble_gap_config_adv_data(&advData));

                /* Full Database Description - Used to add attributes into the database */
                esp_gatts_attr_db_t const gatt_db[HRS_IDX_NB] =
                {
                    // Service Declaration
                    [IDX_SVC]        =
                    {{ESP_GATT_AUTO_RSP}, {ESP_UUID_LEN_16, (uint8_t *)&kGATTTablePrimaryServiceUUID, ESP_GATT_PERM_READ,
                    sizeof(mConfig.serviceUUID), sizeof(mConfig.serviceUUID), (uint8_t *)mConfig.serviceUUID}},

                    // JSONRPC IO Characteristic Declaration - write and notify properties */
                    [IDX_CHAR_A]     =
                    {{ESP_GATT_AUTO_RSP}, {ESP_UUID_LEN_16, (uint8_t *)&kGATTTableCharDeclUUID, ESP_GATT_PERM_READ,
                    sizeof(uint8_t), sizeof(uint8_t), (uint8_t *)&kGATTTableCharPropWN}},

                    /* JSONRPC IO Characteristic Value */
                    [IDX_CHAR_VAL_A] =
                    {{ESP_GATT_AUTO_RSP}, {sizeof(mConfig.characteristicUUID_JSONRPC), mConfig.characteristicUUID_JSONRPC, ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
                    sizeof(mJSONRPCCharValueBuffer), sizeof(mJSONRPCCharValueBuffer), mJSONRPCCharValueBuffer}},

                    /* JSONRPC IO Configuration Descriptor */
                    [IDX_CHAR_CFG_A]  =
                    {{ESP_GATT_AUTO_RSP}, {ESP_UUID_LEN_16, (uint8_t *)&kGATTTableCharClientConfUUID, ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
                    sizeof(mJSONRPCCharClientConfig), sizeof(mJSONRPCCharClientConfig), (uint8_t *)mJSONRPCCharClientConfig}},

                    // Binary IO Characteristic Declaration - write and notify properties */
                    [IDX_CHAR_B]     =
                    {{ESP_GATT_AUTO_RSP}, {ESP_UUID_LEN_16, (uint8_t *)&kGATTTableCharDeclUUID, ESP_GATT_PERM_READ,
                    sizeof(uint8_t), sizeof(uint8_t), (uint8_t *)&kGATTTableCharPropWN}},

                    /* Binary IO Characteristic Value */
                    [IDX_CHAR_VAL_B] =
                    {{ESP_GATT_AUTO_RSP}, {sizeof(mConfig.characteristicUUID_Binary), mConfig.characteristicUUID_Binary, ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
                    sizeof(mBinaryCharValueBuffer), sizeof(mBinaryCharValueBuffer), mBinaryCharValueBuffer}},

                    /* Binary IO Configuration Descriptor */
                    [IDX_CHAR_CFG_B]  =
                    {{ESP_GATT_AUTO_RSP}, {ESP_UUID_LEN_16, (uint8_t *)&kGATTTableCharClientConfUUID, ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
                    sizeof(mBinaryCharClientConfig), sizeof(mBinaryCharClientConfig), (uint8_t *)mBinaryCharClientConfig}}
                };

                ESP_ERROR_CHECK(esp_ble_gatts_create_attr_tab(gatt_db, gatts_if, HRS_IDX_NB, kServiceInstanceId));

                elogt(kBLELogTag, "Registered adv data and attr table!");
                break;
            }
            case ESP_GATTS_START_EVT:
                elogi(kBLELogTag, "BLE service started. Status={}, service_handle={}", (int32_t)param->start.status, param->start.service_handle);
                break;
            case ESP_GATTS_CONNECT_EVT:
            {
                elogi(kBLELogTag, "GATT Connected! Interval = {} ({} ms) latency = {} timeout = {}",
                    (int32_t)param->connect.conn_params.interval, 1.25f * (float)param->connect.conn_params.interval, param->connect.conn_params.latency,
                    param->connect.conn_params.timeout);

                // try to update to our preferred connection interval
                esp_ble_conn_update_params_t conn_params;
                memcpy(conn_params.bda, param->connect.remote_bda, sizeof(esp_bd_addr_t));
                mRemoteConnId = param->connect.conn_id;
                mConnIdGATTIf = gatts_if;

                conn_params.min_int = 0x6;      // in units of 1.25ms
                conn_params.max_int = 0x20;     // in units of 1.25ms
                conn_params.latency = 0;

                // sets how many connection events we can miss before the remote considers us disconnected. In units of 10ms (?)
                // we want a lowish value here so that the desktop app quickly notices when we reboot for OTA or factory reset
                // 36 is the default value for iOS 16 on an iPhone 13 Pro

                // Note: changing this to 100 to get around the issue where starting OTA blocks the BLE task for awhile which was
                // causing disconnections. Ideally, we should dispatch the rx messages to a different task to be handled, then
                // we can revert this to 36 for snappier disconnect response. TODO
                conn_params.timeout = 100;

                //start sent the update connection parameters to the peer device.
                esp_ble_gap_update_conn_params(&conn_params);
                break;
            }
            case ESP_GATTS_MTU_EVT:
                // the max message size is always MTU size - 3 for some reason
                mState.maxMessageSize = param->mtu.mtu - 3;
                elogi(kBLELogTag, "MTU changed to {} bytes. Max message size is now {}", param->mtu.mtu, mState.maxMessageSize);
                break;
            case ESP_GATTS_READ_EVT:
                break;
            case ESP_GATTS_WRITE_EVT:
                if (!param->write.is_prep){
                    // the data length of gattc write  must be less than GATTS_DEMO_CHAR_VAL_LEN_MAX.
                    // elogi(kBLELogTag, "GATT_WRITE_EVT, handle = {}, value len {}, value :", param->write.handle, param->write.len);
                    // elogd_buf(kBLELogTag, param->write.value, param->write.len, "GATT write value");

                    if (mServiceHandleTable[IDX_CHAR_CFG_A] == param->write.handle && param->write.len == 2){

                        uint16_t descr_value = param->write.value[1]<<8 | param->write.value[0];
                        if (descr_value == 0x0002) {
                            elogi(kBLELogTag, "Indicate enabled for JSONRPC characteristic");
                            mJSONIndicateIface = gatts_if;
                            mJSONIndicateConnId = param->write.conn_id;

                        } else if (descr_value == 0x0000){
                            elogi(kBLELogTag, "Indicate disabled for JSONRPC characteristic");
                        } else{
                            eloge(kBLELogTag, "Unknown descr value");
                            elogd_buf(kBLELogTag, param->write.value, param->write.len, "Descriptor value");
                        }
                    }
                    else if (mServiceHandleTable[IDX_CHAR_CFG_B] == param->write.handle && param->write.len == 2){

                        uint16_t descr_value = param->write.value[1]<<8 | param->write.value[0];
                        if (descr_value == 0x0002) {
                            elogi(kBLELogTag, "Indicate enabled for binary characteristic");
                            mBinIndicateIface = gatts_if;
                            mBinIndicateConnId = param->write.conn_id;
                        } else if (descr_value == 0x0000){
                            elogi(kBLELogTag, "Indicate disabled for binary characteristic");
                        } else{
                            eloge(kBLELogTag, "Unknown descr value");
                            elogd_buf(kBLELogTag, param->write.value, param->write.len, "Descriptor value");
                        }
                    }
                    // client write of the characteristic value
                    else if (mServiceHandleTable[IDX_CHAR_VAL_A] == param->write.handle) {
                        std::string str((char*)param->write.value, param->write.len);
                        handleJSONRPCCharWrite(str);
                    } else if (mServiceHandleTable[IDX_CHAR_VAL_B] == param->write.handle) {
                        handleBinaryDataWrite(param->write.value, param->write.len);
                    }
                    /* send response when param->write.need_rsp is true*/
                    if (param->write.need_rsp){
                        esp_ble_gatts_send_response(gatts_if, param->write.conn_id, param->write.trans_id, ESP_GATT_OK, NULL);
                    }
                } else {
                    /* handle prepare write */
                    elogi(kBLELogTag, "handle prepare write");
                    // example_prepare_write_event_env(gatts_if, &prepare_write_env, param);
                }
                break;
            case ESP_GATTS_CONF_EVT:
                if (mCurrSendingBinFile &&
                    gatts_if == mBinIndicateIface &&
                    param->conf.conn_id == mBinIndicateConnId &&
                    param->conf.handle == mServiceHandleTable[IDX_CHAR_VAL_B]) {
                    sendNextBinaryFragment();
                } else if (mCurrSendingStr.size() &&
                           gatts_if == mJSONIndicateIface &&
                           param->conf.conn_id == mJSONIndicateConnId &&
                           param->conf.handle == mServiceHandleTable[IDX_CHAR_VAL_A]) {
                    sendNextJSONFragment();
                }
                break;
            case ESP_GATTS_DISCONNECT_EVT:
                if (mCurrSendingBinFile) {
                    mCurrSendingBinFile->close();
                    mCurrSendingBinFile = nullptr;
                }
                mState.maxMessageSize = 0;
                elogi(kBLELogTag, "ESP_GATTS_DISCONNECT_EVT, reason = 0x{}", (int32_t)param->disconnect.reason);

                // upon disconnection, we should start advertising again unless we've been intentionally disabled from doing so (BT classic coex issues)
                if (!mDisabled) {
                    startAdvertising();
                }
                break;
            case ESP_GATTS_CREAT_ATTR_TAB_EVT:
                if (param->add_attr_tab.status != ESP_GATT_OK){
                    eloge(kBLELogTag, "Create attribute table failed, error code=0x{:X}", (int32_t)param->add_attr_tab.status);
                }
                else if (param->add_attr_tab.num_handle != HRS_IDX_NB){
                    eloge(kBLELogTag, "Created attribute table abnormally, num_handle ({}) doesn't equal to HRS_IDX_NB({})", param->add_attr_tab.num_handle, (int32_t)HRS_IDX_NB);
                }
                else {
                    elogt(kBLELogTag, "Created attribute table successfully, handle = {}",param->add_attr_tab.num_handle);
                    memcpy(mServiceHandleTable, param->add_attr_tab.handles, sizeof(mServiceHandleTable));
                    ESP_ERROR_CHECK(esp_ble_gatts_start_service(mServiceHandleTable[IDX_SVC]));
                }
                break;
            default:
                break;
        }
    }

    void addJSONRPCHandler(string domain, JSONRPCHandler handler)
    {
        // can't add 2 handlers for a domain
        assert(mJSONRPCHandlers.find(domain) == mJSONRPCHandlers.end());
        mJSONRPCHandlers[domain] = handler;
    }

    void addBinaryDataHandler(uint8_t domain, BinaryDataHandler handler)
    {
        // can't add 2 handlers for a domain
        assert(mBinaryHandlers.find(domain) == mBinaryHandlers.end());
        mBinaryHandlers[domain] = handler;
    }

    void handleJSONRPCCharWrite(string const& str)
    {
        if (!nlohmann::json::accept(str)) {
            elogw(kBLELogTag, "Invalid JSON string received, ignoring");
            return;
        }
        auto json = nlohmann::json::parse(str);

        nlohmann::json reply;
        nlohmann::json domainResult;
        int errorCode = 200;
        string errorMsg;

        if (!json.contains("method") || !json["method"].is_string()) {
            elogw(kBLELogTag, "RPC message missing method field");
            errorCode = 400;
            errorMsg = "Missing 'method' field";
        } else {

            auto method = json["method"].get<std::string>();

            nlohmann::json params;
            if (json.contains("params") && json["params"].is_object()) {
                params = json["params"];
            }

            if (method.find(".") == string::npos) {
                errorCode = 400;
                errorMsg = "Invalid method format";
            } else {
                auto domain = method.substr(0, method.find("."));
                if (mJSONRPCHandlers.find(domain) == mJSONRPCHandlers.end()) {
                    errorCode = 400;
                    errorMsg = "Unknown method domain";
                } else {
                    auto domainMethod = method.substr(method.find(".") + 1);
                    auto err = mJSONRPCHandlers[domain](domainMethod, params, domainResult);
                    if (err) {
                        errorCode = err->first;
                        errorMsg = err->second;
                    }
                }
            }
        }

        if (errorCode != 200) {
            nlohmann::json errorObj;
            errorObj["code"] = errorCode;
            errorObj["message"] = errorMsg;
            reply["error"] = errorObj;
        } else {
            reply["result"] = domainResult;
        }
        // Echo the request ID so the client can discard late replies to timed-out requests.
        if (json.contains("id")) {
            reply["id"] = json["id"];
        }
        ble::send(reply);
    }

    void handleBinaryDataWrite(uint8_t* data, uint16_t len)
    {
        uint8_t domain = data[0];

        if (mBinaryHandlers.find(domain) == mBinaryHandlers.end()) {
            elogw(kBLELogTag, "Received binary data for domain {} but no handler registered, ignoring", domain);
            return;
        }

        // call the handler for this domain, increment for the start of the domain message
        mBinaryHandlers[domain](data + 1, len -1);
    }

    void send(nlohmann::json const& msg)
    {
        assert(mJSONIndicateIface);
        mCurrSendingStr = msg.dump();
        mCurrSendingStrIdx = 0;

        // if (mCurrSendingStr.size() > mState.maxMessageSize) {
        //     elogi(kBLELogTag, "Notification string of length {} will be fragmented into {}-byte chunks while sending", mCurrSendingStr.size(), mState.maxMessageSize);
        // }
        sendNextJSONFragment();
    }

    void sendNextJSONFragment()
    {
        uint32_t totalStrSize = mCurrSendingStr.size();

        uint32_t bytesThisTime = std::min(ble::getState().maxMessageSize, mCurrSendingStr.size() - mCurrSendingStrIdx);

        esp_err_t err = esp_ble_gatts_send_indicate(mJSONIndicateIface, mJSONIndicateConnId, mServiceHandleTable[IDX_CHAR_VAL_A],
                                bytesThisTime, (uint8_t*)mCurrSendingStr.c_str() + mCurrSendingStrIdx, true);

        if (err != ESP_OK) {
            eloge(kBLELogTag, "Indication send failed!! {}", err);
        } else {
            // elogd(kBLELogTag, "Sent {} bytes at offset {}", bytesThisTime, mCurrSendingStrIdx);
            mCurrSendingStrIdx += bytesThisTime;

            // clear the string when we're done
            if (mCurrSendingStrIdx >= totalStrSize) {
                mCurrSendingStr.clear();
            }
        }
    }

    static constexpr uint8_t kDomainPlusHeaderSize = 5;

    void sendFile(uint8_t domain, shared_ptr<std::ifstream> binaryFile)
    {
        assert(mBinIndicateIface);
        mCurrSendingBinFile = binaryFile;
        mCurrSendingBinFile->seekg(0, ios::end);
        mCurrSendingBinFileSize = mCurrSendingBinFile->tellg();
        mCurrSendingBinFile->seekg(0, ios::beg);
        mCurrSendingBinOffset = 0;
        mCurrSendingBinFileDomain = domain;

        uint32_t chunkSize = mState.maxMessageSize - kDomainPlusHeaderSize;
        if (mCurrSendingBinFileSize > chunkSize) {
            elogi(kBLELogTag, "Bin file of length {} will be fragmented into {}-byte chunks while sending", mCurrSendingBinFileSize, chunkSize);
        }
        sendNextBinaryFragment();
    }

    void sendNextBinaryFragment()
    {
        std::vector<char> chunkData(mState.maxMessageSize);
        chunkData[0] = mCurrSendingBinFileDomain;
        uint32_t chunkSize = mState.maxMessageSize - kDomainPlusHeaderSize;

        *((uint32_t*)(chunkData.data() + 1)) = mCurrSendingBinOffset;
        uint32_t bytesThisTime = std::min(chunkSize, mCurrSendingBinFileSize - mCurrSendingBinOffset);

        mCurrSendingBinFile->read(chunkData.data() + kDomainPlusHeaderSize, bytesThisTime);
        if (!*mCurrSendingBinFile) {
            eloge(kBLELogTag, "READ ERROR!!");
        }

        if (mCurrSendingBinFile->gcount() != bytesThisTime) {
            eloge(kBLELogTag, "Read error during send. Tried to readn {} but read {}!!", bytesThisTime, mCurrSendingBinFile->gcount());
        }

        esp_err_t err = esp_ble_gatts_send_indicate(mBinIndicateIface, mBinIndicateConnId, mServiceHandleTable[IDX_CHAR_VAL_B],
                                bytesThisTime + kDomainPlusHeaderSize, (uint8_t*)chunkData.data(), true);

        if (err != ESP_OK) {
            eloge(kBLELogTag, "Binary indication send failed! {}", err);

            // back up the file read pointer if it failed
            mCurrSendingBinFile->seekg(mCurrSendingBinOffset, std::ios_base::beg);
        } else {
            // elogd(kBLELogTag, "Sent {} bytes at offset {}", bytesThisTime, mCurrSendingBinOffset);
            mCurrSendingBinOffset += bytesThisTime;

            // clear the string when we're done
            if (mCurrSendingBinOffset >= mCurrSendingBinFileSize) {
                mCurrSendingBinFile->close();
                mCurrSendingBinFile = nullptr;
                elogi(kBLELogTag, "Finished sending file");
            }
        }
    }

    State getState()
    {
        return mState;
    }

    void setDisabled(bool disabled)
    {
        mDisabled = disabled;
        if (disabled) {
            esp_ble_gap_stop_advertising();
            esp_ble_gatts_close(mConnIdGATTIf, mRemoteConnId);
        } else {
            startAdvertising();
        }
    }

private:
    Config mConfig;
    uint8_t mJSONRPCCharClientConfig[2] = {0x00, 0x00};
    uint8_t mJSONRPCCharValueBuffer[kRequestedMTUBytes];
    uint8_t mBinaryCharClientConfig[2] = {0x00, 0x00};
    uint8_t mBinaryCharValueBuffer[kRequestedMTUBytes];
    uint16_t mServiceHandleTable[HRS_IDX_NB];
    esp_gatt_if_t mJSONIndicateIface = 0;
    uint16_t mJSONIndicateConnId;
    esp_gatt_if_t mBinIndicateIface = 0;
    uint16_t mBinIndicateConnId;
    State mState;

    map<string, JSONRPCHandler> mJSONRPCHandlers;
    map<uint8_t, BinaryDataHandler> mBinaryHandlers;

    string mCurrSendingStr;
    uint32_t mCurrSendingStrIdx;

    shared_ptr<std::ifstream> mCurrSendingBinFile;
    uint32_t mCurrSendingBinFileSize;
    uint32_t mCurrSendingBinOffset;
    uint8_t mCurrSendingBinFileDomain;
    uint16_t mRemoteConnId = 0;
    esp_gatt_if_t mConnIdGATTIf = 0;
    bool mDisabled = false;
};

void startServer(Config const& conf)
{
    // need to save pointer to sServer before setting up callbacks that reference the variable
    sServer = make_unique<Server>(conf);
    sServer->start();
}
void addJSONRPCHandler(string domain, JSONRPCHandler handler)
{
    assert(sServer);
    sServer->addJSONRPCHandler(domain, handler);
}
void addBinaryDataHandler(uint8_t domain, BinaryDataHandler handler)
{
    assert(sServer);
    sServer->addBinaryDataHandler(domain, handler);
}
void send(nlohmann::json const& msg)
{
    assert(sServer);
    sServer->send(msg);
}
void sendFile(uint8_t domain, std::shared_ptr<std::ifstream> binaryFile)
{
    assert(sServer);
    sServer->sendFile(domain, binaryFile);
}
State getState()
{
    assert(sServer);
    return sServer->getState();
}
void setDisabled(bool disabled)
{
    if (sServer) {
        sServer->setDisabled(disabled);
    }
}

}   // namespace ble
}   // namespace es