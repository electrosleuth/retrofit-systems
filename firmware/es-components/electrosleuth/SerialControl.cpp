//
//  Created by Jay Coggin on 9/25/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "platform/SerialControl.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "sdkconfig.h"

#include "esp_log.h"

#include "electrosleuth/LogTags.h"
#include "aes/esp_aes.h"

#include <string>

using namespace std;

namespace es {


static constexpr auto kConsoleUart = static_cast<uart_port_t>(CONFIG_ESP_CONSOLE_UART_NUM);

static constexpr uint8_t kAES128Key[] = {0xd5, 0xb1, 0xb1, 0x3b, 0xec, 0x04, 0x2a, 0x0b, 0x00, 0x9b, 0xb4, 0x85, 0x9e, 0xa1, 0x03, 0x97};

SerialConntrolServer::SerialConntrolServer()
{
    /* Drain stdout before reconfiguring it */
    fflush(stdout);
    fsync(fileno(stdout));

    /* Configure UART. Note that REF_TICK is used so that the baud rate remains
     * correct while APB frequency is changing in light sleep mode.
     */
    const uart_config_t uart_config = {
        .baud_rate = CONFIG_ESP_CONSOLE_UART_BAUDRATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .rx_flow_ctrl_thresh = 0,
#if CONFIG_IDF_TARGET_ESP32 || CONFIG_IDF_TARGET_ESP32S2
        .source_clk = UART_SCLK_APB,
#else
        .source_clk = UART_SCLK_XTAL,
#endif
        .flags = 0,
    };
    /* Install UART driver for interrupt-driven reads and writes */
    ESP_ERROR_CHECK(uart_driver_install(kConsoleUart,
        kUARTRxDriverBufferSize, kUARTTxDriverBufferSize, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(kConsoleUart, &uart_config));

    xTaskCreate([](void* arg) {
        ((SerialConntrolServer*)arg)->runRxTask();
    }, "UART_Rx", 4096, this, configMAX_PRIORITIES - 5, NULL);
}

void SerialConntrolServer::runRxTask()
{
    elogd(kSerialControlLogTag, "Serial Control Server starting Rx loop...");
    while (1) {
        const int bytesRead = uart_read_bytes(kConsoleUart, mRxBuffer.data(), mRxBuffer.size() - 1, 50 / portTICK_PERIOD_MS);
        if (bytesRead > 0) {
            mRxBuffer[bytesRead] = 0;
            if (mRxBuffer[0] != '{') {
                elogd(kSerialControlLogTag, "Ignoring non-JSON-looking Rx message, console input?");
            }
            else if (nlohmann::json::accept(mRxBuffer)) {
                auto json = nlohmann::json::parse(mRxBuffer);

                if (!json.contains("id") || !json["id"].is_number()) {
                    eloge(kSerialControlLogTag, "JSON object does not contain an id field: {}", (char*)mRxBuffer.data());
                } else if (!json.contains("method") || !json["method"].is_string()) {
                    eloge(kSerialControlLogTag, "JSON object does not contain a method: {}", (char*)mRxBuffer.data());
                } else {
                    auto replyStr = handleRxMessage(json).dump();
                    uart_write_bytes(kConsoleUart, (void*)replyStr.c_str(), replyStr.size());
                    char endStr[2];
                    endStr[0] = '\n';
                    endStr[1] = '\0';
                    uart_write_bytes(kConsoleUart, (void*)&endStr, 2);

                    if (mOTAState == OTAState::rebooting) {

                        // Drain it first
                        fflush(stdout);
                        fsync(fileno(stdout));

                        esp_restart();
                    }
                }
            } else {
                eloge(kSerialControlLogTag, "Invalid JSON: {}", (char*)mRxBuffer.data());
            }
        }
    }
}

nlohmann::json SerialConntrolServer::handleRxMessage(nlohmann::json const& msg)
{
    auto id = msg["id"].get<uint32_t>();
    auto method = msg["method"].get<string>();
    std::string errorMsg;
    int32_t errorCode = -1;
    nlohmann::json result;

    // elogd(kSerialControlLogTag, "Received msg {} calling method {}", id, method);

    if (method == "GetInfo") {
        esp_app_desc_t const* desc = esp_app_get_description();
        result["model"] = desc->project_name;
        result["version"] = desc->version;
        result["buildDate"] = desc->date;
        result["idfVersion"] = desc->idf_ver;
        result["bootPart"] = esp_ota_get_boot_partition()->subtype;
        result["runPart"] = esp_ota_get_running_partition()->subtype;
        result["nextPart"] = esp_ota_get_next_update_partition(nullptr)->subtype;
    }
    else if (method == "OTAStart") {
        if (mOTAState != OTAState::idle) {
            errorMsg = "OTA session already started";
        } else {
            mOTAImageSize = msg["size"].get<uint32_t>();
            mOTAWritingPart = esp_ota_get_next_update_partition(nullptr);
            auto espErr = esp_ota_begin(mOTAWritingPart, mOTAImageSize, &mOTAHandle);

            if (espErr != ESP_OK) {
                errorCode = espErr;
                errorMsg = esp_err_to_name(espErr);
            } else {
                mOTAWriteOffset = 0;
                mOTAState = OTAState::receiving;

                mOTATimeoutTimer = make_unique<Timer>(1.f, false, [this]() {
                    assert(mOTAHandle);
                    esp_ota_abort(mOTAHandle);
                    mOTAState = OTAState::idle;
                });
                mOTATimeoutTimer->start();

                result["b64Chunk"] = kBase64ChunkSize;
            }
        }
    }
    else if (method == "OTAWrite") {
        if (mOTAState != OTAState::receiving) {
            errorMsg = "OTA session not started";
        } else {

            assert(mOTAHandle);
            assert(mOTATimeoutTimer);

            auto b64 = msg["data"].get<string>();
            auto buf = base64_decode(b64);

            auto espErr = esp_ota_write(mOTAHandle, (void const*)buf.data(), buf.size());
            mOTAWriteOffset += buf.size();

            if (espErr != ESP_OK) {
                errorCode = espErr;
                errorMsg = esp_err_to_name(espErr);
            } else {

                // whenever we get a write, restart the timeout timer
                mOTATimeoutTimer->start();
            }
        }
    }
    else if (method == "OTAWriteEnc") {
        if (mOTAState != OTAState::receiving) {
            errorMsg = "OTA session not started";
        } else {

            assert(mOTAHandle);
            assert(mOTATimeoutTimer);

            auto b64 = msg["data"].get<string>();
            auto buf = base64_decode(b64);
            vector<uint8_t> decrypted(buf.size());

            // decrypt
            uint8_t iv[16];
	        memset( iv, 0, sizeof( iv ) );
            esp_aes_context ctx;
            ctx.key_bytes = sizeof(kAES128Key);
            memcpy(ctx.key, kAES128Key, sizeof(kAES128Key));
            esp_aes_crypt_cbc(&ctx, ESP_AES_DECRYPT, buf.size(), iv, buf.data(), decrypted.data());

            auto espErr = esp_ota_write(mOTAHandle, (void const*)decrypted.data(), decrypted.size());
            mOTAWriteOffset += decrypted.size();

            if (espErr != ESP_OK) {
                errorCode = espErr;
                errorMsg = esp_err_to_name(espErr);
            } else {

                // whenever we get a write, restart the timeout timer
                mOTATimeoutTimer->start();
            }
        }
    }
    else if (method == "OTAFinish") {
        if (mOTAState != OTAState::receiving) {
            errorMsg = "OTA session not started";
        } else if (mOTAWriteOffset != mOTAImageSize) {
            errorMsg = emio::format("Expected to receive {} bytes but only received {}", mOTAImageSize, mOTAWriteOffset);
        } else {
            elogd(kSerialControlLogTag, "Finished OTA write process!");
            auto espErr = esp_ota_set_boot_partition(mOTAWritingPart);
            if (espErr != ESP_OK) {
                errorCode = espErr;
                errorMsg = emio::format("Failed to update boot partition: {}", esp_err_to_name(espErr));
            } else {
                mOTATimeoutTimer = nullptr;
            }
        }
    }
    else if (method == "Reboot") {
        mOTAState = OTAState::rebooting;
    }
    else {
        errorMsg = emio::format("Invalid method: {}", method);
    }

    nlohmann::json reply = {
        { "id", id }
    };
    if (errorMsg.size()) {
        reply["error"] = nlohmann::json();
        reply["error"]["msg"] = errorMsg;
        reply["error"]["code"] = errorCode;
    } else {
        reply["result"] = result;
    }
    return reply;
}

static const std::string base64_chars =
             "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
             "abcdefghijklmnopqrstuvwxyz"
             "0123456789+/";

static inline bool is_base64(uint8_t c) {
    return (isalnum(c) || (c == '+') || (c == '/'));
}

std::vector<uint8_t> SerialConntrolServer::base64_decode(std::string const& encoded_string) {
    int in_len = encoded_string.size();
    int i = 0;
    int j = 0;
    int in_ = 0;
    uint8_t char_array_4[4], char_array_3[3];
    std::vector<uint8_t> ret;

    while (in_len-- && ( encoded_string[in_] != '=') && is_base64(encoded_string[in_])) {
        char_array_4[i++] = encoded_string[in_]; in_++;
        if (i ==4) {
        for (i = 0; i <4; i++)
            char_array_4[i] = base64_chars.find(char_array_4[i]);

        char_array_3[0] = (char_array_4[0] << 2) + ((char_array_4[1] & 0x30) >> 4);
        char_array_3[1] = ((char_array_4[1] & 0xf) << 4) + ((char_array_4[2] & 0x3c) >> 2);
        char_array_3[2] = ((char_array_4[2] & 0x3) << 6) + char_array_4[3];

        for (i = 0; (i < 3); i++)
            ret.push_back(char_array_3[i]);
        i = 0;
        }
    }

    if (i) {
        for (j = i; j <4; j++)
            char_array_4[j] = 0;

        for (j = 0; j <4; j++)
            char_array_4[j] = base64_chars.find(char_array_4[j]);

        char_array_3[0] = (char_array_4[0] << 2) + ((char_array_4[1] & 0x30) >> 4);
        char_array_3[1] = ((char_array_4[1] & 0xf) << 4) + ((char_array_4[2] & 0x3c) >> 2);
        char_array_3[2] = ((char_array_4[2] & 0x3) << 6) + char_array_4[3];

        for (j = 0; (j < i - 1); j++) ret.push_back(char_array_3[j]);
    }

    return ret;
}

}