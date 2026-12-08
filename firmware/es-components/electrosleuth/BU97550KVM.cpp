//
//  BU97550KVM.cpp
//
//  Created by Jay Coggin on 4/21/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "driver/BU97550KVM.h"
#include "strings.h"
#include "string.h"
#include "math.h"
#include "esp_log.h"

#define BU97550_TAG "BU97550"

static inline void logicORByteAtBitIndex(uint8_t value, uint8_t* buffer, uint16_t bitIndex)
{
    uint16_t bytePos = bitIndex / 8;
    uint8_t bitPos1 = bitIndex % 8;
    buffer[bytePos] |= (value << bitPos1);

    // if the bit position is 0, this byte ORed cleanly into one byte of the buffer, otherwise, it's split across 2
    if (bitPos1) {
        uint8_t hiByteVal = (value >> (8 - bitPos1));
        if (hiByteVal) {
            buffer[++bytePos] |= hiByteVal;
        }
    }
}

// reverse a number of bits within a byte (starting at LSB) into the same place in the byte
static inline uint8_t reverseBits(uint8_t inValue, uint8_t numBits)
{
    uint8_t reversed = 0;
    uint8_t pos = numBits - 1;

    for (uint8_t i = 0; i < numBits; i++) {
        if (i < pos) {
            reversed |= ((inValue & (1 << i)) << (pos - i));
        } else {
            reversed |= ((inValue & (1 << i)) >> (i - pos));
        }
        pos--;
    }
    return reversed;
}

BU97550KVM::BU97550KVM(Config const& conf)
    : mConfig(conf)
{
    updateBufferForConfig();

    mDevAddrTransIntCtx.type = TransType::devAddr;
    mDevAddrTransIntCtx.cePin = conf.spiCE;

    mPayloadTransIntCtx.type = TransType::payload;
    mPayloadTransIntCtx.cePin = conf.spiCE;

    for (int i = 0; i < kNumTransferPackets; i++) {
        bzero(&mDevAddrTransactions[i], sizeof(spi_transaction_t));
        mDevAddrTransactions[i].flags = SPI_TRANS_USE_TXDATA;
        mDevAddrTransactions[i].length = 8;
        mDevAddrTransactions[i].tx_data[0] = 0x49;
        mDevAddrTransactions[i].user = &mDevAddrTransIntCtx;

        bzero(&mPayloadTransactions[i], sizeof(spi_transaction_t));
        mPayloadTransactions[i].length = kTotalPacketSize * 8;
        mPayloadTransactions[i].tx_buffer = mPackets[i];
        mPayloadTransactions[i].user = &mPayloadTransIntCtx;
    }

    // drive the CE line ourselves in the SPI send pre/post callbacks based on if it's a address or payload transaction
    ESP_ERROR_CHECK(gpio_set_level(conf.spiCE, 0));
    gpio_config_t ceConf = {};
    ceConf.mode = GPIO_MODE_OUTPUT;
    ceConf.pin_bit_mask = 1ULL << conf.spiCE;
    ESP_ERROR_CHECK(gpio_config(&ceConf));

    spi_device_interface_config_t spiPeriph = {};
    spiPeriph.mode = 0;
    spiPeriph.clock_speed_hz = 4e6;                 // 2.5MHz clock freq just below freq for min CLK period (320ns) from datasheet. Should be able to go to 3MHz but clock cycle time isn't linear - goes below min period
    spiPeriph.spics_io_num = -1;
    spiPeriph.queue_size = 2 * mTotalPacketsRequired;   // we can have one complete screen buffer queued at a time (which is a devAddr + payload transaction for each packet)
    spiPeriph.pre_cb = sPreTransactionCallback;
    spiPeriph.post_cb = sPostTransactionCallback;
    spiPeriph.flags |= SPI_DEVICE_TXBIT_LSBFIRST;   // IC wants data LSB first

    ESP_ERROR_CHECK(spi_bus_add_device(conf.spiHost, &spiPeriph, &mSPIHandle));
}

