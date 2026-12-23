//
//  Created by Jay Coggin on 11/21/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "integration_app_base.h"
#include "magic_enum/magic_enum.hpp"
#include "NVSOnboard.h"
#include "hardware/irq.h"
#include "electrosleuth/platform/static_rtos.h"
#include "mercedes_be780/be780_defs.h"
#include "mercedes_be780/be780_lcd.h"
#include "mercedes_be780/be780_i2c.h"
#include "main.h"

#include <memory>

namespace be780 {

class App : public Integration_App
{
public:

    static constexpr uint8_t RS1_I2C_ADDR = 0x06;

    enum class Power_Mode {

        // normal power up mode
        normal,

        // For when 12V_IGN is active but radio is turned off by user
        // ESP32 is powered down, RP2040 is monitoring for user turn-on
        light_sleep,

        // 12V_IGN is turned off. ESP32 powered down, RP2040 in dormant mode
        // awaiting ignition-on signal
        dormant
    };

    App(App_Context* ctx)
        : Integration_App(ctx)
    {
        _instance = this;
    }

    virtual bool start() override {
        _lcd_mutex.init();
        _queue.init();
        _task.init();
        return true;
    }

private:

    struct Event {
        enum class Type {
            ignition_on_signal_turned_off,
            regmap_isr_evt,
            i2c_sniff_rx,
            power_on_detect_timer_fired
        };
        Type type;

        union {
            RegMap_Event event;
            struct {
                uint8_t size;
                uint8_t payload[16];
            } i2c_sniff;
        };
    };

    void perform_power_down_reboot() {

        // inform the ESP32 to power down
        barbi::Error err = _ctx->bt.power_down();
        if (err != barbi::Error::none) {
            eloge("ESP32 Power down error: {}", magic_enum::enum_name(err));
        } else {
            elogi("ESP32 powered down successfully");
        }

        // commit any pending NVS changes before powering down
        if (_ctx->nvs->isDirty()) {
            _ctx->nvs->commit();
        }

        // pause to allow the ESP32 to power down
        vTaskDelay(pdMS_TO_TICKS(500));

        elogi("Rebooting system after power down...");

        // allow final log to print
        vTaskDelay(pdMS_TO_TICKS(50));

        // trigger a reboot at user power off as a way to reset the system to a known state
        // when we reboot, we'll see the radio is powered off by the user and enter light sleep
        reboot();
    }

    void handle_button_pressed(Flat_Key key) {
        elogd("Button pressed: {}", magic_enum::enum_name(key));
        switch (key) {
            case Flat_Key::off:
                perform_power_down_reboot();
                break;
            case Flat_Key::star:

                elogi("Play/pause button pressed");
                if (_is_playing) {
                    barbi::Error err = _ctx->bt.pause();
                    if (err != barbi::Error::none) {
                    	eloge("Pause error: {}", magic_enum::enum_name(err));
                    }
                } else {
                    barbi::Error err = _ctx->bt.play();
                    if (err != barbi::Error::none) {
                        eloge("Play error: {}", magic_enum::enum_name(err));
                    }
                }
                // _is_playing = !_is_playing;
                // update_lcd_bt();
                break;
            case Flat_Key::seek_up: {
                elogi("Seek up pressed");
                barbi::Error err = _ctx->bt.next_track();
                if (err != barbi::Error::none) {
                    eloge("Next track error: {}", magic_enum::enum_name(err));
                }
                break;
            }
            case Flat_Key::seek_down: {
                elogi("Seek down pressed");
                barbi::Error err = _ctx->bt.previous_track();
                if (err != barbi::Error::none) {
                	eloge("Previous track error: {}", magic_enum::enum_name(err));
                }
                break;
            }
        }
    }

