//
//  main.cpp
//
//  Created by Jay Coggin on 11/11/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#include "main.h"
#include "app_statics.h"

#include "SettingsTables.h"
#include "MediaApp.h"
#include "RicSerialUpdater.h"
#include "RadioStateParser.h"
#include "UISoundSource.h"

#include "electrosleuth/utility/Timer.h"
#include "electrosleuth/utility/PersistentStore.h"
#include "electrosleuth/platform/GPIO.h"
#include "electrosleuth/platform/Platform.h"
#include "electrosleuth/sause/AIC3104Codec.h"
#include "electrosleuth/platform/CrashReporter.h"
#include "electrosleuth/platform/FactoryReset.h"
#include "electrosleuth/platform/Status.h"
#include "electrosleuth/platform/BackgroundTask.h"
#include "electrosleuth/bluetooth/A2DPApp.h"
#include "electrosleuth/bluetooth/BLEServer.h"
#include "electrosleuth/bluetooth/BLEOTA.h"
#include "electrosleuth/media/MediaCenter.h"
#include "sause/clients/ToneGenerator.h"
#include "sause/ESP32Allocators.h"
#include "sause/Server.h"
#include "barbi_handler.h"
#include "emio/emio.hpp"
#include "magic_enum/magic_enum.hpp"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <math.h>
#include <stdio.h>
#include <memory>
#include <string>
#include <cstring>
#include <type_traits>

using namespace std;
using namespace es;


App_Context _ctx;
barbi::Request_Handler _barbi_handler;

void wm8904_delay_us(uint32_t delay_us)
{
    usleep(delay_us);
}
void wm8904_writeI2C(uint8_t regAddr, uint16_t regVal)
{
    std::array<uint8_t, 3> data = {regAddr, (uint8_t)((regVal >> 8) & 0xFF), (uint8_t)(regVal & 0xFF)};
    // std::array<uint8_t, 2> data = {regAddr, (uint8_t)((regVal >> 8) & 0xFF)};
    uint8_t attempt = 0;
    static constexpr uint8_t MAX_ATTEMPTS = 15;
    while (attempt < MAX_ATTEMPTS) {
        if (platform::tryWriteBytesI2C(WM8904_I2C_ADDR, data.data(), data.size())) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(30));
        elogw("WM8904 codec I2C write of value 0x{:X} to address 0x{:X} failed, retrying...", regVal, regAddr);
        attempt++;
    }
    if (attempt >= MAX_ATTEMPTS) {
        eloge("WM8904 codec I2C write failed after {} attempts", MAX_ATTEMPTS);
        esp_restart();
    }
}
uint16_t wm8904_readI2C(uint8_t regAddr)
{
    std::array<uint8_t, 2> data;
    platform::readBytesI2C(WM8904_I2C_ADDR, regAddr, data.data(), data.size());
    uint16_t regVal = (data[0] << 8) | data[1];
    return regVal;
}

void barbi_rx_msg_callback(uint8_t const* data, uint16_t len) {
    uint16_t rsp_len = _barbi_handler.handle_message(data, len, _ctx.barbi.get_tx_payload_buffer(), _ctx.barbi.get_tx_payload_buffer_len());
    if (rsp_len > 0) {
        _ctx.barbi.send_payload(rsp_len);
    }
}

void handle_a2dp_state_change(a2dp::State a2dp) {

    if (_ctx.prev_a2dp_state && *_ctx.prev_a2dp_state == a2dp) {
        return;
    }
    _ctx.prev_a2dp_state = a2dp;

    uint8_t* tx_buffer = _ctx.barbi.get_tx_payload_buffer();
    tx_buffer[0] = barbi::Opcode(barbi::Domain::media, static_cast<uint8_t>(barbi::Media_Method::a2dp_state_change), false).encode();
    barbi::media::A2DP_State_Change_Notification_Args* args = reinterpret_cast<barbi::media::A2DP_State_Change_Notification_Args*>(tx_buffer + 1);

    args->connected = a2dp.connected;
    args->transport = static_cast<barbi::media::Transport_State>(a2dp.transport);
    memcpy(args->connected_dev_addr, a2dp.connectedDeviceAddr.data(), 6);
    args->artist_str_len = a2dp.artist.length();
    args->album_str_len = a2dp.album.length();
    args->track_str_len = a2dp.title.length();

    uint32_t offset = 0;
    memcpy(args->strings + offset, a2dp.artist.data(), a2dp.artist.length());
    offset += a2dp.artist.length();

    memcpy(args->strings + offset, a2dp.album.data(), a2dp.album.length());
    offset += a2dp.album.length();

    memcpy(args->strings + offset, a2dp.title.data(), a2dp.title.length());
    offset += a2dp.title.length();

    _ctx.barbi.send_payload(sizeof(barbi::media::A2DP_State_Change_Notification_Args) + offset);
}

