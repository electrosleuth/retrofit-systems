//
//  Created by Jay Coggin on 9/30/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#include "RadioStateWidgets.h"
#include "RadioStateWidgets.pio.h"
#include "i2c_sniffer.pio.h"

uint sShiftRegSniffSMMain = 0;

void ShiftRegisterSniffer::setupPIO()
{
    printf("Starting Shift Register Sniffer PIO\n");

    // Initialize the four state machines that decode the i2c bus states.
    sShiftRegSniffSMMain = pio_claim_unused_sm(mConfig.pio, true);
    uint offset_main = pio_add_program(mConfig.pio, &shiftreg_sniffer_main_program);
    shiftreg_sniffer_main_program_init(mConfig.pio, sShiftRegSniffSMMain, offset_main, 1.f);

    uint sm_clk = pio_claim_unused_sm(mConfig.pio, true);
    uint offset_clk = pio_add_program(mConfig.pio, &shiftreg_sniffer_clk_trigger_program);
    shiftreg_sniffer_clk_trigger_program_init(mConfig.pio, sm_clk, offset_clk, 1.f);

    uint sm_str = pio_claim_unused_sm(mConfig.pio, true);
    uint offset_str = pio_add_program(mConfig.pio, &shiftreg_sniffer_str_trigger_program);
    shiftreg_sniffer_str_trigger_program_init(mConfig.pio, sm_str, offset_str, 1.f);

    // setup an interrupt to fire when the main state machine's RX FIFO has something in it
    pio_interrupt_source irqSource;
    switch (sShiftRegSniffSMMain) {
        case 0: irqSource = pis_sm0_rx_fifo_not_empty; break;
        case 1: irqSource = pis_sm1_rx_fifo_not_empty; break;
        case 2: irqSource = pis_sm2_rx_fifo_not_empty; break;
        case 3: irqSource = pis_sm3_rx_fifo_not_empty; break;
        default: assert(0);
    }
    pio_set_irq0_source_enabled(mConfig.pio, irqSource, true);

    uint irqNum = mConfig.pio == pio0 ? PIO0_IRQ_0 : PIO1_IRQ_0;
    irq_set_exclusive_handler(irqNum, sShitRegDataRxIRQ);
    irq_set_enabled(irqNum, true);

    // Start running our PIO program in the state machine
    pio_sm_set_enabled(mConfig.pio, sShiftRegSniffSMMain, true);
    pio_sm_set_enabled(mConfig.pio, sm_clk, true);
    pio_sm_set_enabled(mConfig.pio, sm_str, true);
}

void ShiftRegisterSniffer::sShitRegDataRxIRQ()
{
    while (pio_sm_get_rx_fifo_level(__sShiftRegSniffer->mConfig.pio, sShiftRegSniffSMMain) > 0) {
        __sShiftRegSniffer->mConfig.onShiftRegWordRxIRQ(pio_sm_get(__sShiftRegSniffer->mConfig.pio, sShiftRegSniffSMMain));
    }
}

static BMWC33StyleButtonSniffer* __sBMWC33ButtonSniffer = nullptr;

