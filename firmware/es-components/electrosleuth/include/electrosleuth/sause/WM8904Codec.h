//
//  WM8904Codec.h
//
//  Created by Jay Coggin on 1/29/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "sause/Server.h"
#include "../driver/WM8904.h"

template<   uint32_t SAMPLE_RATE,
            uint16_t MCLK_TO_FS_RATIO,
            uint8_t BIT_DEPTH,
            WM8904Input DEFAULT_INPUT,
            WM8904InputPGAGain DEFAULT_INPUT_PGA_GAIN,
            int8_t DAC_DIGITAL_VOL_DB,
            void (*DELAY_US)(uint32_t),
            void (*WRITE_I2C)(uint8_t, uint16_t),
            uint16_t (*READ_I2C)(uint8_t)>
class WM8904Codec : public sause::server::CodecDriver
{
public:

    sause::Error configure(sause::server::Format const& fmt) override
    {
        mCodec.init();
        return sause::Error::none;
    }

    sause::Error start() override
    {
        mCodec.start();
        return sause::Error::none;
    }
    sause::Error stop() override
    {
        return sause::Error::none;
    }
    sause::Error setMute(bool mute) override
    {
        return sause::Error::none;
    }
    bool supportsDigitalVolumeControl() override { return true; }
    sause::Error setDigitalOutputVoldB(float voldB) override
    {
        mCodec.setDigitalVol(voldB);
        return sause::Error::none;
    }
    sause::Error setParameter(sause::server::CodecDriver::Parameter param, sause::server::CodecDriver::ParameterValue value) override
    {
        return sause::Error::notImplemented;
    }
    sause::Error getParameter(Parameter param, ParameterValue& value) override { return sause::Error::notImplemented; }
    sause::Error setADCSource(sause::server::CodecDriver::ADCSource source, float gaindB) override
    {
        WM8904Input inSource = WM8904Input::line1;
        switch (source) {
            case sause::server::CodecDriver::ADCSource::lineIn1:
                inSource = WM8904Input::line1;
                break;
            case sause::server::CodecDriver::ADCSource::lineIn2:
                inSource = WM8904Input::line2;
                break;
            default:
                assert(0);
        }
        mCodec.selectADCSource(inSource);
        return sause::Error::none;
    }

private:
    WM8904<SAMPLE_RATE, MCLK_TO_FS_RATIO, BIT_DEPTH, DEFAULT_INPUT, DEFAULT_INPUT_PGA_GAIN,
        DAC_DIGITAL_VOL_DB, DELAY_US, WRITE_I2C, READ_I2C> mCodec;
};