namespace barb {

template<bool ENABLE_TASK_STATS_LOGGING>
class App
{
public:

    // our entry point at boot
    void start()
    {
        emio::print("                 |-------------- RETROFIT SYSTEM 1 APPLICATION EARLY START -------------|\n");
        _instance = this;

        // minimal init before running crash reporter check. We'll need NVS storage
        ESP_ERROR_CHECK(platform::initNVStorage());

        // ensure this is set before we call platform::getDeviceInfo()
        platform::setFirmwareCompatString("es-rs1");

        // start the background task, which can be needed by the crash reporter
        background_task_conf_t bgTaskConf = {
            .stack_size = 4096,
            .priority = 5,
        };
        background_task_init(bgTaskConf);

        // run the crash reporter service which will do a few things in the case of a reset after crash (panic) if saving is enabled:
        //    a) copy the coredump written to the coredump partition at crash-time to a file at /files/crashX.cor for retrieval later
        //    b) copy the contents of the log buffer from before the crash as well as other metadata to a JSON file at /files/crashX.jsn for retrieval later
        crash::initAndRunEarlyStartup({
            .saveCrashReports = barb::opts.crash_saveReports,
            .crashLoopThreshhold = barb::opts.crash_crashLoopThresh,
            // this is the AES-128 key used for generating crash report signatures to prove device authenticity to the backend server
            // only the backend and us know this key
            .signatureGenAESKey = {0xca, 0x4c, 0x59, 0x4a, 0xb9, 0x98, 0xe3, 0x48, 0xc8, 0x17, 0x7b, 0x8a, 0xfc, 0x90, 0x8e, 0x0a},
            .deviceInfo = platform::getDeviceInfo()
        });

        // init logging after crash reporter runs - this blows away pre-crash logs in the ring buffer
        elog::history::init();
        elog::history::capture_esp_idf_logs();

        heap_caps_register_failed_alloc_callback([](size_t size, uint32_t caps, const char * functionName) {
            printf("##### Malloc failed in \"%s\" ! Size=%u Caps=0x%lX\n", functionName, size, caps);
        });

        elogi("|-------------- RETROFIT SYSTEM 1 APPLICATION LATE START --------------|");
        crash::runLateInit();

        auto const platInfo = platform::getDeviceInfo();
        elogi("Model: {}, Serial: {}, FW Version: {}", platInfo.model, platInfo.serialNumber, platInfo.firmwareVersion);

        printRAMUsage("Late start");

        // if we're crash-looping, bring up the BLE service so hopefully we can grab diagnositcs or get an OTA update
        if (crash::getState().crashLoopDetected) {
            eloge(" #### CRASH LOOP DETECTED, entering basic recovery mode");
            initBT();
            startBLEService();
            return;
        }

        // NO EXTERNAL HARDWARE INTERACTIONS BEFORE HERE

        // init core GPIO and GPIO server
        ESP_ERROR_CHECK(platform::initGPIO());

        _ctx.ntc_sensor.init();

        _ctx.init_ric_checkin_gate();
        _barbi_handler.init(&_ctx);
        _ctx.barbi.init();

        // drive the RESET line high to bring codec out of reset
        bringICsOutofReset();

        // init I2C
        ESP_ERROR_CHECK(platform::initI2CMaster(I2C_PORT, pin::I2C_SCL, pin::I2C_SDA));

        // init the settings subsystem with our settings table
        settings::Config settingsConf = {
            .eraseAll = barb::opts.settings_eraseAll,
            .settingsStart = AUDIO_ENABLE_OUTPUT_DSP_PLUGIN ? barb::SETTINGS_TABLE_WITH_DSP : barb::SETTINGS_TABLE_BASE,
        };
        settings::init(settingsConf);
        settings::addListener([this](const char* k, settings::SettingsValue value) {
            handleSettingsChange(k, value);
        });

        // run the built-in self-test (BIST), and if it fails, enter a "recovery mode" where just the BLE server is active
        if (!runBIST()) {
            eloge("BIST failed. Fatal hardware error.");
            initBT();
            startBLEService();
            settings::registerBLEService();
            return;
        }

        // save a crash report if we crash reset
        bool didCrashReset = crash::didCrashReset();
        if (didCrashReset) {
            crash::saveDiagnosticsSync();
        }

        startAudioServer(barb::opts.sause_serverSampleRate, barb::opts.sause_serverBlockSize);

        printRAMUsage("Post audio server start");

        // start our media app, which will do a minimal init to read back the last source from NVS
        BARBMediaApp::Config mediaConf = {
        };
        mMediaApp = make_unique<BARBMediaApp>(mediaConf);

        _ctx.nvs = new es::PersistentStore("rs1app");
        auto lastSrcPair = _ctx.nvs->get<bool>(NVS_KEY_LAST_SRC_WAS_SHARED);
        mLastRadioSource = (lastSrcPair.first == ESP_OK) ? (lastSrcPair.second ? RadioSource::shared : RadioSource::notShared) : RadioSource::unknown;

        mMediaApp->selectSource(media::Source::a2dp);

        printRAMUsage("Pre-BT start");

        // startup BT and BLE stack - this will take ~500ms total
        initBT();

        startBLEService();

        printRAMUsage("Post-BT start");

        // init the UI sound source
        uisound_init();

        // round-robin output test indefinitely sends tones to all sause output channels
        if (barb::opts.media_doOutputToneTest) {

            // setup the format for our tone generator sause client
            sause::Format fmt = {
                .numInChannels = 0,
                .numOutChannels = 2,
                .sampleRate = barb::opts.sause_serverSampleRate,
                .outputType = sause::OutputType::foreground
            };

            // configure, create, and start our tone generator source
            // if burst mode is enabled, about 183ms of silence will be inserted between each period,
            // and each period is sent to a successive output channel. Otherwise, the tone will be sent
            // to all channels simultaneously with no silence between periods (continuous tone)
            sause::ToneGeneratorClient::Config toneConf = {
                .format = fmt,
                .sineFreq = barb::opts.media_outputToneTestFreqHz,
                .gaindB = barb::opts.media_outputToneTestLeveldB,
                .interPeriodSilenceFrames = (uint16_t)(barb::opts.media_doRoundRobinBurstMode ? 8000 : 0),
                .doInterPeriodRoundRobin = barb::opts.media_doRoundRobinBurstMode
            };
            mToneGen = make_unique<sause::ToneGeneratorClient>(toneConf);
        }
        // otherwise, start the media app to control the audio system
        else {
            mMediaApp->runLateInit([](media::State const& state){
                a2dp::State const& a2dp = *state.a2dp;
                handle_a2dp_state_change(a2dp);
            });
        }

        settings::registerBLEService();
        settings::applyFromNVS();

        platform::setBluetoothDiscoverable(true);

        printRAMUsage("Startup Complete");
        _ctx.barbi.notify_booted();

        if constexpr (ENABLE_TASK_STATS_LOGGING) {
            mPrintStatsTimer.init(nullptr);
            mPrintStatsTimer.start();
        }
    }

