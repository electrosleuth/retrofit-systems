//
//  Created by Jay Coggin on 3/1/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "platform/Platform.h"
#include "platform/CrashReporter.h"
#include "electrosleuth/LogTags.h"
#include "platform/FactoryReset.h"
#include "platform/Status.h"
#include "platform/BackgroundTask.h"
#include "utility/PersistentStore.h"
#include "utility/Timer.h"
#include "bluetooth/BLEServer.h"

#include "esp_core_dump.h"
#include "esp_system.h"
#include "spi_flash_mmap.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_ota_ops.h"
#include "esp_random.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "emio/emio.hpp"

#include <stdio.h>
#include <stdlib.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <iostream>
#include <fstream>

#include "nlohmann/json.hpp"
#include "mbedtls/md.h"
#include "aes/esp_aes.h"

#include <vector>
#include <sstream>

namespace es {
namespace crash {

using namespace std;


class CrashReporterService
{
public:

    static constexpr uint8_t kMaxCrashesStored              = 5;
    static constexpr char kPanicResetCountKey[]             = "pncRstCnt";
    static constexpr char kNextCrashIndexKey[]              = "nxtCrashIdx";
    static constexpr char kNextCrashIndexWrappedKey[]       = "nxtCrashIdxWrp";
    static constexpr char kLifetimeNumCrashesKey[]          = "lifeCrashes";
    static constexpr char kLifetimeNumDiagsKey[]            = "lifeDiags";

    static constexpr size_t kSigChallengeNumBytes           = 112;

    CrashReporterService(Config const& conf)
        : mConfig(conf)
    {
        mState.crashLoopDetected = false;

        // init our FAT fs for crash reports
        mountFATFs();

        mNVS = make_unique<PersistentStore>("diag");

        // add our factory reset handler
        factoryReset::registerHandler([this]() {

            // erase all NVS entries except our lifetime crash count which lives forever
            mNVS->iterateEntries([this](string key) {
                if (key != kLifetimeNumCrashesKey && key != kLifetimeNumDiagsKey) {
                    mNVS->eraseKey(key);
                }
            });

            // erase the /files partition
            platform::unmountFlashFATFs("/files", mFATFsWLHandle);

            esp_partition_t const* filePart = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, "files");
            if (!filePart) {
                eloge(kDiagLogTag, "Failed to find files partition to erase!");
                return;
            }

            elogi(kDiagLogTag, "Erasing files partition");
            auto err = esp_partition_erase_range(filePart, 0, filePart->size);
            if (err != ESP_OK) {
                eloge(kDiagLogTag, "Failed to erase files partition: {}", err);
                return;
            }

            elogi(kDiagLogTag, "Re-mounting files partition to force format");
            mountFATFs();
        });

        auto idxPair = mNVS->get<uint8_t>(kNextCrashIndexKey);
        mNextCrashIndex = idxPair.first == ESP_OK ? idxPair.second : 0;

        auto wrappedPair = mNVS->get<bool>(kNextCrashIndexWrappedKey);
        mCrashIndexWrapped = wrappedPair.first == ESP_OK ? wrappedPair.second : false;

        mState.totalCrashes = mCrashIndexWrapped ? kMaxCrashesStored : mNextCrashIndex;
        mState.newCrashes = mState.totalCrashes; // TODO

        auto panicPair = mNVS->get<uint8_t>(kPanicResetCountKey);
        mState.panicResetCount = panicPair.first == ESP_OK ? panicPair.second : 0;

        auto lifetimeCrashesPair = mNVS->get<uint32_t>(kLifetimeNumCrashesKey);
        mState.lifetimeCrashes = lifetimeCrashesPair.first == ESP_OK ? lifetimeCrashesPair.second : 0;

        auto lifetimeDiagsPair = mNVS->get<uint32_t>(kLifetimeNumDiagsKey);
        mState.lifetimeDiags = lifetimeDiagsPair.first == ESP_OK ? lifetimeDiagsPair.second : 0;

