//
//  Coprocessor.h
//
//  Created by Jay Coggin on 3/22/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "app_statics.h"
#include "hal/gpio_types.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "electrosleuth/platform/GPIO.h"
#include "electrosleuth/platform/elog.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include <functional>

namespace rsbt {

namespace pup {

#define CMD_SYNC   (('S' << 0) | ('Y' << 8) | ('N' << 16) | ('C' << 24))
#define CMD_READ   (('R' << 0) | ('E' << 8) | ('A' << 16) | ('D' << 24))
#define CMD_CSUM   (('C' << 0) | ('S' << 8) | ('U' << 16) | ('M' << 24))
#define CMD_CRC    (('C' << 0) | ('R' << 8) | ('C' << 16) | ('C' << 24))
#define CMD_ERASE  (('E' << 0) | ('R' << 8) | ('A' << 16) | ('S' << 24))
#define CMD_WRITE  (('W' << 0) | ('R' << 8) | ('I' << 16) | ('T' << 24))
#define CMD_SEAL   (('S' << 0) | ('E' << 8) | ('A' << 16) | ('L' << 24))
#define CMD_GO     (('G' << 0) | ('O' << 8) | ('G' << 16) | ('O' << 24))
#define CMD_INFO   (('I' << 0) | ('N' << 8) | ('F' << 16) | ('O' << 24))
#define CMD_REBOOT (('B' << 0) | ('O' << 8) | ('O' << 16) | ('T' << 24))

#define RSP_SYNC (('P' << 0) | ('I' << 8) | ('C' << 16) | ('O' << 24))
#define RSP_OK   (('O' << 0) | ('K' << 8) | ('O' << 16) | ('K' << 24))
#define RSP_ERR  (('E' << 0) | ('R' << 8) | ('R' << 16) | ('!' << 24))

enum class Error {
    none,
    sendTooLarge,
    receiveTooLarge,
    unexpectedResponseSize,
    uartError,
    uartTimeout,
    bootloaderError,
    unexpectedResponse,
    notInAppStartingState,
    noMem,
    appBootTimeout,
};

enum class State {
    rebootingPico,
    syncing,
    writing,
    sealing,
    startingApp,
    done,
    error
};

struct Status {

    State state;

    // make a union with an Error for the error state and a uint32_t for the write progress
    union {
        Error error;
        uint32_t bytesWritten;
    };
};

template <
    uint32_t BAUD_RATE,
    gpio_num_t RX_PIN,
    gpio_num_t TX_PIN,
    gpio_num_t PICO_RESET_PIN,
    gpio_num_t PICO_BOOTLOADER_PIN
>
class PicoSerialUpdater
{
public:

    // buffer size should have enough room for the bootloader's max data payload (1k) plus overhead for the header
    static constexpr uint16_t UART_BUFFER_SIZE = 1024 + 128;
    static constexpr uint16_t UART_TIMEOUT_MS = 300;