void BMWC33StyleButtonSniffer::setupAndStartPIO()
{
    __sBMWC33ButtonSniffer = this;

    pio_program_t const* program = &bmw_c33_style_button_sniffer_program;

    // load the program into PIO memory and find a free state machine
    uint offset = pio_add_program(mConfig.pio, program);
    mPIOSM = pio_claim_unused_sm(mConfig.pio, true);

    pio_sm_config pioConf = bmw_c33_style_button_sniffer_program_get_default_config(offset);

    // set our in pin base to our DATA line which will be wired to OETAP D2
    sm_config_set_in_pins(&pioConf, OETAP_D2_PIN);

    // shift data left, autpush after 27 bits of data clocked in (see PIO program for details)
    sm_config_set_in_shift(&pioConf, false, true, 27);

    if (mConfig.debugPin >= 0) {
        pio_gpio_init(mConfig.pio, mConfig.debugPin);
        sm_config_set_sideset(&pioConf, 2, true, false);
        sm_config_set_sideset_pins(&pioConf, mConfig.debugPin);
        pio_sm_set_consecutive_pindirs(mConfig.pio, mPIOSM, mConfig.debugPin, 1, true);
    }

    // Load our configuration, and jump to the start of the program
    pio_sm_init(mConfig.pio, mPIOSM, offset, &pioConf);

    // set OETAP D2, D3, and D4 as input
    pio_sm_set_consecutive_pindirs(mConfig.pio, mPIOSM, OETAP_D2_PIN, 1, false);
    pio_sm_set_consecutive_pindirs(mConfig.pio, mPIOSM, OETAP_D3_PIN, 1, false);
    pio_sm_set_consecutive_pindirs(mConfig.pio, mPIOSM, OETAP_D4_PIN, 1, false);

    // setup an interrupt to fire when the state machine's RX FIFO has something in it
    pio_interrupt_source irqSource;
    switch (mPIOSM) {
        case 0: irqSource = pis_sm0_rx_fifo_not_empty; break;
        case 1: irqSource = pis_sm1_rx_fifo_not_empty; break;
        case 2: irqSource = pis_sm2_rx_fifo_not_empty; break;
        case 3: irqSource = pis_sm3_rx_fifo_not_empty; break;
        default: assert(0);
    }
    pio_set_irq0_source_enabled(mConfig.pio, irqSource, true);

    uint irqNum = mConfig.pio == pio0 ? PIO0_IRQ_0 : PIO1_IRQ_0;
    irq_set_exclusive_handler(irqNum, sDataRxIRQ);
    irq_set_enabled(irqNum, true);

    // start the state machine running
    rlogi("Starting BMW C33 Style Button Sniffer PIO on SM %d", mPIOSM);
    pio_sm_set_enabled(mConfig.pio, mPIOSM, true);
}

static PIOI2CSniffer* __sPIOI2CSnifferPtr = nullptr;

void BMWC33StyleButtonSniffer::sDataRxIRQ()
{
    while (pio_sm_get_rx_fifo_level(__sBMWC33ButtonSniffer->mConfig.pio, 0) > 0) {
        __sBMWC33ButtonSniffer->mConfig.onFrameRxIRQ(pio_sm_get(__sBMWC33ButtonSniffer->mConfig.pio, 0));
    }
}

void PIOI2CSniffer::setupPIO()
{
    printf("Starting I2C Sniffer PIO\n");
    __sPIOI2CSnifferPtr = this;

    // Experiments determined that the clock divisor can be as low as 2 and get good I2C readings,
    // but once the TWAC sender + DMA for it are started, we start to get intermittent data errors at 2
    // slowing down the clock by a factor of 16 seems to restore it. From logic analyzer captures, it does
    // look like our transitions aren't super clean, which could be causing problems. TODO but this works for now
    float div = 16;

    // Initialize the four state machines that decode the i2c bus states.
    mI2CSniffSMMain = pio_claim_unused_sm(mConfig.pio, true);
    uint offset_main = pio_add_program(mConfig.pio, &i2c_main_program);
    i2c_main_program_init(mConfig.pio, mI2CSniffSMMain, offset_main, div);

    uint sm_data = pio_claim_unused_sm(mConfig.pio, true);
    uint offset_data = pio_add_program(mConfig.pio, &i2c_data_program);
    i2c_data_program_init(mConfig.pio, sm_data, offset_data, div);

    uint sm_start = pio_claim_unused_sm(mConfig.pio, true);
    uint offset_start = pio_add_program(mConfig.pio, &i2c_start_program);
    i2c_start_program_init(mConfig.pio, sm_start, offset_start, div);

    uint sm_stop = pio_claim_unused_sm(mConfig.pio, true);
    uint offset_stop = pio_add_program(mConfig.pio, &i2c_stop_program);
    i2c_stop_program_init(mConfig.pio, sm_stop, offset_stop, div);

    // setup an interrupt to fire when the main state machine's RX FIFO has something in it
    pio_interrupt_source irqSource;
    switch (mI2CSniffSMMain) {
        case 0: irqSource = pis_sm0_rx_fifo_not_empty; break;
        case 1: irqSource = pis_sm1_rx_fifo_not_empty; break;
        case 2: irqSource = pis_sm2_rx_fifo_not_empty; break;
        case 3: irqSource = pis_sm3_rx_fifo_not_empty; break;
        default: assert(0);
    }
    pio_set_irq0_source_enabled(mConfig.pio, irqSource, true);

    uint irqNum = mConfig.pio == pio0 ? PIO0_IRQ_0 : PIO1_IRQ_0;
    irq_set_exclusive_handler(irqNum, sDataRxIRQ);
    irq_set_enabled(irqNum, true);

    // Start running our PIO program in the state machine
    pio_sm_set_enabled(mConfig.pio, mI2CSniffSMMain, true);
    pio_sm_set_enabled(mConfig.pio, sm_start, true);
    pio_sm_set_enabled(mConfig.pio, sm_stop, true);
    pio_sm_set_enabled(mConfig.pio, sm_data, true);
}