    void lcd_write(char const* main_str, LCD_Char_Type preset_char_type, uint8_t preset_char) {
        uint8_t frame[BE780_LCD_FRAME_SIZE];
        memset(frame, 0, sizeof(frame));

        for (uint8_t i = 0; i < 4; i++) {
            if (main_str[i] == '\0') break;
            lcd_set_ascii(frame, i, main_str[i]);
        }
        switch (preset_char_type) {
            case LCD_Char_Type::ascii:
                lcd_set_ascii(frame, 4, preset_char);
                break;
            case LCD_Char_Type::glyph:
                lcd_set_glyph(frame, 4, static_cast<LCD_Glyph_Type>(preset_char));
                break;
            default:
                break;
        }

        _reg_map.set_lcd(true, frame);
    }

    void update_lcd_bt() {
        SMutex_Lock lock(_lcd_mutex);
        if (!lock.acquired()) {
            eloge("Failed to lock LCD state");
            return;
        }
        lcd_write(_lcd_live_text, LCD_Char_Type::glyph,
            _is_playing ? static_cast<uint8_t>(LCD_Glyph_Type::play) : static_cast<uint8_t>(LCD_Glyph_Type::pause));
    }

    void render_lcd_scroll_text() {
        if (_lcd_scroll_text.empty()) {
            return;
        }

        for (size_t i = 0; i < 4; ++i) {
            _lcd_live_text[i] = _lcd_scroll_text[(_lcd_scroll_offset + i) % _lcd_scroll_text.size()];
        }
        _lcd_live_text[4] = '\0';
    }

    void update_lcd_media_text(std::string const& title, std::string const& artist) {
        std::string scroll_text;
        if (!title.empty() && !artist.empty()) {
            scroll_text = title + " - " + artist;
        } else {
            scroll_text = title.empty() ? artist : title;
        }

        if (scroll_text.empty()) {
            _lcd_scroll_text.clear();
            _lcd_scroll_offset = 0;
            _lcd_scroll_poll_count = 0;
            strcpy(_lcd_live_text, "  BT");
            return;
        }

        scroll_text.append(LCD_SCROLL_RESTART_SPACES, ' ');
        if (scroll_text != _lcd_scroll_text) {
            _lcd_scroll_text = std::move(scroll_text);
            _lcd_scroll_offset = 0;
            _lcd_scroll_poll_count = 0;
            render_lcd_scroll_text();
        }
    }

    void handle_lcd_buffer_updated() {
        {
            SMutex_Lock lock(_lcd_mutex);
            if (!lock.acquired()) {
                eloge("Failed to lock LCD scroll state");
                return;
            }

            if (_lcd_scroll_text.empty()) {
                return;
            }

            ++_lcd_scroll_poll_count;
            if (_lcd_scroll_poll_count >= LCD_SCROLL_POLL_INTERVAL) {
                _lcd_scroll_poll_count = 0;
                _lcd_scroll_offset = (_lcd_scroll_offset + 1) % _lcd_scroll_text.size();
                render_lcd_scroll_text();
            }
        }

        // Keep the LCD update pending so the next OE poll continues the cadence.
        update_lcd_bt();
    }

    void handle_regmap_event(RegMap_Event evt) {
        switch (evt.type) {
            case RegMap_Event::Type::mod_oe_fw_version_indicated:
                elogd("Radio powered ON. Mod OE FW Version v{}.{}", evt.mod_fw_version.major, evt.mod_fw_version.minor);
                _power_on_det_delay_timer.stop();
                vTaskDelay(pdMS_TO_TICKS(500));
                esp32_enable(true);
                break;
            case RegMap_Event::Type::bt_source_selected:
                _reg_map.set_audio_source(Audio_Source::bt);
                update_lcd_bt();
                elogd("BT source SELECTED");
                _ctx->nvs->set_u8(NVS_KEY_BE780_LAST_SOURCE, static_cast<uint8_t>(Audio_Source::bt));
                break;
            case RegMap_Event::Type::bt_source_deselected:
                elogd("BT source DESELECTED");
                _ctx->nvs->set_u8(NVS_KEY_BE780_LAST_SOURCE, static_cast<uint8_t>(Audio_Source::radio));
                break;
            case RegMap_Event::Type::button_pressed:
                handle_button_pressed(evt.button_event.key);
                break;
            case RegMap_Event::Type::i2c_trace_rx:
                elogd("I2C RX: {:02X}", evt.i2c_trace.value);
                break;
            case RegMap_Event::Type::i2c_trace_tx:
                elogd("I2C TX: {:02X}", evt.i2c_trace.value);
                break;
            case RegMap_Event::Type::i2c_trace_end:
                elogd("I2C FINISH");
                break;
            case RegMap_Event::Type::lcd_buffer_updated:
                handle_lcd_buffer_updated();
                break;
            case RegMap_Event::Type::status_request_received:

                if (_power_on_det_delay_timer.is_active()) {
                    _power_on_det_delay_timer.stop();
                    elogd("Status request received, radio appears to be powered ON");
                    esp32_enable(true);
                }
                break;
        }
    }

