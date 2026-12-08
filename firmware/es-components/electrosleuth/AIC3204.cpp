//
//  AIC3204.cpp
//
//  Created by Jay Coggin on 5/8/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "driver/AIC3204.h"
#include "platform/Platform.h"
#include <math.h>

// PAGE 0 REGISTERS
#define AIC32X4_PAGESEL             0x00
#define AIC32X4_SWRESET             0x01
#define AIC32X4_NDAC                0x0b
#define AIC32X4_MDAC                0x0c
#define AIC32X4_NADC                0x12
#define AIC32X4_MADC                0x13
#define AIC32X4_ADCOSR              0x14
#define AIC32X4_DACOSR_MSB          0x0d
#define AIC32X4_DACOSR_LSB          0x0e
#define AIC32X4_AUDIOIFACE1         0x1b
#define AIC32X4_DACDSP              0x3c
#define AIC32X4_ADCDSP              0x3d
#define AIC32X4_DACSETUP1           0x3f
#define AIC32X4_DACSETUP2           0x40
#define AIC32X4_LDACDVOL            0x41
#define AIC32X4_ADCSETUP            0x51
#define AIC32X4_ADCFINEGAIN         0x52

// PAGE 1 REGISTERS
#define AIC32X4_PWRCONF             0x01
#define AIC32X4_LDOCTL              0x02
#define AIC32X4_OUTPWRCTL           0x09
#define AIC32X4_CMNMODECTL          0x0a
#define AIC32X4_HPLROUTE            0x0c
#define AIC32X4_HPRROUTE            0x0d
#define AIC32X4_LOLROUTE            0x0e
#define AIC32X4_LORROUTE            0x0f
#define AIC32X4_HPLGAIN             0x10
#define AIC32X4_HPRGAIN             0x11
#define AIC32X4_LOLGAIN             0x12
#define AIC32X4_LORGAIN             0x13
#define AIC32X4_HPSTARTUP           0x14
#define AIC32X4_LAGCCTL1            0x56
#define AIC32X4_LAGCCTL2            0x57
#define AIC32X4_LAGCCTL3            0x58
#define AIC32X4_LAGCCTL4            0x59
#define AIC32X4_LAGCCTL5            0x5a
#define AIC32X4_LAGCCTL6            0x5b
#define AIC32X4_LAGCCTL7            0x5c
#define AIC32X4_RAGCCTL1            0x5e
#define AIC32X4_REFPWRUP            0x7b
#define AIC32X4_INQUICKCHG          0x47
#define AIC32X4_MICBIAS             0x33
#define AIC32X4_LMICPGCAPOS         0x34
#define AIC32X4_LMICPGCANEG         0x36
#define AIC32X4_RMICPGCAPOS         0x37
#define AIC32X4_RMICPGCANEG         0x39
#define AIC32X4_LMICPGAGAIN         0x3b
#define AIC32X4_RMICPGAGAIN         0x3c
#define AIC32X4_DACGAINCTL          0x3f

AIC3204::AIC3204(Config const& conf) :
    mConfig(conf)
{
    es::platform::registerI2CDevice(conf.i2cAddr);

    uint8_t i2cBytes[] = {
        AIC32X4_PAGESEL, 0,     // select page 0
        AIC32X4_SWRESET, 1,     // reset on startup
        0xff
    };
    writeRegVals(i2cBytes);
    vTaskDelay(10 / portTICK_PERIOD_MS);     // delay after reset
}

void AIC3204::writeByteI2C(uint8_t reg_addr, uint8_t value)
{
    es::platform::writeByteI2C(mConfig.i2cAddr, reg_addr, value, mConfig.i2cPort);
}

void AIC3204::writeRegVals(uint8_t* regAndVals)
{
    uint16_t i = 0;
    while (regAndVals[i] != 0xff) {
        es::platform::writeByteI2C(mConfig.i2cAddr, regAndVals[i], regAndVals[i+1], mConfig.i2cPort);
        i += 2;
    }
}

