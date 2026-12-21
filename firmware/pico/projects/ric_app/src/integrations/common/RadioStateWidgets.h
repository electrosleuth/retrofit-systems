//
//  Created by Jay Coggin on 9/30/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "main.h"

#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/i2c_slave.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"
#include "hardware/adc.h"

#include "elog/elog.h"
#include "pico_platform.h"
#include "electrosleuth/utility/Timer.h"

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#include <stdlib.h>
#include <functional>
#include <memory>
#include <vector>

using namespace std;

class I2CSlaveSniffer;

static I2CSlaveSniffer* __sI2CSlaveSnifferPtr = nullptr;

class I2CSlaveSniffer
{
public:

    static constexpr uint8_t kMaxMessageSizeBytes = 32;

    struct Config {
        i2c_inst_t* i2cInst;
        uint8_t sclPin;
        uint8_t sdaPin;

        // address to monitor
        uint8_t i2cAddr;

        // called when a complete write message is sent to the address. Called from an IRQ context
        std::function<void(uint8_t const* data, uint8_t size)> onMessageRxIRQ;
    };

    struct RawMessage {
        uint8_t size = 0;
        uint8_t payload[kMaxMessageSizeBytes];
    };

    I2CSlaveSniffer(Config const& config)
        : mConfig(config)
    {
        __sI2CSlaveSnifferPtr = this;

        gpio_init(mConfig.sclPin);
        gpio_set_function(mConfig.sclPin, GPIO_FUNC_I2C);
        // gpio_pull_up(mConfig.sclPin);

        gpio_init(mConfig.sdaPin);
        gpio_set_function(mConfig.sdaPin, GPIO_FUNC_I2C);
        // gpio_pull_up(mConfig.sdaPin);

        i2c_init(mConfig.i2cInst, 400e3);

        i2c_slave_init(mConfig.i2cInst, mConfig.i2cAddr, &sI2CHandler);

        elogi("I2C sniffer initialized");
    }

    static void sI2CHandler(i2c_inst_t *i2c, i2c_slave_event_t event)
    {
        RawMessage* irqMsg = &__sI2CSlaveSnifferPtr->mIRQMsg;
        switch (event) {
            case I2C_SLAVE_RECEIVE:
                irqMsg->payload[irqMsg->size++] = i2c_read_byte_raw(__sI2CSlaveSnifferPtr->mConfig.i2cInst);
                if (irqMsg->size >= kMaxMessageSizeBytes) {
                    __sI2CSlaveSnifferPtr->mConfig.onMessageRxIRQ(irqMsg->payload, irqMsg->size);
                    irqMsg->size = 0;
                }
                break;
            case I2C_SLAVE_REQUEST:
            // TODO we don't expect to get read requests from the master, we don't want to answer

                // example code for sending a message anyway:
                i2c_write_byte_raw(__sI2CSlaveSnifferPtr->mConfig.i2cInst, 0x00);
                // increment our next byte to write out until we reach the end
                // if (sCurrI2CSlaveTxByteCount < sCurrI2CSlaveTxMessageSize - 1) {
                //     sCurrI2CSlaveTxByteCount++;
                // }
                break;
            case I2C_SLAVE_FINISH:
                if (irqMsg->size) {
                    __sI2CSlaveSnifferPtr->mConfig.onMessageRxIRQ(irqMsg->payload, irqMsg->size);
                    irqMsg->size = 0;
                }
                break;
        }
    }

private:
    Config mConfig;
    RawMessage mIRQMsg;
};

class PIOI2CSniffer
{
public:

    struct Message {
        uint8_t destAddr = 0xFF;
        bool isWrite;
        bool acked;
        uint8_t len = 0;
        uint8_t payload[128];

        // define an = operator to copy the data
        Message& operator=(const Message& other)
        {
            destAddr = other.destAddr;
            isWrite = other.isWrite;
            acked = other.acked;
            len = other.len;
            for (int i = 0; i < len; i++) {
                payload[i] = other.payload[i];
            }
            return *this;
        }
    };

