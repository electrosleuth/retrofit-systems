//
//  Created by Jay Coggin on 5/11/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#include "app_statics.h"
#include "RadioState.h"
#include "pico_platform.h"

#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/i2c_slave.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"
#include "hardware/adc.h"

#include "elog/elog.h"
#include "twac/twac_vendor_types.h"
#include "electrosleuth/utility/Timer.h"

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#include <functional>
#include <memory>

using namespace std;

// PIO I2C sniffer uses all 4 SMs of one PIO
PIO sPIO_I2C = pio0;

// other PIO can be used freely
PIO sPIO_SNIFF = pio1;

struct  __attribute__ ((packed))RSTaskEvent {

    uint32_t type;

    struct BMWC33ButtonFrame {
        uint32_t frame;
    };
    struct I2CSniffPayload {
        uint8_t size;
        uint8_t payload[33];
    };
    struct TSButtonMatrixTimestamp {
        uint64_t timestamp;
        bool isRow1;
        int8_t colIdx;
    };
    struct PIOI2CSniffPayload {
        uint32_t word;
    };

    union {
        BMWC33ButtonFrame bmwC33Btn;
        I2CSniffPayload i2c;
        TSButtonMatrixTimestamp tsBtnMatrix;
        PIOI2CSniffPayload pioI2C;
    };
};