        // happy path of a normal, not post-crash start
        if (!crashed()) {

            // only write to flash when necessary - 0 the count out if it was previously non-zero, otherwise in the
            // happy path of power-on reset, no writing occurs
            if (mState.panicResetCount) {
                mState.panicResetCount = 0;
                mNVS->set<uint8_t>(kPanicResetCountKey, 0);
            }
            return;
        }

        // getting here means we did crash

        // we need to make a copy of the logs from the previous boot before we clear the no-init memory for this boot
        mPrevBootLog = elog::history::read();

        // increment the counts
        mState.panicResetCount++;
        mNVS->set<uint8_t>(kPanicResetCountKey, mState.panicResetCount);

        // increment lifetime crashes
        mState.lifetimeCrashes++;
        mNVS->set<uint32_t>(kLifetimeNumCrashesKey, mState.lifetimeCrashes);

        // check if we're stuck in a crash loop
        if (mState.panicResetCount >= mConfig.crashLoopThreshhold) {
            mState.crashLoopDetected = true;
        }
    }

    void runLateInit()
    {
        elogi(kDiagLogTag, "Reset reason: {} Next crash idx: {}, wrapped: {}, total crash reports: {}, panic resets: {}",
            (int)esp_reset_reason(), mNextCrashIndex, mCrashIndexWrapped, mState.totalCrashes, mState.panicResetCount);
    }

    void mountFATFs()
    {
        auto retPair = platform::initFlashFATFs({
            .mountDir = "/files",
            .partitionName = "files",
            .maxOpenFiles = 1
        });
        ESP_ERROR_CHECK(retPair.first);
        mFATFsWLHandle = retPair.second;
    }

    static bool crashed()
    {
        esp_reset_reason_t reason = esp_reset_reason();
        return reason == ESP_RST_UNKNOWN ||
            reason == ESP_RST_PANIC ||
            reason == ESP_RST_INT_WDT ||
            reason == ESP_RST_TASK_WDT;
    }

    void saveDiagnostics()
    {
        background_task_run([this]() {
            saveDiagnosticsSync();
        });
    }

