//
//  Created by Jay Coggin on 2/14/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "bluetooth/BLEOTA.h"
#include "electrosleuth/LogTags.h"

#include "aes/esp_aes.h"
#include "emio/emio.hpp"
#include <memory>
#include <mutex>

using namespace std;

namespace es {
namespace ble {
namespace ota {


class Core
{
public:

    Core(Config const& conf)
        : mConfig(conf)
    {
        esp_partition_t const* currPart = esp_ota_get_running_partition();
        assert(currPart);
        esp_ota_img_states_t otaState;
        esp_err_t err = esp_ota_get_state_partition(currPart, &otaState);
        if (err != ESP_OK) {
            eloge(kOTALogTag, "Failed to get OTA state partition: {} ({})", esp_err_to_name(err), err);
        }

        if (otaState == ESP_OTA_IMG_PENDING_VERIFY) {
            elogi(kOTALogTag, "First boot after OTA update, waiting for BLE client to commit");
        }

        ble::addJSONRPCHandler("ota", [this](string method, nlohmann::json const& params, nlohmann::json& result) -> optional<ble::Error> {
            return handleJSONRPC(method, params, result);
        });
        ble::addBinaryDataHandler(0, [this](uint8_t const* data, uint16_t len) {
            handleUnencryptedWrite(data, len);
        });
        ble::addBinaryDataHandler(1, [this](uint8_t const* data, uint16_t len) {
            handleEncryptedWrite(data, len);
        });
        ble::addBinaryDataHandler(2, [this](uint8_t const* data, uint16_t len) {
            handleRicFWWrite(data, len);
        });
    }

    State getState()
    {
        return mState;
    }

    void registerPreStartHook(PreStartHook hook)
    {
        mPreStartHook = hook;
    }

    void registerStateChangeHandler(StateChangeHandler handler)
    {
        std::lock_guard<std::mutex> guard(mStateChangeHandlersMutex);
        mStateChangeCBs.push_back(handler);
    }

    void registerRicFWRxHandler(RicFWRxHandler handler)
    {
        mRicFWRxHandler = handler;
    }

    void registerRicFWInstallStatusHandler(RicFWInstallStatusHandler handler)
    {
        mRicInstallStatusHandler = handler;
    }


private:

    void notifyStateChange()
    {
        std::lock_guard<std::mutex> guard(mStateChangeHandlersMutex);
        for (auto const& handler : mStateChangeCBs) {
            handler(mState);
        }
    }

    void setStep(Step step)
    {
        mState.step = step;
        mState.progressPct = 0.f;
        notifyStateChange();
    }

    void updateProgressIndicator()
    {
        mState.progressPct = (float)mOTAWriteOffset / (float)mOTAImageSize;
        notifyStateChange();
    }

    void handleUnencryptedWrite(uint8_t const* data, uint16_t len)
    {
        // validate that we are supposed to be receiveing update data
        if (mState.step != Step::receiving) {
            elogw(kOTALogTag, "Received unencrypted firmware fragment when not expected");
            return;
        }

        // would be programming error to not have these if we are receiving
        assert(mOTAHandle);
        assert(mOTATimeoutTimer);

        // assemble the 24-bit offset of this fragment, indicated in multiples of 16 bytes
        uint32_t writeOffsetBytes = 16 * ( (uint32_t)data[0] | ((uint32_t)(data[1]) << 8) | ((uint32_t)(data[2]) << 16) );
        // elogd(kOTALogTag, "Bin write @ {}, len={}", writeOffsetBytes, len);

        if (writeOffsetBytes != mOTAWriteOffset) {
            eloge(kOTALogTag, "Attempting write at offset {} but expected {}, ignoring!", writeOffsetBytes, mOTAWriteOffset);
            return;
        }

        auto espErr = esp_ota_write(mOTAHandle, data + 3, len - 3);

        if (espErr) {
            eloge(kOTALogTag, "Write failed! {} ({})", esp_err_to_name(espErr), espErr);
            return;
        }

        // increment our write offset and restart our timeout timer
        mOTAWriteOffset += (len - 3);
        updateProgressIndicator();
        mOTATimeoutTimer->start();
    }

