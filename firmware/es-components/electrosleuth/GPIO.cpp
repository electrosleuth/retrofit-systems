//
//  GPInput.cpp
//
//  Created by Jay Coggin on 1/17/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "electrosleuth/platform/GPIO.h"
#include "electrosleuth/platform/CRLog.h"
#include "esp_timer.h"

namespace es {
namespace gpio {

using namespace std;

#define LOGTAG "GPIO"

// ======================== INPUT BASE CLASS ========================== //
class Input {
public:

    bool hasChangeHandler() { return mHandler != nullptr; }

    Input(Location const& loc,
        gpio::in::Config const& conf,
        EventHandler handler)
        : mLocation(loc)
        , mConfig(conf)
        , mHandler(handler)
    {
    }

    bool isActive()
    {
        // if there's no debounce requirement, just read it directly
        if (!mConfig.debounceLenMS) {
            return (mCurrentPinVal && mConfig.activeHigh) || (!mCurrentPinVal && !mConfig.activeHigh);
        }
        return mState == State::active || (mConfig.debounceLenMS && !mConfig.debounceOnActive && mState == State::debouncing);
    }

    void processBitfieldUpdate(uint32_t deviceBitfield, int64_t ts)
    {
        // get the boolean value for this position. Assumes position field is an index into the device bitfield
        bool val = (deviceBitfield & (1 << mLocation.position)) > 0;
        processGPIOValue(val, ts);
    }

    // process a (potential) change to a GPIO input value
    void processGPIOValue(bool val, int64_t ts)
    {
        mCurrentPinVal = val;
        bool active = (val && mConfig.activeHigh) || (!val && !mConfig.activeHigh);

        if (active) {
            switch (mState) {
            case State::idle: {
                mLastActivateTS = ts;
                if (mConfig.debounceLenMS && mConfig.debounceOnActive) {
                    mState = State::debouncing;
                } else {
                    mState = State::active;
                    mTriggeredLongPress = false;
                    if (mHandler)
                        mHandler(mLocation, Event::active, 0);
                }
                break;
            }
            case State::debouncing: {
                if (mConfig.debounceOnActive) {
                    if (ts - mLastActivateTS >= mConfig.debounceLenMS) {
                        mState = State::active;
                        mTriggeredLongPress = false;
                        if (mHandler)
                            mHandler(mLocation, Event::active, 0);
                    }
                }
                // we're in debounce and we debounce on inactivate, but now it's active again, reset to active (but don't call out)
                else {
                    mState = State::active;
                    mTriggeredLongPress = false;
                }
                break;
            }
            case State::active: {
                if (mConfig.longPressThreshMS && !mTriggeredLongPress && ts - mLastActivateTS >= mConfig.longPressThreshMS) {
                    if (mHandler)
                        mHandler(mLocation, Event::longPressBegan, mConfig.longPressThreshMS);
                    mTriggeredLongPress = true;
                }
                break;
            }
            default:
                break;
            }
        } else {
            switch (mState) {
            case State::idle: {
                // nothing to do
                break;
            }
            case State::debouncing: {
                if (!mConfig.debounceOnActive) {
                    if (ts - mLastDeactivateTS >= mConfig.debounceLenMS) {
                        mState = State::idle;
                        if (mHandler)
                            mHandler(mLocation, Event::inactive, ts - mLastActivateTS);
                    }
                }
                // we're in debounce but we debounce on activate, now it's inactive again, reset to inactive
                else {
                    mState = State::idle;
                }
                break;
            }
            case State::active: {
                mLastDeactivateTS = ts;
                if (mConfig.debounceLenMS && !mConfig.debounceOnActive) {
                    mState = State::debouncing;
                } else {
                    mState = State::idle;
                    if (mHandler)
                        mHandler(mLocation, Event::inactive, ts - mLastActivateTS);
                }
                break;
            }
            default:
                break;
            }
        }

        // save our state at last run
        // ctx->activeAtLastRun = active;
    }

private:
    enum class State {
        idle,
        debouncing,
        active
    };
    Location const mLocation;
    gpio::in::Config const mConfig;
    EventHandler mHandler;

    State mState = State::idle;
    uint32_t mLastActivateTS = 0;
    uint32_t mLastDeactivateTS = 0;
    bool mTriggeredLongPress = false;
    bool mCurrentPinVal = 0;
};

// ======================== OUTPUT BASE CLASS ========================== //
class Output {
public:

    using SetPinStateHandler = std::function<void(PinState)>;
    Output(out::Config const& conf,
        SetPinStateHandler pinStateHandler)
        : mConfig(conf)
        , mSetPinStateHandler(pinStateHandler)
    {
        // configure for inactive state initially
        mSetPinStateHandler(mConfig.inactiveState);
    }

