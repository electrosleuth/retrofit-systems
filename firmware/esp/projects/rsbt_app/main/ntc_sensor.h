//
//  ntc_sensor.h
//
//  Created by Jay Coggin on 12/4/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include <stdint.h>

#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_continuous.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

template<uint8_t GPIO_PIN>
class NTCSensor
{
public:
    void init()
    {
        adc_unit_t ntcADCUnit;
        adc_continuous_io_to_channel(GPIO_PIN, &ntcADCUnit, &mNTCADCChannel);

        adc_atten_t atten = ADC_ATTEN_DB_6;
        adc_bitwidth_t bitwidth = ADC_BITWIDTH_12;

        adc_oneshot_unit_init_cfg_t init_config2 = {
            .unit_id = ntcADCUnit,
            .clk_src = ADC_RTC_CLK_SRC_DEFAULT,
            .ulp_mode = ADC_ULP_MODE_DISABLE,
        };
        ESP_ERROR_CHECK(adc_oneshot_new_unit(&init_config2, &mNTCADCHandle));

        adc_oneshot_chan_cfg_t chan_conf = {
            .atten = atten,
            .bitwidth = bitwidth,
        };
        ESP_ERROR_CHECK(adc_oneshot_config_channel(mNTCADCHandle, mNTCADCChannel, &chan_conf));

#if ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
        adc_cali_line_fitting_config_t cali_config = {
            .unit_id = ntcADCUnit,
            .atten = atten,
            .bitwidth = bitwidth,
            .default_vref = 3300,
        };
        ESP_ERROR_CHECK(adc_cali_create_scheme_line_fitting(&cali_config, &mNTCADCCaliHandle));
#endif
    }

    int32_t read_temp_mC()
    {
        static constexpr float VREF = 3.3;

        // attributes of voltage divider
        static constexpr float SERIES_RESISTOR = 10000.0;

        // attributes of NTC thermistor
        static constexpr float NOMINAL_RESISTANCE = 10e3;
        static constexpr float NOMINAL_TEMPERATURE = 25.0;
        static constexpr float BETA = 3455.f;   // B25/100 value

        int raw_value, voltage_mV;
        esp_err_t err = adc_oneshot_read(mNTCADCHandle, mNTCADCChannel, &raw_value);
        err = adc_cali_raw_to_voltage(mNTCADCCaliHandle, raw_value, &voltage_mV);

        if (err != ESP_OK) {
            return INT32_MIN;
        }

        float voltage = voltage_mV / 1000.0;
        float resistance = (SERIES_RESISTOR * voltage) / (VREF - voltage);

        // Steinhart-Hart equation (simplified)
        float temperature_K = 1.0 / ((1.0 / (NOMINAL_TEMPERATURE + 273.15)) +
                                (std::log(resistance / NOMINAL_RESISTANCE) / BETA));

        float temp_C = temperature_K - 273.15;

        CRLogDebug("NTC", "NTC Temp: raw = {}, voltage = {:.2f} V, resistance = {:.2f} Ohms, temp = {:.2f} C", raw_value, voltage, resistance, temp_C);

        // Convert from Kelvin to milli-Celsius
        return temp_C * 1000;
    }

private:
    adc_channel_t mNTCADCChannel;
    adc_oneshot_unit_handle_t mNTCADCHandle;
    adc_cali_handle_t mNTCADCCaliHandle;
};