RadioStateSniffer::RadioStateSniffer(Config const& conf)
    : mConfig(conf)
    , mRadioStateBlobSize(RSD_STATE_BLOB_SIZE)
{
    // initialize the radio state blob to all zeros
    memset(mRadioStateBlob, 0, mRadioStateBlobSize);

    mQueue = xQueueCreate(20, sizeof(RSTaskEvent));

#if RSD_SNIFF_I2C

#if I2C_SNIFF_USE_PIO
    PIOI2CSniffer::Config pioI2CSnifferConfig = {
        .pio = sPIO_I2C,
        .onRxIRQ = [this](uint32_t word) {
            RSTaskEvent evt;
            evt.type = RS_TASK_EVENT_PIO_I2C_SNIFF_RX;
            evt.pioI2C.word = word;
            xQueueSendFromISR(mQueue, &evt, nullptr);
        },
        .onMessageRx = [this](PIOI2CSniffer::Message const& msg) {
            elogd_buf(msg.payload, msg.len, "PIO sniffed I2C message to addr=0x{:02X}", msg.destAddr);
            placeI2CRxIntoState(msg.payload, msg.len);
        }
    };
    mPIOI2CSniffer = make_unique<PIOI2CSniffer>(pioI2CSnifferConfig);
#else
    I2CSlaveSniffer::Config i2cSlaveSnifferConfig = {
        .i2cInst = i2c1,
        .sclPin = PLATPIN_OETAP_D0,
        .sdaPin = PLATPIN_OETAP_D1,
        .i2cAddr = RSD_ASP_I2C_ADDR,
        .onMessageRxIRQ = [this](uint8_t const* data, uint8_t size) {
            RSTaskEvent evt;
            evt.type = RS_TASK_EVENT_I2C_SNIFF_RX;
            evt.i2c.size = size;
            memcpy(evt.i2c.payload, data, size);
            xQueueSendFromISR(mQueue, &evt, nullptr);
        }
    };
    mI2CSlaveSniffer = make_unique<I2CSlaveSniffer>(i2cSlaveSnifferConfig);
#endif
#endif
#if RSD_SNIFF_SHIFTREG
    ShiftRegisterSniffer::Config shiftRegSnifferConfig = {
        .pio = sPIO_SNIFF,
        .onShiftRegWordRxIRQ = [this](uint32_t word) {
            TWACMainTaskEvent evt;
            evt.type = IRB_MAIN_TASK_EVENT_SHIFTREG_SNIFF_RX;
            evt.shiftRegSniffRx.word = word;
            xQueueSendFromISR(mQueue, &evt, nullptr);
        }
    };
    mShiftRegisterSniffer = make_unique<ShiftRegisterSniffer>(shiftRegSnifferConfig);
#endif
#if RSD_SNIFF_AMDET

    // setup our AMDET GPIO to trigger on a change
    crp_gpio_input_conf_t amdetConf = {
        .pin = PLATPIN_AMDET,
        .pull = crp_gpio_pull_t::none,
        .edge = crp_gpio_trigger_edge_t::both,
        .isr_callback = [this](crp_gpio_trigger_edge_t edge) {
            RSTaskEvent evt;
            evt.type = RS_TASK_EVENT_AM_DETECT_CHANGE;
            xQueueSendFromISR(mQueue, &evt, nullptr);
        }
    };
    crp_gpio_register_input(amdetConf);

    // do an initial read of the AMDET state
    RSD_CRSV_TYPE* crsv = (RSD_CRSV_TYPE*)mRadioStateBlob;
    crsv->shsrc_selected = crp_gpio_get(PLATPIN_AMDET);
#endif
#if RSD_SNIFF_VOLPOT

    // configure PLATPIN_ALT_BANK1_SEL as an output and set high to select 3.3V ref and VOLPOT input
    crp_gpio_output_conf_t volPotSelConf = {
        .pin = PLATPIN_ALT_BANK_SEL,
        .initial_state = 1
    };
    crp_gpio_register_output(volPotSelConf);

    // also configure PLATPIN_ALT_BANK2_SEL as an output and set high to provide GND reference on black tap wires
    // (potentially needed to solder to low side of pot if not tied to ground otherwise)
    crp_gpio_output_conf_t altBank2SelConf = {
        .pin = PLATPIN_ALT_BANK2_SEL,
        .initial_state = 1
    };
    crp_gpio_register_output(altBank2SelConf);

    VolumePotReader::Config pwmVolSnifferConfig = {
        .adcPin = PLATPIN_VOLPOT_ADC,
        .readIntervalMS = 50,
        .onVolumeChange = [this](uint8_t vol0to100) {
            TWACMainTaskEvent evt;
            evt.type = IRB_MAIN_TASK_EVENT_VOLPOT_CHANGE;
            evt.vendorEvt.size = 1;
            evt.vendorEvt.payload[0] = vol0to100;
            xQueueSend(sMainTaskQueueRef, &evt, portMAX_DELAY);
        }
    };
    mVolumePotReader = make_unique<VolumePotReader>(pwmVolSnifferConfig);
    mRadioStateBlob[1] = 0;
#endif
#if RSD_SNIFF_BMWC33BTN
    BMWC33StyleButtonSniffer::Config c33BtnConf = {
        .pio = sPIO_SNIFF,
        .debugPin = -1,
        .onFrameRxIRQ = [this](uint32_t word) {
            RSTaskEvent evt;
            evt.type = RS_TASK_EVENT_BMW_C33_BTN_FRAME_RX;
            evt.bmwC33Btn.frame = word;
            xQueueSendFromISR(mQueue, &evt, nullptr);
        },
        // called from within the processFrame() method when a button change is detected
        .onButtonChange = [this](uint32_t buttonBitfield) {
            elogd("C33 button bitfield changed: 0x{:08x}", buttonBitfield);
            updateButtonBitfieldInStateVector(buttonBitfield);
        }
    };
    mBMWC33ButtonSniffer = make_unique<BMWC33StyleButtonSniffer>(c33BtnConf);
#endif
#if RSD_SNIFF_TSBTNMATRIX
    TSButtonMatrixSniffer::Config tsBtnMatrixConf = {
        .numDriveRows = RSD_BTNMATRIX_NROWS,
        .numReadCols = RSD_BTNMATRIX_NCOLS,
        .row1DrivePin = PLATPIN_OETAP_D0,
        .colReadPins = { PLATPIN_OETAP_D1, PLATPIN_OETAP_D2, PLATPIN_OETAP_D3, PLATPIN_OETAP_D4},
        .onGPIOIrq = [this](uint64_t timestamp, bool isRow1, int8_t col) {
            RSTaskEvent evt;
            evt.type = RS_TASK_EVENT_TSBTNMATRIX_TIMESTAMP;
            evt.tsBtnMatrix.timestamp = timestamp;
            evt.tsBtnMatrix.isRow1 = isRow1;
            evt.tsBtnMatrix.colIdx = col;
            xQueueSendFromISR(mQueue, &evt, nullptr);
        },
        .onButtonChange = [this](uint32_t buttonBitfield) {
            elogd("TS Button Matrix button bitfield changed: 0x{:08x}", buttonBitfield);
            updateButtonBitfieldInStateVector(buttonBitfield);
        }
    };
    mTSButtonMatrixSniffer = make_unique<TSButtonMatrixSniffer>(tsBtnMatrixConf);
#endif

    xTaskCreate([](void* arg) {
        ((RadioStateSniffer*)arg)->runTask();
    }, "RSNIFF", 4096, this, configMAX_PRIORITIES - 3, NULL);
}