    void applyRadioState(RadioState const& rs)
    {
        // create a mutable string stream that we'll add a comma-separated list of pressed buttons to
        stringstream btnStr;
        if (rs.btn_playPause) btnStr << "Play/Pause, ";
        if (rs.btn_prev) btnStr << "Prev, ";
        if (rs.btn_next) btnStr << "Next, ";
        if (rs.btn_rwd) btnStr << "RWD, ";
        if (rs.btn_ff) btnStr << "FF, ";
        if (rs.btn_sharedSrcToggle) btnStr << "Shared Source Toggle, ";
        if (rs.btn_conn) btnStr << "Conn, ";
        // remove the trailing comma and space
        string btnStrFinal = btnStr.str();
        if (!btnStrFinal.empty()) {
            btnStrFinal = btnStrFinal.substr(0, btnStrFinal.size() - 2);
        } else {
            btnStrFinal = "None";
        }
        elogi(">>> RADIO STATE VECTOR UPDATED: Source = {}, Button(s) Pressed = {}", getRadioSourceString(rs.source), btnStrFinal);
        elogi(">>>     Volume (dB)={:.1f}, LF Att={:.1f}, RF Att={:.1f}, LR Att={:.1f}, RR Att={:.1f}, Bass={:.0f}, Treble={:.0f} ",
                rs.voldB, rs.attenLF, rs.attenRF, rs.attenLR, rs.attenRR, rs.bassdB, rs.trebledB);

        if (rs.source != RadioSource::unknown && rs.source != mLastRadioSource) {
            mLastRadioSource = rs.source;
            elogi("Updating NVS radio source to {}", getRadioSourceString(rs.source));
            _ctx.nvs->set(NVS_KEY_LAST_SRC_WAS_SHARED, rs.source == RadioSource::shared);
        }

        // send state to media app where we'll do something with it
        mMediaApp->onRadioStateChange(rs);
    }

