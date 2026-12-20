//
//  main.h
//
//  Created by Jay Coggin on 11/11/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "app_statics.h"
#include "electrosleuth/platform/Platform.h"
#include "barbi_uart.h"
#include "electrosleuth/sause/WM8904Codec.h"
#include "electrosleuth/utility/PersistentStore.h"
#include "electrosleuth/media/Endpoint.h"
#include "electrosleuth/platform/host_id.h"
#include "electrosleuth/platform/static_rtos.h"
#include "BARBOutputPlugin.h"
#include "ntc_sensor.h"
#include "RicSerialUpdater.h"

#include <atomic>
#include <memory>
#include <optional>

void barbi_rx_msg_callback(uint8_t const* data, uint16_t len);
void wm8904_delay_us(uint32_t delay_us);
void wm8904_writeI2C(uint8_t regAddr, uint16_t regVal);
uint16_t wm8904_readI2C(uint8_t regAddr);

struct App_Context {

    WM8904Codec<
        SAUSE_SERVER_SAMPLE_RATE,
        SAUSE_MCLK_MULTIPLE,
        SAUSE_BIT_DEPTH,
        WM8904Input::line1,
        WM8904InputPGAGain::_3p2dB,
        -3,
        wm8904_delay_us,
        wm8904_writeI2C,
        wm8904_readI2C
    > codec;

    es::BARBOutputPlugin<
        SAUSE_SERVER_SAMPLE_RATE,
        SAUSE_SERVER_BLOCK_SIZE
    > output_plugin;

    barbi::UART_Interface <
        UART_NUM_1,
        BARBI_BAUD_RATE,
        pin::RIC_UART_RX,
        pin::RIC_UART_TX,
        BARBI_MAX_TX_PAYLOAD_SIZE,
        BARBI_MAX_RX_PAYLOAD_SIZE,
        barbi_rx_msg_callback
    > barbi;

    barb::ric_fw::RicSerialUpdater <
        BARBI_BAUD_RATE,
        pin::RIC_UART_RX,
        pin::RIC_UART_TX,
        pin::RIC_RESET,
        pin::RIC_BOOTLOAD_SEL
    > ric_updater;

    NTCSensor<pin::NTC_TEMP_ADC> ntc_sensor;

    es::PersistentStore* nvs;

    std::optional<es::a2dp::State> prev_a2dp_state;

    std::string ric_fw_version;
    rhid::Id host_id;

    struct Supported_Host {
        rhid::Id host_id;
        std::string host_name;
    };
    std::vector<Supported_Host> supported_hosts;
    int16_t ric_internal_temp_cc;
    int16_t ntc_temp_cc;

    void init_ric_checkin_gate() {
        ric_checkin_semaphore.init();
    }

    void begin_ric_checkin_wait() {
        ric_checkin_semaphore.take(0);
        ric_checkin_waiting.store(true, std::memory_order_release);
    }

    void signal_ric_checkin() {
        if (ric_checkin_waiting.load(std::memory_order_acquire)) {
            ric_checkin_semaphore.give();
        }
    }

    bool wait_for_ric_checkin(uint32_t ms_to_wait) {
        bool checked_in = ric_checkin_semaphore.take(ms_to_wait);
        ric_checkin_waiting.store(false, std::memory_order_release);
        if (!checked_in) {
            ric_checkin_semaphore.take(0);
        }
        return checked_in;
    }

    void cancel_ric_checkin_wait() {
        ric_checkin_waiting.store(false, std::memory_order_release);
        ric_checkin_semaphore.take(0);
    }

private:
    SBinary_Semaphore ric_checkin_semaphore;
    std::atomic_bool ric_checkin_waiting = false;
};

namespace barb {

// container struct for compile-time options that are referenced at runtime in various parts of the codebase
struct Options {

    // whether to save crash reports to the /files partition on boot if a crash caused a reset
    bool crash_saveReports = true;

    // number of consecutive crash resets allowed to occur before we declare we've entered a crash loop and stop
    // in an early boot state to allow for BLE OTA or other recovery
    uint8_t crash_crashLoopThresh = 3;

    // start a tone generator test output at startup instead of the normal media system
    bool media_doOutputToneTest = false;

    // level in dB of sine tone output if test is enabled
    float media_outputToneTestLeveldB = 0.f;
    float media_outputToneTestFreqHz = 240.f;

    // if true, a period of sine tone will be sent to each output successively, with a period of silence between each (useful for latency or logic measurements)
    // requires media_doOutputToneTest to be true
    bool media_doRoundRobinBurstMode = false;

    // audio sample rate to run the sause system audio server at. Note clients can have different rates, this sets what the hardware runs at.
    uint32_t sause_serverSampleRate = 44100;

    // block size (aka DMA period size) in number of frames for the sause server. Audio processing is triggered every time this number of audio 
    // frames is clocked in/out.
    uint16_t sause_serverBlockSize = 256;

    // rate at which the MCLK output runs relative to the audio sample rate, given as a multiple of fs (eg. 128. 256, 384, etc.)
    // 128 is required for TWAC functionality with >1 foot Cat-5 cable length, higher causes signal integrity issues
    uint16_t sause_mclkMultiple = 256;

    // audio sample bit depth
    uint8_t sause_bitDepth = 32;

    // logs periodic CPU usage stats for sause realtime processing
    bool sause_logCPUStats = false;

    // force an erase of all NVS electrosleuth "settings" registered in the settings subsystem at startup
    bool settings_eraseAll = false;
};

// the static const instance of the options struct, referenced in code as `barb::opts::domain_someOptAbove`
static Options const opts = {};

}