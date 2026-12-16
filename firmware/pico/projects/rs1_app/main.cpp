//
//  Created by Jay Coggin on 2/9/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#include "main.h"
#include "app_statics.h"
#include "rs_driver_base.h"

#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/i2c_slave.h"
#include "pico/util/queue.h"
#include "pico/unique_id.h"
#include "hardware/watchdog.h"
#include "hardware/adc.h"

#include "app_statics.h"
#include "InterCoreQueueTypes.h"
#include "rlog.h"
#include "crp_platform.h"
#include "rs_drivers.h"

#include "FreeRTOSConfig.h"
#include "FreeRTOS.h"

#include <stdio.h>
#include <vector>
#include <memory>

using namespace std;

App_Context _ctx;
std::unique_ptr<RS_Driver> _radio_app;

// forward async RBCI received messages to the main task queue
void rbci_async_rx_callback(es::Framer_Error error, uint8_t const* data, uint16_t len) {
    if (error != es::Framer_Error::none) {
        rloge("Framer async RX error: %s", magic_enum::enum_name(error).data());
        return;
    }

    // we are currently running in the UART task, send this to the main task queue
    Main_Task_Event event = {
        .type = Main_Task_Event::Type::rbci_async_rx
    };
    event.rbci_async_rx.size = len;

    if (len > BT_UART_MAX_ASYNC_RX_MSG_SIZE) {
        rloge("Async RX message too large: %d", len);
        return;
    }
    memcpy(event.rbci_async_rx.payload, data, len);

    xQueueSend(_ctx.main_queue(), &event, portMAX_DELAY);
}

void print_welcome()
{
    pico_unique_board_id_t boardId;
    pico_get_unique_board_id(&boardId);
    uint64_t uniqueID = *(uint64_t*)boardId.id;

    rlogi("=======================================================");
    rlogi("|               Electrosleuth RS-1 App                |");
    rlogi("=======================================================");
    rlogi("         Board Id:    0x%llX", uniqueID);
    rlogi("       FW Version:    %d.%d.%d",
        PROJECT_VERSION_MAJOR,
        PROJECT_VERSION_MINOR,
        PROJECT_VERSION_PATCH
    );
    rlogi("=======================================================");
}

void configure_internal_temp_sensor()
{
    // Initialize ADC
    adc_init();

    // Enable temperature sensor
    adc_set_temp_sensor_enabled(true);

    // Select the temperature sensor ADC channel
    adc_select_input(4);
}

void temp_sensor_timer_cb(void* arg) {
    // Read raw ADC value
    uint16_t raw = adc_read();

    const float conversion_factor = 3.3f / (1<<12);
    float result = raw * conversion_factor;
    float temp = 27 - (result -0.706)/0.001721;

    // rlogi("Internal temperature: %.2f C", temp);

    // TODO do something with it?
    (void)temp;
}

void handle_rbci_media_event(rbci::Media_Method method, uint8_t const* payload, uint8_t size) {
    switch (method) {
        case rbci::Media_Method::a2dp_state_change: {
            if (size < sizeof(rbci::media::A2DP_State_Change_Notification_Args) - 1) {
                rloge("Invalid A2DP state change notification size: expected %d, got %d", sizeof(rbci::media::A2DP_State_Change_Notification_Args) - 1, size);
                break;
            }
            auto const* args = reinterpret_cast<rbci::media::A2DP_State_Change_Notification_Args const*>(payload);

            // package to be easier to work with, then pass to radio app
            RS_Driver::A2DP_State state;
            state.connected = args->connected;
            state.transport_state = args->transport;
            memcpy(&state.connected_dev_addr, &args->connected_dev_addr, sizeof(state.connected_dev_addr));
            state.artist = args->artist_str_len ? string(args->strings, args->artist_str_len) : "";
            state.album = args->album_str_len ? string(args->strings + args->artist_str_len, args->album_str_len) : "";
            state.title = args->track_str_len ? string(args->strings + args->artist_str_len + args->album_str_len, args->track_str_len) : "";
            _radio_app->a2dp_state_changed(state);
        }
    }
}