    void printRAMUsage(std::string checkpoint)
    {
        elogi("RAM Checkpoint: {}. Free Internal: {:.1f} kB, External: {:.1f} kB", checkpoint, (float)esp_get_free_internal_heap_size() / 1000.f,
            (float)heap_caps_get_free_size( MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM ) / 1000.f);
    }

    void initBT()
    {
        auto devInfo = platform::getDeviceInfo();

        elogi("Starting Bluetooth PHY and stack...");

        // read the Bluetooth name from NVS if it exists
        string bt_name = "RS-1 Radio";
        auto btNamePair = _ctx.nvs->get<std::string>(NVS_KEY_BT_NAME);
        if (btNamePair.first == ESP_OK) {
            bt_name = btNamePair.second;
        }
        elogi("Using Bluetooth name: {}", bt_name);

        // Startup the Bluetooth & Bluedroid stack
        ESP_ERROR_CHECK(platform::initBluetooth({
            .deviceName = bt_name,
            .deviceType = platform::BTConfig::DeviceType::carStereo,
            .useMaxTxPower = false
        }));
        elogi("Bluetooth initialized");
    }

    void startBLEService()
    {
        auto devInfo = platform::getDeviceInfo();
        // start our BLE server
        ble::Config bleConf = {
            .deviceName             = devInfo.bluetoothName,
            // byte ordering of UUIDs are declared backwards with respect to the way the UUID is written
            // Electrosleuth Service UUID: a9c5887f-6dfb-4821-8a44-7c76efe3b97a
            .serviceUUID                    = {0x7a, 0xb9, 0xe3, 0xef, 0x76, 0x7c, 0x44, 0x8a, 0x21, 0x48, 0xfb, 0x6d, 0x7f, 0x88, 0xc5, 0xa9},
            // JSONRPC IO Characteristic UUID: c30e58af-5e53-4050-a8b1-ccd3a13e01f0
            .characteristicUUID_JSONRPC     = {0xf0, 0x01, 0x3e, 0xa1, 0xd3, 0xcc, 0xb1, 0xa8, 0x50, 0x40, 0x53, 0x5e, 0xaf, 0x58, 0x0e, 0xc3},
            // Binary IO Characteristic UUID: 03d0b68a-45c0-4eb6-8b12-f80e525860da
            .characteristicUUID_Binary      = {0xda, 0x60, 0x58, 0x52, 0x0e, 0xf8, 0x12, 0x8b, 0xb6, 0x4e, 0xc0, 0x45, 0x8a, 0xb6, 0xd0, 0x03},
        };
        ble::startServer(bleConf);

        ble::addJSONRPCHandler("device", [this](string method, nlohmann::json const& params, nlohmann::json& result) -> optional<ble::Error> {
            if (method == "getInfo") {
                auto crashInfo = crash::getState();
                auto deviceInfo = platform::getDeviceInfo();

                result["model"] = deviceInfo.model;
                result["compat"] = deviceInfo.firmwareCompat;
                result["hostId"] = _ctx.host_id.as_uint32();
                auto hostNamePair = _ctx.nvs->get<std::string>(NVS_KEY_HOST_NAME);
                result["hostName"] = hostNamePair.first == ESP_OK ? hostNamePair.second : "UNSET";
                result["barbFwVer"] = deviceInfo.firmwareVersion;
                result["ricFwVer"] = _ctx.ric_fw_version;
                result["serial"] = deviceInfo.serialNumber;
                result["crashTot"] = crashInfo.totalCrashes;
                result["crashNew"] = crashInfo.newCrashes;
                result["lifetc"] = crashInfo.lifetimeCrashes;
                return nullopt;
            } else if (method == "reboot") {
                _ctx.barbi.reboot_system();
            }
            return make_pair(-1, emio::format("Unknown method: \"{}\"", method));
        });

        ble::addJSONRPCHandler("rs1", [this](string method, nlohmann::json const& params, nlohmann::json& result) -> optional<ble::Error> {
            if (method == "setHost") {
                if (!params.contains("id") || !params["id"].is_number()){
                    return make_pair(-1, "Missing or non-number \"id\" field");
                }
                _ctx.barbi.change_host_id(params["id"].get<uint32_t>());

            } else if (method == "getSupHosts") {

                // Get the host IDs supported by the RIC
                std::map<uint32_t, std::string> supported_host_ids;
                for (auto host : _ctx.supported_hosts) {
                    supported_host_ids[host.host_id.as_uint32()] = host.host_name;
                }
                result["ids"] = supported_host_ids;
            } else {
                return make_pair(-1, emio::format("Unknown method: \"{}\"", method));
            }
            return nullopt;
        });

        // register device info status providers
        std::vector<es::status::Attribute> attributes = {
            {"s.uptm", "System Uptime (ms)"},
            {"s.rtmp", "RIC Internal Temp (°cC)"},
            {"s.btmp", "PCB Temp (°cC)"},
            {"a.lil", "Left factory audio input level (dB)"},
            {"a.lir", "Right factory audio input level (dB)"},
            {"a.lol", "Left Output Level (dB)"},
            {"a.lor", "Right Output Level (dB)"},
        };
        es::status::registerProvider(attributes, [this](es::status::ValueMap& values) {
            values["s.uptm"] = (int)(esp_timer_get_time() / 1e3);
            values["s.rtmp"] = _ctx.ric_internal_temp_cc;
            // TODO move to using _ctx.ntc_temp_cc once RS-1 samples the NTC
            values["s.btmp"] = static_cast<int16_t>(_ctx.ntc_sensor.read_temp_mC() / 10.f);
            values["a.lil"] = (int)(sause::server::getInputSignalLevel(0) * 100.f);
            values["a.lir"] = (int)(sause::server::getInputSignalLevel(1) * 100.f);
            values["a.lol"] = (int)(sause::server::getOutputSignalLevel(0) * 100.f);
            values["a.lor"] = (int)(sause::server::getOutputSignalLevel(1) * 100.f);
        });

        // start our BLE OTA service
        ble::ota::Config otaConf = {
            // this is the key used to encrypt firmware images prior to making available for download, which we decrypt upon receiving
            .aesKey = {0x64, 0xaf, 0x72, 0xcc, 0x02, 0xbe, 0x35, 0xc8, 0x54, 0xe4, 0x64, 0x9c, 0x33, 0x05, 0xf3, 0x40}
        };
        ble::ota::init(otaConf);

        ble::ota::registerPreStartHook([this]() {
            enterUtilityMode();
        });
        ble::ota::registerRicFWInstallStatusHandler([this]() -> ble::ota::RicInstallStatus {

            ble::ota::RicInstallStatus status;
            ric_fw::Status updaterStatus = _ctx.ric_updater.getStatus();
            if (_ctx.ric_updater.is_initialized() || updaterStatus.state == ric_fw::State::done) {
                switch (updaterStatus.state) {
                    case ric_fw::State::rebootingRic:
                    case ric_fw::State::syncing:
                        status.phase = ble::ota::RicInstallPhase::startingBootloader;
                        break;
                    case ric_fw::State::writing:
                        status.phase = ble::ota::RicInstallPhase::writing;
                        status.bytesWritten = updaterStatus.bytesWritten;
                        break;
                    case ric_fw::State::sealing:
                    case ric_fw::State::startingApp:
                        status.phase = ble::ota::RicInstallPhase::finalizing;
                        break;
                    case ric_fw::State::done:
                        status.phase = ble::ota::RicInstallPhase::done;
                        break;
                    case ric_fw::State::error:
                        status.phase = ble::ota::RicInstallPhase::error;
                        status.error = magic_enum::enum_name(updaterStatus.error);
                        break;
                }
            } else {
                status.phase = ble::ota::RicInstallPhase::idle;
            }
            return status;
        });
        ble::ota::registerRicFWRxHandler([this](uint8_t const* data, uint32_t len) {

            // close the UART used for normal BARBI communication
            _ctx.barbi.close_uart();

            // init the updater object which reopens the UART
            _ctx.ric_updater.init();

            // prepare the updater with the firmware data
            _ctx.ric_updater.prepareForUpdate(data, len);

            background_task_run([this]() {
                _ctx.begin_ric_checkin_wait();

                // do the RIC firmware update
                ric_fw::Error err = _ctx.ric_updater.doUpdate();
                if (err != ric_fw::Error::none) {
                    _ctx.cancel_ric_checkin_wait();
                    eloge("Failed to update RIC firmware. Error = {} (Code={})", magic_enum::enum_name(err), (int)err);
                    return;
                } else {
                    elogi("RIC firmware update successful.");
                }

                _ctx.ric_updater.close_uart();

                _ctx.barbi.init();

                static constexpr uint32_t RIC_CHECKIN_TIMEOUT_MS = 1000;
                if (!_ctx.wait_for_ric_checkin(RIC_CHECKIN_TIMEOUT_MS)) {
                    _ctx.ric_updater.fail_boot_confirmation();
                    eloge("Timed out waiting for RIC check-in after firmware update.");
                    return;
                }

                _ctx.ric_updater.confirm_booted();
                elogi("RIC firmware update complete and check-in received.");
            });
        });

        // register any other system BLE services
        crash::registerBLEService();
        factoryReset::registerBLEService();
        factoryReset::registerPreStartHook([this]() {
            enterUtilityMode();
        });
        factoryReset::registerHandler([this]() {
            elogi("Sending factory reset notification to RIC");
            _ctx.barbi.factory_reset();
        });
        status::registerBLEService();
    }

