//
//  Created by Jay Coggin on 7/14/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#include "mercedes_cm1910.h"

void MB_CM1910_Button_Sniffer::setup_start_pio()
{
    pio_program_t const* program = &mb_cm1910_button_sniffer_program;

    // load the program into PIO memory and find a free state machine
    uint offset = pio_add_program(_config.pio, program);
    _pio_sm = pio_claim_unused_sm(_config.pio, true);

    pio_sm_config pioConf = mb_cm1910_button_sniffer_program_get_default_config(offset);

    // set our in pin base to our DATA line which will be wired to OETAP D2
    sm_config_set_in_pins(&pioConf, OETAP_D4_PIN);

    // shift data left, autpush after 20 bits of data clocked in (see PIO program for details)
    sm_config_set_in_shift(&pioConf, false, true, 20);

    if (_config.debugPin >= 0) {
        pio_gpio_init(_config.pio, _config.debugPin);
        sm_config_set_sideset(&pioConf, 2, true, false);
        sm_config_set_sideset_pins(&pioConf, _config.debugPin);
        pio_sm_set_consecutive_pindirs(_config.pio, _pio_sm, _config.debugPin, 1, true);
    }

    // Load our configuration, and jump to the start of the program
    pio_sm_init(_config.pio, _pio_sm, offset, &pioConf);

    // set OETAP D2, D3, and D4 as input
    pio_sm_set_consecutive_pindirs(_config.pio, _pio_sm, OETAP_D2_PIN, 1, false);
    pio_sm_set_consecutive_pindirs(_config.pio, _pio_sm, OETAP_D3_PIN, 1, false);
    pio_sm_set_consecutive_pindirs(_config.pio, _pio_sm, OETAP_D4_PIN, 1, false);

    // setup an interrupt to fire when the state machine's RX FIFO has something in it
    pio_interrupt_source irqSource;
    switch (_pio_sm) {
        case 0: irqSource = pis_sm0_rx_fifo_not_empty; break;
        case 1: irqSource = pis_sm1_rx_fifo_not_empty; break;
        case 2: irqSource = pis_sm2_rx_fifo_not_empty; break;
        case 3: irqSource = pis_sm3_rx_fifo_not_empty; break;
        default: assert(0);
    }
    pio_set_irq0_source_enabled(_config.pio, irqSource, true);

    uint irqNum = _config.pio == pio0 ? PIO0_IRQ_0 : PIO1_IRQ_0;
    irq_set_exclusive_handler(irqNum, _data_rx_irq);
    irq_set_enabled(irqNum, true);

    // start the state machine running
    rlogi("Starting MB CM1910 Button Sniffer PIO on SM %d", _pio_sm);
    pio_sm_set_enabled(_config.pio, _pio_sm, true);
}

void MB_CM1910_Button_Sniffer::_data_rx_irq()
{
    while (pio_sm_get_rx_fifo_level(_instance->_config.pio, 0) > 0) {
        _instance->_config.on_frame_rx_irq(pio_sm_get(_instance->_config.pio, 0));
    }
}