    void print_tda7300_sniff(uint8_t const* data, uint8_t size) {
        // elogd_buf(data, size, "Sniff TDA7300");
        printf("TDA7300: ");
        for (uint8_t i = 0; i < size; ++i) {
            uint8_t val = data[i];

            // audio switch - top 3 bits set to 0b010
            if ((val & 0xE0) == 0x40) {
                printf("Source=");
                uint8_t src = val & 0x07;
                switch (src) {
                    case 0: printf("Stereo 1,"); break;
                    case 1: printf("Stereo 2,"); break;
                    case 2: printf("Stereo 3,"); break;
                    case 3: printf("Stereo 4,"); break;
                    case 4: printf("Mono,"); break;
                    default: printf("Not allowed,"); break;
                }
            }

            // volume control - top 2 bits set to 0
            if ((val & 0xC0) == 0) {
                uint8_t vol_bits_coarse = (val & 0x38) >> 3;
                uint8_t vol_bits_fine = val & 0x07;
                if (vol_bits_fine <= 4) {
                    int16_t vol_coarse_db = 10 - (vol_bits_coarse * 10);
                    int16_t vol_fine_db = -1 * (vol_bits_fine * 2);
                    int16_t vol_db = vol_coarse_db + vol_fine_db;
                    printf("Vol=%ddB, ", vol_db);
                } else {
                    printf("Vol=Not allowed, ");
                }
            }

            static constexpr int16_t tone_tenths_db_by_code[] = {
                -150, -150, -125, -100, -75, -50, -25, 0,
                150, 150, 125, 100, 75, 50, 25, 0,
            };

            // bass control - top 4 bits set to 0b0110
            if ((val & 0xF0) == 0x60) {
                uint8_t bass_code = val & 0x0F;
                int16_t bass_tenths_db = tone_tenths_db_by_code[bass_code];
                int16_t bass_magnitude_tenths_db =
                    bass_tenths_db < 0 ? -bass_tenths_db : bass_tenths_db;
                printf("Bass=%s%d.%ddB, ",
                    bass_tenths_db < 0 ? "-" : "",
                    bass_magnitude_tenths_db / 10,
                    bass_magnitude_tenths_db % 10);
            }

            // treble control - top 4 bits set to 0b0111
            if ((val & 0xF0) == 0x70) {
                uint8_t treble_code = val & 0x0F;
                int16_t treble_tenths_db = tone_tenths_db_by_code[treble_code];
                int16_t treble_magnitude_tenths_db =
                    treble_tenths_db < 0 ? -treble_tenths_db : treble_tenths_db;
                printf("Treble=%s%d.%ddB, ",
                    treble_tenths_db < 0 ? "-" : "",
                    treble_magnitude_tenths_db / 10,
                    treble_magnitude_tenths_db % 10);
            }

            // speaker attenuators - top bit set to 1, next 2 bits select the speaker
            if ((val & 0xE0) >= 0x80) {
                static constexpr char const* speaker_by_code[] = {"LF", "RF", "LR", "RR"};
                char const* speaker = speaker_by_code[((val & 0xE0) >> 5) - 4];

                uint8_t speaker_bits_coarse = (val & 0x18) >> 3;
                uint8_t speaker_bits_fine = val & 0x07;
                if (speaker_bits_fine <= 4) {
                    int16_t speaker_attenuation_db =
                        -1 * (speaker_bits_coarse * 10 + speaker_bits_fine * 2);
                    printf("%s=%ddB, ", speaker, speaker_attenuation_db);
                } else {
                    printf("Speaker%s=Not allowed, ", speaker);
                }
            }
        }
        printf("\n");
    }