    void enterUtilityMode()
    {
        elogi("Entering utility mode - stopping media");

        // stop all media sources
        media::stop();

        // disconnect BT classic profiles and don't allow ourselves to be connectable
        platform::setBluetoothDiscoverable(false);
        a2dp::execute(media::Command(media::cmd::Disconnect()));

        // stop rendering audio alltogether
        sause::server::stop();
    }

    void bringICsOutofReset()
    {
        // set ESP IO12 as output high
        ESP_ERROR_CHECK(gpio_set_level(pin::RESET, 1));
        gpio_config_t resetConf = {};
        resetConf.mode = GPIO_MODE_OUTPUT;
        resetConf.pin_bit_mask = 1ULL << pin::RESET;
        ESP_ERROR_CHECK(gpio_config(&resetConf));
    }

    bool runBIST()
    {
        bool passed = true;

        elogi("Running built-in self-test...");

        if (platform::i2cDeviceResponsinve(I2C_PORT, WM8904_I2C_ADDR)) {
            elogi("   WM8904 Codec ... OK");
        } else {
            eloge("  WM8904 Codec ... NOT DETECTED");
            passed = false;
        }

        return passed;
    }

private:

    void startAudioServer(uint32_t sampleRate, uint16_t blockSize)
    {
        es::platform::registerI2CDevice(WM8904_I2C_ADDR, 400e3);

        sause::server::Config serverConf = {
            .mclk = pin::I2S_MCLK,
            .bclk = pin::I2S_BCLK,
            .lrclk = pin::I2S_LRCLK,
            .dout1 = pin::I2S_DSPK,
            .dout2 = GPIO_NUM_NC,
            .din1 = pin::I2S_DIN,
            .din2 = GPIO_NUM_NC,
            .serverProfile = GPIO_NUM_NC,
            .clientProfile = GPIO_NUM_NC,
            .mclkMultiple = barb::opts.sause_mclkMultiple,
            .logCPUStats = barb::opts.sause_logCPUStats,
            .enableInputLevelMetering = true,
            .enableOutputLevelMetering = true,
            .clientTimeoutRealtimePercent = 95
        };

        sause::BitDepth bitDepth;
        switch (barb::opts.sause_bitDepth) {
            case 16: bitDepth = sause::BitDepth::_16bit; break;
            case 24: bitDepth = sause::BitDepth::_24bit; break;
            case 32: bitDepth = sause::BitDepth::_32bit; break;
            default: bitDepth = sause::BitDepth::_16bit; break;
        }

        sause::server::Format fmt = {
            .numInChannels = 2,
            .numOutChannels = 2,
            .sampleRate = sampleRate,
            .bitDepth = bitDepth,
            .bufferSize = blockSize
        };
        sause::server::init(serverConf, fmt, &_ctx.codec);

        if constexpr (AUDIO_ENABLE_OUTPUT_DSP_PLUGIN) {
            _ctx.output_plugin.init();
            sause::server::registerOutputPlugin(&_ctx.output_plugin);
        }

        sause::server::start();
    }

