//
//  Created by Jay Coggin on 8/28/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "esp_console.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "argtable3/argtable3.h"
#include "esp_vfs_dev.h"
#include "linenoise/linenoise.h"
#include "emio/emio.hpp"
#include "driver/uart.h"

#include <variant>
#include <functional>
#include <string>

namespace es {

#define PROMPT_STR "input> "

class Console
{
public:

    Console()
    {
        initConsole();

        // register default help command
        esp_console_register_help_command();

        // mQueue = xQueueCreate(4, sizeof(cns::Command));
        // xTaskCreate([](void* arg) {
            // ((Console*)arg)->runInputLoop();
        // }, "CM5908-Console", 3072, this, configMAX_PRIORITIES - 8, NULL);
        // runInputLoop();
    }

    void registerCommandWithArgs(const char* command, const char* help, void* argTable, esp_console_cmd_func_t handler)
    {
        esp_console_cmd_t cmd = {
            .command = command,
            .help = help,
            .hint = NULL,
            .func = handler,
            .argtable = argTable
        };
        esp_console_cmd_register(&cmd);
    }

    void runInputLoop()
    {
        /* Prompt to be printed before each line.
        * This can be customized, made dynamic, etc.
        */
        const char* prompt = PROMPT_STR;

        // NEEDS to be in dumb mode to work with pySerial testing, otherwise it can be off for better interactive usage
        // linenoiseSetDumbMode(1);

        /* Main loop */
        while (true) {
            /* Get a line using linenoise.
            * The line is returned when ENTER is pressed.
            */
            char* line = linenoise(prompt);
            if (line == NULL) { /* Break on EOF or error */
                continue;
            }
            /* Add the command to the history if not empty*/
            if (strlen(line) > 0) {
                linenoiseHistoryAdd(line);
            }

            /* Try to run the command */
            int ret;
            esp_err_t err = esp_console_run(line, &ret);
            if (err == ESP_ERR_NOT_FOUND) {
                printf("Unrecognized command\n");
            } else if (err == ESP_ERR_INVALID_ARG) {
                // command was empty
            } else if (err != ESP_OK) {
                printf("Internal error: %s\n", esp_err_to_name(err));
            }
            /* linenoise allocates line buffer on the heap, so need to free it */
            linenoiseFree(line);
        }

        ESP_LOGE("CONSOLE", "Error or end-of-input, terminating console");
        esp_console_deinit();
    }

    template<typename ATT>
    static bool parseArgs(int argc, char** argv, ATT* argTable)
    {
        int nerrors = arg_parse(argc, argv, (void**)argTable);
        if (nerrors != 0) {
            arg_print_errors(stderr, argTable->end, argv[0]);
            return 1;
        }
        return 0;
    }

private:

    void initConsole()
    {
        /* Drain stdout before reconfiguring it */
        fflush(stdout);
        fsync(fileno(stdout));

        /* Disable buffering on stdin */
        setvbuf(stdin, NULL, _IONBF, 0);

        /* Minicom, screen, idf_monitor send CR when ENTER key is pressed */
        esp_vfs_dev_uart_port_set_rx_line_endings(CONFIG_ESP_CONSOLE_UART_NUM, ESP_LINE_ENDINGS_CR);
        // /* Move the caret to the beginning of the next line on '\n' */
        esp_vfs_dev_uart_port_set_tx_line_endings(CONFIG_ESP_CONSOLE_UART_NUM, ESP_LINE_ENDINGS_CRLF);

        /* Configure UART. Note that REF_TICK is used so that the baud rate remains
        * correct while APB frequency is changing in light sleep mode.
        */
        const uart_config_t uart_config = {
            .baud_rate = CONFIG_ESP_CONSOLE_UART_BAUDRATE,
            .data_bits = UART_DATA_8_BITS,
            .parity = UART_PARITY_DISABLE,
            .stop_bits = UART_STOP_BITS_1,
            .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
            .rx_flow_ctrl_thresh = 0,
#if CONFIG_IDF_TARGET_ESP32 || CONFIG_IDF_TARGET_ESP32S2
            .source_clk = UART_SCLK_APB,
#else
            .source_clk = UART_SCLK_XTAL,
#endif
        };
        /* Install UART driver for interrupt-driven reads and writes */
        ESP_ERROR_CHECK(uart_driver_install(CONFIG_ESP_CONSOLE_UART_NUM,
            256, 0, 0, NULL, 0));
        ESP_ERROR_CHECK(uart_param_config(CONFIG_ESP_CONSOLE_UART_NUM, &uart_config));

        /* Tell VFS to use UART driver */
        esp_vfs_dev_uart_use_driver(CONFIG_ESP_CONSOLE_UART_NUM);

        /* Initialize the console */
        esp_console_config_t console_config = {
            .max_cmdline_length = 256,
            .max_cmdline_args = 20,
#if CONFIG_LOG_COLORS
            .hint_color = atoi(LOG_COLOR_CYAN),
#endif
            .hint_bold = 1
        };
        ESP_ERROR_CHECK(esp_console_init(&console_config));

        /* Configure linenoise line completion library */
        /* Enable multiline editing. If not set, long commands will scroll within
        * single line.
        */
        linenoiseSetMultiLine(1);

        /* Tell linenoise where to get command completions and hints */
        linenoiseSetCompletionCallback(&esp_console_get_completion);
        linenoiseSetHintsCallback((linenoiseHintsCallback*)&esp_console_get_hint);

        /* Set command history size */
        linenoiseHistorySetMaxLen(10);

        /* Don't return empty lines */
        linenoiseAllowEmpty(false);
    }

    // QueueHandle_t mQueue;
};

}