BU97550KVM::~BU97550KVM()
{
    // make sure we've read all transaction results before removing the device from the bus, or else ESP-IDF will complain about unfinished transactions
    spi_transaction_t* spiTransPtr = nullptr;
    esp_err_t err = ESP_OK;
    while (err == ESP_OK) {
        err = spi_device_get_trans_result(mSPIHandle, &spiTransPtr, 0);
    }

    spi_bus_remove_device(mSPIHandle);
}

void BU97550KVM::updateBufferForConfig()
{
    // use the values from the config to pre-fill the "control data" and "direction data" portions of each packet
    uint8_t ctlData[kControlDataSize];

    // starting with packet 0 (DD = 0)
    for (uint8_t i = 0; i < kNumTransferPackets; i++) {

        // start with a zero'd buffer
        bzero(ctlData, kControlDataSize);

        // init write position to end of packet minus the length of DD we have to fill in, then write the DD value
        uint8_t ctlDataBitInd = kControlDataSize * 8 - 3;
        logicORByteAtBitIndex(reverseBits(i, 3), ctlData, ctlDataBitInd);

        if (i == 0) {

            // next 3 bits are BU0 to BU2 for power savings mode, not supporting, 0 is normal operating
            // leave SC to 0 for ON to turn segments on
            // leave OC to 0 for internal oscillator

            // set the output frame frequency
            ctlDataBitInd -= 9;
            uint8_t fcDivisor = 0;
            switch (mConfig.frameFrequency) {
                case FrameFrequency::_49Hz: fcDivisor = 0; break;
                case FrameFrequency::_56Hz: fcDivisor = 1; break;
                case FrameFrequency::_65Hz: fcDivisor = 2; break;
                case FrameFrequency::_78Hz: fcDivisor = 3; break;
                case FrameFrequency::_98Hz: fcDivisor = 4; break;
                case FrameFrequency::_130Hz: fcDivisor = 5; break;
                case FrameFrequency::_156Hz: fcDivisor = 6; break;
                case FrameFrequency::_195Hz: fcDivisor = 7; break;
                case FrameFrequency::_208Hz: fcDivisor = 8; break;
                case FrameFrequency::_223Hz: fcDivisor = 9; break;
                case FrameFrequency::_240Hz: fcDivisor = 10; break;
                case FrameFrequency::_260Hz: fcDivisor = 11; break;
                case FrameFrequency::_284Hz: fcDivisor = 12; break;
                case FrameFrequency::_313Hz: fcDivisor = 13; break;
                case FrameFrequency::_347Hz: fcDivisor = 14; break;
                case FrameFrequency::_391Hz: fcDivisor = 15; break;
                default: break;
            }
            logicORByteAtBitIndex(reverseBits(fcDivisor, 4), ctlData, ctlDataBitInd);

            // set FL according to frame/line inversion selection
            ctlDataBitInd -= 1;
            logicORByteAtBitIndex(mConfig.inversionMode == Inversion::frame ? 1 : 0, ctlData, ctlDataBitInd);

            // P0-P3 set to all 0's means all segment outputs which is what we want

            // need to set KM0- KM2 to all 1's to for segment ouput, below is that start index
            ctlDataBitInd -= 7;
            logicORByteAtBitIndex(0x7, ctlData, ctlDataBitInd);

            // next field is DT0-DT2 for duty setting
            ctlDataBitInd -= 3;
            uint8_t dtVal = 0;
            switch (mConfig.duty) {
                case Duty::staticDrive: dtVal = 0; mTotalSegments = 70; mPerSegmentInc = 1; break;
                case Duty::third:       dtVal = 1; mTotalSegments = 70; mPerSegmentInc = 3; break;
                case Duty::quarter:     dtVal = 2; mTotalSegments = 70; mPerSegmentInc = 4; break;
                case Duty::fifth:       dtVal = 3; mTotalSegments = 69; mPerSegmentInc = 5; break;
                case Duty::seventh:     dtVal = 4; mTotalSegments = 67; mPerSegmentInc = 7; break;
                case Duty::eighth:      dtVal = 5; mTotalSegments = 66; mPerSegmentInc = 8; break;
                default:                dtVal = 0; mTotalSegments = 70; mPerSegmentInc = 1; break;
            }
            logicORByteAtBitIndex(reverseBits(dtVal, 3), ctlData, ctlDataBitInd);

            mTotalPacketsRequired = ceilf((float)(mTotalSegments * mPerSegmentInc)/(float)(kDisplayDataSize * 8));

            // next field is DR0-DR1 for voltage bias setting
            ctlDataBitInd -= 2;
            uint8_t drVal = 0;
            switch(mConfig.bias) {
                case Bias::third:       drVal = 0; break;
                case Bias::one:         drVal = 1; break;
                case Bias::quarter:     drVal = 2; break;
                case Bias::half:        drVal = 3; break;
                default:                drVal = 0; break;
            }
            logicORByteAtBitIndex(reverseBits(drVal, 2), ctlData, ctlDataBitInd);
        }
        else if (i == 1) {

            // go to start of contrast data
            ctlDataBitInd -= 4;
            logicORByteAtBitIndex(reverseBits(mConfig.contrast, 4), ctlData, ctlDataBitInd);
            // all other control bits in packet 1 are fine at 0
        }
        // all other control data in other packets has to do with PWM outputs which we don't care about

        // copy control + DD data packets into persistent packet storage buffers
        memcpy(&mPackets[i][kDisplayDataSize], ctlData, kControlDataSize);
    }
}

