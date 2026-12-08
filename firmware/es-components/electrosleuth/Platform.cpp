//
//  Platform.cpp
//
//  Created by Jay Coggin on 1/26/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "platform/Platform.h"

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_bt_device.h"
#include "esp_gap_bt_api.h"
#include "esp_system.h"
#include "esp_console.h"
#include "driver/sdspi_host.h"
#include "esp_vfs.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_efuse.h"
#include "esp_ota_ops.h"

#include "platform/Testing.h"
#include "platform/CRLog.h"
#include "bluetooth/HFPApp.h"

#include <map>

using namespace std;

#ifdef __cplusplus
extern "C" {
#endif

namespace es
{

namespace platform {

string sFWCompatStr = "INVALID";

uint64_t get_time_ms() {
    return static_cast<uint64_t>(esp_timer_get_time() / 1000);
}

esp_err_t initGPIO()
{
    return gpio_install_isr_service(0);
}
esp_err_t initNVStorage()
{
    // Initialize NVS — it is used to store PHY calibration data
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    return err;
}
esp_err_t initBluetooth(BTConfig const& config)
{
    esp_bt_controller_config_t btCfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    esp_bt_mode_t btMode = (esp_bt_mode_t)btCfg.mode;

    if (btMode == ESP_BT_MODE_BLE) {
        ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT));
    } else if (btMode == ESP_BT_MODE_CLASSIC_BT) {
        ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_BLE));
    }
    // for BTDM, don't release either
    
    ESP_ERROR_CHECK(esp_bt_controller_init(&btCfg));
    ESP_ERROR_CHECK(esp_bt_controller_enable((esp_bt_mode_t)btCfg.mode));

    if (config.useMaxTxPower) {
        ESP_ERROR_CHECK(esp_bredr_tx_power_set(ESP_PWR_LVL_P9, ESP_PWR_LVL_P9));
    }

    ESP_ERROR_CHECK(esp_bluedroid_init());
    ESP_ERROR_CHECK(esp_bluedroid_enable());

    ESP_ERROR_CHECK(esp_bt_gap_set_device_name(config.deviceName.c_str()));

#if (CONFIG_BT_SSP_ENABLED == true)
    /* Set default parameters for Secure Simple Pairing */
    esp_bt_sp_param_t param_type = ESP_BT_SP_IOCAP_MODE;
    esp_bt_io_cap_t iocap = ESP_BT_IO_CAP_NONE;
    ESP_ERROR_CHECK(esp_bt_gap_set_security_param(param_type, &iocap, sizeof(uint8_t)));
#endif
    /*
     * Set default parameters for Legacy Pairing
     * Use fixed pin code
     */
    esp_bt_pin_type_t pin_type = ESP_BT_PIN_TYPE_FIXED;
    esp_bt_pin_code_t pin_code;
    pin_code[0] = '1';
    pin_code[1] = '2';
    pin_code[2] = '3';
    pin_code[3] = '4';
    ESP_ERROR_CHECK(esp_bt_gap_set_pin(pin_type, 4, pin_code));

    ESP_ERROR_CHECK(esp_bt_gap_register_callback([](esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param) {
        switch (event) {
            case ESP_BT_GAP_MODE_CHG_EVT:
            {
                string pmMode;
                switch (param->mode_chg.mode) {
                    case ESP_BT_PM_MD_ACTIVE: pmMode = "ACTIVE"; break;
                    case ESP_BT_PM_MD_HOLD: pmMode = "HOLD"; break;
                    case ESP_BT_PM_MD_SNIFF: pmMode = "SNIFF"; break;
                    case ESP_BT_PM_MD_PARK: pmMode = "PARK"; break;
                    default: pmMode = "UNKNOWN"; break;
                }

                CRLogTrace("GAP", "BT Mode changed to {}", pmMode);
                break;
            }
            default:
            CRLogTrace("GAP", "GAP event cb: {}", (int)event);
                break;
        }

#if CONFIG_BT_HFP_ENABLE
        hfp::informGAPEvent(event, param);
#endif
    }));
    // esp_bt_cod_t cod;
    // uint32_t maj, min, svc;
    // ESP_ERROR_CHECK(esp_bt_gap_get_cod(&cod));
    // svc = cod.service;
    // maj = cod.major;
    // min = cod.minor;
    // CRLogDebug("GAP", "Current COD: {:X}:{:X}:{:X}", svc, maj, min);

    // initialize our BT class of device according to the specified device type
    // reference: https://www.ampedrftech.com/datasheets/cod_definition.pdf
    esp_bt_cod_t cod;
    switch(config.deviceType) {
        case BTConfig::DeviceType::carStereo:
            cod.service = 0x100;    // Service class Audio (Speaker, microphone, headset device)
            cod.major = 0x4;        // Major device class Audio/Video
            cod.minor = 0x8;        // Minor device class Car Audio
            break;
        case BTConfig::DeviceType::wearableHeadset:
            cod.service = 0x100;    // Service class Audio (Speaker, microphone, headset device)
            cod.major = 0x4;        // Major device class Audio/Video
            cod.minor = 0x1;        // Minor device class Wearable Headset
            break;
        default:
            cod.service = 0;        // None
            cod.major = 0x1F;       // Uncategorized
            cod.minor = 0;          // None
            break;
    }
    ESP_ERROR_CHECK(esp_bt_gap_set_cod(cod, ESP_BT_INIT_COD));
    return ESP_OK;
}