    void init()
    {
        // configure the RP2040 reset and bootloader pins as outputs. reset should initially be high, bootloader low
        gpio_reset_pin(PICO_RESET_PIN);
        gpio_set_level(PICO_RESET_PIN, 1);
        gpio_set_direction(PICO_RESET_PIN, GPIO_MODE_OUTPUT_OD);

        gpio_reset_pin(PICO_BOOTLOADER_PIN);
        gpio_set_level(PICO_BOOTLOADER_PIN, 0);
        gpio_set_direction(PICO_BOOTLOADER_PIN, GPIO_MODE_OUTPUT);

        // setup UART
        uart_config_t uart_config;
        uart_config.baud_rate = BAUD_RATE;
        uart_config.data_bits = UART_DATA_8_BITS;
        uart_config.parity = UART_PARITY_DISABLE;
        uart_config.stop_bits = UART_STOP_BITS_1;
        uart_config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
        uart_config.rx_flow_ctrl_thresh = 0;
        uart_config.source_clk = UART_SCLK_APB;
        uart_config.flags.backup_before_sleep = 0;

        // configure UART
        ESP_ERROR_CHECK(uart_param_config(UART_NUM, &uart_config));

        // Set RX and TX pins
        ESP_ERROR_CHECK(uart_set_pin(UART_NUM, TX_PIN, RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

        /* Install UART driver for interrupt-driven reads and writes */
        ESP_ERROR_CHECK(uart_driver_install(UART_NUM,
            UART_BUFFER_SIZE, UART_BUFFER_SIZE, 10, &mUARTQueue, 0));

        mInitialized = true;
    }

    void close_uart()
    {
        uart_driver_delete(UART_NUM);
        mInitialized = false;
    }

    ~PicoSerialUpdater()
    {
        // uninstall the UART driver
        uart_driver_delete(UART_NUM);
    }

    bool is_initialized() const {
        return mInitialized;
    }

    void prepareForUpdate(uint8_t const* fwData, uint32_t len)
    {
        mFirmwareData = fwData;
        mFirmwareDataLen = len;
    }

    Error doUpdate()
    {
        Error err = Error::none;

        printf("Starting RP2040 serial firmware update with %lu byte image\n", mFirmwareDataLen);

        uint64_t startTS = esp_timer_get_time();

        mStatus.state = State::rebootingPico;

        // begin by asserting the coprocessor reset line low to bring it into reset
        gpio_set_level(PICO_RESET_PIN, 0);

        // now assert the bootloader output pin high so the rp2040 stays in the bootloader when we release reset
        gpio_set_level(PICO_BOOTLOADER_PIN, 1);

        // pause to ensure levels stable and reset is picked up
        vTaskDelay(pdMS_TO_TICKS(20));

        // raise the reset line to bring it out of reset and into bootloader mode
        gpio_set_level(PICO_RESET_PIN, 1);

        // pause to allow boot
        vTaskDelay(pdMS_TO_TICKS(100));

        mStatus.state = State::syncing;

        // send the 'SYNC' command to the bootloader
        Error syncErr = cmd_sync();
        if (syncErr != Error::none) {
            mStatus.state = State::error;
            mStatus.error = syncErr;
            return syncErr;
        }
        printf("Sync successful, pico is in bootloader mode\n");

        uint32_t flashStart, flashSize, eraseSize, writeSize, maxDataLen;
        Error infoErr = cmd_info(&flashStart, &flashSize, &eraseSize, &writeSize, &maxDataLen);
        if (infoErr != Error::none) {
            mStatus.state = State::error;
            mStatus.error = infoErr;
            return infoErr;
        }
        printf("Pico flash info: start=0x%08lX, size=0x%08lX, eraseSize=0x%08lX, writeSize=0x%08lX, maxDataLen=%lu\n",
            flashStart, flashSize, eraseSize, writeSize, maxDataLen);

        mStatus.bytesWritten = 0;
        mStatus.state = State::writing;

        // go in chunks of eraseSize and iteratively erase the region, then write the data in chunks of maxDataLen
        uint32_t addr = flashStart;
        uint32_t remaining = mFirmwareDataLen;
        uint8_t const* fwDataPtr = mFirmwareData;
        while (remaining > 0) {
            uint32_t eraseChunkSize = remaining > eraseSize ? eraseSize : remaining;

            printf("Erasing %lu bytes at 0x%08lX\n", eraseSize, addr);

            // erase the region. Always pass in the full erase size, even if technically have less to erase
            Error eraseErr = cmd_erase(addr, eraseSize);
            if (eraseErr != Error::none) {
                mStatus.state = State::error;
                mStatus.error = eraseErr;
                return eraseErr;
            }

            // write the data in chunks of maxDataLen
            uint32_t writeAddr = addr;
            uint32_t writeRemaining = eraseChunkSize;
            while (writeRemaining > 0) {
                uint32_t writeChunkSize = writeRemaining > maxDataLen ? maxDataLen : writeRemaining;

                printf("Writing %lu bytes to 0x%08lX\n", maxDataLen, writeAddr);

                // write the data. Always pass in the full write size (maxDataLen), even if technically have less to write
                Error writeErr = cmd_write(writeAddr, maxDataLen, fwDataPtr);
                if (writeErr != Error::none) {
                    mStatus.state = State::error;
                    mStatus.error = writeErr;
                    return writeErr;
                }

                // move to the next chunk
                writeAddr += writeChunkSize;
                fwDataPtr += writeChunkSize;
                writeRemaining -= writeChunkSize;
                mStatus.bytesWritten += writeChunkSize;
            }

            // move to the next erase chunk
            addr += eraseChunkSize;
            remaining -= eraseChunkSize;
        }

        mStatus.state = State::sealing;

        // write complete, now we need to calculate the CRC of the image and attempt to seal it
        uint32_t crc = calc_crc(mFirmwareData, mFirmwareDataLen);

        printf("Calculated CRC32 of image: 0x%08lX\n", crc);

        Error sealErr = cmd_seal(flashStart, mFirmwareDataLen, crc);
        if (sealErr != Error::none) {
            mStatus.state = State::error;
            mStatus.error = sealErr;
            return sealErr;
        }

        printf("Seal successful, image verified. Jumping to app start...\n");

        mStatus.state = State::startingApp;

        // jump to the start of the app
        Error goErr = cmd_go(flashStart);
        if (goErr != Error::none) {
            mStatus.state = State::error;
            mStatus.error = goErr;
            return goErr;
        }

        uint64_t endTS = esp_timer_get_time();
        printf("Pico firmware update completed in %.2f seconds\n", (endTS - startTS) / 1e6);

        return err;
    }

    Status getStatus()
    {
        return mStatus;
    }

    Error checkAppRunning(uint8_t const* msg, uint32_t msgLen, uint8_t const* expectedRsp, uint32_t expectedRspLen)
    {
        if (mStatus.state != State::startingApp) {
            return Error::notInAppStartingState;
        }
        uint8_t* rspBuffer = (uint8_t*)malloc(expectedRspLen);
        if (!rspBuffer) {
            return Error::noMem;
        }
        Error err = sendBytes(msg, msgLen, rspBuffer, expectedRspLen);
        if (err != Error::none) {
            free(rspBuffer);
            return err;
        }
        if (memcmp(rspBuffer, expectedRsp, expectedRspLen) != 0) {
            free(rspBuffer);
            return Error::unexpectedResponse;
        }
        free(rspBuffer);
        return Error::none;
    }

    void confirm_booted()
    {
        mStatus.state = State::done;
    }

    void fail_boot_confirmation()
    {
        mStatus.state = State::error;
        mStatus.error = Error::appBootTimeout;
    }

private:

    Error cmd_sync()
    {
        uint32_t cmd = CMD_SYNC;
        uint32_t rsp = 0;
        Error err = sendCommand(cmd, nullptr, 0, nullptr, 0, &rsp, 1, nullptr, 0);
        if (err != Error::none) {
            return err;
        }
        if (rsp != RSP_SYNC) {
            return Error::unexpectedResponse;
        }
        return Error::none;
    }

    Error cmd_info( uint32_t* out_flash_start, uint32_t* out_flash_size, uint32_t* out_erase_size,
                    uint32_t* out_write_size, uint32_t* out_max_data_len)
    {
        uint32_t cmd = CMD_INFO;
        uint32_t rsp[6];
        Error err = sendCommand(cmd, nullptr, 0, nullptr, 0, rsp, 6, nullptr, 0);
        if (err != Error::none) {
            return err;
        }
        if (rsp[0] == RSP_ERR) {
            return Error::bootloaderError;
        }
        if (rsp[0] != RSP_OK) {
            return Error::unexpectedResponse;
        }

        *out_flash_start = rsp[1];
        *out_flash_size = rsp[2];
        *out_erase_size = rsp[3];
        *out_write_size = rsp[4];
        *out_max_data_len = rsp[5];

        return Error::none;
    }

    Error cmd_erase(uint32_t addr, uint32_t len)
    {
        uint32_t cmd = CMD_ERASE;
        uint32_t args[2] = {addr, len};
        uint32_t rsp = 0;
        Error err = sendCommand(cmd, args, 2, nullptr, 0, &rsp, 1, nullptr, 0);
        if (err != Error::none) {
            return err;
        }
        if (rsp == RSP_ERR) {
            return Error::bootloaderError;
        }
        if (rsp != RSP_OK) {
            return Error::unexpectedResponse;
        }
        return Error::none;
    }

    Error cmd_write(uint32_t addr, uint32_t len, uint8_t const* data, uint32_t* out_crc = nullptr)
    {
        uint32_t cmd = CMD_WRITE;
        uint32_t args[2] = {addr, len};
        uint32_t rsp[2];
        Error err = sendCommand(cmd, args, 2, data, len, rsp, 2, nullptr, 0);
        if (err != Error::none) {
            return err;
        }
        if (rsp[0] == RSP_ERR) {
            return Error::bootloaderError;
        }
        if (rsp[0] != RSP_OK) {
            return Error::unexpectedResponse;
        }
        if (out_crc) {
            *out_crc = rsp[1];
        }
        return Error::none;
    }

    Error cmd_seal(uint32_t start_addr, uint32_t len, uint32_t crc)
    {
        uint32_t cmd = CMD_SEAL;
        uint32_t args[3] = {start_addr, len, crc};
        uint32_t rsp = 0;
        Error err = sendCommand(cmd, args, 3, nullptr, 0, &rsp, 1, nullptr, 0);
        if (err != Error::none) {
            return err;
        }
        if (rsp == RSP_ERR) {
            return Error::bootloaderError;
        }
        if (rsp != RSP_OK) {
            return Error::unexpectedResponse;
        }
        return Error::none;
    }

    Error cmd_go(uint32_t addr)
    {
        uint32_t cmd = CMD_GO;
        uint32_t args[1] = {addr};
        Error err = sendCommand(cmd, args, 1, nullptr, 0, nullptr, 0, nullptr, 0);
        if (err != Error::none) {
            return err;
        }
        return Error::none;
    }

    Error sendCommand(  uint32_t cmd, uint32_t* args, uint16_t nargs, uint8_t const* inData, uint32_t inDataLen,
                        uint32_t* rsp_args, uint32_t rsp_nargs, uint8_t* outData, uint32_t outDataLen)
    {
        uint32_t txCmdSize = sizeof(cmd) + nargs * sizeof(args[0]) + inDataLen;

        // assert that the total tx command fits in our tx buffer
        if (txCmdSize > UART_BUFFER_SIZE) {
            return Error::sendTooLarge;
        }

        // copy the command into the tx buffer
        uint8_t* txBuf = mTxBuffer;
        memcpy(txBuf, &cmd, sizeof(cmd));
        txBuf += sizeof(cmd);

        // copy the args into the tx buffer
        for (uint16_t i = 0; i < nargs; ++i) {
            memcpy(txBuf, &args[i], sizeof(args[i]));
            txBuf += sizeof(args[i]);
        }

        // copy the inData into the tx buffer
        memcpy(txBuf, inData, inDataLen);

        // send the data
        uart_write_bytes(UART_NUM, (const char*)mTxBuffer, txCmdSize);

        // check that the response is the expected size
        uint32_t expRspSize = rsp_nargs * sizeof(args[0]) + outDataLen;

        // no response expected, return early
        if (expRspSize == 0) {
            return Error::none;
        }

        // wait for the response
        uart_event_t event;
        if (pdTRUE == xQueueReceive(mUARTQueue, &event, pdMS_TO_TICKS(UART_TIMEOUT_MS))) {

            // process the response
            switch (event.type) {
                case UART_DATA:
                {
                    // assert the response fits in our buffer
                    if (event.size > UART_BUFFER_SIZE) {
                        return Error::receiveTooLarge;
                    }

                    uart_read_bytes(UART_NUM, mRxBuffer, event.size, portMAX_DELAY);

                    if (event.size != expRspSize) {
                        printf("Unexpected response size: %u, expected %lu\n", event.size, expRspSize);
                        return Error::unexpectedResponseSize;
                    }

                    // copy the response args
                    uint8_t* rspBuf = mRxBuffer;
                    for (uint16_t i = 0; i < rsp_nargs; ++i) {
                        memcpy(&rsp_args[i], rspBuf, sizeof(rsp_args[i]));
                        rspBuf += sizeof(rsp_args[i]);
                    }

                    // copy the response data
                    memcpy(outData, rspBuf, outDataLen);

                    return Error::none;
                }
                default:
                    return Error::uartError;
            }
        } else {
            return Error::uartTimeout;
        }
    }

    Error sendBytes(uint8_t const* data, uint32_t len, uint8_t* rsp, uint32_t rspLen)
    {
        // send the data
        uart_write_bytes(UART_NUM, (const char*)data, len);

        // no response expected, return early
        if (rspLen == 0) {
            return Error::none;
        }

        // wait for the response
        uart_event_t event;
        if (pdTRUE == xQueueReceive(mUARTQueue, &event, pdMS_TO_TICKS(UART_TIMEOUT_MS))) {

            // process the response
            switch (event.type) {
                case UART_DATA:
                {
                    // assert the response fits in our buffer
                    if (event.size > UART_BUFFER_SIZE) {
                        return Error::receiveTooLarge;
                    }

                    uart_read_bytes(UART_NUM, mRxBuffer, event.size, portMAX_DELAY);

                    if (event.size != rspLen) {
                        printf("Unexpected response size: %u, expected %lu\n", event.size, rspLen);
                        return Error::unexpectedResponseSize;
                    }
                    // copy from our rx buffer to the response buffer
                    memcpy(rsp, mRxBuffer, rspLen);

                    return Error::none;
                }
                default:
                    return Error::uartError;
            }
        } else {
            return Error::uartTimeout;
        }
    }

    uint32_t calc_crc(uint8_t const* data, uint32_t len)
    {
        // calculate CRC of buffer according to IEEE802.3 CRC-32 standard
        uint32_t crc = 0xFFFFFFFF;
        for (uint32_t i = 0; i < len; i++) {
            crc ^= data[i];
            for (uint32_t j = 0; j < 8; j++) {
                crc = (crc >> 1) ^ (0xEDB88320 & (-(crc & 1)));
            }
        }
        return ~crc;
    }

    QueueHandle_t mUARTQueue;
    uint8_t mRxBuffer[UART_BUFFER_SIZE];
    uint8_t mTxBuffer[UART_BUFFER_SIZE];
    uint8_t const* mFirmwareData;
    uint32_t mFirmwareDataLen;
    Status mStatus;
    bool mInitialized = false;
};

} // namespace pup

} // namespace rsbt