    void power_on_det_delay_timer_fired() {
        elogd("Power on detect delay timer fired, radio appears to be powered off");
        esp32_enable(false);
    }

    void task_run()
    {
        elog::set_task_color(INTEGRATION_TASK_LOG_COLOR);

        // setup our OETAP_D7 GPIO to trigger on a change to know when we should enter/exit low-power mode
        // based on when the 12V_SW actually turns on (which will turn on the 5V rail connected to AMDET
        // that powers the OE MCU). Rising edge handling is done by a specific dormant-power-mode handler
        epp::GPIO_Input turn_on_det_input = {
            .pin = PLATPIN_AMDET,
            .pull = epp::GPIO_Pull::none,
            .edge = epp::GPIO_Trigger::falling,
            .context = this,
            .isr_callback = [](void* context, uint8_t pin, epp::GPIO_Trigger edge) {
                auto* self = static_cast<App*>(context);
                Event evt;
                evt.type = Event::Type::ignition_on_signal_turned_off;
                xQueueSendFromISR(self->_queue(), &evt, nullptr);
            }
        };
        _ctx->gpio.register_input(turn_on_det_input);

        epp::GPIO_Input turn_on_det_conf = {
            .pin = PLATPIN_AMDET,
            .pull = epp::GPIO_Pull::none,
            .edge = epp::GPIO_Trigger::falling,
            .context = this,
            .isr_callback = [](void* context, uint8_t pin, epp::GPIO_Trigger edge) {
                auto* self = static_cast<App*>(context);
                Event evt;
                evt.type = Event::Type::ignition_on_signal_turned_off;
                xQueueSendFromISR(self->_queue(), &evt, nullptr);
            }
        };
        _ctx->gpio.register_input(turn_on_det_conf);

        _prev_ign_on_signal = _ctx->gpio.read(PLATPIN_AMDET);

        if (_ctx->nvs->contains(NVS_KEY_BE780_LAST_SOURCE)) {
            uint8_t val = 0;
            _ctx->nvs->get_u8(NVS_KEY_BE780_LAST_SOURCE, &val);
            _source = static_cast<Audio_Source>(val);
        }
        elogi("BE780 startup audio source: {}", magic_enum::enum_name(_source));

#if SNIFF_AUSIOSP
        I2CSlaveSniffer::Config i2c_conf = {
            .i2cInst = i2c1,
            .sclPin = PLATPIN_OETAP_D0,
            .sdaPin = PLATPIN_OETAP_D1,
            .i2cAddr = 0x44,
            .onMessageRxIRQ = [this](uint8_t const* data, uint8_t size) {
                Event evt;
                evt.type = Event::Type::i2c_sniff_rx;
                evt.i2c_sniff.size = size;
                memcpy(evt.i2c_sniff.payload, data, size);
                xQueueSendFromISR(_queue(), &evt, nullptr);
            }
        };
        _audiosp_sniffer = make_unique<I2CSlaveSniffer>(i2c_conf);
#else
        // if the 5V ignition signal is not on, enter dormant mode immediately
        _prev_ign_on_signal = _ctx->gpio.read(PLATPIN_AMDET);

        elogi("Initial ignition signal state: {}", _prev_ign_on_signal);
        if (!_prev_ign_on_signal) {
            esp32_enable(false);
            epp::enter_dormant_until_gpio_level(PLATPIN_AMDET, true);
            _prev_ign_on_signal = _ctx->gpio.read(PLATPIN_AMDET);
            elogi("Woke from dormant power mode");
        }

        _power_on_det_delay_timer.init("pwr_on_det");
        _power_on_det_delay_timer.start();

        // initialize our I2C slave register map class with who the current source should be
        _reg_map.set_audio_source(_source);
        {
            SMutex_Lock lock(_lcd_mutex);
            if (lock.acquired()) {
                strcpy(_lcd_live_text, "  BT");
            } else {
                eloge("Failed to initialize LCD state");
            }
        }
        update_lcd_bt();
        _reg_map.start();
#endif

        elogd("BE780 task entering event loop");
        Event evt;
        for (;;) {
            if (pdTRUE == xQueueReceive(_queue(), &evt, portMAX_DELAY)) {
                switch (evt.type) {
                    case Event::Type::ignition_on_signal_turned_off: {
                        bool new_val = _ctx->gpio.read(PLATPIN_AMDET);
                        if (!new_val && _prev_ign_on_signal) {
                            _prev_ign_on_signal = new_val;
                            elogi("Ignition turned OFF");
                            perform_power_down_reboot();
                        }
                        break;
                    }
                    case Event::Type::regmap_isr_evt:
                        handle_regmap_event(evt.event);
                        break;
                    case Event::Type::i2c_sniff_rx:
                        print_tda7300_sniff(evt.i2c_sniff.payload, evt.i2c_sniff.size);
                        break;
                    case Event::Type::power_on_detect_timer_fired:
                        power_on_det_delay_timer_fired();
                        break;
                }
            }
        }
    }