    void handleEncryptedWrite(uint8_t const* data, uint16_t len)
    {
        // validate that we are supposed to be receiveing update data
        if (mState.step != Step::receiving) {
            elogw(kOTALogTag, "Received unencrypted firmware fragment when not expected");
            return;
        }

        // would be programming error to not have these if we are receiving
        assert(mOTAHandle);
        assert(mOTATimeoutTimer);

        uint32_t writeOffsetBytes = 16 * ( (uint32_t)data[0] | ((uint32_t)(data[1]) << 8) | ((uint32_t)(data[2]) << 16) );
        uint8_t const* pChunk = data + 3;
        uint16_t chunkSize = len - 3;

        if (writeOffsetBytes != mOTAWriteOffset) {
            eloge(kOTALogTag, "Attempting write at offset {} but expected {}, ignoring!", writeOffsetBytes, mOTAWriteOffset);
            return;
        }

        // elogd(kOTALogTag, "Received {} byte chunk @ {}", chunkSize, writeOffsetBytes);

        vector<uint8_t> decrypted(chunkSize);

        // decrypt
        esp_aes_context ctx;
        ctx.key_bytes = 16;
        memcpy(ctx.key, mConfig.aesKey, 16);
        int aesErr = esp_aes_crypt_cbc(&ctx, ESP_AES_DECRYPT, chunkSize, mAESIV, pChunk, decrypted.data());
        if (aesErr) {
            eloge(kOTALogTag, "AES decrypt error: {}", aesErr);
            return;
        }

        auto espErr = esp_ota_write(mOTAHandle, decrypted.data(), decrypted.size());
        if (espErr) {
            eloge(kOTALogTag, "Write failed! {} ({})", esp_err_to_name(espErr), espErr);
            return;
        }

        // increment our write offset and restart our timeout timer
        mOTAWriteOffset += chunkSize;
        updateProgressIndicator();
        mOTATimeoutTimer->start();
    }

    void handleRicFWWrite(uint8_t const* data, uint16_t len)
    {
        // validate that we are supposed to be receiveing update data
        if (mState.step != Step::ricOTAReceiving) {
            elogw(kOTALogTag, "Received RIC firmware fragment when not expected");
            return;
        }

        // would be programming error to not have these if we are receiving
        assert(mOTAHandle);
        assert(mOTATimeoutTimer);

        // assemble the 24-bit offset of this fragment, indicated in multiples of 16 bytes
        uint32_t writeOffsetBytes = 16 * ( (uint32_t)data[0] | ((uint32_t)(data[1]) << 8) | ((uint32_t)(data[2]) << 16) );
        elogd(kOTALogTag, "Bin write @ {}, len={}", writeOffsetBytes, len);

        if (writeOffsetBytes != mOTAWriteOffset) {
            eloge(kOTALogTag, "Attempting write at offset {} but expected {}, ignoring!", writeOffsetBytes, mOTAWriteOffset);
            return;
        }

        // Copy this new data into our RIC firmware receiving buffer.
        memcpy(mRicFWBuffer.data() + mOTAWriteOffset, data + 3, len - 3);

        // increment our write offset and restart our timeout timer
        mOTAWriteOffset += (len - 3);
        updateProgressIndicator();
        mOTATimeoutTimer->start();
    }

    uint32_t calc_crc(uint8_t const* data, uint32_t len)
    {
        // calculate CRC of buffer according to IEEE802.3 CRC-32 standard
        uint32_t crc = 0xFFFFFFFF;
        for (uint32_t i = 0; i < len; i++) {
            crc ^= data[i];
            for (uint32_t j = 0; j < 8; j++) {
                crc = (crc >> 1) ^ (0xEDB88320 & (-(crc & 1)));
            }
        }
        return ~crc;
    }