esp_err_t setBluetoothDiscoverable(bool discoverable)
{
    return esp_bt_gap_set_scan_mode(discoverable ? ESP_BT_CONNECTABLE : ESP_BT_NON_CONNECTABLE, discoverable ? ESP_BT_GENERAL_DISCOVERABLE : ESP_BT_NON_DISCOVERABLE);
}

esp_err_t setBluetoothName(std::string const& name) {
    return esp_bt_gap_set_device_name(name.c_str());
}

SemaphoreHandle_t sI2cMutex = nullptr;
i2c_master_bus_handle_t sI2CMasterBusHandle = nullptr;
map<uint16_t, i2c_master_dev_handle_t> sI2CDevices;

esp_err_t initI2CMaster(i2c_port_num_t port, gpio_num_t scl, gpio_num_t sda)
{
    sI2cMutex = xSemaphoreCreateMutex();

    i2c_master_bus_config_t i2c_bus_config;
    i2c_bus_config.i2c_port = port;
    i2c_bus_config.sda_io_num = sda;
    i2c_bus_config.scl_io_num = scl;
    i2c_bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
    i2c_bus_config.glitch_ignore_cnt = 7;
    i2c_bus_config.intr_priority = 0;
    i2c_bus_config.trans_queue_depth = 0;
    i2c_bus_config.flags.enable_internal_pullup = true;
    ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_config, &sI2CMasterBusHandle));

    return ESP_OK;
}

esp_err_t registerI2CDevice(uint16_t devAddr, uint32_t sclClockFreq)
{
    assert(sI2CMasterBusHandle);

    i2c_device_config_t i2c_dev_conf;
    i2c_dev_conf.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    i2c_dev_conf.device_address = devAddr;
    i2c_dev_conf.scl_speed_hz = sclClockFreq;
    i2c_dev_conf.scl_wait_us = 0;
    i2c_dev_conf.flags.disable_ack_check = 0;

    i2c_master_dev_handle_t devHandle;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(sI2CMasterBusHandle, &i2c_dev_conf, &devHandle));

    // insert into our map
    sI2CDevices[devAddr] = devHandle;

    return ESP_OK;
}

bool i2cDeviceResponsinve(i2c_port_num_t port, uint8_t addr)
{
    assert(sI2CMasterBusHandle);
    esp_err_t ret = ESP_OK;

    // lock the I2C mutex
    xSemaphoreTake(sI2cMutex, portMAX_DELAY);

    ret = i2c_master_probe(sI2CMasterBusHandle, addr, 20);

    // unlock the I2C mutex
    xSemaphoreGive(sI2cMutex);

    return ret == ESP_OK ? true : false;
}

void writeBytesI2C(uint8_t devAddr, uint8_t* payload, uint16_t len, int8_t /* port */)
{
    assert(sI2CMasterBusHandle);
    assert(sI2CDevices.find(devAddr) != sI2CDevices.end());

    // lock the I2C mutex
    xSemaphoreTake(sI2cMutex, portMAX_DELAY);

    ESP_ERROR_CHECK(i2c_master_transmit(sI2CDevices[devAddr], payload, len, -1));

    // unlock the I2C mutex
    xSemaphoreGive(sI2cMutex);
}