    struct Config {
        PIO pio;

        uint16_t maxMessageLen;

        // called when a word of data is sniffed from an IRQ context. Should be sent to a task, then call process() below
        std::function<void(uint32_t word)> onRxIRQ;

        // called from within process() when a full message is sniffed
        std::function<void(Message const&)> onMessageRx;
    };

    PIOI2CSniffer(Config const& config)
        : mConfig(config)
    {
        setupPIO();
    }

    void process(uint32_t rxWord);

private:

    static void sDataRxIRQ();
    void setupPIO();

    Config const mConfig;
    Message mCurrMessage;
    uint mI2CSniffSMMain = 0;
};

class VolumePotReader
{
public:
    struct Config {
        uint adcPin;
        uint32_t readIntervalMS;
        std::function<void(uint8_t vol0to100)> onVolumeChange;
    };

    static constexpr uint8_t kNumReadingsPerSample = 10;

    VolumePotReader(Config const& config)
        : mConfig(config)
    {
        setup_adc_gpio(mConfig.adcPin);

        mTimer = make_unique<es::Timer>(mConfig.readIntervalMS, true, [this]() {

            uint16_t adcVal = getADCValue();
            uint8_t vol0to100 = (adcVal * 100) / 4095;
            bool volChanged = false;

            if (vol0to100 <= 2) {
                vol0to100 = 0;
                if (mPrevVol0to100 != 0) {
                    volChanged = true;
                }
            }
            else if (vol0to100 >= 98) {
                vol0to100 = 100;
                if (mPrevVol0to100 != 100) {
                    volChanged = true;
                }
            } else if (abs(vol0to100 - mPrevVol0to100) > 1) {
                volChanged = true;
            }
            // notify the client of a volume change
            if (volChanged) {
                mPrevVol0to100 = vol0to100;
                mConfig.onVolumeChange(vol0to100);
            }
        });
        mTimer->start();
    }

    uint16_t getADCValue()
    {
        uint32_t sum = 0;
        for (uint8_t i = 0; i < kNumReadingsPerSample; i++) {
            sum += adc_read();
        }
        return sum / kNumReadingsPerSample;
    }

private:

    void setup_adc_gpio(uint gpio_num)
    {
        // Initialize the ADC
        adc_init();

        adc_gpio_init(gpio_num);

        // Select the ADC input (GPIO 26 is ADC 0, GPIO 27 is ADC 1, etc.)
        switch (gpio_num) {
            case 26:
                adc_select_input(0);
                break;
            case 27:
                adc_select_input(1);
                break;
            case 28:
                adc_select_input(2);
                break;
            case 29:
                adc_select_input(3);
                break;
            default:
                // Invalid GPIO for ADC
                assert(0);
        }
    }

    Config const mConfig;
    unique_ptr<es::Timer> mTimer;

    // init to a negative number so that we force a volume update on the first read
    int8_t mPrevVol0to100 = -100;
};

static bool sBMQueueFull = false;
class ButtonMatrixSniffer
{
public:
    static constexpr uint8_t kMaxCols = 4;
    static constexpr uint8_t kNumScanFramesForCalibration = 10;

    struct Config {
        uint8_t numDriveRows;
        uint8_t numReadCols;
        uint row1DrivePin;
        uint colReadPins[kMaxCols];
        bool triggerOnRisingEdge;
        std::function<void(uint8_t row, uint8_t col, bool pressed)> onButtonChange;
    };

    ButtonMatrixSniffer(Config const& conf)
        : mConfig(conf)
    {
        assert(conf.numReadCols <= kMaxCols);

        // configure the row pin as an input
        configureInputPin(conf.row1DrivePin, conf.triggerOnRisingEdge, sRow1DriveIRQ);

        // configure the column pins as inputs
        for (uint8_t i = 0; i < conf.numReadCols; i++) {
            configureInputPin(conf.colReadPins[i], conf.triggerOnRisingEdge, i == 0 ? sCol1TriggeredIRQ :
                i == 1 ? sCol2TriggeredIRQ :
                i == 2 ? sCol3TriggeredIRQ :
                sCol4TriggeredIRQ);
        }
    }

