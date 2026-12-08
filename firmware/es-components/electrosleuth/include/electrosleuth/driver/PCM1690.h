//
//  Created by Jay Coggin on 9/1/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <math.h>
#include <stdint.h>
#include <assert.h>
#include <unistd.h>
#include <functional>

#define PCM1690_SRST_REG        0x40
#define PCM1690_AFMT_REG        0x41
#define PCM1690_OPCTL_REG       0x42
#define PCM1690_MUTDA_REG       0x44
#define PCM1690_ATDA1_REG       0x48

// platform-independent I2C driver for the TI PCM1690 8-channel audio DAC with differential outputs
class PCM1690
{
public:
    struct Config {
        std::function<void(uint8_t regAddr, uint8_t regVal)> i2c_send;

        bool enablePowerSaveMode = false;

        bool dac12Enabled = true;
        bool dac34Enabled = true;
        bool dac56Enabled = true;
        bool dac78Enabled = true;
    };

    PCM1690(Config const& conf)
    : mConfig(conf)
    {
    }

    void start()
    {
        // reset at start, clear bit 6, SRST
        mConfig.i2c_send(PCM1690_SRST_REG, 0x80);

        // reset takes a about 80us from my math
        usleep(120);

        // mute all channels
        mConfig.i2c_send(PCM1690_MUTDA_REG, 0xff);

        // set power save mode on/off, assume I2S format
        mConfig.i2c_send(PCM1690_AFMT_REG, (!mConfig.enablePowerSaveMode) << 7);

        // set pairs of DACs on/off, active low, so inverse
        uint8_t opeda = (!mConfig.dac78Enabled << 3) | (!mConfig.dac56Enabled << 2) | (!mConfig.dac34Enabled << 1) | !mConfig.dac12Enabled;
        mConfig.i2c_send(PCM1690_OPCTL_REG, opeda << 4);

        // unmute all channels
        mConfig.i2c_send(PCM1690_MUTDA_REG, 0);
    }

    void setDigitalGain(uint8_t chIdx, float gaindB)
    {
        assert(chIdx < 8);
        uint8_t regAddr = PCM1690_ATDA1_REG + chIdx;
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

    void setMute(bool muteAllChannels)
    {
        mConfig.i2c_send(PCM1690_MUTDA_REG, muteAllChannels ? 0xff : 0);
    }

private:
    Config const mConfig;
};