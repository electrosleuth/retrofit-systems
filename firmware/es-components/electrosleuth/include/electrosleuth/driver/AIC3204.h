//
//  AIC3204.h
//
//  Created by Jay Coggin on 5/8/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "driver/i2c_master.h"
#include <stdint.h>

class AIC3204
{
public:

    enum class ADCSource : uint8_t {
        in1,
        in2,
        in3,
        none
    };

    enum class DACDestination : uint8_t {
        lineOut,
        headphones,
        none
    };

    struct Config
    {
        // the configured i2c port
        i2c_port_num_t i2cPort;

        uint8_t i2cAddr;

        // do NOT enable with external AVDD applied
        bool enableInternalALDO;

        // destination for DAC output data
        DACDestination dacDest;

        // analog gain of the DAC amplifier
        int8_t dacAnalogGaindB;

        // set true to use only one channel of I2S DAC-bound data and output to Line/HP output as a mono differential signal
        // If using headphone out, LEFT I2S channel is used, with HPL = Left+, HPR = Left-
        // If using line out, RIGHT I2S channel is used, with LOR = Right+, LOL = Right-
        bool differentialMonoOut;

        // set true to power the HPL and HPR amplifiers from the LDOIN supply. Set to false (default) to power from the VDDA supply
        bool dacPoweredFromLDOIN;
    };

    AIC3204(Config const& conf);

    struct Format
    {
        uint32_t sampleRate;
        uint8_t bitDepth;
        ADCSource source;

        int8_t dacGaindB;
        int8_t adcGaindB;
    };

    void configure(Format const& fmt);
    void start();
    void stop();
    void setMute(bool mute);
    void setDigitalGain(float voldB);
    void setADCSource(ADCSource source, float gaindB);

    // 0 to +47.5 dB
    void setADCAnalogGain(float gaindB);

    struct AGCConfig {
        bool enabled = false;
        float targetLeveldB = -5.5f;
        float attackTimeMs = 0.f;
        float decayTimeMs = 0.f;
        float gainHysteresisdB = 0.f;
        float noiseThresholddB = 0.f;
        float maxGaindB = 0.f;
        float hysteresis = 0.f;
        float debounceTimeMs = 0.f;
    };

    void setAGCConfig(AGCConfig const& config);

    void setAGCEnabled(bool enabled);
    void setAGCTargetLevel(float targetLeveldB);
    void setAGCAttackTime(float attackTimeMs);
    void setAGCDecayTime(float decayTimeMs);
    void setAGCGainHysteresis(float gainHysteresisdB);
    void setAGCNoiseThreshold(float noiseThresholddB);
    void setAGCMaxGain(float maxGaindB);
    void setAGCHysteresis(float hysteresis);
    void setAGCDebounceTime(float debounceTimeMs);

private:

    void writeByteI2C(uint8_t reg_addr, uint8_t value);
    void writeRegVals(uint8_t* regAndVals);

    Config const mConfig;
    Format mCurrentFmt;
    bool mStarted = false;
    bool mAGCEnabled = false;
};