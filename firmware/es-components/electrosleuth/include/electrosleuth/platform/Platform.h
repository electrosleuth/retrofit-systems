//
//  Platform.h
//
//  Created by Jay Coggin on 1/26/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_bt.h"
#include "wear_levelling.h"
#include "electrosleuth/platform/GPIO.h"

#include <string>
#include <functional>
#include <utility>
#include <memory>

#ifdef __cplusplus
extern "C" {
#endif

namespace es {
namespace platform {

uint64_t get_time_ms();

esp_err_t initGPIO();
esp_err_t initNVStorage();

struct BTConfig {

    enum class DeviceType {
        carStereo,
        wearableHeadset
    };
    std::string deviceName;
    DeviceType deviceType;
    bool useMaxTxPower;
};

esp_err_t initBluetooth(BTConfig const& config);
esp_err_t setBluetoothDiscoverable(bool discoverable);
esp_err_t setBluetoothName(std::string const& name);

esp_err_t initI2CMaster(i2c_port_num_t port, gpio_num_t scl, gpio_num_t sda);
esp_err_t registerI2CDevice(uint16_t devAddr, uint32_t sclClockFreq = 400000);

// by using the default value of -1 for the I2C port, these calls will use the last I2C port initialized with initI2CMaster() above
void writeByteI2C(uint8_t devAddr, uint8_t regAddr, uint8_t value, int8_t port = -1);
void writeBytesI2C(uint8_t devAddr, uint8_t* payload, uint16_t len, int8_t port = -1);
void readBytesI2C(uint8_t devAddr, uint8_t regAddr, uint8_t* outValues, uint8_t len = 1, int8_t port = -1);

// return true if succeeded, false if timed out with not ACK
bool tryWriteBytesI2C(uint8_t devAddr, uint8_t* payload, uint16_t len, int8_t port = -1);

struct SPIMasterConfig {
    spi_host_device_t device;
    gpio_num_t clk;
    gpio_num_t mosi;
    gpio_num_t miso;
    spi_dma_chan_t dma;
    int maxTransferSize;
};
esp_err_t initSPIMaster(SPIMasterConfig const& conf);

bool i2cDeviceResponsinve(i2c_port_num_t port, uint8_t addr);

struct SDCardFATFsConfig {
    std::string mountDir;
    spi_host_device_t spiHost;
    gpio_num_t pinCS;
    gpio_num_t pinDetect;
    uint16_t maxOpenFiles;
    int busSpeed_kHz;
};
esp_err_t initSDCardFATFs(SDCardFATFsConfig const& config);
esp_err_t deinitSDCardFATFs();

struct FlashFATFsConfig {
    std::string mountDir;
    std::string partitionName;
    uint16_t maxOpenFiles;
};

std::pair<esp_err_t, wl_handle_t> initFlashFATFs(FlashFATFsConfig const& config);

esp_err_t unmountFlashFATFs(std::string basePath, wl_handle_t wlHandle);

enum class ProductId : uint32_t {
    undefined,
    b01_rs1 = 10,
    a208_rs1 = 208,
};

static inline std::string getModelName(ProductId pid)
{
    switch (pid) {
        case ProductId::a208_rs1:
        case ProductId::b01_rs1:
            return "RS-1";
        default: return "undefined";
    }
}

static inline std::string getBluetoothName(ProductId pid)
{
    switch (pid) {
        case ProductId::b01_rs1: return "Electrosleuth RS-1";
        default: return "Electrosleuth Device";
    }
}

struct DeviceInfo {
    ProductId productId;
    std::string model;
    std::string bluetoothName;
    std::string firmwareCompat;
    std::string firmwareVersion;
    std::string serialNumber;
};

void setFirmwareCompatString(std::string firmwareCompat);

ProductId getProductId();
std::string getSerialNumber();
uint8_t getBoardRevision();

DeviceInfo getDeviceInfo();

}   // namespace platform
}   // namespace es

#ifdef __cplusplus
}
#endif