    void saveDiagnosticsSync()
    {
        // if a crash occurred, we want to collect previous boot logs and core dump
        // otherwise, we want current boot logs and no core dump
        bool collectCrashData = mConfig.saveCrashReports && crashed();

        if (collectCrashData) {
            elogi(kDiagLogTag, "Crash occurred, generating crash report...");
        } else {
            elogi(kDiagLogTag, "Generating diagnostic report...");
        }

        // get the buffer of logs from before the crash
        nlohmann::json diagData;

        // add other info bits to the json we'll save
        diagData["isCrash"] = crashed();
        diagData["logs"] = collectCrashData ? mPrevBootLog : elog::history::read();
        diagData["model"] = mConfig.deviceInfo.model;
        diagData["compat"] = mConfig.deviceInfo.firmwareCompat;
        diagData["version"] = mConfig.deviceInfo.firmwareVersion;
        diagData["serial"] = mConfig.deviceInfo.serialNumber;
        diagData["lifetc"] = mState.lifetimeCrashes;
        diagData["lifetd"] = mState.lifetimeDiags;
        diagData["status"] = status::getJSONRepresentation();

        char binSHABuf[32];
        esp_app_get_elf_sha256(binSHABuf, sizeof(binSHABuf));
        diagData["binsha"] = string(binSHABuf);

        // generate a UUID to associate with these diagnostics
        uint8_t uuid[16];
        esp_fill_random(uuid, 16);

        // thanks to ChatGPT for this tedious UUID to stirng formatting. First ChatGPT contribution!
        diagData["uuid"] = emio::format("{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}",
                       uuid[0], uuid[1], uuid[2], uuid[3], uuid[4], uuid[5], uuid[6], uuid[7],
                       uuid[8], uuid[9], uuid[10], uuid[11], uuid[12], uuid[13], uuid[14], uuid[15]);

        bool coreDumpImageCheckPassed = false;
        esp_err_t err;
        if (collectCrashData) {
            elogi(kDiagLogTag, "Checking coredump validity...");
            auto startCDCheckT = esp_timer_get_time();
            err = esp_core_dump_image_check();
            auto endCDCheckT = esp_timer_get_time();

            // if the partition is blank (aka no problems, just no core dump right now), it'll return ESP_ERR_NOT_FOUND (our modification) - don't erase
            if (err != ESP_OK && err != ESP_ERR_NOT_FOUND) {
                elogw(kDiagLogTag, "coredump image invalid, (err=0x{:X}), erasing...", err);
                err = esp_core_dump_image_erase();
                if (err != ESP_OK) {
                    eloge(kDiagLogTag, "Failed to erase core dump partition (err=0x{:X})", err);
                }
                diagData["cdcorrupt"] = true;
            } else if (err == ESP_OK) {
                coreDumpImageCheckPassed = true;
                elogi(kDiagLogTag, "Validated coredump validity in {:.2f} seconds", (float)(endCDCheckT - startCDCheckT) / (float)1e6 );
                diagData["cdcorrupt"] = false;
            }
        }

        // the base name of the crash files for this
        string crashFileBase = emio::format("/files/crash{}", mNextCrashIndex);

        // generate our path names
        string diagDataPath = crashFileBase + ".jsn";
        string coreDumpPath = crashFileBase + ".cor";

        FILE* diagDataFile = fopen(diagDataPath.c_str(), "w");
        if (diagDataFile) {

            elogi(kDiagLogTag, "Writing diagnostics info JSON to file...");

            auto startT = esp_timer_get_time();

            // dump the JSON to string, replacing any invalid characters encountered to avoid a throw
            auto diagDataStr = diagData.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
            int written = fprintf(diagDataFile, diagDataStr.c_str());
            if (written != diagDataStr.size()) {
                eloge(kDiagLogTag, "Tried to write {} bytes of diag data to file but wrote {}", diagDataStr.size(), written);
            }
            fclose(diagDataFile);

            auto endT = esp_timer_get_time();

            auto deltaSecs = (float)(endT - startT) / (float)1e6;
            elogi(kDiagLogTag, "Wrote {} byte diag info to {} in {:.2f} seconds ({:.1f} kB/s)",
                diagDataStr.size(), diagDataPath, deltaSecs, (float)diagDataStr.size() / (1000.f * deltaSecs));
        } else {
            eloge(kDiagLogTag, "Failed to open diag info file at {}", diagDataPath);
            return;
        }

        // increment our crash index, wrap if necessary, and write it back to NVS
        mNextCrashIndex++;
        if (mNextCrashIndex == kMaxCrashesStored) {
            mNextCrashIndex = 0;
            mCrashIndexWrapped = true;
            mNVS->set(kNextCrashIndexWrappedKey, mCrashIndexWrapped);
        }
        mNVS->set<uint8_t>(kNextCrashIndexKey, mNextCrashIndex);

        // increment these if we successfully get to at least here
        // these are not super accurately named since total crashes can include non-crash diagnostics
        mState.totalCrashes++;
        mState.newCrashes++;

        // if this wasn't a crash but just a triggered diagnostic, we're done
        if (!collectCrashData) {
            elogi(kDiagLogTag, "Diagnostic report complete");
            mState.lifetimeDiags++;
            mNVS->set<uint32_t>(kLifetimeNumDiagsKey, mState.lifetimeDiags);
            return;
        }

        // we *should* have a coredump, but if it was corrupted, return early
        if (!coreDumpImageCheckPassed) {
            elogw(kDiagLogTag, "Coredump image check failed previously, not saving core");
            return;
        }

        // get the core dump's literal address in SPI flash and its length
        size_t cdFlashAddr;
        size_t cdLen;
        err = esp_core_dump_image_get(&cdFlashAddr, &cdLen);
        if (err != ESP_OK) {
            eloge(kDiagLogTag, "Coredump image get addr failed: {}", err);
            return;
        }

        // temporarily mmap this region into memory space to make writing it to file easier
        void const* pCoreDump = nullptr;
        spi_flash_mmap_handle_t mmapHandle;
        err = spi_flash_mmap(cdFlashAddr, cdLen, SPI_FLASH_MMAP_DATA, &pCoreDump, &mmapHandle);
        if (err != ESP_OK) {
            eloge(kDiagLogTag, "Failed to mmap core dump flash location: {}", err);
            return;
        }
        if (pCoreDump == nullptr) {
            eloge(kDiagLogTag, "mmap'd core dump pointer is NULL!");
            return;
        }

        // open a core dump file we'll write the data to
        FILE* cdFile = fopen(coreDumpPath.c_str(), "wb");
        if (!cdFile) {
            eloge(kDiagLogTag, "Failed to open core dump file for writing");
            return;
        }

        {
            auto startT = esp_timer_get_time();

            // write the mmap'd data to the file then close. This will take a few seconds
            elogi(kDiagLogTag, "Writing core...");

            int written = fwrite(pCoreDump, 1, cdLen, cdFile);

            if (written != cdLen) {
                eloge(kDiagLogTag, "Attempted to write core data of len {}, but fwrite returned {}", cdLen, written);
            }
            fclose(cdFile);

            auto endT = esp_timer_get_time();

            auto deltaSecs = (float)(endT - startT) / (float)1e6;
            elogi(kDiagLogTag, "Wrote {} byte core dump to {} in {:.2f} seconds ({:.1f} kB/s)",
                cdLen, coreDumpPath, deltaSecs, (float)cdLen / (1000.f * deltaSecs));

            // unmap the memory region
            spi_flash_munmap(mmapHandle);

            // erase the core dump from its raw flash partition so that esp_core_dump_image_check() will return that there's no core dump available
            err = esp_core_dump_image_erase();
            if (err != ESP_OK) {
                eloge(kDiagLogTag, "Failed to erase core dump iamge");
            }
        }
    }

