//
//  Created by Jay Coggin on 2/9/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#include "main.h"
#include "app_statics.h"
#include "integration_app_base.h"

#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/i2c_slave.h"
#include "pico/util/queue.h"
#include "pico/unique_id.h"
#include "hardware/watchdog.h"
#include "hardware/adc.h"

#include "app_statics.h"
#include "elog/elog.h"
#include "pico_platform.h"
#include "integrations.h"

#include "FreeRTOSConfig.h"
#include "FreeRTOS.h"

#include <stdio.h>
#include <vector>
#include <memory>

using namespace std;

App_Context _ctx;
std::unique_ptr<Integration_App> _integration_app;

// forward async BARBI received messages to the main task queue
void barbi_async_rx_callback(es::Framer_Error error, uint8_t const* data, uint16_t len) {
    if (error != es::Framer_Error::none) {
        eloge("Framer async RX error: {}", magic_enum::enum_name(error));
        return;
    }

    // we are currently running in the UART task, send this to the main task queue
    Main_Task_Event event = {
        .type = Main_Task_Event::Type::barbi_async_rx
    };
    event.barbi_async_rx.size = len;

    if (len > BT_UART_MAX_ASYNC_RX_MSG_SIZE) {
        eloge("Async RX message too large: {}", len);
        return;
    }
    memcpy(event.barbi_async_rx.payload, data, len);

    xQueueSend(_ctx.main_queue(), &event, portMAX_DELAY);
}

void print_welcome()
{
    pico_unique_board_id_t boardId;
    pico_get_unique_board_id(&boardId);
    uint64_t uniqueID = *(uint64_t*)boardId.id;

    elogi("=======================================================");
    elogi("|               Electrosleuth RS-1 App                |");
    elogi("=======================================================");
    elogi("         Board Id:    0x{:X}", uniqueID);
    elogi("       FW Version:    {}.{}.{}",
        PROJECT_VERSION_MAJOR,
        PROJECT_VERSION_MINOR,
        PROJECT_VERSION_PATCH
    );
    elogi("=======================================================");
}

void configure_internal_temp_sensor()
{
    // Initialize ADC
    epp::adc_initialize();

    // Enable temperature sensor
    adc_set_temp_sensor_enabled(true);
}

void temp_sensor_timer_cb(void* arg) {
    Main_Task_Event event = {
        .type = Main_Task_Event::Type::temp_sensor_timer_fired
    };
    xQueueSend(_ctx.main_queue(), &event, portMAX_DELAY);
}

void handle_barbi_media_event(barbi::Media_Method method, uint8_t const* payload, uint8_t size) {
    switch (method) {
        case barbi::Media_Method::a2dp_state_change: {
            if (size < sizeof(barbi::media::A2DP_State_Change_Notification_Args) - 1) {
                eloge("Invalid A2DP state change notification size: expected {}, got {}", sizeof(barbi::media::A2DP_State_Change_Notification_Args) - 1, size);
                break;
            }
            auto const* args = reinterpret_cast<barbi::media::A2DP_State_Change_Notification_Args const*>(payload);

            constexpr size_t strings_offset =
                sizeof(barbi::media::A2DP_State_Change_Notification_Args) - sizeof(args->strings);
            uint32_t strings_len =
                args->artist_str_len + args->album_str_len + args->track_str_len;
            if (strings_len > size - strings_offset) {
                eloge("Invalid A2DP metadata length: expected {} string bytes, got {}",
                    strings_len, size - strings_offset);
                break;
            }

            // package to be easier to work with, then pass to radio app
            Integration_App::A2DP_State state;
            state.connected = args->connected;
            state.transport_state = args->transport;
            memcpy(&state.connected_dev_addr, &args->connected_dev_addr, sizeof(state.connected_dev_addr));
            state.artist.assign(args->strings, args->artist_str_len);
            state.album.assign(args->strings + args->artist_str_len, args->album_str_len);
            state.title.assign(
                args->strings + args->artist_str_len + args->album_str_len,
                args->track_str_len
            );
            if (_integration_app)
                _integration_app->a2dp_state_changed(state);
        }
    }
}

const char* get_bt_name_from_host_id(rhid::Id const& host_id) {

    if (host_id.vid == rhid::Vendor::special) {
        rhid::Special_Model model = static_cast<rhid::Special_Model>(host_id.mid);
        switch (model) {
            case rhid::Special_Model::none:
                return "Electrosleuth RS-1";
        }
    }
    return host_id.name();
}