rbci::Error checkin(rbci::system::Checkin_Rsp_Args& rsp) {
    rbci::Error err = _ctx.bt.checkin(
        PROJECT_VERSION_MAJOR,
        PROJECT_VERSION_MINOR,
        PROJECT_VERSION_PATCH,
        _ctx.radio_id.as_uint32(),
        _ctx.radio_id.name(),
        _ctx.radio_id.name(),
        rsp
    );
    if (err != rbci::Error::none)
        return err;

    _ctx.btm_version_major = rsp.btm_version_major;
    _ctx.btm_version_minor = rsp.btm_version_minor;
    _ctx.btm_version_patch = rsp.btm_version_patch;
    return err;
}

void handle_rbci_system_event(rbci::System_Method method, uint8_t const* payload, uint8_t size) {
    switch (method) {
        case rbci::System_Method::btm_booted: {
            rbci::system::Checkin_Rsp_Args rsp;
            rbci::Error err = checkin(rsp);
            if (err != rbci::Error::none) {
                rloge("Checkin failed: %s", magic_enum::enum_name(err).data());
            } else {
                rlogd("Checkin successful, BTM version: %d.%d.%d", rsp.btm_version_major, rsp.btm_version_minor, rsp.btm_version_patch);
            }
            _radio_app->bluetooth_boot_complete();
            break;
        }
    }
}

void handle_rbci_async_message(uint8_t const* data, uint16_t len) {

    rbci::Opcode opcode = static_cast<rbci::Opcode>(data[0]);
    uint8_t const* payload = data + 1;
    uint16_t size = len - 1;

    switch (opcode.domain) {
        case rbci::Domain::system:
            handle_rbci_system_event(static_cast<rbci::System_Method>(opcode.method), payload, size);
            break;
        case rbci::Domain::media:
            handle_rbci_media_event(static_cast<rbci::Media_Method>(opcode.method), payload, size);
            break;
    }
}

void handle_main_task_event(Main_Task_Event const& event) {
    switch (event.type) {
        case Main_Task_Event::Type::rbci_async_rx:
            handle_rbci_async_message(event.rbci_async_rx.payload, event.rbci_async_rx.size);
            break;
    }
}

void main_task_run(void *arg) {

    crp_debug_uart_conf_t conf = {
        .tx_pin = PLATPIN_UART_DEBUG_TX,
        .baud_rate = DBG_UART_BAUD_RATE
    };
    crp_debug_uart_init(conf);

    print_welcome();

    crp_gpio_init();

    configure_internal_temp_sensor();

    _ctx.nvs = NVSOnboard::getInstance(ERASE_NVS_ON_STARTUP);
    uint32_t numKeys = _ctx.nvs->numKeys();
    if (numKeys == 0) {
        rlogi("No keys found in NVS, possibly uninitialized NVS region. Erasing and reinitializing...");
        NVSOnboard::delInstance();
        _ctx.nvs = NVSOnboard::getInstance(true);
    }
    if (!_ctx.nvs->contains(NVS_KEY_RADIO_ID)) {
        rlogi("No radio ID found in NVS, setting to default of generic");
        _ctx.radio_id.vid = Radio_Vendor::generic;
        _ctx.radio_id.mid = 0;
        _ctx.nvs->set_u32(NVS_KEY_RADIO_ID, _ctx.radio_id.as_uint32());
        _ctx.nvs->commit();
    } else {
        uint32_t id;
        _ctx.nvs->get_u32(NVS_KEY_RADIO_ID, &id);
        _ctx.radio_id = RadioID(id);
    }

    if constexpr (FORCE_RADIO_ID) {
        _ctx.radio_id.vid = Radio_Vendor::becker;
        _ctx.radio_id.mid = static_cast<uint16_t>(Becker_Model::be780);
    }

    rlogi("Radio Model: %s", _ctx.radio_id.name());

    // create our radio driver based on the radio ID
    _radio_app = create_radio_app(_ctx.radio_id, &_ctx);

    bool success = _radio_app->start();
    if (!success) {
        rloge("###### Failed to start radio driver");
    }

    crp_gpio_start();

    _ctx.internal_temp_timer.init(nullptr);
    _ctx.internal_temp_timer.start();

    rbci::system::Checkin_Rsp_Args rsp;
    rlogi("Sending checkin to BTM");
    rbci::Error err = checkin(rsp);
    rlogi("Boot checkin %s", err == rbci::Error::none ? "ACKNOWLEDGED" : "no response");
    if (err == rbci::Error::none) {
        rlogi("BTM Version: %u.%u.%u", _ctx.btm_version_major, _ctx.btm_version_minor, _ctx.btm_version_patch);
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
