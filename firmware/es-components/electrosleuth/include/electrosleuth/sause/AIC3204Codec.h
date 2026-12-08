//
//  AIC3204Codec.h
//
//  Created by Jay Coggin on 5/19/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "sause/Server.h"
#include "../driver/AIC3204.h"

class AIC3204Codec : public sause::server::CodecDriver
{
public:

    AIC3204Codec(AIC3204::Config const& conf);

    sause::Error configure(sause::server::Format const& fmt) override;
    sause::Error start() override;
    sause::Error stop() override;
    sause::Error setMute(bool mute) override;
    bool supportsDigitalVolumeControl() override { return true; }
    sause::Error setDigitalOutputVoldB(float voldB) override;
    sause::Error setParameter(sause::server::CodecDriver::Parameter param, sause::server::CodecDriver::ParameterValue value) override;
    sause::Error getParameter(Parameter param, ParameterValue& value) override { return sause::Error::notImplemented; }
    sause::Error setADCSource(sause::server::CodecDriver::ADCSource source, float gaindB) override;

private:
    AIC3204 mCodec;
    AIC3204::AGCConfig mAGCConfig;
};