    // lenMS ignored for active/inactive modes
    void setMode(Mode mode, uint16_t lenMS)
    {
        switch (mode) {
        case Mode::inactive:
            mSetPinStateHandler(mConfig.inactiveState);
            break;
        case Mode::active:
            mSetPinStateHandler(mConfig.activeState);
            break;
        default:
            break;
        }
    }

protected:
    out::Config const mConfig;
    SetPinStateHandler mSetPinStateHandler;
};


namespace server {

class Server
{
public:
    Server()
    {
        mGPIOQueue = xQueueCreate(20, sizeof(Event));
    }

    // register a DeviceInterface for the native ESP32 GPIOs
    void addNativeDevice()
    {
        DeviceInterface interface;
        interface.init = [](uint8_t pos) {
            ESP_ERROR_CHECK(gpio_reset_pin((gpio_num_t)pos));
        };
        interface.setDirection = [this](uint8_t pos, bool makeInput) {
            ESP_ERROR_CHECK(gpio_set_direction((gpio_num_t)pos, makeInput ? GPIO_MODE_INPUT : GPIO_MODE_OUTPUT));
        };
        interface.setPull = [this](uint8_t pos, Pull pull) {
            ESP_ERROR_CHECK(gpio_set_pull_mode((gpio_num_t)pos, pull == Pull::up ? GPIO_PULLUP_ONLY : pull == Pull::down ? GPIO_PULLDOWN_ONLY : GPIO_FLOATING));
        };
        interface.enableInterrupts = [this](uint8_t pos, bool enable) {
            gpio_num_t gpioNum = (gpio_num_t)pos;

            if (enable) {

                // create our interrupt context for it
                unique_ptr<InterruptContext> ctx = unique_ptr<InterruptContext>(new InterruptContext());
                ctx->eventQueue = mGPIOQueue;
                ctx->event.type = Event::Type::nativeGPIOInterrupt;
                ctx->event.nativeGPIOChange.pin = gpioNum;
                mInterruptContexts[gpioNum] = std::move(ctx);

                // add the ISR handler
                ESP_ERROR_CHECK(gpio_set_intr_type(gpioNum, GPIO_INTR_ANYEDGE));
                ESP_ERROR_CHECK(gpio_isr_handler_add(gpioNum, sGPIOISRHandler, mInterruptContexts[gpioNum].get()));
            }
            else {
                ESP_ERROR_CHECK(gpio_isr_handler_remove(gpioNum));
                mInterruptContexts.erase(gpioNum);
            }
        };
        interface.setOutputLevel = [this](uint8_t pos, bool level) {
            ESP_ERROR_CHECK(gpio_set_level((gpio_num_t)pos, level));
        };
        interface.readLevel = [this](uint8_t pos) {
            return gpio_get_level((gpio_num_t)pos);
        };
        // input bitfield is not supported for native GPIOs
        interface.readInputsBitfield = nullptr;

        addDevice(Device::native, GPIO_NUM_NC, std::move(interface));
    }

    void startAsyncTask()
    {
        // create our event queue and task to service it
        xTaskCreatePinnedToCore([](void* arg) {
            ((Server*)arg)->serviceEventQueue();
        }, "GPIOSvr", 3072, this, configMAX_PRIORITIES - 3, NULL, 0);
    }

    void stopAsyncTask()
    {
        mProcessAsyncEvents = false;
    }

    void reset(ESPCompletion completion)
    {
        dispatch_async(mGPIOQueue, [this, completion]() {
            // delete the inputs before their interrupt contexts
            mInputs.clear();
            mOutputs.clear();

            completion(ESP_OK);
        });
    }

    static void IRAM_ATTR sGPIOISRHandler(void* arg)
    {
        InterruptContext* ctx = static_cast<InterruptContext*>(arg);
        xQueueSendFromISR(ctx->eventQueue, &ctx->event, NULL);
    }

