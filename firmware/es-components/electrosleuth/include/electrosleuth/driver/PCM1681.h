//
//  Created by Jay Coggin on 12/20/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <math.h>
#include <stdint.h>
#include <functional>
#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
#include <time.h>
#include <unistd.h>

#define PCM1681_AT1_REG         0x01
#define PCM1681_AT2_REG         0x02
#define PCM1681_AT3_REG         0x03
#define PCM1681_AT4_REG         0x04
#define PCM1681_AT5_REG         0x05
#define PCM1681_AT6_REG         0x06
#define PCM1681_AT7_REG         0x10
#define PCM1681_AT8_REG         0x11
#define PCM1681_MUTE_REG        0x07
#define PCM1681_DACEN_REG       0x08
#define PCM1681_FMT_REG         0x09
#define PCM1681_SRST_REG        0x0A

// platform-independent I2C driver for the TI PCM1681 8-channel audio DAC
class PCM1681
{
public:
    struct Config {
        std::function<void(uint8_t regAddr, uint8_t regVal)> i2c_send;

        // bitfield of which DACs to enable, 0x80 = DAC8, 0x40 = DAC7, ... , 0x01 = DAC1
        uint8_t dacEnableBitfield;
    };

    PCM1681(Config const& conf)
    : mConfig(conf)
    {
    }

    void start()
    {
        // reset at start
        mConfig.i2c_send(PCM1681_SRST_REG, 0x80);

        // reset takes a about 80us from my math
        usleep(120);

        // mute all channels
        mConfig.i2c_send(PCM1681_MUTE_REG, 0xff);

        // enable selected DACs, active low, so inverse
        mConfig.i2c_send(PCM1681_DACEN_REG, ~mConfig.dacEnableBitfield);

        // set format to I2S, 16-24 bit
        mConfig.i2c_send(PCM1681_FMT_REG, 0x04);

        // unmute all channels
        mConfig.i2c_send(PCM1681_MUTE_REG, 0x00);
    }

    void setDigitalGain(uint8_t chIdx, float gaindB)
    {
        uint8_t regAddr = PCM1681_AT1_REG;
        switch (chIdx) {
            case 0: regAddr = PCM1681_AT1_REG; break;
            case 1: regAddr = PCM1681_AT2_REG; break;
            case 2: regAddr = PCM1681_AT3_REG; break;
            case 3: regAddr = PCM1681_AT4_REG; break;
            case 4: regAddr = PCM1681_AT5_REG; break;
            case 5: regAddr = PCM1681_AT6_REG; break;
            case 6: regAddr = PCM1681_AT7_REG; break;
            case 7: regAddr = PCM1681_AT8_REG; break;
            default: break;
        }

        uint8_t regVal = 0.f;
        // assumes we're using default digital vol range of -63 to 0 dB in 0.5 dB steps
        if (gaindB > 0.f) {
            regVal = 0xFF;
        } else if (gaindB < -63.f) {
            regVal = 0x00;
        } else {
            regVal = 0xFF - (uint8_t)(roundf(-gaindB * 2.f));
        }

        // printf("Setting digital gain for channel %d to %0.1f dB (regVal=0x%X)\n", chIdx, gaindB, regVal);

        mConfig.i2c_send(regAddr, regVal);
    }

private:
    Config const mConfig;
};