barbi::Error checkin(barbi::system::Checkin_Rsp_Args& rsp) {
    barbi::Error err = _ctx.bt.checkin(
        PROJECT_VERSION_MAJOR,
        PROJECT_VERSION_MINOR,
        PROJECT_VERSION_PATCH,
        _ctx.host_id.as_uint32(),
        _ctx.host_id.name(),
        get_bt_name_from_host_id(_ctx.host_id),
        rsp
    );
    if (err != barbi::Error::none)
        return err;

    _ctx.barb_version_major = rsp.barb_version_major;
    _ctx.barb_version_minor = rsp.barb_version_minor;
    _ctx.barb_version_patch = rsp.barb_version_patch;
    return err;
}

void perform_graceful_reboot() {

    // Tell the ESP32 to gracefully power down, stopping audio and disconnecting BT clients
    barbi::Error err = _ctx.bt.power_down();
    if (err != barbi::Error::none) {
        eloge("ESP32 Power down error: {}", magic_enum::enum_name(err));
    }

    // actually turn off the ESP32 by driving its enable pin low
    epp::GPIO_Output esp_en_output = {
        .pin = GPIO_ESP_EN,
        .initial_state = false
    };
    _ctx.gpio.register_output(esp_en_output);

    elogi("Rebooting...");

    // pause briefly to take effect
    vTaskDelay(pdMS_TO_TICKS(200));

    // Reboot ourselves
    Integration_App::reboot();
}

void handle_barbi_system_event(barbi::System_Method method, uint8_t const* payload, uint8_t size) {
    switch (method) {
        case barbi::System_Method::barb_booted: {
            elogi("BARB boot complete");
            if (_integration_app)
                _integration_app->bluetooth_boot_complete();

            barbi::system::Checkin_Rsp_Args rsp;
            barbi::Error err = checkin(rsp);
            if (err != barbi::Error::none) {
                eloge("Checkin failed: {}", magic_enum::enum_name(err));
            } else {
                elogi("Checkin successful, BARB version: {}.{}.{}", rsp.barb_version_major, rsp.barb_version_minor, rsp.barb_version_patch);

                _ctx.bt.report_supported_integrations(INTEGRATION_REGISTRATIONS);
            }
            break;
        }
        case barbi::System_Method::factory_reset: {
            elogi("Factory reset requested, erasing all NVS keys");
            _ctx.nvs->erase_all();
            _ctx.nvs->commit();
            break;
        }
        case barbi::System_Method::reboot: {
            elogi("Reboot requested, performing graceful reboot...");
            perform_graceful_reboot();
            break;
        }
    }
}

void handle_barbi_integration_event(barbi::Integration_Method method, uint8_t const* payload, uint8_t size) {
    switch (method) {
        case barbi::Integration_Method::set_host: {
            if (size < sizeof(barbi::integration::Set_Host_Req_Args)) {
                break;
            }
            auto const* args = reinterpret_cast<barbi::integration::Set_Host_Req_Args const*>(payload);

            rhid::Id requested_host(args->host_id);
            if (find_integration_registration(requested_host) == nullptr) {
                elogw("Rejecting unsupported host ID: 0x{:X}", args->host_id);
                break;
            }

            // update host ID in context and NVS
            _ctx.host_id = requested_host;
            _ctx.nvs->set_u32(NVS_KEY_HOST_ID, _ctx.host_id.as_uint32());
            _ctx.nvs->commit();

            elogi("Accepted new host ID: 0x{:X} ({}). Informing BARB and powering down...", _ctx.host_id.as_uint32(), _ctx.host_id.name());

            // check in with BARB with the new host ID and name so it can use the correct values on next boot
            barbi::system::Checkin_Rsp_Args rsp;
            barbi::Error err = checkin(rsp);
            if (err != barbi::Error::none) {
                eloge("Host-change BARB checkin failed: {}", magic_enum::enum_name(err));
            }

            // pause briefly while UI shows that we will be rebooting soon
            vTaskDelay(pdMS_TO_TICKS(1000));

            perform_graceful_reboot();
            break;
        }
    }
}

