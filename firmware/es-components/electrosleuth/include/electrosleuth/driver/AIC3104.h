//
//  AIC3104.h
//
//  Created by Jay Coggin on 5/26/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <stdint.h>
#include <functional>
#include <math.h>
#include <stdio.h>
#include <assert.h>

// Page 0
#define AIC3104_PAGESEL_REG     0
#define AIC3104_SWRESET_REG     1
#define AIC3104_PLLA_REG        3
#define AIC3104_PLLB_REG        4
#define AIC3104_PLLC_REG        5
#define AIC3104_PLLD_REG        6
#define AIC3104_CDPSET_REG      7
#define AIC3104_ASDICA_REG      8
#define AIC3104_ASDICB_REG      9
#define AIC3104_ACOVF_REG       11
#define AIC3104_LPGACTL_REG     15
#define AIC3104_RPGACTL_REG     16
#define AIC3104_SRC2LADC_REG    17
#define AIC3104_SRC2RADC_REG    18
#define AIC3104_M1LP2LADC_REG   19
#define AIC3104_M1RP2RADC_REG   22
#define AIC3104_MICBIAS_REG     25
#define AIC3104_DACPWR_REG      37
#define AIC3104_HIPWOUTST_REG   40
#define AIC3104_LDACDVOL_REG    43
#define AIC3104_RDACDVOL_REG    44
#define AIC3104_DACL12LLO_REG   82
#define AIC3104_DACR12RLO_REG   92
#define AIC3104_LLOLVLCTL_REG   86
#define AIC3104_RLOLVLCTL_REG   93

// Page 1
#define AIC3104_LADCIN1_REG     52
#define AIC3104_LADCIN2_REG     54
#define AIC3104_RADCIN1_REG     55
#define AIC3104_RADCIN2_REG     57

#define AIC3104_I2C_ADDR        0x18

// I2C driver for the TI AIC3104 stereo audio codec (ADC + DAC)
class AIC3104
{
public:

    enum class ADCSource : uint8_t {
        in1DiffMono,
        in2SEStereo,
        none
    };

    enum class CommonModeVoltage : uint8_t {
        _1p35V,
        _1p5V,
        _1p65V,
        _1p8V
    };

    struct Config {

        bool usePLL;

        // only used in master mode
        uint32_t mclkFreq;
        uint32_t sampleRate;

        uint8_t bitDepth;

        // if set true, the codec generates BCLK and WCLK
        bool masterMode;
        bool enableMicBias;

        // set true if input 1 is connected differentially, false if single-ended
        bool in1IsDifferential;

        // set from -12 to 0 to set a pad on single-ended input 2, set to less than -12 to disable input 2
        float in2GainPaddB;

        // common mode voltage (DC bias) of outputs. Set to 0.5 AVDD to allow for maximum output swing (raise analogOutGain to take advantage)
        CommonModeVoltage cmOutputVoltage;

        // set from 0 to +9 dB. Allows you to go beyond the rated 0.707 Vrms output level if you have the AVDD to support it
        uint8_t analogOutGain;

        std::function<void(uint8_t regAddr, uint8_t regVal)> writeI2C;
        std::function<uint8_t(uint8_t regAddr)> readI2C;
    };