void BU97550KVM::setInvserion(Inversion inv)
{
    mConfig.inversionMode = inv;
    updateBufferForConfig();
}

void BU97550KVM::setFrameFreq(FrameFrequency ff)
{
    mConfig.frameFrequency = ff;
    updateBufferForConfig();
}

void BU97550KVM::setContrast(uint8_t contrast)
{
    mConfig.contrast = contrast;
    updateBufferForConfig();
}

void IRAM_ATTR BU97550KVM::sPreTransactionCallback(spi_transaction_t* trans)
{
    TransactionIntCtx* ctx = (TransactionIntCtx*)trans->user;
    if (ctx->type == TransType::payload) {
        gpio_set_level(ctx->cePin, 1);
    }
}

void IRAM_ATTR BU97550KVM::sPostTransactionCallback(spi_transaction_t* trans)
{
    TransactionIntCtx* ctx = (TransactionIntCtx*)trans->user;
    if (ctx->type == TransType::payload) {
        gpio_set_level(ctx->cePin, 0);
    }
}

void BU97550KVM::writeFrame(uint8_t* frameBuffer)
{
    uint16_t bitPos = 0;
    uint8_t i = 0;
    uint8_t displayData[kDisplayDataSize * kNumTransferPackets];
    bzero(displayData, sizeof(displayData));

    // bit pack the 8-bit segment data into the compacted (based on duty) layout in the display data portion of the packet
    while (i < mTotalSegments) {
        logicORByteAtBitIndex(frameBuffer[i], displayData, bitPos);
        i++;
        bitPos += mPerSegmentInc;
    }

    // now copy the shifted output of that into our allocated frame buffer
    for (i = 0; i < mTotalPacketsRequired; i++) {
        memcpy(mPackets[i], displayData + (i * kDisplayDataSize), kDisplayDataSize);
    }

    // write it out SPI
    sendMemberFrame();
}

void BU97550KVM::sendMemberFrame()
{
    ESP_ERROR_CHECK(spi_device_acquire_bus(mSPIHandle, portMAX_DELAY));

    for (uint8_t i = 0; i < mTotalPacketsRequired; i++) {

        ESP_ERROR_CHECK(spi_device_queue_trans(mSPIHandle, &mDevAddrTransactions[i], portMAX_DELAY));
        ESP_ERROR_CHECK(spi_device_queue_trans(mSPIHandle, &mPayloadTransactions[i], portMAX_DELAY));
    }

    spi_device_release_bus(mSPIHandle);
}