void handle_barbi_async_message(uint8_t const* data, uint16_t len) {

    barbi::Opcode opcode = static_cast<barbi::Opcode>(data[0]);
    uint8_t const* payload = data + 1;
    uint16_t size = len - 1;

    switch (opcode.domain) {
        case barbi::Domain::system:
            handle_barbi_system_event(static_cast<barbi::System_Method>(opcode.method), payload, size);
            break;
        case barbi::Domain::integration:
            handle_barbi_integration_event(static_cast<barbi::Integration_Method>(opcode.method), payload, size);
            break;
        case barbi::Domain::media:
            handle_barbi_media_event(static_cast<barbi::Media_Method>(opcode.method), payload, size);
            break;
    }
}

int16_t read_internal_temperature_cc() {

    // Select the temperature sensor ADC channel
    adc_select_input(4);

    // Read raw ADC value
    int32_t const raw = adc_read();

    constexpr int32_t ADC_VREF_MV = 3300;
    constexpr int32_t ADC_ZERO_C_MV = 706;
    constexpr int32_t ADC_VALUE_Q12 = 1 << 12;
    constexpr int32_t TEMP_AT_ZERO_C_CENTIDEG = 2700;

    // 100000 / (4096 * 1721) reduces to 3125 / 220288.
    constexpr int32_t TEMP_SCALE_NUMERATOR = 3125;
    constexpr int32_t TEMP_SCALE_DENOMINATOR = 220288;

    int32_t voltage_delta_q12 =
        ADC_ZERO_C_MV * ADC_VALUE_Q12 - raw * ADC_VREF_MV;

    // Split the multiplication to keep all intermediates within 32 bits.
    int32_t temperature_delta_cc =
        (voltage_delta_q12 / TEMP_SCALE_DENOMINATOR) * TEMP_SCALE_NUMERATOR;
    int32_t remainder =
        (voltage_delta_q12 % TEMP_SCALE_DENOMINATOR) * TEMP_SCALE_NUMERATOR;
    temperature_delta_cc += remainder >= 0
        ? (remainder + TEMP_SCALE_DENOMINATOR / 2) / TEMP_SCALE_DENOMINATOR
        : (remainder - TEMP_SCALE_DENOMINATOR / 2) / TEMP_SCALE_DENOMINATOR;

    int16_t temperature_cc = static_cast<int16_t>(TEMP_AT_ZERO_C_CENTIDEG + temperature_delta_cc);
    return temperature_cc;
}

void handle_temp_sensor_timer_fired() {
    int16_t internal_temp_cc = read_internal_temperature_cc();
    int16_t ntc_temp_cc = 6900; // TODO read actual NTC temperature in next HW rev
    _ctx.bt.report_telemetry(internal_temp_cc, ntc_temp_cc);
}

void handle_main_task_event(Main_Task_Event const& event) {
    switch (event.type) {
        case Main_Task_Event::Type::barbi_async_rx:
            handle_barbi_async_message(event.barbi_async_rx.payload, event.barbi_async_rx.size);
            break;
        case Main_Task_Event::Type::temp_sensor_timer_fired:
            handle_temp_sensor_timer_fired();
            break;
    }
}