    void serviceEventQueue()
    {
        Event evt;
        for (;;) {
            if (pdTRUE == xQueueReceive(mGPIOQueue, &evt, (TickType_t)portMAX_DELAY)) {
                if (!mProcessAsyncEvents) {
                    continue;
                }
                switch (evt.type) {
                case Event::Type::lambdaInvoke: {
                    CallableEvent* cevt = (CallableEvent*)&evt;
                    cevt->invoke(cevt->helper);
                    break;
                }
                case Event::Type::ioxpChangeInterrupt: {
                    gpio_num_t intGPIO = evt.ioxpGPIOChange.intPin;
                    if (mInterruptAssociations.find(intGPIO) != mInterruptAssociations.end()) {
                        int64_t now = esp_timer_get_time();

                        // iterate over all the devices that share this interrupt
                        for (auto const& dev : mInterruptAssociations[intGPIO]) {
                            assert(mDevices.find(dev) != mDevices.end());

                            // read the values for this device
                            auto readVals = mDevices[dev].readInputsBitfield();

                            // now feed that to every input registered on this device
                            for (auto& it : mInputs) {
                                if (it.first.device == dev) {
                                    it.second->processBitfieldUpdate(readVals, now);
                                }
                            }
                        }
                    }
                    break;
                }
                case Event::Type::nativeGPIOInterrupt:
                {
                    gpio_num_t gpioNum = evt.nativeGPIOChange.pin;
                    bool value = mDevices[Device::native].readLevel(gpioNum);
                    if (mInputs.find(Location(Device::native, gpioNum)) != mInputs.end()) {
                        mInputs[Location(Device::native, gpioNum)]->processGPIOValue(value, esp_timer_get_time());
                    }
                    break;
                }
                default:
                    break;
                }
            }
        }
    }

    esp_err_t addDevice(Device id, gpio_num_t interruptPin, DeviceInterface&& funcs)
    {
        if (mDevices.find(id) != mDevices.end()) {
            return ESP_ERR_INVALID_ARG;
        }

        // copy in their callbacks
        mDevices[id] = funcs;

        // if this interrupt pin is already associated with another device, just add this to the list of devices we'll check when the int happens
        if (interruptPin == GPIO_NUM_NC) {
            return ESP_OK;
        } else if (mInterruptAssociations.find(interruptPin) != mInterruptAssociations.end()) {
            mInterruptAssociations[interruptPin].insert(id);
        } else {

            mInterruptAssociations[interruptPin] = unordered_set<Device>();
            mInterruptAssociations[interruptPin].insert(id);

            // not already in use, configure the interrupt on the falling edge
            gpio_config_t io_conf;
            io_conf.intr_type = GPIO_INTR_NEGEDGE;
            io_conf.mode = GPIO_MODE_INPUT;
            io_conf.pin_bit_mask = 1ULL << interruptPin;
            io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
            io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
            ESP_ERROR_CHECK(gpio_config(&io_conf));

            // create our interrupt context for it
            unique_ptr<InterruptContext> ctx = unique_ptr<InterruptContext>(new InterruptContext());
            ctx->eventQueue = mGPIOQueue;
            ctx->event.type = Event::Type::ioxpChangeInterrupt;
            ctx->event.ioxpGPIOChange.intPin = interruptPin;
            mInterruptContexts[interruptPin] = std::move(ctx);

            // add the ISR handler
            ESP_ERROR_CHECK(gpio_isr_handler_add(interruptPin, sGPIOISRHandler, mInterruptContexts[interruptPin].get()));
        }
        return ESP_OK;
    }

    void registerInput(Location const& loc,
        gpio::in::Config const& conf,
        gpio::EventHandler handler,
        ESPCompletion completion)
    {
        assert(0);
        // if (loc.scope == Scope::esp) {
        //     registerESPInput((gpio_num_t)loc.pin, conf, handler, completion);
        // } else if (loc.scope == Scope::ioxp) {
        //     registerIOXPInput(loc.pin, conf, handler, completion);
        // }
    }

    esp_err_t registerInputSync(Location const& loc,
        gpio::in::Config const& conf,
        gpio::EventHandler handler)
    {
        if (mDevices.find(loc.device) == mDevices.end()) {
            if (loc.device == Device::native) {
                addNativeDevice();
            } else {
                return ESP_ERR_INVALID_ARG;
            }
        }
        if (mInputs.find(loc) != mInputs.end()) {
            return ESP_ERR_INVALID_ARG;
        }

        unique_ptr<Input> input = unique_ptr<Input>(new Input(loc, conf, handler));

        // set direction, pull up/down, and enable interrupts for this position
        mDevices[loc.device].setPull(loc.position, conf.pull);
        mDevices[loc.device].setDirection(loc.position, 1);

        // enable interrupts if a change handler is provided
        if (input->hasChangeHandler()) {
            mDevices[loc.device].enableInterrupts(loc.position, true);
        }

        // do an initial read - important to do this after enabling interrupts
        bool value = mDevices[loc.device].readLevel(loc.position);
        input->processGPIOValue(value, esp_timer_get_time());

        // move into storage
        mInputs[loc] = std::move(input);

        return ESP_OK;
    }