void PIOI2CSniffer::sDataRxIRQ()
{
    while (pio_sm_get_rx_fifo_level(__sPIOI2CSnifferPtr->mConfig.pio, __sPIOI2CSnifferPtr->mI2CSniffSMMain) > 0) {
        __sPIOI2CSnifferPtr->mConfig.onRxIRQ(pio_sm_get(__sPIOI2CSnifferPtr->mConfig.pio, __sPIOI2CSnifferPtr->mI2CSniffSMMain));
    }
}

void PIOI2CSniffer::process(uint32_t rxWord)
{
    // The format of the uint32_t returned by the sniffer is composed of two event
    // code bits (EV1 = Bit12, EV0 = Bit11), and when it comes to data, the nine least
    // significant bits correspond to (ACK = Bit0), and the value 8 bits
    // where (B0 = Bit1 and B7 = Bit8).
    uint32_t ev_code = (rxWord >> 10) & 0x03;
    uint8_t  data = ((rxWord >> 1) & 0xFF);
    bool ack = (rxWord & 1) ? false : true;

    if (ev_code == EV_START) {

        mCurrMessage.acked = false;
        mCurrMessage.isWrite = false;
        mCurrMessage.len = 0;

        // use 0xFF to indicate that we don't have the address yet
        mCurrMessage.destAddr = 0xFF;
        // printf("I2C START %X\n", rxWord);

    } else if (ev_code == EV_DATA) {

        // printf("I2C DATA %X\n", rxWord);
        if (mCurrMessage.destAddr == 0xFF) {
            mCurrMessage.destAddr = data >> 1;
            mCurrMessage.isWrite = (data & 1) ? false : true;
            mCurrMessage.acked = ack;
        } else {
            // printf("Byte %d = %02X\n", mCurrMessage.len, data);
            mCurrMessage.payload[mCurrMessage.len++] = data;

            // if anything is not acked, mark it as false
            if (!ack) {
                mCurrMessage.acked = ack;
            }
        }
    } else if (ev_code == EV_STOP) {

        // printf("I2C STOP %X\n", rxWord);

        if (mCurrMessage.len > 0) {
            mConfig.onMessageRx(mCurrMessage);
        }

        mCurrMessage.acked = false;
        mCurrMessage.isWrite = false;
        mCurrMessage.len = 0;
        mCurrMessage.destAddr = 0xFF;

    } else {
        printf("?: %X\n", rxWord);
    }
}

static constexpr uint8_t I2CRD_SCL              = OETAP_D0_PIN;
static constexpr uint8_t I2CRD_SDA              = OETAP_D1_PIN;
static constexpr uint8_t I2CRD_MAIN_IRQ         = PIO_SIG0_PIN;
static constexpr uint8_t I2CRD_EVT_CODE         = PIO_SIG1_PIN;
static constexpr uint8_t I2CRD_IRQ_ACK          = PIO_SIG2_PIN;

#define PIO_WATCH pio0
#define PIO_MAIN  pio1

void Porsche_CR210_I2C_Redirector::setup_pio()
{
    printf("Starting Porsche CR210 I2C Redirector PIO\n");

    // connect GPIO outputs to their PIO blocks

    // watcher PIO drives MAIN_IRQ and EVT_CODE
    pio_gpio_init(PIO_WATCH, I2CRD_MAIN_IRQ);
    gpio_disable_pulls(I2CRD_MAIN_IRQ);
    pio_gpio_init(PIO_WATCH, I2CRD_EVT_CODE);
    gpio_disable_pulls(I2CRD_EVT_CODE);

    // main PIO drives IRQ_ACK and can drive SDA
    pio_gpio_init(PIO_MAIN, I2CRD_IRQ_ACK);
    gpio_set_pulls(I2CRD_IRQ_ACK, true, false);
    pio_gpio_init(PIO_MAIN, I2CRD_SDA);
    gpio_disable_pulls(I2CRD_SDA);

    setup_start_stop_sm();
    setup_sclock_sm();
    setup_main_sm();
}