    void handleSettingsChange(std::string key, settings::SettingsValue value)
    {
        // elogd("Set settting key: {}", key);

        using DSPParameter = sause::DSPParameter;

        // audio DSP
        if (key == "aud.eq.en") {
            _ctx.output_plugin.setParameter(DSPParameter::eqEnable, std::get<bool>(value));
        } else if (key == "aud.eq.0.gain") {
            _ctx.output_plugin.setParameter(DSPParameter::eqGainBand0, std::get<float>(value));
        } else if (key == "aud.eq.0.freq") {
            _ctx.output_plugin.setParameter(DSPParameter::eqFrequencyBand0, std::get<float>(value));
        } else if (key == "aud.eq.1.gain") {
            _ctx.output_plugin.setParameter(DSPParameter::eqGainBand1, std::get<float>(value));
        } else if (key == "aud.eq.1.freq") {
            _ctx.output_plugin.setParameter(DSPParameter::eqFrequencyBand1, std::get<float>(value));
        } else if (key == "aud.eq.2.gain") {
            _ctx.output_plugin.setParameter(DSPParameter::eqGainBand2, std::get<float>(value));
        } else if (key == "aud.eq.2.freq") {
            _ctx.output_plugin.setParameter(DSPParameter::eqFrequencyBand2, std::get<float>(value));
        } else if (key == "aud.eq.3.gain") {
            _ctx.output_plugin.setParameter(DSPParameter::eqGainBand3, std::get<float>(value));
        } else if (key == "aud.eq.3.freq") {
            _ctx.output_plugin.setParameter(DSPParameter::eqFrequencyBand3, std::get<float>(value));
        } else if (key == "aud.eq.4.gain") {
            _ctx.output_plugin.setParameter(DSPParameter::eqGainBand4, std::get<float>(value));
        } else if (key == "aud.eq.4.freq") {
            _ctx.output_plugin.setParameter(DSPParameter::eqFrequencyBand4, std::get<float>(value));
        }
    }

