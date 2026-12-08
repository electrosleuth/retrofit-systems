//
//  AIC3204Codec.cpp
//
//  Created by Jay Coggin on 5/19/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "sause/AIC3204Codec.h"
#include "electrosleuth/platform/CRLog.h"
#include "electrosleuth/platform/Status.h"

#include <string>
#include <sstream>

#define LOGTAG "SCOD"

using namespace std;

AIC3204Codec::AIC3204Codec(AIC3204::Config const& conf)
    : mCodec(conf)
{
    mAGCConfig.enabled = false;
    mAGCConfig.targetLeveldB = -12;
    mAGCConfig.gainHysteresisdB = 1;
    mAGCConfig.hysteresis = 1;
    mAGCConfig.noiseThresholddB = -40;
    mAGCConfig.maxGaindB = 20;

    mCodec.setAGCConfig(mAGCConfig);
}

sause::Error AIC3204Codec::configure(sause::server::Format const& fmt)
{
    AIC3204::Format aicFmt;
    aicFmt.sampleRate = fmt.sampleRate;
    aicFmt.bitDepth = sause::byteWidthForDepth(fmt.bitDepth) * 8;

    // aicFmt.source = AIC3204::ADCSource::none;
    // if (fmt.input == sause::DriverInput::lineIn1) {
    //     aicFmt.source = AIC3204::ADCSource::in1;
    // } else if (fmt.input == sause::DriverInput::lineIn2 || fmt.input == sause::DriverInput::tuner) {
    //     aicFmt.source = AIC3204::ADCSource::in2;
    // } else if (fmt.input == sause::DriverInput::lineIn3 || fmt.input == sause::DriverInput::microphone) {
    //     aicFmt.source = AIC3204::ADCSource::in3;
    // }

    // aicFmt.dest = AIC3204::DACDestination::none;
    // if (fmt.output == sause::DriverOutput::headphones) {
    //     aicFmt.dest = AIC3204::DACDestination::headphones;
    // } else if (fmt.output == sause::DriverOutput::lineOut) {
    //     aicFmt.dest = AIC3204::DACDestination::lineOut;
    // }

    aicFmt.source = AIC3204::ADCSource::in3;

    aicFmt.dacGaindB = 0;
    aicFmt.adcGaindB = 0;

    mCodec.configure(aicFmt);

    return sause::Error::none;
}
sause::Error AIC3204Codec::start()
{
    mCodec.start();
    return sause::Error::none;
}
sause::Error AIC3204Codec::stop()
{
    mCodec.stop();
    return sause::Error::none;
}
sause::Error AIC3204Codec::setMute(bool mute)
{
    mCodec.setMute(mute);
    return sause::Error::none;
}
sause::Error AIC3204Codec::setDigitalOutputVoldB(float voldB)
{
    mCodec.setDigitalGain(voldB);
    return sause::Error::none;
}

sause::Error AIC3204Codec::setParameter(sause::server::CodecDriver::Parameter param, sause::server::CodecDriver::ParameterValue value)
{
    using Parameter = sause::server::CodecDriver::Parameter;
    switch (param) {
        case Parameter::agcEnable:
            mAGCConfig.enabled = std::get<bool>(value);
            mCodec.setAGCConfig(mAGCConfig);
            break;
        case Parameter::agcGainHysteresis_dB:
            mAGCConfig.gainHysteresisdB = std::get<float>(value);
            mCodec.setAGCConfig(mAGCConfig);
            break;
        default:
            break;
    }
    return sause::Error::none;
}

sause::Error AIC3204Codec::setADCSource(sause::server::CodecDriver::ADCSource source, float gaindB)
{
    AIC3204::ADCSource aicSource = AIC3204::ADCSource::none;
    switch (source) {
        case sause::server::CodecDriver::ADCSource::lineIn1:
            aicSource = AIC3204::ADCSource::in1;
            break;
        case sause::server::CodecDriver::ADCSource::lineIn2:
            aicSource = AIC3204::ADCSource::in2;
            break;
        case sause::server::CodecDriver::ADCSource::lineIn3:
        case sause::server::CodecDriver::ADCSource::microphone:
            aicSource = AIC3204::ADCSource::in3;
            break;
    }
    assert(aicSource != AIC3204::ADCSource::none);

    mCodec.setADCSource(aicSource, gaindB);
    return sause::Error::none;
}