void main_task_run(void *arg) {
    elog::set_task_color(MAIN_TASK_LOG_COLOR);

    epp::Debug_UART_Config conf = {
        .tx_pin = PLATPIN_UART_DEBUG_TX,
        .baud_rate = DBG_UART_BAUD_RATE
    };
    epp::debug_uart_init(conf);

    print_welcome();

    _ctx.gpio.init();

    configure_internal_temp_sensor();

    _ctx.nvs = NVSOnboard::getInstance(ERASE_NVS_ON_STARTUP);
    uint32_t numKeys = _ctx.nvs->numKeys();
    if (numKeys == 0) {
        elogi( "No keys found in NVS, possibly uninitialized NVS region. Erasing and reinitializing...");
        NVSOnboard::delInstance();
        _ctx.nvs = NVSOnboard::getInstance(true);
    }
    if (!_ctx.nvs->contains(NVS_KEY_HOST_ID)) {
        elogi("No host ID found in NVS, setting to default of none");
        _ctx.host_id = rhid::Id(rhid::Special_Model::none);
        _ctx.nvs->set_u32(NVS_KEY_HOST_ID, _ctx.host_id.as_uint32());
        _ctx.nvs->commit();
    } else {
        uint32_t id;
        _ctx.nvs->get_u32(NVS_KEY_HOST_ID, &id);
        _ctx.host_id = rhid::Id(id);
        elogi("Loaded host ID from NVS: 0x{:X} ({})", _ctx.host_id.as_uint32(), _ctx.host_id.name());
    }

    if constexpr (FORCE_HOST_ID) {
        _ctx.host_id = rhid::Id(rhid::Becker_Model::be780);
        // elogi("### FORCING host ID to: 0x{:X} ({})", _ctx.host_id.as_uint32(), _ctx.host_id.name());
    }

    // elogd("This is a debug message");
    // elogi("This is an info message");
    // elogw("This is a warning message");
    // eloge("This is an error message");

    _ctx.bt.start();

    // create our integration app based on the host ID
    _integration_app = create_integration_app(_ctx.host_id, &_ctx);
    if (_integration_app) {
        elogi("Starting integration app for host: {}", _ctx.host_id.name());
        if (!_integration_app->start())
            eloge("Failed to start integration app");
    } else if (find_integration_registration(_ctx.host_id) != nullptr) {
        elogi("Host selected with no integration app: {}", _ctx.host_id.name());
    } else {
        eloge("No integration registration for host: {}", _ctx.host_id.name());
    }

    _ctx.gpio.start();

    _ctx.read_temps_timer.init("temps", nullptr);
    _ctx.read_temps_timer.start();

    barbi::system::Checkin_Rsp_Args rsp;
    elogi("Sending checkin to BARB");
    barbi::Error err = checkin(rsp);
    elogi("Boot checkin {}", err == barbi::Error::none ? "ACKNOWLEDGED" : "no response");
    if (err == barbi::Error::none) {
        elogi("BARB Version: {}.{}.{}", _ctx.barb_version_major, _ctx.barb_version_minor, _ctx.barb_version_patch);
        _ctx.bt.report_supported_integrations(INTEGRATION_REGISTRATIONS);
    }

    Main_Task_Event event;
    for (;;) {
        if (xQueueReceive(_ctx.main_queue(), &event, portMAX_DELAY) == pdTRUE) {
            handle_main_task_event(event);
        }
    }
}

int main()
{
    set_sys_clock_khz(CPU_CLOCK_SPEED_KHZ, true);

    _ctx.main_queue.init();
    _ctx.main_task.init(nullptr);

    // Start the FreeRTOS scheduler
    // Our main task has already been created, so main_task_run() will continue setup from here
    vTaskStartScheduler();

    return 0;
}


// =========================== FreeRTOS Hooks ===========================

void vApplicationMallocFailedHook( void );
void vApplicationIdleHook( void );
void vApplicationStackOverflowHook( TaskHandle_t pxTask, char *pcTaskName );
void vApplicationTickHook( void );

/*-----------------------------------------------------------*/

void vApplicationMallocFailedHook( void )
{
    /* Called if a call to pvPortMalloc() fails because there is insufficient
    free memory available in the FreeRTOS heap.  pvPortMalloc() is called
    internally by FreeRTOS API functions that create tasks, queues, software
    timers, and semaphores.  The size of the FreeRTOS heap is set by the
    configTOTAL_HEAP_SIZE configuration constant in FreeRTOSConfig.h. */

    /* Force an assert. */
    configASSERT( ( volatile void * ) NULL );
}
/*-----------------------------------------------------------*/

void vApplicationStackOverflowHook( TaskHandle_t pxTask, char *pcTaskName )
{
    ( void ) pcTaskName;
    ( void ) pxTask;

    /* Run time stack overflow checking is performed if
    configCHECK_FOR_STACK_OVERFLOW is defined to 1 or 2.  This hook
    function is called if a stack overflow is detected. */

    /* Force an assert. */
    configASSERT( ( volatile void * ) NULL );
}
/*-----------------------------------------------------------*/

void vApplicationIdleHook( void )
{
    volatile size_t xFreeHeapSpace;

    /* This is just a trivial example of an idle hook.  It is called on each
    cycle of the idle task.  It must *NOT* attempt to block.  In this case the
    idle task just queries the amount of FreeRTOS heap that remains.  See the
    memory management section on the http://www.FreeRTOS.org web site for memory
    management options.  If there is a lot of heap memory free then the
    configTOTAL_HEAP_SIZE value in FreeRTOSConfig.h can be reduced to free up
    RAM. */
    xFreeHeapSpace = xPortGetFreeHeapSize();

    /* Remove compiler warning about xFreeHeapSpace being set but never used. */
    ( void ) xFreeHeapSpace;
}
/*-----------------------------------------------------------*/

void vApplicationTickHook( void )
{
}
