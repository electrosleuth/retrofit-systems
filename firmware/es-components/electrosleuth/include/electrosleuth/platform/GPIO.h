//
//  GPInput.h
//
//  Created by Jay Coggin on 1/17/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

// Abstractions for GPIOs used as inputs/outputs

#pragma once

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "electrosleuth/utility/Dispatch.h"
#include "electrosleuth/utility/Timer.h"

#include <functional>
#include <map>
#include <memory>
#include <utility>
#include <string>
#include <unordered_set>

namespace es {
namespace gpio {

using ESPCompletion = std::function<void(esp_err_t)>;

// Device identifier used to address GPIOs on different devices with different drivers (i.e. native GPIO, I2C IO expanders, shift registers, etc)
// Device identifier <-> driver mapping is done when server::addDevice() is called. Associating GPIOs with this device is then done
// when specifying the Location of an input or output when calling a registerInput() or registerOutput() method.
// In other words, these Device identifiers have no inherent mapping to a driver implementation or location (aside from the `native` type, which does
// specifically mean ESP32 native GPIOs).
enum class Device : uint8_t {
    native,
    ioxp1,
    ioxp2,
    ioxp3,
    shiftReg1,
    copro1,
    invalid
};

static inline std::string getString(Device const& d)
{
    switch (d) {
        case Device::ioxp1: return "IOXP 1";
        case Device::ioxp2: return "IOXP 2";
        case Device::ioxp3: return "IOXP 3";
        default: return "INVALID";
    }
}

static inline Device deviceFromString(std::string const& s)
{
    if (s == "ioxp1") {
        return Device::ioxp1;
    } else if (s == "ioxp2") {
        return Device::ioxp2;
    } else if (s == "ioxp3") {
        return Device::ioxp3;
    } else {
        return Device::invalid;
    }
}

struct Location
{
    Device device;
    uint8_t position;

    constexpr Location(Device d, uint8_t p) : device(d), position(p) {}

    bool operator==(Location const& o) const   
    { 
        return device == o.device && position == o.position;
    }

    constexpr operator int() const
    {
        return ((uint16_t)device << 8) | position;
    }
};

static inline std::string getString(Location const& loc) {
    return getString(loc.device) + " GPIO " + std::to_string(loc.position);
}

// ================= Types related to inputs =============== //
enum class Pull : uint8_t {
    none,
    up,
    down
};

enum class Event : uint8_t {
    inactive,
    active,
    longPressBegan
};

// ================= Types related to outputs =============== //
enum class Mode : uint8_t {
    inactive,
    active,
    oneShot,
    pulse
};

// the 3 states an ouptut GPIO pin can be in
enum class PinState : uint8_t  {
    low,            // driving low
    high,           // driving high
    hiZ,            // hi-impedance (like an input)
    openDrain       // open-drain (if supported by HW)
};

static inline std::string getString(Event const& e)
{
    switch (e) {
    case Event::inactive:
        return "inactive";
    case Event::active:
        return "active";
    case Event::longPressBegan:
        return "longPressBegan";
    default:
        return "UNKNOWN";
    }
}

using EventHandler = std::function<void(Location const&, Event, uint32_t)>;

namespace in {
struct Config {

    Config() = default;

    static Config activeLowPullup()
    {
        return Config(Pull::up, false);
    }
    static Config activeHighPulldown()
    {
        return Config(Pull::down, true);
    }
    static Config activeHighPullup()
    {
        return Config(Pull::up, true);
    }
    static Config activeHighNoPull()
    {
        return Config(Pull::none, true);
    }
    static Config activeLowNoPull()
    {
        return Config(Pull::none, false);
    }

    Config(Pull p, bool a)
        : pull(p)
        , activeHigh(a)
        , debounceLenMS(0)
        , debounceOnActive(false)
        , longPressThreshMS(0)
    {
    }

    Pull pull;
    bool activeHigh;
    uint16_t debounceLenMS;
    bool debounceOnActive;
    uint16_t longPressThreshMS;
};
}
namespace out {
struct Config {
    Config(PinState inactive, PinState active)
        : inactiveState(inactive)
        , activeState(active)
    {
    }

    static Config activeHighDrive()
    {
        return Config(PinState::low, PinState::high);
    }

    static Config activeLowDrive()
    {
        return Config(PinState::high, PinState::low);
    }

    PinState inactiveState;
    PinState activeState;
};
}

namespace server {

void init();

struct DeviceInterface
{
    std::function<void(uint8_t position)> init = nullptr;
    std::function<void(uint8_t position, bool isInput)> setDirection;
    std::function<void(uint8_t position, gpio::Pull direction)> setPull;
    std::function<void(uint8_t position, bool enable)> enableInterrupts;
    std::function<void(uint8_t position, bool level)> setOutputLevel;

    // if the device supports reading all inputs at once (i.e. and I2C IO expander), this should be defined to return all inputs as a bitfield
    // Devices that don't register an interruptPin in addDevice() can safely leave this undefined
    std::function<uint32_t()> readInputsBitfield;

    // ALL device interfaces must define single-pin read capability
    std::function<bool(uint8_t position)> readLevel;
};

// all devices must be added prior to calling start startAsyncTask()
// interruptPin here refers to an interrupt from an external IO expander to trigger a read. For native GPIO, set to GPIO_NUM_NC
esp_err_t addDevice(Device id, gpio_num_t interruptPin, DeviceInterface&& funcs);

// All methods ending in "Sync" can only be called prior to calling startAsyncTask()
// Use these versions during device config at power up to synchronously configure and
// read/write IO levels. After starting the async task, these are no longer safe to call

// Inputs
esp_err_t registerInputSync(Location const& loc, gpio::in::Config const& conf, gpio::EventHandler handler);
esp_err_t unregisterInputSync(Location const& loc);
esp_err_t makeOpenDrainOutputSync(Location const& loc, bool enableOD);
bool isActiveSync(Location const& loc);

// Outputs
esp_err_t registerOutputSync(Location const& loc, gpio::out::Config const& conf);
esp_err_t setOutputModeSync(Location const& loc, gpio::Mode mode, uint16_t lenMS = 0);

// task start (monitors for asynchronous input changes)
void startAsyncTask();

void stopAsyncTask();

void registerInput(Location const& loc,
    gpio::in::Config const& conf,
    gpio::EventHandler handler,
    ESPCompletion completion);

void registerOutput(Location const& loc,
    gpio::out::Config const& conf,
    ESPCompletion completion);

void setOutputMode(Location const& loc,
    gpio::Mode mode,
    uint16_t lenMS = 0,
    ESPCompletion completion = nullptr);

void unregisterInput(Location const& loc, ESPCompletion completion);

void makeOpenDrainOutput(Location const& loc, bool enableOD, ESPCompletion completion = nullptr);

// void readInput(Location const& loc, ReadCompletion completion);

// delete all inputs and outputs, return to initial state
void reset(ESPCompletion completion);

}   // namespace server

}   // namespace gpio
}   // namespace es