    esp_err_t unregisterInputSync(Location const& loc)
    {
        if (mInputs.find(loc) == mInputs.end()) {
            return ESP_ERR_INVALID_ARG;
        }
        assert(mDevices.find(loc.device) != mDevices.end());

        // disable interrupts for this pin and delete our object for it
        mDevices[loc.device].enableInterrupts(loc.position, false);
        mInputs.erase(loc);

        return ESP_OK;
    }

    esp_err_t makeOpenDrainOutputSync(Location const& loc, bool enableOD)
    {
        if (mInputs.find(loc) == mInputs.end()) {
            return ESP_ERR_INVALID_ARG;
        }
        assert(mDevices.find(loc.device) != mDevices.end());

        mDevices[loc.device].setOutputLevel(loc.position, 0);
        mDevices[loc.device].setDirection(loc.position, !enableOD);

        return ESP_OK;
    }
    void unregisterInput(Location const& loc, ESPCompletion completion)
    {
        dispatch_async(mGPIOQueue, [this, loc, completion] {
            completion(unregisterInputSync(loc));
        });
    }

    bool isActiveSync(Location const& loc)
    {
        assert(mInputs.find(loc) != mInputs.end());
        assert(mDevices.find(loc.device) != mDevices.end());

        auto value = mDevices[loc.device].readLevel(loc.position);
        mInputs[loc]->processGPIOValue(value, esp_timer_get_time());

        return mInputs[loc]->isActive();
    }

    esp_err_t registerOutputSync(Location const& loc, out::Config const& conf)
    {
        if (mDevices.find(loc.device) == mDevices.end()) {
            if (loc.device == Device::native) {
                addNativeDevice();
            } else {
                return ESP_ERR_INVALID_ARG;
            }
        }
        if (mOutputs.find(loc) != mOutputs.end()) {
            return ESP_ERR_INVALID_ARG;
        }

        if (mDevices[loc.device].init) {
            mDevices[loc.device].init(loc.position);
        }

        auto output = make_unique<Output>(conf, [this, loc](PinState ps) {
            switch (ps) {
            case PinState::low:
                mDevices[loc.device].setOutputLevel(loc.position, 0);
                mDevices[loc.device].setDirection(loc.position, 0);
                break;
            case PinState::high:
                mDevices[loc.device].setOutputLevel(loc.position, 1);
                mDevices[loc.device].setDirection(loc.position, 0);
                break;
            case PinState::hiZ:
                mDevices[loc.device].setDirection(loc.position, 1);
                break;
            default:
                break;
            }
        });
        mOutputs[loc] = move(output);

        return ESP_OK;
    }

    esp_err_t setOutputModeSync(Location const& loc, gpio::Mode mode, uint16_t lenMS)
    {
        if (mOutputs.find(loc) == mOutputs.end()) {
            return ESP_ERR_INVALID_ARG;
        }
        mOutputs[loc]->setMode(mode, lenMS);

        return ESP_OK;
    }

    void registerOutput(Location const& loc, out::Config const& conf, ESPCompletion completion)
    {
        dispatch_async(mGPIOQueue, [this, loc, conf, completion]() {
            // can't register twice on the same GPIO
            // if(!(mOutputs.find(loc) == mOutputs.end())) {
            //     completion(ESP_ERR_INVALID_ARG);
            //     return;
            // }

            // if (loc.scope == Scope::ioxp) {
            //     auto output = unique_ptr<Output>(new Output(loc, conf, [this, loc](PinState ps) {
            //         setIOXPOutputPinState(loc.pin, ps);
            //     }));
            //     mOutputs[loc] = move(output);
            // } else if (loc.scope == Scope::esp) {
            //     auto output = unique_ptr<Output>(new Output(loc, conf, [this, loc](PinState ps) {
            //         switch (ps) {
            //             case PinState::low:
            //                 break;
            //             case PinState::high:
            //                 break;
            //             case PinState::hiZ:
            //                 break;
            //             default:
            //                 assert(0);
            //         };
            //     }));
            //     mOutputs[loc] = move(output);
            // }
            completion(ESP_OK);
        });
    }

    void setOutputMode(Location const& loc, gpio::Mode mode, uint16_t lenMS, ESPCompletion completion)
    {
        dispatch_async(mGPIOQueue, [this, loc, mode, lenMS, completion]() {
            esp_err_t err = setOutputModeSync(loc, mode, lenMS);
            if (completion) completion(err);
        });
    }

