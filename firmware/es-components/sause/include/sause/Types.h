//
//  Types.h
//
//  Created by Jay Coggin on 5/9/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <stdint.h>
#include <functional>
#include <string>

namespace sause {

enum class Error : uint8_t {
    none,
    alreadyRegistered,
    formatNotAllowed,
    overtaken,
    notImplemented,
    invalidArgument
};

static inline std::string getString(Error const& err)
{
    switch (err) {
        case Error::none: return "none";
        case Error::alreadyRegistered: return "alreadyRegistered";
        case Error::formatNotAllowed: return "formatNotAllowed";
        default: return "UNKNOWN";
    }
}

enum class DriverInput {
    none,
    lineIn1,
    lineIn2,
    lineIn3,
    microphone,
    tuner,
    spdif
};

enum class DriverOutput {
    none,
    systemDefault,
    lineOut,
    headphones
};

enum class BitDepth : uint8_t {
    systemDefault,
    _16bit,
    _24bit,
    _32bit
};

static inline uint8_t byteWidthForDepth(BitDepth const& bd)
{
    switch (bd) {
        case BitDepth::_16bit: return 2;
        case BitDepth::_24bit: return 3;
        case BitDepth::_32bit: return 4;
        default: return 0;
    }
}

enum class OutputType : uint8_t {
    none,
    foreground,
    background,
    momentary
};

static inline std::string getString(OutputType const& type)
{
    switch (type) {
        case OutputType::none: return "None";
        case OutputType::foreground: return "Foreground";
        case OutputType::background: return "Background";
        case OutputType::momentary: return "Momentary";
        default: return "UNKNOWN";
    }
}

struct Format
{
    uint16_t numInChannels;
    uint16_t numOutChannels;
    uint32_t sampleRate;
    OutputType outputType;
};

struct Timestamp
{
    uint64_t sampleTime;
    int64_t systemTime;
};

struct ServerInfo
{
    std::string codecId;
    uint32_t sampleRate;
    uint16_t bufferSize;
    BitDepth bitDepth;

    uint16_t inputLatencyFrames;

    // the latency a client would experience from output to server until going to the DAC
    uint16_t outputLatencyFrames;

    // the latency of the mono reference signal that the client can access
    // this will be different from the output latency above becuase 1) the ref is delayed by one block size
    // and 2) the ref latency won't include server-side DSP latency if the ref was generated after that processing
    // the output ref latency is important to something like an echo canceller to make maximum use of the filter window.
    // The total output->input latency for an output ref from the render() callback where the ref is accessed would
    // be outputRefLatencyFrames + inputLatencyFrames (+ any acoustic path delay if applicable)
    uint16_t outputRefLatencyFrames;
};

namespace server {

struct Format
{
    uint16_t numInChannels;
    uint16_t numOutChannels;

    uint32_t sampleRate;
    BitDepth bitDepth;
    uint16_t bufferSize;
};

}   // namespace server

}   // namespace sause