void Porsche_CR210_I2C_Redirector::setup_start_stop_sm()
{
    pio_program_t const* program = &i2c_redirector_start_stop_watcher_program;
    uint offset = pio_add_program(PIO_WATCH, program);
    _pio_start_stop_sm = pio_claim_unused_sm(PIO_WATCH, true);
    pio_sm_config conf = i2c_redirector_start_stop_watcher_program_get_default_config(offset);

    sm_config_set_sideset_pins(&conf, I2CRD_MAIN_IRQ);
    sm_config_set_set_pins(&conf, I2CRD_MAIN_IRQ, 2);
    sm_config_set_out_pins(&conf, I2CRD_MAIN_IRQ, 2);

    // set our jump pin to be SCL
    sm_config_set_jmp_pin(&conf, I2CRD_SCL);

    // Load our configuration, and jump to the start of the program
    pio_sm_init(PIO_WATCH, _pio_start_stop_sm, offset, &conf);

    // set main irq and evt code pins as output
    pio_sm_set_consecutive_pindirs(PIO_WATCH, _pio_start_stop_sm, I2CRD_MAIN_IRQ, 2, true);

    // start the state machine running
    pio_sm_set_enabled(PIO_WATCH, _pio_start_stop_sm, true);
}

void Porsche_CR210_I2C_Redirector::setup_sclock_sm()
{
    pio_program_t const* program = &i2c_redirector_scl_watcher_program;
    uint offset = pio_add_program(PIO_WATCH, program);
    _pio_scl_sm = pio_claim_unused_sm(PIO_WATCH, true);
    pio_sm_config conf = i2c_redirector_scl_watcher_program_get_default_config(offset);

    sm_config_set_sideset_pins(&conf, I2CRD_MAIN_IRQ);
    sm_config_set_set_pins(&conf, I2CRD_MAIN_IRQ, 2);
    sm_config_set_out_pins(&conf, I2CRD_MAIN_IRQ, 2);

    // set our jump pin to be SCL
    sm_config_set_jmp_pin(&conf, I2CRD_SCL);

    // Load our configuration, and jump to the start of the program
    pio_sm_init(PIO_WATCH, _pio_scl_sm, offset, &conf);

    // set main irq and evt code pins as output
    pio_sm_set_consecutive_pindirs(PIO_WATCH, _pio_scl_sm, I2CRD_MAIN_IRQ, 2, true);

    // start the state machine running
    pio_sm_set_enabled(PIO_WATCH, _pio_scl_sm, true);
}

void Porsche_CR210_I2C_Redirector::setup_main_sm()
{
    pio_program_t const* program = &porsche_cr210_i2c_redirector_main_program;
    uint offset = pio_add_program(PIO_MAIN, program);
    _pio_main_sm = pio_claim_unused_sm(PIO_MAIN, true);
    pio_sm_config conf = porsche_cr210_i2c_redirector_main_program_get_default_config(offset);

    sm_config_set_set_pins(&conf, I2CRD_SDA, 1);

    sm_config_set_jmp_pin(&conf, I2CRD_EVT_CODE);

    if (_config.debug_pin >= 0) {
        pio_gpio_init(PIO_MAIN, _config.debug_pin);
        pio_sm_set_consecutive_pindirs(PIO_MAIN, _pio_main_sm, _config.debug_pin, 1, true);

        sm_config_set_sideset(&conf, 3, true, false);
    } else {
        sm_config_set_sideset(&conf, 2, true, false);
    }
    sm_config_set_sideset_pins(&conf, I2CRD_IRQ_ACK);

    // Load our configuration, and jump to the start of the program
    pio_sm_init(PIO_MAIN, _pio_main_sm, offset, &conf);

    // set IRQ ack pin as output and set high initially
    pio_sm_set_consecutive_pindirs(PIO_MAIN, _pio_main_sm, I2CRD_IRQ_ACK, 1, true);

    // start the state machine running
    pio_sm_set_enabled(PIO_MAIN, _pio_main_sm, true);
}