    static void sPrintTaskStatsTimerCallback(void*)
    {
        crash::printCPUStats();
    }

    struct EmptyTimer {};
    std::conditional_t<
        ENABLE_TASK_STATS_LOGGING,
        TimerT<DIAG_PRINT_TASK_STATS_PERIOD_MS, true, sPrintTaskStatsTimerCallback>,
        EmptyTimer
    > mPrintStatsTimer;

    static inline App* _instance = nullptr;

    unique_ptr<sause::ToneGeneratorClient> mToneGen;
    std::unique_ptr<BARBMediaApp> mMediaApp;
    unique_ptr<RadioStateParser> mRadioStateParser;
    RadioProperties mRadioProps;
    int32_t mRicTemp_mC = 0;
    RadioSource mLastRadioSource = RadioSource::unknown;

    void on_sys_mon_update(int32_t temp_mC)
    {
        mRicTemp_mC = temp_mC;
    }

    static void _on_radio_state_update(uint8_t* data, uint16_t len) { _instance->on_radio_state_update(data, len); }
    static void _on_sys_mon_update(int32_t temp_mC) { _instance->on_sys_mon_update(temp_mC); }
};

}

using AppType = barb::App<DIAG_ENABLE_TASK_STATS_LOGS>;

EXT_RAM_BSS_ATTR AppType sApplication;

extern "C" {

void app_main(void)
{
    elog::set_task_color(MAIN_TASK_LOG_COLOR);

    // start the app
    sApplication.start();
}

}