    void processTimestamp(uint8_t gpioIdx, uint64_t timestamp)
    {
        // row 1 drive pin
        if (gpioIdx == 0) {

            // haven't completed initial calibration yet
            if (mFrameLen_us < 0) {

                // very first frame start, record the timestamp
                if (mCalibrationFrameIdx == 0) {
                    mFrameStartTS = timestamp;
                }
                // otherwise, wait until we've seen enough frames to calculate the frame length
                else if (mCalibrationFrameIdx == kNumScanFramesForCalibration) {
                    mFrameLen_us = (timestamp - mFrameStartTS) / kNumScanFramesForCalibration;
                    printf("Button matrix frame length: %d us\n", mFrameLen_us);
                }
                mCalibrationFrameIdx++;
            }
            // after calibration is complete, we always store the frame start timestamp
            else {
                mFrameStartTS = timestamp;
            }
        } else {
            // if we haven't completed calibration, ignore this frame
            if (mFrameLen_us < 0) {
                return;
            }

            printf("Button scan col %d, Place = %.1f %%\n", gpioIdx, (timestamp - mFrameStartTS) / (float)mFrameLen_us * 100.f);
        }
    }

private:

    // configures a GPIO pin as an input, no pull, and associate a raw C function pointer passed in to the IRQ
    void configureInputPin(uint gpio, bool triggerOnRisingEdge, void (*irqHandler)(void))
    {
        gpio_init(gpio);
        gpio_set_dir(gpio, GPIO_IN);
        gpio_set_pulls(gpio, false, false);
        gpio_add_raw_irq_handler(gpio, irqHandler);
        gpio_set_irq_enabled(gpio, triggerOnRisingEdge ? GPIO_IRQ_EDGE_RISE : GPIO_IRQ_EDGE_FALL, true);
    }

    static void enqueueButtonIRQEvent(uint8_t gpioIdx)
    {
        // uint64_t triggerTime = time_us_64();
        // ButtonMatrixSniffRx sniffEvt = {
        //     .gpioIdx = gpioIdx,
        //     .timestamp = triggerTime
        // };
        // MainTaskEvent evt = {
        //     .type = IRB_MAIN_TASK_EVENT_BUTTON_MATRIX_SNIFF_RX
        // };
        // evt.vendorEvt.size = sizeof(sniffEvt);
        // memcpy(evt.vendorEvt.payload, &sniffEvt, sizeof(sniffEvt));

        // if (xQueueIsQueueFullFromISR(sMainTaskQueueRef) == pdTRUE) {
        //     sBMQueueFull = true;
        // } else {
        //     xQueueSendFromISR(sMainTaskQueueRef, &evt, nullptr);
        // }
    }

    static void sRow1DriveIRQ()
    {
        enqueueButtonIRQEvent(0);
    }
    static void sCol1TriggeredIRQ()
    {
        enqueueButtonIRQEvent(1);
    }
    static void sCol2TriggeredIRQ()
    {
        enqueueButtonIRQEvent(2);
    }
    static void sCol3TriggeredIRQ()
    {
        enqueueButtonIRQEvent(3);
    }
    static void sCol4TriggeredIRQ()
    {
        enqueueButtonIRQEvent(4);
    }

    Config const mConfig;
    uint64_t mFrameStartTS = 0;
    uint8_t mCalibrationFrameIdx = 0;

    int32_t mFrameLen_us = -1;
};

static bool sShiftRegQueueFull = false;

class ShiftRegisterSniffer;

static ShiftRegisterSniffer* __sShiftRegSniffer = nullptr;

