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
#include "rbci_uart.h"
#include "electrosleuth/sause/WM8904Codec.h"
#include "electrosleuth/utility/PersistentStore.h"
#include "electrosleuth/media/Endpoint.h"
#include "electrosleuth/platform/host_id.h"
#include "electrosleuth/platform/static_rtos.h"
#include "RSBTOutputPlugin.h"
#include "ntc_sensor.h"
#include "RcuSerialUpdater.h"

#include <atomic>
#include <memory>
#include <optional>

void rbci_rx_msg_callback(uint8_t const* data, uint16_t len);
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

    es::RSBTOutputPlugin<
        SAUSE_SERVER_SAMPLE_RATE,
        SAUSE_SERVER_BLOCK_SIZE
    > output_plugin;

    rbci::UART_Interface <
        UART_NUM_1,
        RBCI_BAUD_RATE,
        pin::RCU_UART_RX,
        pin::RCU_UART_TX,
        RBCI_MAX_TX_PAYLOAD_SIZE,
        RBCI_MAX_RX_PAYLOAD_SIZE,
        rbci_rx_msg_callback
    > rbci;

    rsbt::rcu_fw::RcuSerialUpdater <
        RBCI_BAUD_RATE,
        pin::RCU_UART_RX,
        pin::RCU_UART_TX,
        pin::RCU_RESET,
        pin::RCU_BOOTLOAD_SEL
    > rcu_updater;

    NTCSensor<pin::NTC_TEMP_ADC> ntc_sensor;

    es::PersistentStore* nvs;

    std::optional<es::a2dp::State> prev_a2dp_state;

    std::string rcu_fw_version;
    rhid::Id host_id;

    struct Supported_Host {
        rhid::Id host_id;
        std::string host_name;
    };
    std::vector<Supported_Host> supported_hosts;
    int16_t rcu_internal_temp_cc;
    int16_t ntc_temp_cc;

    void init_rcu_checkin_gate() {
        rcu_checkin_semaphore.init();
    }

    void begin_rcu_checkin_wait() {
        rcu_checkin_semaphore.take(0);
        rcu_checkin_waiting.store(true, std::memory_order_release);
    }

    void signal_rcu_checkin() {
        if (rcu_checkin_waiting.load(std::memory_order_acquire)) {
            rcu_checkin_semaphore.give();
        }
    }

    bool wait_for_rcu_checkin(uint32_t ms_to_wait) {
        bool checked_in = rcu_checkin_semaphore.take(ms_to_wait);
        rcu_checkin_waiting.store(false, std::memory_order_release);
        if (!checked_in) {
            rcu_checkin_semaphore.take(0);
        }
        return checked_in;
    }

    void cancel_rcu_checkin_wait() {
        rcu_checkin_waiting.store(false, std::memory_order_release);
        rcu_checkin_semaphore.take(0);
    }

private:
    SBinary_Semaphore rcu_checkin_semaphore;
    std::atomic_bool rcu_checkin_waiting = false;
};

namespace rsbt {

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

// the static const instance of the optinos struct, referenced in code as `rsbt::opts::domain_someOptAbove`
static Options const opts = {};

}