    optional<ble::Error> handleJSONRPC(string method, nlohmann::json const& params, nlohmann::json& result)
    {
        string errorMsg;
        int32_t errorCode = ESP_OK;

        // elogd(kOTALogTag, "Calling method {}", method);

        if (method == "info") {
            esp_app_desc_t const* desc = esp_app_get_description();
            result["model"] = desc->project_name;
            result["version"] = desc->version;
            result["buildDate"] = desc->date;
            result["idfVersion"] = desc->idf_ver;
            result["bootPart"] = esp_ota_get_boot_partition()->subtype;
            result["runPart"] = esp_ota_get_running_partition()->subtype;
            result["nextPart"] = esp_ota_get_next_update_partition(nullptr)->subtype;
            result["state"] = getString(mState.step);
            result["writePos"] = mOTAWriteOffset;
        }
        else if (method == "start") {
            if (mState.step != Step::idle) {
                errorMsg = "OTA session already started";
                errorCode = -1;
            } else {
                if (!params.contains("size") || !params["size"].is_number()) {
                    errorMsg = "Missing or non-number binary size field";
                    errorCode = -1;
                } else {
                    mOTAImageSize = params["size"].get<uint32_t>();

                    elogi(kOTALogTag, "Client requesting to start OTA update for binary of size {} bytes!", mOTAImageSize);

                    if (mPreStartHook) {
                        mPreStartHook();
                    }

                    setStep(Step::initiating);

                    mOTAWritingPart = esp_ota_get_next_update_partition(nullptr);

                    // this blocks for a few seconds
                    auto espErr = esp_ota_begin(mOTAWritingPart, mOTAImageSize, &mOTAHandle);

                    if (espErr != ESP_OK) {
                        errorCode = espErr;
                        errorMsg = esp_err_to_name(espErr);
                    } else {
                        mOTAWriteOffset = 0;
                        setStep(Step::receiving);
                        std::fill(mAESIV, mAESIV + sizeof(mAESIV), 0);

                        mOTATimeoutTimer = make_unique<Timer>(1.f, false, [this]() {
                            esp_ota_abort(mOTAHandle);
                            setStep(Step::idle);
                            elogi(kOTALogTag, "OTA aborted due to timeout");
                        });
                        mOTATimeoutTimer->start();

                        // the chunk size is the number of bytes of firmware that the client
                        // should send in every message. It's equal to our maximum BLE message
                        // size minus 1 byte for our domain header, then 3 byes for our chunk offset
                        // and then the next lower multiple of 16 for AES and encrypted flash
                        auto chunkSize = ble::getState().maxMessageSize - 4;
                        chunkSize = chunkSize - (chunkSize % 16);

                        result["chunkSize"] = chunkSize;
                        elogi(kOTALogTag, "OTA starting for image size {} with a chunk size of {}. Updating...", mOTAImageSize, chunkSize);
                    }
                }
            }
        }
        else if (method == "startricfwdl") {
            if (mState.step != Step::idle) {
                errorMsg = "OTA session already started";
                errorCode = -1;
            } else {
                if (!params.contains("size") || !params["size"].is_number()) {
                    errorMsg = "Missing or non-number binary size field";
                    errorCode = -1;
                } else if (!params.contains("crc") || !params["crc"].is_number()) {
                    errorMsg = "Missing or non-number binary CRC field";
                    errorCode = -1;
                } else {
                    mOTAImageSize = params["size"].get<uint32_t>();
                    mRicImageCRC = params["crc"].get<uint32_t>();

                    elogi(kOTALogTag, "Client requesting RIC OTA update for binary of size {} bytes with CRC = 0x{:X}", mOTAImageSize, mRicImageCRC);

                    // round the image size up to the next multiple of 4k
                    // The RIC firmware updater must write full flash pages, including the final partial page.
                    // we'll probably have something less than a full page to write of firmware. This spare sspace allows the overrun to
                    // be into valid, zeroed memory. And it's external ram so we have plenty.
                    uint32_t bufferSize = (mOTAImageSize + 4095) & ~4095;
                    mRicFWBuffer.resize(bufferSize);

                    // fill with zeros
                    std::fill(mRicFWBuffer.begin(), mRicFWBuffer.end(), 0);

                    elogi(kOTALogTag, "Allocated RAM buffer to receive RIC firmware");

                    mOTAWriteOffset = 0;
                    setStep(Step::ricOTAReceiving);

                    mOTATimeoutTimer = make_unique<Timer>(1.f, false, [this]() {
                        setStep(Step::idle);
                        elogi(kOTALogTag, "RIC OTA aborted due to timeout");
                    });
                    mOTATimeoutTimer->start();

                    // the chunk size is the number of bytes of firmware that the client
                    // should send in every message. It's equal to our maximum BLE message
                    // size minus 1 byte for our domain header, then 3 byes for our chunk offset
                    // and then the next lower multiple of 16 for AES and encrypted flash
                    auto chunkSize = ble::getState().maxMessageSize - 4;
                    chunkSize = chunkSize - (chunkSize % 16);

                    result["chunkSize"] = chunkSize;
                    elogi(kOTALogTag, "RIC OTA starting for image size {} with chunk size {}. Receiving RIC firmware image...", mOTAImageSize, chunkSize);
                }
            }
        }
        else if (method == "finish") {
            if (mState.step != Step::receiving) {
                errorMsg = "OTA session not started";
                errorCode = -1;
            } else if (mOTAWriteOffset != mOTAImageSize) {
                errorMsg = emio::format("Expected to receive {} bytes but only received {}", mOTAImageSize, mOTAWriteOffset);
                errorCode = -1;
            } else {
                auto espErr = esp_ota_set_boot_partition(mOTAWritingPart);
                if (espErr != ESP_OK) {
                    errorCode = espErr;
                    errorMsg = emio::format("Failed to update boot partition: {}", esp_err_to_name(espErr));
                } else {
                    mOTATimeoutTimer = nullptr;
                    mState.step = Step::finished;
                    elogi(kOTALogTag, "Finished OTA and updated boot partition!");
                }
            }
        } else if (method == "startricfwinstall") {
            if (mState.step != Step::ricOTAReceiving) {
                errorMsg = "RIC OTA session not started";
                errorCode = -1;
            } else if (mOTAWriteOffset != mOTAImageSize) {
                errorMsg = emio::format("Expected to receive {} bytes but only received {}", mOTAImageSize, mOTAWriteOffset);
                errorCode = -1;
            } else {
                // The RIC installer handles rebooting into the new firmware.

                mOTATimeoutTimer = nullptr;
                mState.step = Step::ricOTAInstalling;
                elogi(kOTALogTag, "Finished receiving RIC firmware image. Checking that CRC matches...");

                uint32_t crc = calc_crc(mRicFWBuffer.data(), mOTAImageSize);
                if (crc != mRicImageCRC) {
                    eloge(kOTALogTag, "CRC mismatch! Expected 0x{:X} but calculated 0x{:X}", mRicImageCRC, crc);
                    errorCode = -1;
                    errorMsg = "CRC mismatch in received RIC firmware image";
                } else {
                    elogi(kOTALogTag, "CRC matches! Calling out to client to handle.");

                    if (mRicFWRxHandler) {
                        mRicFWRxHandler(mRicFWBuffer.data(), mOTAImageSize);
                    }
                }
            }
        } else if (method == "ricinstprog") {
            if (mState.step == Step::idle) {
                result["phase"] = "idle";
                result["bytesWritten"] = 0;
            } else if (mState.step != Step::ricOTAInstalling) {
                errorMsg = "RIC OTA session not installing";
                errorCode = -1;
            } else if (!mRicInstallStatusHandler) {
                errorMsg = "No RIC install status handler registered";
                errorCode = -1;
            } else {
                auto status = mRicInstallStatusHandler();
                if (status.phase == RicInstallPhase::done) {
                    elogi(kOTALogTag, "RIC firmware install complete, marking BLE OTA state as idle");
                    mState.step = Step::idle;
                }
                result["phase"] = getString(status.phase);
                result["bytesWritten"] = status.bytesWritten;
                elogi(kOTALogTag, "RIC install progress: phase {}, bytes written {}", getString(status.phase), status.bytesWritten);
                if (!status.error.empty()) {
                    result["error"] = status.error;
                }
            }

        } else if (method == "reboot") {

            // delay reboot so response has a chance to get sent out
            mRebootTimer = make_unique<Timer>(0.5f, false, [this]() {

                if (mState.step == Step::finished) {
                    elogi(kOTALogTag, "Triggering delayed reboot after OTA completion. Restarting into new version...");
                }

                mState.step = Step::rebooting;
                fflush(stdout);
                fsync(fileno(stdout));
                esp_restart();
            });
            mRebootTimer->start();
        } else if (method == "abort") {
            mOTATimeoutTimer = nullptr;
            mState.step = Step::idle;

            auto espErr = esp_ota_abort(mOTAHandle);
            if (espErr) {
                errorCode = espErr;
                errorMsg = esp_err_to_name(espErr);
            }
        } else if (method == "commit") {
            esp_err_t espErr = esp_ota_mark_app_valid_cancel_rollback();
            if (espErr) {
                errorCode = espErr;
                errorMsg = esp_err_to_name(espErr);
            } else {
                elogi(kOTALogTag, "Committed OTA update! It's real now.");
            }
        } else {
            errorMsg = emio::format("Invalid method: {}", method);
        }
        if (errorCode != ESP_OK) {
            eloge(kOTALogTag, "{} ({})", errorMsg, errorCode);
            return make_pair(errorCode, errorMsg);
        } else {
            return std::nullopt;
        }
    }