class ShiftRegisterSniffer
{
public:
    struct Config {
        PIO pio;
        std::function<void(uint32_t word)> onShiftRegWordRxIRQ;
    };

    ShiftRegisterSniffer(Config const& config)
        : mConfig(config)
    {
        __sShiftRegSniffer = this;
        setupPIO();
    }

private:

    static void sShitRegDataRxIRQ();

    void setupPIO();

    Config const mConfig;
};

class BMWC33StyleButtonSniffer
{
public:
    struct Config {
        PIO pio;
        int8_t debugPin;
        std::function<void(uint32_t word)> onFrameRxIRQ;
        std::function<void(uint32_t buttonBitfield)> onButtonChange;
    };

    BMWC33StyleButtonSniffer(Config const& config)
        : mConfig(config)
    {
        setupAndStartPIO();
    }

    void processFrame(uint32_t word)
    {
        // get the 3 STROBE pin data markers. The one that's a logic 0 indicates the start of the frame
        bool str0 = (word >> 26) & 1;
        bool str1 = (word >> 17) & 1;
        bool str2 = (word >> 8) & 1;

        // get the 3 data bytes associated with each strobe
        uint8_t b0 = (word >> 18) & 0xFF;
        uint8_t b1 = (word >> 9) & 0xFF;
        uint8_t b2 = word & 0xFF;

        // the STROBE bit that's low indicates the start of a frame. Shuffle the individual data bytes accordingly
        // Note that technically this could mean we're calling data across 2 consecutive frames the same frame, but that's fine
        // and it'll be consistent. A frame comes in about every 8ms
        uint32_t frameBitfield;
        if (!str0) {
            frameBitfield = (b0 << 16) | (b1 << 8) | b2;
        } else if (!str1) {
            frameBitfield = (b1 << 16) | (b2 << 8) | b0;
        } else {
            frameBitfield = (b2 << 16) | (b0 << 8) | b1;
        }

        // invert the bitfield so we have the expected active high logic
        frameBitfield = ~frameBitfield;

        // zero the top byte since it'll now be all 1's
        frameBitfield &= 0x00FFFFFF;

        if (frameBitfield != mPrevButtonBitfield) {

            elogd("C33 button frame: {:08x}. ST0={}, ST1={}, ST2={}", frameBitfield, str0, str1, str2);

            // call the client callback if anything changed
            mConfig.onButtonChange(frameBitfield);

            for (uint8_t i = 0; i < 24; i++) {

                // compare current to previous for each button, log changes
                uint32_t mask = 1 << i;
                bool prevVal = mPrevButtonBitfield & mask;
                bool newVal = frameBitfield & mask;
                if (newVal != prevVal) {
                    elogd("  Button {} {}", i, newVal ? "PRESSED" : "RELEASED");
                }
            }

            mPrevButtonBitfield = frameBitfield;
        }
    }

private:

    void setupAndStartPIO();
    static void sDataRxIRQ();

    Config const mConfig;
    uint8_t mPIOSM;
    uint32_t mPrevButtonBitfield = 0;
};

// Timestamp-Based Button Matrix Sniffer
//
// Button Matrix Intro: https://www.embeddedrelated.com/showarticle/519.php
// In this class, rows are driven, and columns are read
//
// This class sniffs a button matrix where the rows are driven in a round-robin fashion by the OE MCU with constant time between
// each row's pulse, and all columns are sampled at each row pulse by the OE MCU to determine which buttons are pressed.
//
// It operates by monitoring just the first row's drive pin for a rising edge to establish a frame timebase, then reacts to rising edges
// on columns, determining which row must have caused the column rising edge by comparing the column trigger timestamp against our
// first-row timebase, assuming the row pulses are evenly spaced
class TSButtonMatrixSniffer
{
public:

    // Sets the maximum allowable error in the time between the theoretical row drive time and the actual column trigger time
    // for us to classify the column trigger as a button press on that row
    static constexpr uint64_t kColTriggerMaxError_us = 1000;