void AIC3204::configure(Format const& fmt)
{
    writeByteI2C(AIC32X4_PAGESEL, 0);   // select page 0

    switch (fmt.bitDepth) {
        case 16: writeByteI2C(AIC32X4_AUDIOIFACE1, 0); break;
        case 24: writeByteI2C(AIC32X4_AUDIOIFACE1, 0x20); break;
        case 32: writeByteI2C(AIC32X4_AUDIOIFACE1, 0x30); break;
        default: break;
    }
    
    if (mConfig.dacDest != DACDestination::none) {
        uint8_t dacCfg[] = {
            AIC32X4_NDAC, 0x81,         // Power up the NDAC divider with value 1
            AIC32X4_MDAC, 0x82,         // Power up the NDAC divider with value 2
            AIC32X4_DACOSR_MSB, 0,      // set the DAC OSR to 128
            AIC32X4_DACOSR_LSB, 128,
            0xff
        };
        writeRegVals(dacCfg);
    }
    if (fmt.source != ADCSource::none) {
        uint8_t adcCfg[] = {
            AIC32X4_NADC, 0x81,         // Power up the NADC divider with value 1
            AIC32X4_MADC, 0x82,         // Power up the MADC divider with value 2
            AIC32X4_ADCOSR, 0x80,       // Set ADC OSR to 128
            0xff
        };
        writeRegVals(adcCfg);
    }

    uint8_t ldoCtlVal = mConfig.enableInternalALDO ? 0xa1 : 0;
    uint8_t pwrCfg[] = {
        AIC32X4_DACDSP, 1,              // select the first processing chains for in/out - highest quality, minimal extra processing
        AIC32X4_ADCDSP, 1,
        AIC32X4_PAGESEL, 1,             // go to page 1
        AIC32X4_PWRCONF, 0x08,          // disable weak connection of AVDD and DVDD
        AIC32X4_LDOCTL, ldoCtlVal,      // enable Master Analog Power Control
        AIC32X4_REFPWRUP, 1,            // set the REF charging time to 40ms
        0xff
    };
    writeRegVals(pwrCfg);

    // for a differential mono output, route Right DAC- to LOL, otherwise route Left DAC+
    uint8_t seOrDiffRegVal = mConfig.differentialMonoOut ? 0x10 : 0x08;

    uint8_t dacGainRegVal = 0;
    if (mConfig.dacAnalogGaindB >= 0) {
        dacGainRegVal = std::min<uint8_t>(29, mConfig.dacAnalogGaindB);
    } else if (mConfig.dacAnalogGaindB < -6) {
        dacGainRegVal = 0x3A;
    } else {
        dacGainRegVal = 0x3A + (6 + mConfig.dacAnalogGaindB);
    }

    if (mConfig.dacDest == DACDestination::lineOut) {
        uint8_t commonModeRegVal = mConfig.dacPoweredFromLDOIN ? 0x08 : 0;
        uint8_t lineOutCfg[] = {
            AIC32X4_LOLROUTE, seOrDiffRegVal,     
            AIC32X4_LORROUTE, 0x08,     // Route Right DAC+ to LOR
            AIC32X4_OUTPWRCTL, 0x0C,    // Power up LOL and LOR drivers
            AIC32X4_CMNMODECTL, commonModeRegVal,
            AIC32X4_LOLGAIN, dacGainRegVal,      // unmute and set user dac gain
            AIC32X4_LORGAIN, dacGainRegVal,
            AIC32X4_DACGAINCTL, 0x30,   // make programmed gain apply
            0xff
        };
        writeRegVals(lineOutCfg);
    } else if (mConfig.dacDest == DACDestination::headphones) {
        uint8_t commonModeRegVal = mConfig.dacPoweredFromLDOIN ? 0x03 : 0;
        uint8_t hpCfg[] = {
            // HP soft stepping settings for optimal pop performance at power up
            // Rpop used is 6k with N = 6 and soft step = 20usec. This should work with 47uF coupling
            // capacitor. Can try N=5,6 or 7 time constants as well. Trade-off delay vs “pop” sound.
            AIC32X4_HPSTARTUP, 0x25,
            AIC32X4_HPLROUTE, 0x08,     // Route Left DAC+ to HPL
            AIC32X4_HPRROUTE, seOrDiffRegVal,    // for diff-mono, route Left DAC- to HPR, otherwise route Right DAC+ to HPR
            AIC32X4_OUTPWRCTL, 0x30,    // Power up HPL and HPR drivers
            AIC32X4_CMNMODECTL, commonModeRegVal,
            AIC32X4_HPLGAIN, dacGainRegVal,         // set HP driver gains to set level and unmute
            AIC32X4_HPRGAIN, dacGainRegVal,
            0xff
        };
        writeRegVals(hpCfg);
    }

    if (fmt.source != ADCSource::none) {
        writeByteI2C(AIC32X4_PAGESEL, 1);           // go to page 1
        writeByteI2C(AIC32X4_INQUICKCHG, 0x31);     // Set MicPGA startup delay to 3.1ms

        setADCSource(fmt.source, 0);
    }

    // save the format
    mCurrentFmt = fmt;
}