    AIC3104(Config const& conf)
        : mConf(conf)
    {
        assert(mConf.analogOutGain <= 9);

        // go to page 0 and reset
        mConf.writeI2C(AIC3104_PAGESEL_REG, 0);
        mConf.writeI2C(AIC3104_SWRESET_REG, 1);

        // configure master/slave mode
        // if in master mode, BCLK and WCLK are outputs, otherwise they're inputs
        uint8_t regVal = mConf.masterMode ? 0xC0 : 0x00;
        mConf.writeI2C(AIC3104_ASDICA_REG, regVal);

        // configure PLL for 256x MCLK generation if requested
        if (mConf.usePLL) {
            configurePLL();
        }

        // configure bit depth and mode to I2S
        regVal = 0x00;
        switch (mConf.bitDepth) {
            case 20: regVal |= 0x10; break;
            case 24: regVal |= 0x20; break;
            case 32: regVal |= 0x30; break;
            default: break;     // default to 16-bit
        }
        mConf.writeI2C(AIC3104_ASDICB_REG, regVal);

        // power up the left and right ADC, set input 1 as differential or single-ended
        regVal = mConf.in1IsDifferential ? 0xFC : 0x7C;
        mConf.writeI2C(AIC3104_M1LP2LADC_REG, regVal);
        mConf.writeI2C(AIC3104_M1RP2RADC_REG, regVal);

        // set the common mode voltage for the output
        regVal = 0x00;
        switch (mConf.cmOutputVoltage) {
            case CommonModeVoltage::_1p35V: regVal = 0x00; break;
            case CommonModeVoltage::_1p5V: regVal = 0x01; break;
            case CommonModeVoltage::_1p65V: regVal = 0x02; break;
            case CommonModeVoltage::_1p8V: regVal = 0x03; break;
        }
        mConf.writeI2C(AIC3104_HIPWOUTST_REG, regVal << 6);

        // route left data to left DAC, right data to right DAC
        mConf.writeI2C(AIC3104_CDPSET_REG, 0x0A);

        // power up left and right DAC
        mConf.writeI2C(AIC3104_DACPWR_REG, 0xC0);

        // route DAC_L1 and DAC_R1 to left and right line out with 0dB analog gain (TODO add possibility for output attenuation)
        mConf.writeI2C(AIC3104_DACL12LLO_REG, 0x80);
        mConf.writeI2C(AIC3104_DACR12RLO_REG, 0x80);

        // enable mic bias to 2V if requested
        mConf.writeI2C(AIC3104_MICBIAS_REG, mConf.enableMicBias ? 0x40 : 0x00);
    }

    void start()
    {
        // power up left and right line output drivers, unmute, set analog gain from config
        uint8_t regVal = (mConf.analogOutGain << 4) | 0x09;
        mConf.writeI2C(AIC3104_LLOLVLCTL_REG, regVal);
        mConf.writeI2C(AIC3104_RLOLVLCTL_REG, regVal);
        printf("AIC3104 started!\n");
    }

    void configurePLL()
    {
        uint8_t pll_q = 2;
        uint8_t pll_p = 0;
        uint8_t pll_r = 0;
        uint8_t pll_j = 0;
        uint16_t pll_d = 0;

        bool handled = false;

        switch (mConf.sampleRate) {
            case 48000:
                switch (mConf.mclkFreq) {
                    case 6144000:
                        pll_p = 1;
                        pll_r = 1;
                        pll_j = 16;
                        pll_d = 0;
                        handled = true;
                        break;
                    default: break;
                }
        }
        
        if (!handled) {
            printf("### Unsupported sample rate and MCLK frequency combination\n");
        } else {
            uint8_t pll_q_reg_val;
            switch (pll_q) {
                case 16: pll_q_reg_val = 0; break;
                case 17: pll_q_reg_val = 1; break;
                default:
                    pll_q_reg_val = pll_q;
                    break;
            }

            uint8_t pll_p_reg_val;
            switch (pll_p) {
                case 8: pll_p_reg_val = 0; break;
                default:
                    pll_p_reg_val = pll_p;
                    break;
            }

            uint8_t pll_r_reg_val;
            switch (pll_r) {
                case 16: pll_r_reg_val = 0; break;
                default:
                    pll_r_reg_val = pll_r;
                    break;
            }

            // set the PLL registers
            mConf.writeI2C(AIC3104_PLLB_REG, (pll_j << 2));
            mConf.writeI2C(AIC3104_PLLC_REG, (pll_d >> 8));
            mConf.writeI2C(AIC3104_PLLD_REG, (pll_d & 0x3F) << 2);
            mConf.writeI2C(AIC3104_ACOVF_REG, pll_r_reg_val);
            mConf.writeI2C(AIC3104_PLLA_REG, (1 << 7) | (pll_q_reg_val << 3) | pll_p_reg_val);
        }
    }

    void setPGAGain(float gaindB)
    {
        uint8_t regVal = 0;
        if (gaindB >= 59.5) {
            regVal = 0x77;
        }
        // set a negative gain to mute the PGA
        else if (gaindB < 0) {
            regVal = 0x80;
        } else {

            // gain is in 0.5 dB steps, so multiply by 2 and round for the regVal
            regVal = roundf(gaindB * 2.f);
        }

        // set PGA gain on left and right channels
        mConf.writeI2C(AIC3104_LPGACTL_REG, regVal);
        mConf.writeI2C(AIC3104_RPGACTL_REG, regVal);
    }