    // max number of read columns
    static constexpr uint8_t kMaxCols = 8;

    struct Config {

        App_Context* ctx;

        // number of rows driven by the OE MCU in a round-robin fashion
        uint8_t numDriveRows;

        // number of columns read by the OE MCU at each row drive event
        uint8_t numReadCols;

        // pin connected to the first row drive signal
        uint8_t row1DrivePin;

        // During trials, I found I could get spurious column triggers causing mis-read buttons on the CM5903. Looking at it with a logic analyzer,
        // I see we can get momentary low pulses while a column is high. When the low pulse goes back high a moment later, that edge could
        // fall in a region we would think is a valid press.
        //
        // Now, we wait for the buttons that we understand to be pressed to be stable for
        // this number of read cycles before we consider it a valid press and notify the client.
        // The period of a read cycle is radio-depenedent, but usually around 15-50 ms.
        uint8_t debouncePeriods;

        // Sets the maximum allowable error in the time between the theoretical row drive time and the actual column trigger time
        // for us to classify the column trigger as a button press on that row
        uint32_t colTriggerMaxError_us;

        // pins connected to the column read signals
        uint8_t colReadPins[kMaxCols];

        // called when a GPIO IRQ is triggered. Event should be sent to a task that then calls processTimestamp()
        std::function<void(uint64_t timestamp, bool isRow1, int8_t col)> onGPIOIrq;

        // called from within processTimestamp() when a button change occurs
        std::function<void(uint32_t buttonBitfield)> onButtonChange;
    };

    TSButtonMatrixSniffer(Config const& conf)
        : mConfig(conf)
    {
        assert(conf.numReadCols <= kMaxCols);

        // register interrupt for row 1 drive pin
        epp::GPIO_Input row1DriveConf = {
            .pin = conf.row1DrivePin,
            .pull = epp::GPIO_Pull::none,
            .edge = epp::GPIO_Trigger::rising,
            .context = this,
            .isr_callback = [](void* context, uint8_t pin, epp::GPIO_Trigger edge) {
                static_cast<TSButtonMatrixSniffer*>(context)->mConfig.onGPIOIrq(epp::get_time_us(), true, -1);
            }
        };
        conf.ctx->gpio.register_input(row1DriveConf);

        // regsiter interrupts for all column read pins
        for (uint8_t i = 0; i < conf.numReadCols; i++) {
            epp::GPIO_Input colReadConf = {
                .pin = conf.colReadPins[i],
                .pull = epp::GPIO_Pull::none,
                .edge = epp::GPIO_Trigger::rising,
                .context = this,
                .isr_callback = [](void* context, uint8_t pin, epp::GPIO_Trigger edge) {
                    auto* self = static_cast<TSButtonMatrixSniffer*>(context);
                    self->mConfig.onGPIOIrq(epp::get_time_us(), false, pin);
                }
            };
            conf.ctx->gpio.register_input(colReadConf);
        }
    }