void AIC3204::start()
{
    writeByteI2C(AIC32X4_PAGESEL, 0);           // go to page 0

    if (mConfig.dacDest != DACDestination::none) {
        uint8_t dacStart[] = {
            AIC32X4_DACSETUP1, 0xd5,            // power up the DACs 
            AIC32X4_DACSETUP2, 0x02,            // unmute, tie right volume to be controlled by left
            0xff
        };
        writeRegVals(dacStart);
    }
    if (mCurrentFmt.source != ADCSource::none) {
        uint8_t adcStart[] = {
            AIC32X4_ADCSETUP, 0xc0,             // power up the ADCs 
            AIC32X4_ADCFINEGAIN, 0,             // unmute
            0xff
        };
        writeRegVals(adcStart);
    }
    mStarted = true;
}

void AIC3204::stop()
{
    writeByteI2C(AIC32X4_PAGESEL, 0);               // go to page 0

    if (mConfig.dacDest != DACDestination::none) {
        uint8_t dacStop[] = {
            AIC32X4_DACSETUP2, 0x0e,                // mute
            AIC32X4_DACSETUP1, 0x15,                // power down the DACs
            0xff
        };
        writeRegVals(dacStop);
    }
    if (mCurrentFmt.source != ADCSource::none) {
        uint8_t adcStop[] = {
            AIC32X4_ADCFINEGAIN, 0x88,              // mute
            AIC32X4_ADCSETUP, 0,                    // power down the ADCs 
            0xff
        };
        writeRegVals(adcStop);
    }
    mStarted = false;
}

void AIC3204::setMute(bool mute)
{
    writeByteI2C(AIC32X4_PAGESEL, 0);                       // go to page 0
    writeByteI2C(AIC32X4_DACSETUP2, mute ? 0x0e : 0x02);    // apply or unapply mute
}

void AIC3204::setDigitalGain(float voldB)
{
    int32_t gainNearestHalfdB = roundf(voldB * 2.f);
    // printf("AIC set vol: %.1fdB - %d\n", voldB, gainNearestHalfdB);

    if (gainNearestHalfdB < -127) {
        setMute(true);
    } else {
        if (gainNearestHalfdB > 48) gainNearestHalfdB = 48;

        uint8_t gainCtl[] = {
            AIC32X4_PAGESEL, 0,                                 // go to page 0
            AIC32X4_LDACDVOL, (uint8_t)gainNearestHalfdB,       // apply the volume
            AIC32X4_DACSETUP2, 0x02,                            // ensure unmuted and left/right volumes tied
            0xff
        };
        writeRegVals(gainCtl);
    }
}

void AIC3204::setADCSource(ADCSource source, float gaindB)
{
    if (mStarted) {
        uint8_t adcStop[] = {
            AIC32X4_PAGESEL, 0,
            AIC32X4_ADCFINEGAIN, 0x88,              // mute the ADCs
            0xff
        };
        writeRegVals(adcStop);
    }

    writeByteI2C(AIC32X4_PAGESEL, 1);           // go to page 1

    if (source == ADCSource::in1) {
        uint8_t in1Cfg[] = {
            AIC32X4_MICBIAS, 0x10,              // ensure mic bias is powered down
            AIC32X4_LMICPGCAPOS, 0x80,          // Route IN1L to LEFT_P with 20K input impedance
            AIC32X4_LMICPGCANEG, 0x80,          // Route Common Mode to LEFT_M with impedance of 20K
            AIC32X4_RMICPGCAPOS, 0x80,          // Route IN1R to RIGHT_P with input impedance of 20K
            AIC32X4_RMICPGCANEG, 0x80,          // Route Common Mode to RIGHT_M with impedance of 20K
            0xff
        };
        writeRegVals(in1Cfg);
    } else if (source == ADCSource::in2) {
        uint8_t in2Cfg[] = {
            AIC32X4_MICBIAS, 0x10,              // ensure mic bias is powered down
            AIC32X4_LMICPGCAPOS, 0x20,          // Route IN2L to LEFT_P with 20K input impedance
            AIC32X4_LMICPGCANEG, 0x02,          // Route Common Mode to LEFT_M with impedance of 20K
            AIC32X4_RMICPGCAPOS, 0x20,          // Route IN2R to RIGHT_P with input impedance of 20K
            AIC32X4_RMICPGCANEG, 0x02,          // Route Common Mode to RIGHT_M with impedance of 20K
            0xff
        };
        writeRegVals(in2Cfg);
    } else if (source == ADCSource::in3) {
        uint8_t in3Cfg[] = {
            AIC32X4_MICBIAS, 0x50,              // power up the mic bias with MICBIAS = 1.7V generated from AVDD
            AIC32X4_LMICPGCAPOS, 0x08,          // Route IN3L to LEFT_P with 20K input impedance
            AIC32X4_LMICPGCANEG, 0x08,          // Route IN3R to LEFT_N with 20k input impedance
            AIC32X4_RMICPGCAPOS, 0,             // Don't route anything to RIGHT_P
            AIC32X4_RMICPGCANEG, 0,             // Don't route anything to RIGHT_M
            0xff
        };
        writeRegVals(in3Cfg);
    }

    setADCAnalogGain(gaindB);

    if (mStarted) {
        uint8_t adcStart[] = {
            AIC32X4_PAGESEL, 0,
            AIC32X4_ADCFINEGAIN, 0,              // unmute the ADCs
            0xff
        };
        writeRegVals(adcStart);
    }
}

