//
//  Created by Jay Coggin on 5/11/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "twac/twac_types.h"
#include "twac/twac_vendor_types.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include <stdint.h>
#include <functional>
#include <memory>
#include <array>
#include <utility>

// The radio ID determines the radio-specific behavior of the radio state sniffer
// It's also retrieved at startup and used by the host to parse the radio state blobs we send it
// It's set at build time to prevent having all of our special sause in every IRB (since we can't encrypt the flash)
#ifndef IRB_RADIO_ID
#error "Radio ID must be defined!"
#endif

// Enumeration of audio signal processor ICs used in various radios
#define CR_ASP_ID_NONE              0x0
#define CR_ASP_ID_TDA7342           0x1
#define CR_ASP_ID_TC9188N           0x2
#define CR_ASP_ID_TDA731X           0x3
#define CR_ASP_ID_LC7537            0x4

// ========================= RADIO STATE DEFINES =========================
#if IRB_RADIO_ID == CR_RADIO_ID_GENERIC
    #define RSD_CRSV_TYPE                   crsv_generic_t
    #define RSD_SNIFF_AMDET                 1
    #define RSD_HAS_BUTTONS                 0
#elif IRB_RADIO_ID == CR_RADIO_ID_BMW_C43
    #define RSD_CRSV_TYPE                   crsv_bmw_c43_t
    #define RSD_SNIFF_I2C                   1
    #define RSD_HAS_BUTTONS                 1
    #define RSD_SNIFF_BMWC33BTN             1
    #define RSD_ASP_I2C_ADDR                0x44
    #define RSD_ASP_ID                      CR_ASP_ID_TDA7342
#elif IRB_RADIO_ID == CR_RADIO_ID_BMW_C33
    #define RSD_CRSV_TYPE                   crsv_bmw_c33_t
    #define RSD_SNIFF_I2C                   1
    #define RSD_HAS_BUTTONS                 1
    #define RSD_SNIFF_BMWC33BTN             1
    #define RSD_ASP_I2C_ADDR                0x44
    #define RSD_ASP_ID                      CR_ASP_ID_TDA731X
#elif IRB_RADIO_ID == CR_RADIO_ID_MB_BE1492
    #define RSD_SNIFF_I2C                   1
    #define RSD_ASP_I2C_ADDR                0x44
    #define RSD_ASP_ID                      CR_ASP_ID_TDA731X
#elif IRB_RADIO_ID == CR_RADIO_ID_MB_CM2191
    #define RSD_SNIFF_SPI                   1
    #define RSD_SNIFF_AMDET                 1
    #define RSD_ASP_ID                      CR_ASP_ID_LC7537
#elif IRB_RADIO_ID == CR_RADIO_ID_BMW_CM5901
    #define RSD_CRSV_TYPE                   crsv_bmw_cm5901_t
    #define RSD_SNIFF_SPI                   1
    #define RSD_SNIFF_AMDET                 1
    #define RSD_ASP_ID                      CR_ASP_ID_LC7537
#elif IRB_RADIO_ID == CR_RADIO_ID_BMW_CM5903L
    #define RSD_CRSV_TYPE                   crsv_bmw_cm5903l_t
    #define RSD_SNIFF_AMDET                 1
    #define RSD_HAS_BUTTONS                 1
    #define RSD_SNIFF_TSBTNMATRIX           1
    #define RSD_BTNMATRIX_NROWS             3
    #define RSD_BTNMATRIX_NCOLS             4
    // #define RSD_SNIFF_I2C                   1
    // #define RSD_ASP_I2C_ADDR                0x44
    // #define RSD_ASP_ID                      CR_ASP_ID_TDA731X
#elif IRB_RADIO_ID == CR_RADIO_ID_PORSCHE_CR210
    #define RSD_SNIFF_I2C                   1
    #define RSD_ASP_I2C_ADDR                0x44
    #define RSD_ASP_ID                      CR_ASP_ID_TDA731X
#endif

#define I2C_SNIFF_USE_PIO               0

#define RSD_STATE_BLOB_SIZE             sizeof(RSD_CRSV_TYPE)

#include "RadioStateWidgets.h"

enum {
    RS_TASK_EVENT_INVALID,
    RS_TASK_EVENT_BMW_C33_BTN_FRAME_RX,
    RS_TASK_EVENT_AM_DETECT_CHANGE,
    RS_TASK_EVENT_I2C_SNIFF_RX,
    RS_TASK_EVENT_TSBTNMATRIX_TIMESTAMP,
    RS_TASK_EVENT_PIO_I2C_SNIFF_RX,
};

class RadioStateSniffer
{
public:
    struct Config {
        std::function<void(uint8_t* stateBlob, uint16_t len)> onStateChange;
    };

    RadioStateSniffer(Config const& conf);

    void processI2CSniffRx(uint8_t* data, uint8_t len);
    void processShiftRegSniffRx(uint32_t word);
    void processButtonMatrixTimestamp(uint8_t gpioIdx, uint64_t timestamp);
    void processVolumePotChange(uint8_t vol0to100);

    twac_error_t processVendorControl(twac::ControlMessage const& ctlMsg, uint8_t* pOutData, uint16_t& outDataLen);

    QueueHandle_t getQueue() { return mQueue; }

private:

    void runTask();
    void placeI2CRxIntoState(uint8_t const* data, uint8_t size);
    void updateButtonBitfieldInStateVector(uint32_t bitfield);
    void sendStateUpdate();

    Config const mConfig;

    uint8_t mRadioStateBlob[TWAC_CTLD_VENDOR_CR_RADIO_STATE_MAX_SIZE];
    uint8_t const mRadioStateBlobSize;
    bool mHostHasCheckedIn = false;
#if RSD_SNIFF_I2C
    std::unique_ptr<I2CSlaveSniffer> mI2CSlaveSniffer;
    std::unique_ptr<PIOI2CSniffer> mPIOI2CSniffer;
#endif
#if RSD_SNIFF_SHIFTREG
    std::unique_ptr<ShiftRegisterSniffer> mShiftRegisterSniffer;
#endif
#if RSD_SNIFF_VOLPOT
    std::unique_ptr<VolumePotReader> mVolumePotReader;
#endif
#if RSD_SNIFF_BTNMATRIX
    std::unique_ptr<ButtonMatrixSniffer> mButtonMatrixSniffer;
#endif
#if RSD_SNIFF_BMWC33BTN
    std::unique_ptr<BMWC33StyleButtonSniffer> mBMWC33ButtonSniffer;
#endif
#if RSD_SNIFF_AMDET
    bool mAMSelected = false;
#endif
#if RSD_SNIFF_TSBTNMATRIX
    std::unique_ptr<TSButtonMatrixSniffer> mTSButtonMatrixSniffer;
#endif
    QueueHandle_t mQueue;
};