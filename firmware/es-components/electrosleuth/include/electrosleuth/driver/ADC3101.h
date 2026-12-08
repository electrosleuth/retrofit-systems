//
//  ADC3101.h
//
//  Created by Jay Coggin on 4/3/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <stdint.h>
#include <functional>
#include <math.h>

// Page 0
#define ADC3101_PAGESEL_REG     0x00
#define ADC3101_SWRESET_REG     0x01
#define ADC3101_CLKGEN_REG      0x04
#define ADC3101_NADCDIV_REG     0x12
#define ADC3101_MADCDIV_REG     0x13
#define ADC3101_AOSR_REG        0x14
#define ADC3101_AIFCTL1_REG     0x1B
#define ADC3101_BCLKDIV_REG     0x1E
#define ADC3101_ADCFLAG_REG     0x24
#define ADC3101_ADCDIG_REG      0x51
#define ADC3101_ADCVOL_REG      0x52

// Page 1
#define ADC3101_MICBIAS_REG     0x33
#define ADC3101_LADCIN1_REG     0x34
#define ADC3101_LADCIN2_REG     0x36
#define ADC3101_RADCIN1_REG     0x37
#define ADC3101_RADCIN2_REG     0x39
#define ADC3101_LPGACTL_REG     0x3B
#define ADC3101_RPGACTL_REG     0x3C

// I2C driver for the TI ADC3101 stereo audio ADC
class ADC3101
{
public:

    enum class ADCSource : uint8_t {
        in1,
        in1Diff,
        in2,
        in3,
        none
    };

    struct Config {

        uint16_t mclkFsMultiplier;
        uint8_t bitDepth;
        bool masterMode;
        float pgaGaindB;
        bool apply6dBPad;
        bool enableMicBias;

        std::function<void(uint8_t regAddr, uint8_t regVal)> writeI2C;
        std::function<uint8_t(uint8_t regAddr)> readI2C;
    };

    ADC3101(Config const& conf)
        : mConf(conf)
    {
        // go to page 0 and reset
        mConf.writeI2C(ADC3101_PAGESEL_REG, 0);
        mConf.writeI2C(ADC3101_SWRESET_REG, 1);

        // power up the NADC divider with divider set to 1
        mConf.writeI2C(ADC3101_NADCDIV_REG, 0x81);

        // power up the MADC divider with divider set to 2
        mConf.writeI2C(ADC3101_MADCDIV_REG, 0x82);

        // set over-sampling to 128 (default)
        mConf.writeI2C(ADC3101_AOSR_REG, 0x80);

        uint8_t regVal = 0x00;
        switch (mConf.bitDepth) {
            case 20: regVal |= 0x10; break;
            case 24: regVal |= 0x20; break;
            case 32: regVal |= 0x30; break;
            default: break;     // default to 16-bit
        }

        // if in master mode, BCLK and WCLK are outputs, otherwise they're inputs
        if (mConf.masterMode) {
            regVal |= 0x0C;
        }

        // configure audio interface for I2S, set bit depth, and set master/slave mode
        mConf.writeI2C(ADC3101_AIFCTL1_REG, regVal);

        if (mConf.masterMode) {
            // in master mode, we need to turn on the BCLK divider and set its divider value to generate BCLK from MCLK
            regVal = 0x80 | (mConf.mclkFsMultiplier / (2 * mConf.bitDepth));
            mConf.writeI2C(ADC3101_BCLKDIV_REG, regVal);
        }

        // go to page 1 and set PGA gains
        setPGAGain(mConf.pgaGaindB);

        // enable mic bias if requested
        if (mConf.enableMicBias) {

            // power up MICBIAS1 at 2.5V
            mConf.writeI2C(ADC3101_MICBIAS_REG, 0x40);
        }

        // configure for single-ended stereo in using IN1L and IN1R inputs, apply pad if requested
        // TODO generalize for other inputs
        regVal = mConf.apply6dBPad ? 0xFD : 0xFC;
        mConf.writeI2C(ADC3101_LADCIN1_REG, regVal);
        mConf.writeI2C(ADC3101_RADCIN1_REG, regVal);

        // go back to page 0
        mConf.writeI2C(ADC3101_PAGESEL_REG, 0);

        // power up left and right ADC channels
        mConf.writeI2C(ADC3101_ADCDIG_REG, 0xC2);

        // unmute and set digital volume to 0 dB
        mConf.writeI2C(ADC3101_ADCVOL_REG, 0x00);
    }

    void setPGAGain(float gaindB)
    {
        mConf.writeI2C(ADC3101_PAGESEL_REG, 1);

        uint8_t regVal = 0;
        if (gaindB > 40) {
            regVal = 0x50;
        } else if (gaindB < 0) {
            regVal = 0x00;
        } else {

            // gain is in 0.5 dB steps, so multiply by 2 and round for the regVal
            regVal = roundf(gaindB * 2.f);
        }

        // set PGA gain on left and right channels
        mConf.writeI2C(ADC3101_LPGACTL_REG, regVal);
        mConf.writeI2C(ADC3101_RPGACTL_REG, regVal);
    }

    uint8_t readStatusRegister()
    {
        return mConf.readI2C(ADC3101_ADCFLAG_REG);
    }

    void dumpRegisters()
    {
        mConf.writeI2C(ADC3101_PAGESEL_REG, 0);
        printf(" ---- PAGE 0 ----\n");
        for (uint8_t i = 0; i < 102; i++) {
            uint8_t regVal = mConf.readI2C(i);
            printf("Reg %d (0x%02X): 0x%02X\n", i, i, regVal);
        }
        printf("\n");

        mConf.writeI2C(ADC3101_PAGESEL_REG, 1);
        printf(" ---- PAGE 1 ----\n");
        for (uint8_t i = 0; i < 62; i++) {
            uint8_t regVal = mConf.readI2C(i);
            printf("Reg %d (0x%02X): 0x%02X\n", i, i, regVal);
        }
    }

    void setADCSource(ADCSource source, float gaindB)
    {
        // go to page 1
        mConf.writeI2C(ADC3101_PAGESEL_REG, 1);

        uint8_t regVal0 = 0xFF;
        uint8_t regVal1 = 0x3F;
        switch (source) {
            case ADCSource::in1:
                regVal0 = mConf.apply6dBPad ? 0xFD : 0xFC;
                break;
            case ADCSource::in1Diff:
                regVal1 = mConf.apply6dBPad ? 0x1F : 0x0F;
                break;
            case ADCSource::in2:
                regVal0 = mConf.apply6dBPad ? 0xF7 : 0xF3;
                break;
            case ADCSource::in3:
                regVal0 = mConf.apply6dBPad ? 0xDF : 0xCF;
                break;
            default:
                break;
        }

        mConf.writeI2C(ADC3101_LADCIN1_REG, regVal0);
        mConf.writeI2C(ADC3101_RADCIN1_REG, regVal0);

        mConf.writeI2C(ADC3101_LADCIN2_REG, regVal1);
        mConf.writeI2C(ADC3101_RADCIN2_REG, regVal1);

        setPGAGain(gaindB);
    }

private:
    Config const mConf;
};