bool tryWriteBytesI2C(uint8_t devAddr, uint8_t* payload, uint16_t len, int8_t /* port */)
{
    assert(sI2CMasterBusHandle);
    assert(sI2CDevices.find(devAddr) != sI2CDevices.end());

    // lock the I2C mutex
    xSemaphoreTake(sI2cMutex, portMAX_DELAY);

    esp_err_t err = i2c_master_transmit(sI2CDevices[devAddr], payload, len, 50);

    // unlock the I2C mutex
    xSemaphoreGive(sI2cMutex);

    return err == ESP_OK;
}

void writeByteI2C(uint8_t devAddr, uint8_t regAddr, uint8_t value, int8_t port)
{
    uint8_t writeBytes[2] = {regAddr, value};
    writeBytesI2C(devAddr, writeBytes, 2, port);
}

void readBytesI2C(uint8_t devAddr, uint8_t regAddr, uint8_t* outValues, uint8_t len, int8_t /* port */)
{
    assert(sI2CMasterBusHandle);
    assert(sI2CDevices.find(devAddr) != sI2CDevices.end());

    // lock the I2C mutex
    xSemaphoreTake(sI2cMutex, portMAX_DELAY);

    ESP_ERROR_CHECK(i2c_master_transmit_receive(sI2CDevices[devAddr], &regAddr, 1, outValues, len, -1));

    // unlock the I2C mutex
    xSemaphoreGive(sI2cMutex);
}

esp_err_t initSPIMaster(SPIMasterConfig const& conf)
{
    // Configuration for the SPI master bus
    spi_bus_config_t masterBusConfig = {
        .mosi_io_num = conf.mosi,
        .miso_io_num = conf.miso,
        .sclk_io_num = conf.clk,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .data4_io_num = -1,
        .data5_io_num = -1,
        .data6_io_num = -1,
        .data7_io_num = -1,
        .max_transfer_sz = conf.maxTransferSize,
        .flags = 0,
        .isr_cpu_id = ESP_INTR_CPU_AFFINITY_0,
        .intr_flags = 0
    };

    // init the master bus
    esp_err_t err = spi_bus_initialize(conf.device, &masterBusConfig, conf.dma);
    return err;
}

SDCardFATFsConfig sSDCardFATFsConfig;
sdmmc_card_t* sSDCardHandle;

esp_err_t initSDCardFATFs(SDCardFATFsConfig const& config)
{
    sSDCardFATFsConfig = config;

    sdmmc_host_t host;
    host.flags = SDMMC_HOST_FLAG_SPI | SDMMC_HOST_FLAG_DEINIT_ARG;
    host.slot = SDSPI_DEFAULT_HOST;
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;
    host.io_voltage = 3.3f;
    host.init = &sdspi_host_init;
    host.set_bus_width = NULL;
    host.get_bus_width = NULL;
    host.set_bus_ddr_mode = NULL;
    host.set_card_clk = &sdspi_host_set_card_clk;
    host.set_cclk_always_on = NULL;
    host.do_transaction = &sdspi_host_do_transaction;
    host.deinit_p = &sdspi_host_remove_device;
    host.io_int_enable = &sdspi_host_io_int_enable;
    host.io_int_wait = &sdspi_host_io_int_wait;
    host.command_timeout_ms = 0;
    host.get_real_freq = &sdspi_host_get_real_freq;
    host.input_delay_phase = SDMMC_DELAY_PHASE_0;
    host.set_input_delay = NULL;
    host.dma_aligned_buffer = NULL;
    host.pwr_ctrl_handle = NULL;
    host.get_dma_info = &sdspi_host_get_dma_info;

    // it turns out, setting the bus speed here is only half of it. The correct speed option also needs to be in the list in the esp-idf.
    // without the esp-idf change, the only speed options are 400 kHz, 20 MHz, and other higher ones. We found 20 MHz is unreliable with SDSPI
    // and would produce many CRC errors, data corruption, etc. 8 MHz seems fine, and others between 8 and 20 may work too.
    // see https://www.esp32.com/viewtopic.php?f=13&t=24994
    host.max_freq_khz = config.busSpeed_kHz;

    sdspi_device_config_t sdspiConf = SDSPI_DEVICE_CONFIG_DEFAULT();
    sdspiConf.host_id = config.spiHost;
    sdspiConf.gpio_cs = config.pinCS;
    sdspiConf.gpio_cd = config.pinDetect;
    sdspiConf.gpio_int = SDSPI_SLOT_NO_INT;
    sdspiConf.gpio_wp = SDSPI_SLOT_NO_WP;

    esp_vfs_fat_mount_config_t vfsConf = {
        .format_if_mount_failed = true,
        .max_files = config.maxOpenFiles,
        .allocation_unit_size = 0,
        .disk_status_check_enable = false,
        .use_one_fat = false
    };

    esp_err_t err = esp_vfs_fat_sdspi_mount(config.mountDir.c_str(), &host, &sdspiConf, &vfsConf, &sSDCardHandle);
    if (err == ESP_OK) {
        sdmmc_card_print_info(stdout, sSDCardHandle);
        // err = host.set_card_clk(host.slot, config.busSpeed_kHz);
        // return err;
    }
    return err;
}