    optional<ble::Error> handleJSONRPC(string method, nlohmann::json const& params, nlohmann::json& result)
    {
        elogd(kDiagLogTag, "Diags JSON RPC received: {}", method);
        if (method == "summary") {

            result["crashTot"] = mState.totalCrashes;
            result["crashNew"] = mState.newCrashes;
            result["lifetc"] = mState.lifetimeCrashes;
            result["lifetd"] = mState.lifetimeDiags;

            if (mState.totalCrashes) {
                int newestCrashIdx = mNextCrashIndex - 1;
                bool reverseWrapped = false;

                if (newestCrashIdx < 0) {
                    reverseWrapped = true;
                    newestCrashIdx = kMaxCrashesStored - 1;
                }
                result["lastCrash"] = newestCrashIdx;

                vector<uint8_t> crashIndices;
                for (int i = newestCrashIdx; i >= 0; i--) {
                    crashIndices.push_back(i);
                }
                if (!reverseWrapped && mCrashIndexWrapped) {
                    for (int i = kMaxCrashesStored - 1; i > newestCrashIdx; i--) {
                        crashIndices.push_back(i);
                    }
                }
                result["ids"] = crashIndices;
            }
            return std::nullopt;
        } else if (method == "getCrashData") {
            if (!params.contains("id") || !params["id"].is_number()) {
                return make_pair(-1, "Missing \"id\" field");
            }

            uint8_t crashIndex = params["id"].get<uint8_t>();
            if (!mCrashIndexWrapped && crashIndex >= mNextCrashIndex) {
                return make_pair(-1, "Invalid crash id");
            }

            // open the file, read it in, and add it to result
            std::ifstream crashInfoFile(emio::format("/files/crash{}.jsn", crashIndex));
            if (!crashInfoFile.is_open()) {
                return make_pair(-1, "Failed to open crash info file for unknown reason");
            }
            std::string fileContents((std::istreambuf_iterator<char>(crashInfoFile)), std::istreambuf_iterator<char>());
            crashInfoFile.close();

            if (!nlohmann::json::accept(fileContents)) {
                return make_pair(-1, "Corrupt info JSON format");
            }

            // parse the string and add the JSON blob to the results
            result["info"] = nlohmann::json::parse(fileContents);
            return std::nullopt;
        } else if (method == "getCrashCore") {
            if (!params.contains("id") || !params["id"].is_number()) {
                return make_pair(-1, "Missing \"id\" field");
            }

            uint8_t crashIndex = params["id"].get<uint8_t>();
            if (!mCrashIndexWrapped && crashIndex >= mNextCrashIndex) {
                return make_pair(-1, "Invalid crash id");
            }

            auto coreDumpFile = make_shared<std::ifstream>(
                emio::format("/files/crash{}.cor", crashIndex), ios::binary
            );
            if (!coreDumpFile->is_open()) {
                return make_pair(-1, "Failed to open core dump file for unknown reason");
            }

            coreDumpFile->seekg(0, ios::end);
            uint32_t fileSize = coreDumpFile->tellg();
            coreDumpFile->seekg(0, ios::beg);

            elogd(kDiagLogTag, "Client requesting core dump for crash {}. Size = {} bytes", crashIndex, fileSize);

            result["size"] = fileSize;

            if (fileSize > 0) {
                mStartBinFileSendTimer = make_unique<Timer>(0.3f, false, [coreDumpFile]() {
                    ble::sendFile(3, coreDumpFile);
                });
                mStartBinFileSendTimer->start();
            }

            return std::nullopt;
        } else if (method == "genSig") {

            // some random random bytes we'll use as the challenge
            std::vector<uint8_t> randomBytes(kSigChallengeNumBytes);

            // first substring is the serial TODO
            auto deviceInfo = platform::getDeviceInfo();

            esp_fill_random(randomBytes.data(), randomBytes.size());
            // logDataBuffer("Challenge randos", randomBytes);

            // generate a random init vector for the encryption
            std::vector<uint8_t> aesIV(16);
            esp_fill_random(aesIV.data(), aesIV.size());
            // logDataBuffer("IV", aesIV);
            std::vector<uint8_t> aesIVMutable = aesIV;

            // encrypt the challenge bytes
            std::vector<uint8_t> encrypted(kSigChallengeNumBytes);
            esp_aes_context aesCtx;
            aesCtx.key_bytes = 16;

            // copy in our key and perform the encryption
            memcpy(aesCtx.key, mConfig.signatureGenAESKey, 16);
            int aesErr = esp_aes_crypt_cbc(&aesCtx, ESP_AES_ENCRYPT, kSigChallengeNumBytes, aesIVMutable.data(), randomBytes.data(), encrypted.data());
            if (aesErr) {
                eloge(kDiagLogTag, "AES encrypt error: {}", aesErr);
                return make_pair(-1, "AES encrypt error");
            }
            // logDataBuffer("Encrypted challenge", encrypted);

            // and now compute the hash of that
            vector<uint8_t> sha256(32);
            mbedtls_md_context_t shaCtx;
            mbedtls_md_type_t md_type = MBEDTLS_MD_SHA256;
            mbedtls_md_init(&shaCtx);
            mbedtls_md_setup(&shaCtx, mbedtls_md_info_from_type(md_type), 0);
            mbedtls_md_starts(&shaCtx);
            mbedtls_md_update(&shaCtx, encrypted.data(), encrypted.size());
            mbedtls_md_finish(&shaCtx, sha256.data());
            mbedtls_md_free(&shaCtx);
            // logDataBuffer("SHA-256", sha256);

            // returned challenge should be challenge + iv vector
            randomBytes.insert(randomBytes.end(), aesIV.begin(), aesIV.end());
            // logDataBuffer("Concat challenge", randomBytes);

            // format challenge as hex string
            stringstream challengeSS;
            challengeSS << std::hex;
            for (const auto& byte : randomBytes) {
                challengeSS << std::setw(2) << std::setfill('0') << static_cast<int>(byte);
            }
            string challengeHexStr = challengeSS.str();

            // format the SHA-256 siganture of the encrypted challenge as a hex string
            stringstream signatureSS;
            signatureSS << std::hex;
            for (const auto& byte : sha256) {
                signatureSS << std::setw(2) << std::setfill('0') << static_cast<int>(byte);
            }
            string signatureHexStr = signatureSS.str();

            // elogd(kDiagLogTag, "Challenge: {}\nSignature: {}", challengeHexStr, signatureHexStr);

            // and fill those into our result json
            result["challenge"] = challengeHexStr;
            result["signature"] = signatureHexStr;
            return std::nullopt;
        } else if (method == "getLog") {
            result["log"] = elog::history::read();
            return std::nullopt;
        } else if (method == "getStatus") {
            result["status"] = status::getJSONRepresentation();
            return std::nullopt;
        }

        return make_pair(-1, "Unknown method");
    }

