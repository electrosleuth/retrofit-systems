//
//  BU97550KVM.h
//
//  Created by Jay Coggin on 4/21/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

// driver for the Rohm BU97550KV-M LCD driver
// datasheet: https://fscdn.rohm.com/en/products/databook/datasheet/ic/driver/lcd_segment/bu97550kv-m-e.pdf

#include "driver/spi_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"

class BU97550KVM
{
public:
    enum class Bias : uint8_t {
        quarter,
        third,
        half,
        one
    };

    enum class Duty : uint8_t {
        eighth,
        seventh,
        fifth,
        quarter,
        third,
        staticDrive
    };

    enum class Inversion : uint8_t {
        line,
        frame
    };

    enum class FrameFrequency : uint8_t {
        _49Hz,
        _56Hz,
        _65Hz,
        _78Hz,
        _98Hz,
        _130Hz,
        _156Hz,
        _195Hz,
        _208Hz,
        _223Hz,
        _240Hz,
        _260Hz,
        _284Hz,
        _313Hz,
        _347Hz,
        _391Hz
    };

    struct Config
    {
        spi_host_device_t   spiHost;    // the configured SPI master bus to which we attach
        gpio_num_t          spiCE;      // the pin used for the SCE line

        // Not supporting key scan functionality, all pins used as segment drivers
        // Not supporting PWM/General Purpose Output functionality, all pins used as segment drivers
        Bias bias;
        Duty duty;
        Inversion inversionMode;
        FrameFrequency frameFrequency;

        // Not supporting external oscillator, always use internal and use OSC_IN pin for S70 output
        // Not supporting power-saving mode, always run in Normal mode
        uint8_t contrast;   // 0-15, consult table on page 25 of datasheet for min contrast setting for given VDD
    };

    // total possible number of payload packets we might need to transfer ("packet" meaning one session of 19 bytes while SCE is high)
    static constexpr uint8_t kNumTransferPackets = 6;

    // the size of the display data portion of each packet
    static constexpr uint8_t kDisplayDataSize = 12;

    // the size of the control data portion of each packet (includes the 3-bit DD value at the end)
    static constexpr uint8_t kControlDataSize = 7;

    // total size of each packet is sum of display + control length
    static constexpr uint8_t kTotalPacketSize = kDisplayDataSize + kControlDataSize;

    BU97550KVM(Config const& conf);
    ~BU97550KVM();

    void updateBufferForConfig();
    void setInvserion(Inversion inv);
    void setFrameFreq(FrameFrequency ff);
    void setContrast(uint8_t contrast);

    void writeFrame(uint8_t* frameBuffer);

    void enableSegments(bool enable);

private:

    Config mConfig;

    enum class TransType {
        devAddr,
        payload
    };

    struct TransactionIntCtx {
        TransType type;
        gpio_num_t cePin;
    };
    TransactionIntCtx mDevAddrTransIntCtx;
    TransactionIntCtx mPayloadTransIntCtx;

    spi_transaction_t mDevAddrTransactions[kNumTransferPackets];
    spi_transaction_t mPayloadTransactions[kNumTransferPackets];

    void sendMemberFrame();
    static void sPreTransactionCallback(spi_transaction_t* trans);
    static void sPostTransactionCallback(spi_transaction_t* trans);

    uint8_t mTotalSegments = 0;
    uint8_t mPerSegmentInc = 0;
    uint8_t mTotalPacketsRequired = 0;
    uint8_t mPackets[kNumTransferPackets][kTotalPacketSize];
    spi_device_handle_t mSPIHandle;
};