    void makeOpenDrainOutput(Location const& loc, bool enableOD, ESPCompletion completion)
    {
        dispatch_async(mGPIOQueue, [this, loc, enableOD, completion]() {
            esp_err_t err = makeOpenDrainOutputSync(loc, enableOD);
            if (completion) completion(err);
        });
    }

private:
    struct Event {
        enum class Type : uint16_t {
            lambdaInvoke,
            ioxpChangeInterrupt,
            nativeGPIOInterrupt
        };
        Type type;

        // actual type for lambdas is a CallableEvent defined in Dispatch.h, but we need to ensure our Event struct here at least has enough
        // room to fit that event type
        struct LambdaInvoke {
            void (*invoke)(void* ref);
            void* helper;
        };

        struct IOXPGPIOChange {
            gpio_num_t intPin;
        };

        struct NativeGPIOChange {
            gpio_num_t pin;
        };

        union {
            LambdaInvoke lambdaInvoke;
            IOXPGPIOChange ioxpGPIOChange;
            NativeGPIOChange nativeGPIOChange;
        };
    };

    struct InterruptContext {
        QueueHandle_t eventQueue;
        Event event;
    };

    void setIOXPOutputPinState(uint8_t pin, PinState ps);

    QueueHandle_t mGPIOQueue;
    std::map<Device, DeviceInterface> mDevices;
    std::map<gpio_num_t, std::unique_ptr<InterruptContext>> mInterruptContexts;
    std::map<gpio_num_t, std::unordered_set<Device>> mInterruptAssociations;
    std::map<Location, std::unique_ptr<Input>> mInputs;
    std::map<Location, std::unique_ptr<Output>> mOutputs;
    bool mProcessAsyncEvents = true;
};

std::unique_ptr<Server> sGPIOServer = nullptr;

void init()
{
    if (!sGPIOServer)
        sGPIOServer = make_unique<Server>();
}
esp_err_t addDevice(Device id, gpio_num_t interruptPin, DeviceInterface&& funcs)
{
    assert(sGPIOServer);
    return sGPIOServer->addDevice(id, interruptPin, std::move(funcs));
}
esp_err_t registerInputSync(Location const& loc, gpio::in::Config const& conf, gpio::EventHandler handler)
{
    assert(sGPIOServer);
    return sGPIOServer->registerInputSync(loc, conf, handler);
}
esp_err_t unregisterInputSync(Location const& loc)
{
    assert(sGPIOServer);
    return sGPIOServer->unregisterInputSync(loc);
}
esp_err_t makeOpenDrainOutputSync(Location const& loc, bool enableOD)
{
    assert(sGPIOServer);
    return sGPIOServer->makeOpenDrainOutputSync(loc, enableOD);
}
bool isActiveSync(Location const& loc)
{
    assert(sGPIOServer);
    return sGPIOServer->isActiveSync(loc);
}
esp_err_t registerOutputSync(Location const& loc, out::Config const& conf)
{
    assert(sGPIOServer);
    return sGPIOServer->registerOutputSync(loc, conf);
}
esp_err_t setOutputModeSync(Location const& loc, gpio::Mode mode, uint16_t lenMS)
{
    assert(sGPIOServer);
    return sGPIOServer->setOutputModeSync(loc, mode, lenMS);
}
void startAsyncTask()
{
    assert(sGPIOServer);
    return sGPIOServer->startAsyncTask();
}
void stopAsyncTask()
{
    assert(sGPIOServer);
    return sGPIOServer->stopAsyncTask();
}

void registerInput(Location const& loc,
    gpio::in::Config const& conf,
    gpio::EventHandler handler,
    ESPCompletion completion)
{
    // TODO
    assert(0);
    assert(sGPIOServer);
}

void registerOutput(Location const& loc,
    out::Config const& conf,
    ESPCompletion completion)
{
    // TODO
    assert(0);
    assert(sGPIOServer);
}

void setOutputMode(Location const& loc,
    gpio::Mode mode,
    uint16_t lenMS,
    ESPCompletion completion)
{
    assert(sGPIOServer);
    sGPIOServer->setOutputMode(loc, mode, lenMS, completion);
}

void unregisterInput(Location const& loc, ESPCompletion completion)
{
    // TODO
    assert(0);
    assert(sGPIOServer);
}

void makeOpenDrainOutput(Location const& loc, bool enableOD, ESPCompletion completion)
{
    assert(sGPIOServer);
    sGPIOServer->makeOpenDrainOutput(loc, enableOD, completion);
}

// void readInput(Location const& loc, ReadCompletion completion)
// {
//     assert(sGPIOServer);
// }

// delete all inputs and outputs, return to initial state
void reset(ESPCompletion completion)
{
    assert(0);
    assert(sGPIOServer);
}

}   // namespace server

}   // namespace gpio
}   // namespace es