    // called from a task context
    void processTimestamp(uint64_t timestamp, bool isRow1, int8_t col)
    {
        if (isRow1) {
            // shift in this new row1 timestamp
            mRow1DriveTime_z2 = mRow1DriveTime_z1;
            mRow1DriveTime_z1 = timestamp;

            // check if our bitfield has changed or is stable
            if (mButtonBitfield_curr == mButtonBitfield_z1) {
                // incrment until our thresh but cap so don't wrap
                mBitfieldStableCount = mBitfieldStableCount >= mConfig.debouncePeriods ? mBitfieldStableCount : mBitfieldStableCount + 1;
            } else {
                mBitfieldStableCount = 0;
            }

            // once primed, check for a stable change in the button bitfield
            // if the bitfield is stable and has changed from what we last notified the client, call the client callback
            if (mRow1DriveTime_z2 && mRow1DriveTime_z1 && (mButtonBitfield_curr != mButtonBitfield_lastNotified) &&
                mBitfieldStableCount >= mConfig.debouncePeriods) {
                mConfig.onButtonChange(mButtonBitfield_curr);
                mButtonBitfield_lastNotified = mButtonBitfield_curr;
            }

            // shift our button bitfield history
            mButtonBitfield_z1 = mButtonBitfield_curr;
            mButtonBitfield_curr = 0;
        }
        // wait until we are primed with at least 2 row1 timestamps before processing column triggers
        else if (mRow1DriveTime_z2 && mRow1DriveTime_z1) {

            // find the time between the previous two row1 trirgger times, this establishes the scan period
            uint64_t scanPeriod_us = mRow1DriveTime_z1 - mRow1DriveTime_z2;

            // get the time between each row drive pulse
            uint64_t perRowScanPeriod_us = scanPeriod_us / mConfig.numDriveRows;

            bool rowFound = false;

            // iterate over each theoretical row drive time to see which one is within the error margin of the actual column trigger time
            for (uint8_t row = 0; row <= mConfig.numDriveRows; row++) {

                // calculate the theoretical row drive time based on our previous row 1 drive time
                uint64_t theoretRowDriveTime = mRow1DriveTime_z1 + (row * perRowScanPeriod_us);

                // if the column trigger time is within the error margin of the theoretical row drive time, we have a button press at that row/col
                if ((theoretRowDriveTime >= timestamp && theoretRowDriveTime - timestamp < mConfig.colTriggerMaxError_us) ||
                    (theoretRowDriveTime < timestamp && timestamp - theoretRowDriveTime < mConfig.colTriggerMaxError_us)) {

                    // calculate the bitfield index as a function of row and col. Fill row 1 first, then row 2, etc.
                    uint8_t bitfieldIdx = (row % mConfig.numDriveRows) * mConfig.numReadCols + col;

                    // save the button state into our current button bitfield. An update will be triggered at the end of the frame
                    // if this is a new button press
                    mButtonBitfield_curr |= 1 << bitfieldIdx;
                    // elogd("Row {} col {} is pressed", row, col);
                    rowFound = true;

                    break;
                }
            }
            if (!rowFound) {
                int64_t delta_z1 = (int64_t)timestamp - (int64_t)mRow1DriveTime_z1;
                int64_t delta_z2 = (int64_t)timestamp - (int64_t)mRow1DriveTime_z2;
                // elogw("UKCOL: col={}, ts={} r1_z1={}, r1_z2={}, sper={}, prper={}, dz1={} dz2={}", col, timestamp,
                //     mRow1DriveTime_z1, mRow1DriveTime_z2, scanPeriod_us, perRowScanPeriod_us, delta_z1, delta_z2);
            }
        }
    }

private:
    Config const mConfig;

    // row 1 trigger time from 2 frames ago (Z-notation from DSP, z2 meaning 2 frames ago)
    uint64_t mRow1DriveTime_z2 = 0;

    // last row 1 trigger time
    uint64_t mRow1DriveTime_z1 = 0;

    // button bitfield of the current frame
    uint32_t mButtonBitfield_curr = 0;

    // number of process calls where the bitfield has been stable
    uint8_t mBitfieldStableCount = 0;

    // button bitfield of the current frame
    uint32_t mButtonBitfield_lastNotified = 0;

    // button bitfield of the previous frame (occurring between [mRow1DriveTime_z2, mRow1DriveTime_z1])
    uint32_t mButtonBitfield_z1 = 0;
};

class Porsche_CR210_I2C_Redirector
{
public:
    struct Config {
        int8_t debug_pin;
    };

    Porsche_CR210_I2C_Redirector(Config const& config)
        : _config(config)
    {
        setup_pio();
    }

private:

    void setup_pio();

    void setup_start_stop_sm();
    void setup_sclock_sm();
    void setup_main_sm();

    Config const _config;
    uint _pio_start_stop_sm = 0;
    uint _pio_scl_sm = 0;
    uint _pio_main_sm = 0;
};
