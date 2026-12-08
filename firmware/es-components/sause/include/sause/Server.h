//
//  sause/Server.h
//
//  Created by Jay Coggin on 5/18/22.
//  SPDX-FileCopyrightText: 2021 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "Types.h"
#include "driver/gpio.h"
#include <functional>
#include <variant>

namespace sause {

enum class DSPParameter : uint8_t {
    xoverFrequency,
    xoverLowPassEnable,
    xoverHiPassEnable,
    eqBandFrequency,

    eqGainBand0,
    eqGainBand1,
    eqGainBand2,
    eqGainBand3,
    eqGainBand4,

    eqFrequencyBand0,
    eqFrequencyBand1,
    eqFrequencyBand2,
    eqFrequencyBand3,
    eqFrequencyBand4,

    fader_minus8toPlus8,
    balance_minus8toPlus8,

    subPhaseInvert,
    subOutputGaindB,
    subDelaySamples,

    monoRefSenderFunc,
    eqEnable,
};

using MonoSenderFunc = std::function<void(float* samples, uint16_t numFrames)>;
using DSPParameterValue = std::variant<bool, float, int, MonoSenderFunc>;

namespace server {

class AudioIODriver
{
public:
    virtual Error setRenderTrigger(std::function<void(void)> triggerFunc) = 0;
    virtual Error configure(Format const& fmt) = 0;
    virtual Error start() = 0;
    virtual Error stop() = 0;
};

class CodecDriver
{
public:
    virtual Error configure(Format const& fmt) = 0;
    virtual Error start() = 0;
    virtual Error stop() = 0;
    virtual Error setMute(bool mute) = 0;
    virtual Error setAnalogOutputGaindB(float gaindB) { return Error::notImplemented; }

    virtual bool  supportsDigitalVolumeControl() { return false; }
    virtual Error setDigitalOutputVoldB(float voldB) { return Error::notImplemented; }

    // like above but allows individual control per channel
    virtual Error setChannelGain(uint8_t channel, float gaindB) { return Error::notImplemented; }

    enum class ADCSource {
        lineIn1,
        lineIn2,
        lineIn3,
        microphone
    };

    virtual Error setADCSource(ADCSource source, float gaindB) = 0;

    enum class Parameter {
        agcEnable,
        agcTargetLevel_dB,
        agcAttackTime_samples,
        agcDecayTime_samples,
        agcGainHysteresis_dB,
        agcNoiseThreshold_dB,
        agcMaxGain_dB,
        agcHysteresis,
        agcDebounceTime,
        classHEnable,
        speakerState_LF,
        speakerState_RF,
        speakerState_LR,
        speakerState_RR
    };

    enum class SpeakerState {
        ok,
        shortedLoad,
        shortedToGND,
        shortedToPWR
    };

    using ParameterValue = std::variant<bool, float, int32_t>;

    virtual Error setParameter(Parameter param, ParameterValue value) = 0;

    virtual Error getParameter(Parameter param, ParameterValue& value) = 0;

    virtual void printDiagnostics() {};
};

class OutputPlugin
{
public:
    virtual uint32_t getNumOutChannels() = 0;

    // An output plugin implementation should generate an appropriate mono output reference to be used with something like an echo canceller
    virtual void processPreVolume(float** ioBuffers, uint16_t numFrames, sause::Timestamp const& ts) {}
    virtual void process(float** ioBuffers, float* outMonoRef, uint16_t numFrames, Timestamp const& ts) = 0;
    virtual void setScratchBuffer(float* buffer, uint32_t size) {}
    virtual uint16_t getLatencyFrames() { return 0; }
    virtual void setParameter(DSPParameter param, DSPParameterValue value) {}
};

struct Config
{
    gpio_num_t mclk;
    gpio_num_t bclk;
    gpio_num_t lrclk;
    gpio_num_t dout1;
    gpio_num_t dout2;
    gpio_num_t din1;
    gpio_num_t din2;
    gpio_num_t serverProfile;
    gpio_num_t clientProfile;

    // rate at which MCLK output runs relative to the audio sample rate, given as a multiple of fs (eg. 128. 256, 384, etc.)
    uint16_t mclkMultiple;

    bool logCPUStats;

    // set true to enable a DSP block to monitor the input signal levels. Call getInputSignalLevel() to get the level
    bool enableInputLevelMetering;

    // set true to enable a DSP block to monitor the output signal levels. Call getOutputSignalLevel() to get the level
    bool enableOutputLevelMetering;

    // 0-100 value of the the percentage of real buffer time that a client is allowed to use for processing
    // after this percentage of realtime, a hardware timer will kick in to bail on waiting for the client to finish
    // in order to prevent an I2S DMA xrun
    uint8_t clientTimeoutRealtimePercent;
};

Error init(Config const& conf, Format const& fmt, CodecDriver* driver);

Error registerOutputPlugin(OutputPlugin* plugin);

Error start();

Error stop();

ServerInfo getServerInfo();

CodecDriver* getCodecDriver();

OutputPlugin* getOutputPlugin();

Error setOutputVolume(float voldB);

Error setOutputMute(bool mute);

gpio_num_t getClientProfilingGPIO();

// requires enableInputLevelMetering to be set to true in the server config at startup
float getInputSignalLevel(uint16_t channel);

// requires enableOutputLevelMetering to be set to true in the server config at startup
float getOutputSignalLevel(uint16_t channel);

}   // namespace server
}   // namespace sause