esp_err_t deinitSDCardFATFs()
{
    esp_vfs_fat_sdcard_unmount(sSDCardFATFsConfig.mountDir.c_str(), sSDCardHandle);
    return ESP_OK;
}

pair<esp_err_t, wl_handle_t> initFlashFATFs(FlashFATFsConfig const& config)
{
    esp_vfs_fat_mount_config_t fatConfig = {
        .format_if_mount_failed = true,
        .max_files = config.maxOpenFiles,
        .allocation_unit_size = 0,
        .disk_status_check_enable = false,
        .use_one_fat = false
    };
    wl_handle_t wlhandle;
    esp_err_t err = esp_vfs_fat_spiflash_mount_rw_wl(config.mountDir.c_str(), config.partitionName.c_str(), &fatConfig, &wlhandle);
    return make_pair(err, wlhandle);
}

esp_err_t unmountFlashFATFs(std::string basePath, wl_handle_t wlHandle)
{
    return esp_vfs_fat_spiflash_unmount_rw_wl(basePath.c_str(), wlHandle);
}

void setFirmwareCompatString(std::string firmwareCompat)
{
    sFWCompatStr = firmwareCompat;
}

ProductId getProductId()
{
    uint32_t pidInt = 0;
    esp_efuse_read_block(EFUSE_BLK3, (void*)&pidInt, 80, 8 * sizeof(pidInt));
    return (ProductId)pidInt;
}
std::string getSerialNumber()
{
    uint8_t serialNum[10];
    esp_efuse_read_block(EFUSE_BLK3, serialNum, 0, 8 * sizeof(serialNum));

    return emio::format("{}{:03}{}{}{}{:02}{:02}{:04}",
                            char(serialNum[0]),                 // product class char
                            serialNum[1] << 8 | serialNum[2],   // product number, 3 digits printed
                            char(serialNum[3]),                 // hardware revision char
                            char(serialNum[4]),                 // hardware variant char
                            char(serialNum[5]),                 // CM code char
                            serialNum[6],                       // build week, 2 digits printed
                            serialNum[7],                       // build year, 2 digits printed
                            (serialNum[8] << 8) | serialNum[9]  // sequence number, 4 digits printed
                        );
}

uint8_t getBoardRevision()
{
    uint8_t boardRevCharData[1];
    esp_efuse_read_block(EFUSE_BLK3, boardRevCharData, 24, 8 * sizeof(boardRevCharData));

    // board revision is 1-indexed (A = 1, B = 2, etc)
    return (uint8_t)((char)boardRevCharData[0] - 'A') + 1;
}

DeviceInfo getDeviceInfo()
{
    ProductId prodId = getProductId();
    return {
        .productId = prodId,
        .model = getModelName(prodId),
        .bluetoothName = getBluetoothName(prodId),
        .firmwareCompat = sFWCompatStr,
        .firmwareVersion = esp_app_get_description()->version,
        .serialNumber = getSerialNumber()
    };
}

}

}   // namespace electrosleuth

#ifdef __cplusplus
}
#endif