    void logDataBuffer(string name, vector<uint8_t> const& buffer)
    {
        stringstream ss;
        ss << std::hex;
        for (const auto& byte : buffer) {
            ss << std::setw(2) << std::setfill('0') << static_cast<int>(byte);
        }
        elogd(kDiagLogTag, "{} data: {}", name, ss.str());
    }

    void registerBLEHooks()
    {
        ble::addJSONRPCHandler("diag", [this](string method, nlohmann::json const& params, nlohmann::json& result) -> optional<ble::Error> {
            return handleJSONRPC(method, params, result);
        });
    }

    State getState()
    {
        return mState;
    }

private:

    Config const mConfig;
    State mState;
    uint8_t mNextCrashIndex;
    bool mCrashIndexWrapped;
    wl_handle_t mFATFsWLHandle;

    unique_ptr<PersistentStore> mNVS;
    unique_ptr<Timer> mStartBinFileSendTimer;
    string mPrevBootLog;
};

unique_ptr<CrashReporterService> sCrashService = nullptr;

void initAndRunEarlyStartup(Config const& conf)
{
    assert(sCrashService == nullptr);
    sCrashService = make_unique<CrashReporterService>(conf);
}
void runLateInit()
{
    assert(sCrashService);
    sCrashService->runLateInit();
}

void registerBLEService()
{
    assert(sCrashService);
    sCrashService->registerBLEHooks();
}

State getState()
{
    assert(sCrashService);
    return sCrashService->getState();
}

bool didCrashReset()
{
    return CrashReporterService::crashed();
}

void saveDiagnostics()
{
    assert(sCrashService);
    sCrashService->saveDiagnostics();
}
void saveDiagnosticsSync()
{
    assert(sCrashService);
    sCrashService->saveDiagnosticsSync();
}

void printCPUStats()
{
    auto numTasks = uxTaskGetNumberOfTasks();
    vector<TaskStatus_t> taskStatuses(numTasks);
    uxTaskGetSystemState(taskStatuses.data(), taskStatuses.size(), NULL);

    emio::print("\n ===== CPU SNAPSHOT =====\n\tFree Internal RAM: {:.1f} kB, External RAM: {:.1f} kB, NumTasks: {}\n", (float)esp_get_free_internal_heap_size() / 1000.f,
            (float)heap_caps_get_free_size( MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM ) / 1000.f, numTasks);

    emio::print("{:>16} {:>6} {:>10} {:>10}\n", "Task", "Core", "Priority", "MinStack");
    for (auto const& task : taskStatuses) {
        emio::print("{:>16} {:>6} {:>10} {:>10}\n", task.pcTaskName, task.xCoreID, task.uxCurrentPriority, task.usStackHighWaterMark);
    }
}

}
}