    virtual void a2dp_state_changed(Integration_App::A2DP_State const& state) override {
        elogi("A2DP state changed: connected={}, transport={}", state.connected, magic_enum::enum_name(state.transport_state));
        elogi("     artist='{}', album='{}', title='{}'", state.artist, state.album, state.title);
        {
            SMutex_Lock lock(_lcd_mutex);
            if (!lock.acquired()) {
                eloge("Failed to lock LCD metadata state");
                return;
            }
            _is_playing = state.transport_state == barbi::media::Transport_State::playing;
            update_lcd_media_text(state.title, state.artist);
        }
        update_lcd_bt();
    }

private:

    static inline App* _instance = nullptr;

    static void _task_run(void *arg) {
        _instance->task_run();
    }

    static constexpr char TASK_NAME[] = "BE780";

    SQueue<
        20,
        sizeof(Event)
    > _queue;

    STask<
        TASK_NAME,
        1024,
        configMAX_PRIORITIES - 3,
        _task_run
    > _task;

    bool _prev_ign_on_signal = false;

    void i2c_rx_callback(RegMap_Event evt) {
        Event e;
        e.type = Event::Type::regmap_isr_evt;
        e.event = evt;
        xQueueSendFromISR(_queue(), &e, nullptr);
    }

    static void _i2c_rx_callback(RegMap_Event evt) {
        if (_instance) {
            _instance->i2c_rx_callback(evt);
        }
    }

    I2C_Register_Map<
        1,
        PLATPIN_OETAP_D0,
        PLATPIN_OETAP_D1,
        RS1_I2C_ADDR,
        _i2c_rx_callback
    > _reg_map;

    static void power_on_det_delay_timer_fired(void* arg) {
        Event e;
        e.type = Event::Type::power_on_detect_timer_fired;
        xQueueSend(_instance->_queue(), &e, portMAX_DELAY);
    }

    STimer <
        400, // delay in milliseconds, twice the OE MCU's polling interval
        false, // repeat
        power_on_det_delay_timer_fired
    > _power_on_det_delay_timer;

    std::unique_ptr<I2CSlaveSniffer> _audiosp_sniffer;

    Audio_Source _source = Audio_Source::bt;

    bool _is_playing = false;

    char _lcd_live_text[5];
    std::string _lcd_scroll_text;
    size_t _lcd_scroll_offset = 0;
    uint8_t _lcd_scroll_poll_count = 0;
    SMutex _lcd_mutex;
};

}