    void setDACDigitalVolume(float voldB)
    {
        uint8_t regVal;

        // less than the min settable limit results in a mute
        if (voldB < -63.5) {
            regVal = 0x80;
        }
        // can't go postive, set to full-scale and unmute
        else if (voldB > 0) {
            regVal = 0;
        } else {
            // volume is in 0.5 dB steps, so multiply by 2 and round for the regVal
            regVal = roundf(fabsf(voldB) * 2.f);
        }

        mConf.writeI2C(AIC3104_LDACDVOL_REG, regVal);
        mConf.writeI2C(AIC3104_RDACDVOL_REG, regVal);
    }

    void setMute(bool mute)
    {
        // read the current left and right DAC volume registers
        uint8_t ldacRegVal = mConf.readI2C(AIC3104_LDACDVOL_REG);
        uint8_t rdacRegVal = mConf.readI2C(AIC3104_RDACDVOL_REG);

        // set or clear the mute bit
        ldacRegVal = mute ? (ldacRegVal | 0x80) : (ldacRegVal & 0x7F);
        rdacRegVal = mute ? (rdacRegVal | 0x80) : (rdacRegVal & 0x7F);

        // write the new values back
        mConf.writeI2C(AIC3104_LDACDVOL_REG, ldacRegVal);
        mConf.writeI2C(AIC3104_RDACDVOL_REG, rdacRegVal);
    }

    void dumpRegisters()
    {
        mConf.writeI2C(AIC3104_PAGESEL_REG, 0);
        printf(" ---- PAGE 0 ----\n");
        for (uint8_t i = 0; i < 102; i++) {
            uint8_t regVal = mConf.readI2C(i);
            printf("Reg %d (0x%02X): 0x%02X\n", i, i, regVal);
        }
        printf("\n");

        mConf.writeI2C(AIC3104_PAGESEL_REG, 1);
        printf(" ---- PAGE 1 ----\n");
        for (uint8_t i = 0; i < 62; i++) {
            uint8_t regVal = mConf.readI2C(i);
            printf("Reg %d (0x%02X): 0x%02X\n", i, i, regVal);
        }
    }

    // get the 4-bit value for an input level attenuation from 0 to -12 dB
    uint8_t getNibbleValueForInputLevelAtten(float atten)
    {
        // get as a positive value
        atten = fabsf(atten);

        if (atten > 12) {
            return 0x08;
        } else {
            return roundf(atten / 1.5f);
        }
    }

    void setADCSource(ADCSource source, float gaindB)
    {
        // mute the PGAs before reconfiguring
        setPGAGain(-120);

        // disconnect possibe inputs from the PGA to start
        // disconnect line 1
        uint8_t regVal = mConf.in1IsDifferential ? 0xFC : 0x7C;
        mConf.writeI2C(AIC3104_M1LP2LADC_REG, regVal);
        mConf.writeI2C(AIC3104_M1RP2RADC_REG, regVal);

        // disconnect line 2
        mConf.writeI2C(AIC3104_SRC2LADC_REG, 0xFF);
        mConf.writeI2C(AIC3104_SRC2RADC_REG, 0xFF);

        switch (source) {
            case ADCSource::in1DiffMono:
                // configure mic/line 1 left as fully differential input, no pad
                mConf.writeI2C(AIC3104_M1LP2LADC_REG, 0x84);
                break;
            case ADCSource::in2SEStereo:
                // route line 2 to PGA and apply input pad
                regVal = getNibbleValueForInputLevelAtten(mConf.in2GainPaddB);
                mConf.writeI2C(AIC3104_SRC2LADC_REG, (regVal << 4) | 0x0F);
                mConf.writeI2C(AIC3104_SRC2RADC_REG, regVal | 0xF0);
                break;
            default:
                break;
        }

        // unmute and set the PGA gain
        setPGAGain(gaindB);
    }

private:
    Config const mConf;
};