void RadioStateSniffer::runTask()
{
    RSTaskEvent evt;
    for (;;) {
        if (pdTRUE == xQueueReceive(mQueue, &evt, portMAX_DELAY)) {
            switch (evt.type) {
#if RSD_SNIFF_BMWC33BTN
                case RS_TASK_EVENT_BMW_C33_BTN_FRAME_RX:
                    mBMWC33ButtonSniffer->processFrame(evt.bmwC33Btn.frame);
                    break;
#endif
#if RSD_SNIFF_AMDET
                case RS_TASK_EVENT_AM_DETECT_CHANGE:
                {
                    bool amDetected = crp_gpio_get(PLATPIN_AMDET);
                    if (amDetected != mAMSelected) {
                        mAMSelected = amDetected;
                        elogd("AMDET changed state: {}", amDetected);
                        RSD_CRSV_TYPE* crsv = (RSD_CRSV_TYPE*)mRadioStateBlob;
                        crsv->shsrc_selected = amDetected;
                        sendStateUpdate();
                    }
                    break;
                }
#endif
#if RSD_SNIFF_I2C
                case RS_TASK_EVENT_I2C_SNIFF_RX:
                {
                    uint8_t* data = evt.i2c.payload;
                    uint8_t len = evt.i2c.size;

                    // must contain at least 1 byte of payload
                    if (!data || !len) {
                        return;
                    }
                    if (len > 32) {
                        eloge("I2C SNIFF: Message size ({}) too large to send, dropping", len);
                        return;
                    }

                    elogd_buf(data, len, "I2C Sniff Rx");
                    placeI2CRxIntoState(data, len);
                    break;
                }
                case RS_TASK_EVENT_PIO_I2C_SNIFF_RX:
                    mPIOI2CSniffer->process(evt.pioI2C.word);
                    break;
#endif
#if RSD_SNIFF_TSBTNMATRIX
                case RS_TASK_EVENT_TSBTNMATRIX_TIMESTAMP:
                    mTSButtonMatrixSniffer->processTimestamp(evt.tsBtnMatrix.timestamp, evt.tsBtnMatrix.isRow1, evt.tsBtnMatrix.colIdx);
                    break;
#endif
            }
        }
    }
}

#if RSD_SNIFF_I2C
void RadioStateSniffer::processI2CSniffRx(uint8_t* data, uint8_t len)
{
    // must contain at least 1 byte of payload
    if (!data || !len) {
        return;
    }
    if (len > 32) {
        eloge("I2C SNIFF: Message size ({}) too large to send, dropping", len);
        return;
    }

    elogd_buf(data, len, "I2C Sniff Rx");
    placeI2CRxIntoState(data, len);
}
#endif

void RadioStateSniffer::processShiftRegSniffRx(uint32_t word)
{
#if RSD_ASP_ID == CR_ASP_ID_TC9188N
    uint8_t addr = word >> 12;
    uint8_t data = (word >> 4) & 0xFF;
    uint8_t code = word & 0xF;

    // printf("Shift Register SNIFF (%X): Addr=%X Data=%X Code=%X\n", word, addr, data, code);

    // LSB is always high, shift over again
    addr >>= 1;

    // now we have a 3-bit address but it's bit-reversed, so we need to reverse it
    addr = ((addr & 0x1) << 2) | (addr & 0x2) | ((addr & 0x4) >> 2);

    // data byte is also bit-reversed, so reverse it
    data = ((data & 0x1) << 7) | ((data & 0x2) << 5) | ((data & 0x4) << 3) | ((data & 0x8) << 1) |
        ((data & 0x10) >> 1) | ((data & 0x20) >> 3) | ((data & 0x40) >> 5) | ((data & 0x80) >> 7);

    // place into our raw state blob, leaving the first byte open for AM detection
    mRadioStateBlob[addr + 1] = data;

    elogd("ShiftReg SNIFF: Addr={:X} Data={:X} Code={:X}", addr, data, code);

    // send after the last address is written
    if (addr == 4) {
        mInitialStateSynced = true;
        sendStateUpdate();
    }
#endif
}

void RadioStateSniffer::processButtonMatrixTimestamp(uint8_t gpioIdx, uint64_t timestamp)
{
#if RSD_SNIFF_BTNMATRIX
    mButtonMatrixSniffer->processTimestamp(gpioIdx, timestamp);
#endif
}

void RadioStateSniffer::processVolumePotChange(uint8_t vol0to100)
{
    mRadioStateBlob[1] = vol0to100;
    sendStateUpdate();
}

void RadioStateSniffer::sendStateUpdate()
{
    // don't send an async state update if the host hasn't checked in yet
    if (!mHostHasCheckedIn) {
        return;
    }

    elogd_buf(mRadioStateBlob, mRadioStateBlobSize, "RS UPDATE");

    mConfig.onStateChange(mRadioStateBlob, mRadioStateBlobSize);
}