void AIC3204::setADCAnalogGain(float gaindB)
{
    if (gaindB < 0.f) {
        gaindB = 0.f;
    } else if (gaindB > 47.5) {
        gaindB = 47.5f;
    }

    uint8_t gainRegVal = roundf(gaindB * 2);

    uint8_t adcGainCfg[] = {
        AIC32X4_PAGESEL, 1,                         // go to page 1
        AIC32X4_LMICPGAGAIN, gainRegVal,            // apply MICPGA gain to left
        AIC32X4_RMICPGAGAIN, gainRegVal,            // apply MICPGA gain to right
        0xff
    };
    writeRegVals(adcGainCfg);
}

void AIC3204::setAGCConfig(AGCConfig const& config)
{
    uint8_t agcCtl1 = config.enabled ? 0x80 : 0;

    int8_t gainX2 = roundf(config.targetLeveldB * 2.f);

    // set the target gain level bits
    if (gainX2 >= -11) {
        agcCtl1 |= 0;
    } else if (gainX2 >= -16) {
        agcCtl1 |= 0x10;
    } else if (gainX2 >= -20) {
        agcCtl1 |= 0x20;
    } else if (gainX2 >= -24) {
        agcCtl1 |= 0x30;
    } else if (gainX2 >= -28) {
        agcCtl1 |= 0x40;
    } else if (gainX2 >= -34) {
        agcCtl1 |= 0x50;
    } else if (gainX2 >= -40) {
        agcCtl1 |= 0x60;
    } else {
        agcCtl1 |= 0x70;
    }

    // set the gain hysterisis bits
    int8_t gainHystX2 = roundf(config.gainHysteresisdB * 2.f);
    if (gainHystX2 >= 3) {
        agcCtl1 |= 0x03;
    } else if (gainHystX2 >= 2) {
        agcCtl1 |= 0x02;
    } else if (gainHystX2 >= 1) {
        agcCtl1 |= 0x01;
    }

    uint8_t agcCtl2 = 0;

    // AGC hysteresis bits
    uint8_t agcHyst = roundf(config.hysteresis);
    if (agcHyst >= 4) {
        agcCtl2 |= 0x80;
    } else if (agcHyst >= 2) {
        agcCtl2 |= 0x40;
    } else if (agcHyst >= 1) {
        agcCtl2 |= 0;
    } else {
        agcCtl2 |= 0xC0;
    }

    // Noise threshold bits
    int8_t noiseThreshdB = roundf(config.hysteresis);
    if (noiseThreshdB > -30) {
        agcCtl2 |= 0;
    } else {
        uint8_t bitVal = 1 + ((-1 * noiseThreshdB) - 30) / 2;
        agcCtl2 |= (bitVal << 1);
    }

    // Max gain register
    uint8_t agcCtl3 = roundf(config.maxGaindB * 2);

    uint8_t agcCmd[] = {
        AIC32X4_PAGESEL, 0,
        AIC32X4_LAGCCTL1, agcCtl1,
        AIC32X4_LAGCCTL2, agcCtl2,
        AIC32X4_LAGCCTL3, agcCtl3,
        AIC32X4_LAGCCTL4, 0x10,
        AIC32X4_LAGCCTL5, 0x10,
        AIC32X4_LAGCCTL6, 0x03,
        AIC32X4_LAGCCTL7, 0x03,
        0xff
    };
    writeRegVals(agcCmd);
}

// void setAGCTargetLevel(float targetLeveldB);
// void setAGCAttackTime(float attackTimeMs);
// void setAGCDecayTime(float decayTimeMs);
// void setAGCGainHysteresis(float gainHysteresisdB);
// void setAGCNoiseThreshold(float noiseThresholddB);
// void setAGCMaxGain(float maxGaindB);
// void setAGCHysteresis(float hysteresis);
// void setAGCDebounceTime(float debounceTimeMs);