    Config const mConfig;
    std::mutex mStateChangeHandlersMutex;
    std::vector<std::function<void(State const&)>> mStateChangeCBs;
    PreStartHook mPreStartHook = nullptr;
    State mState;
    esp_ota_handle_t mOTAHandle;
    esp_partition_t const* mOTAWritingPart;
    uint32_t mOTAImageSize;
    uint32_t mOTAWriteOffset;
    uint32_t mRicImageCRC = 0;
    std::vector<uint8_t> mRicFWBuffer;
    std::unique_ptr<Timer> mOTATimeoutTimer;
    std::unique_ptr<Timer> mRebootTimer;
    uint8_t mAESIV[16];
    RicFWRxHandler mRicFWRxHandler = nullptr;
    RicFWInstallStatusHandler mRicInstallStatusHandler = nullptr;
};

unique_ptr<Core> sOTACore = nullptr;

void init(Config const& conf)
{
    assert(!sOTACore);
    sOTACore = make_unique<Core>(conf);
}

void registerPreStartHook(PreStartHook hook)
{
    assert(sOTACore);
    sOTACore->registerPreStartHook(hook);
}

void registerStateChangeHandler(StateChangeHandler handler)
{
    assert(sOTACore);
    sOTACore->registerStateChangeHandler(handler);
}

void registerRicFWRxHandler(RicFWRxHandler handler)
{
    assert(sOTACore);
    sOTACore->registerRicFWRxHandler(handler);
}

void registerRicFWInstallStatusHandler(RicFWInstallStatusHandler handler)
{
    assert(sOTACore);
    sOTACore->registerRicFWInstallStatusHandler(handler);
}

State getState()
{
    assert(sOTACore);
    return sOTACore->getState();
}

}
}
}