void RadioStateSniffer::placeI2CRxIntoState(uint8_t const* data, uint8_t size)
{
#if RSD_ASP_ID == CR_ASP_ID_TDA7342

    uint8_t aspRegMapLen = ASP_REG_MAP_SIZE_TDA7342;

    uint8_t* aspRegMapStart = nullptr;
#if IRB_RADIO_ID == CR_RADIO_ID_BMW_C43
    aspRegMapStart = ((crsv_bmw_c43_t*)mRadioStateBlob)->asp_reg_map;
#endif
    assert(aspRegMapStart);

    uint8_t const startAddr = data[0] & 0xF;
    bool autoIncrement = (data[0] >> 4) & 1;

    // copy in the new payload
    uint8_t payloadIdx = 1;
    uint8_t addr = startAddr;
    while (payloadIdx < size) {

        aspRegMapStart[addr] = data[payloadIdx];

        if (autoIncrement) {
            addr++;
        }
        payloadIdx++;
    }

    if (size == aspRegMapLen + 1) {
#if IRB_RADIO_ID == CR_RADIO_ID_BMW_C43
        if ( !((crsv_bmw_c43_t*)mRadioStateBlob)->asp_reg_map_synced ) {
            elogd("TDA7342 reg map synced");
        }
        ((crsv_bmw_c43_t*)mRadioStateBlob)->asp_reg_map_synced = true;
#endif
    }
#elif RSD_ASP_ID == CR_ASP_ID_TDA731X

    uint8_t aspRegMapLen = 8;

    uint8_t* aspRegMapStart = nullptr;
#if IRB_RADIO_ID == CR_RADIO_ID_BMW_C33
    aspRegMapStart = ((crsv_bmw_c33_t*)mRadioStateBlob)->asp_reg_map;
#endif
    assert(aspRegMapStart);

    uint8_t i = 0;
    while (i < size) {
        uint8_t dataIdx = 0;

        // map the upper 2-4 bits of the data byte to their address in our state blob
        // upper 2 bits of 0's means volume control, index 0
        if (data[i] >> 6 == 0) {
            dataIdx = 0;
        }
        // otherwise, the index is determined by the upper 3 bits
        else {
            switch (data[i] >> 5) {
                case 6: dataIdx = 1; break;
                case 7: dataIdx = 2; break;
                case 4: dataIdx = 3; break;
                case 5: dataIdx = 4; break;
                case 2: dataIdx = 5; break;
                // If upper 3 bits are 0b011, next lower bit tells us whether it's bass or treble control (index 6 or 7, respectively)
                case 3: dataIdx = ((data[i] >> 4) & 0x1) ? 7 : 6; break;
                deafult: break;
            }
        }

        // copy the data byte into the state blob
        aspRegMapStart[dataIdx] = data[i];

        i++;
    }

    // wait until we get a full register map write to consider the reg map synced
    if (size == aspRegMapLen) {
#if IRB_RADIO_ID == CR_RADIO_ID_BMW_C33
        ((crsv_bmw_c33_t*)mRadioStateBlob)->asp_reg_map_synced = true;
        elogd("TDA731X reg map synced");
#endif
    }
#endif

    // send a state update on any I2C Rx
    sendStateUpdate();
}

void RadioStateSniffer::updateButtonBitfieldInStateVector(uint32_t buttonBitfield)
{
#if RSD_HAS_BUTTONS
    RSD_CRSV_TYPE* sv = (RSD_CRSV_TYPE*)mRadioStateBlob;
    sv->btn_bitfield = buttonBitfield;
    sendStateUpdate();
#endif
}

twac_error_t RadioStateSniffer::processVendorControl(twac::ControlMessage const& ctlMsg, uint8_t* pOutData, uint16_t& outDataLen)
{
    switch (ctlMsg.opcode) {
        case TWAC_CTLD_VENDOR_CR_OPCODE_CHECKIN:
        {
            elogi(">>> HOST CHECKING IN");
            mHostHasCheckedIn = true;

            twac_ctld_vendor_cr_checkin_rsp_t rsp = {
                .radioId = (cr_radio_id_t)IRB_RADIO_ID
            };

            // send our current radio state vector in the checkin response
            assert(outDataLen >= sizeof(cr_radio_id_t) + mRadioStateBlobSize);
            memcpy(rsp.radioState, mRadioStateBlob, mRadioStateBlobSize);
            outDataLen = sizeof(cr_radio_id_t) + mRadioStateBlobSize;

            // copy the response into the output buffer
            memcpy(pOutData, &rsp, outDataLen);
            return TWAC_ERROR_NONE;
        }
        default:
            outDataLen = 0;
            return TWAC_ERROR_INVALID_OPCODE;
    }
}
