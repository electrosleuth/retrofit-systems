//
//  AIC3104Codec.cpp
//
//  Created by Jay Coggin on 11/11/24.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "sause/AIC3104Codec.h"
#include "electrosleuth/platform/CRLog.h"
#include "electrosleuth/platform/Status.h"

#include <string>
#include <sstream>

#define LOGTAG "SCOD"

using namespace std;

AIC3104Codec::AIC3104Codec(AIC3104::Config const& conf)
    : mCodec(conf)
{
}

sause::Error AIC3104Codec::configure(sause::server::Format const& fmt)
{
    // AIC3104::Format aicFmt;
    // aicFmt.sampleRate = fmt.sampleRate;
    // aicFmt.bitDepth = sause::byteWidthForDepth(fmt.bitDepth) * 8;

    // aicFmt.source = AIC3104::ADCSource::in3;

    // aicFmt.dacGaindB = 0;
    // aicFmt.adcGaindB = 0;

    // mCodec.configure(aicFmt);

    return sause::Error::none;
}
sause::Error AIC3104Codec::start()
{
    mCodec.start();
    return sause::Error::none;
}
sause::Error AIC3104Codec::stop()
{
    // mCodec.stop();
    return sause::Error::none;
}
sause::Error AIC3104Codec::setMute(bool mute)
{
    mCodec.setMute(mute);
    return sause::Error::none;
}
sause::Error AIC3104Codec::setDigitalOutputVoldB(float voldB)
{
    mCodec.setDACDigitalVolume(voldB);
    return sause::Error::none;
}

sause::Error AIC3104Codec::setParameter(sause::server::CodecDriver::Parameter param, sause::server::CodecDriver::ParameterValue value)
{
    return sause::Error::notImplemented;
}

sause::Error AIC3104Codec::setADCSource(sause::server::CodecDriver::ADCSource source, float gaindB)
{
    AIC3104::ADCSource aicSource = AIC3104::ADCSource::none;
    switch (source) {
        case sause::server::CodecDriver::ADCSource::lineIn1:
            // aicSource = AIC3104::ADCSource::in1;
            break;
        case sause::server::CodecDriver::ADCSource::lineIn2:
            aicSource = AIC3104::ADCSource::in2SEStereo;
            break;
        case sause::server::CodecDriver::ADCSource::lineIn3:
            break;
        case sause::server::CodecDriver::ADCSource::microphone:
            aicSource = AIC3104::ADCSource::in1DiffMono;
            break;
    }
    assert(aicSource != AIC3104::ADCSource::none);

    mCodec.setADCSource(aicSource, gaindB);
    return sause::Error::none;
}