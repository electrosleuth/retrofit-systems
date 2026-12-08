//
//  Created by Jay Coggin on 1/24/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <stdint.h>
#include <functional>
#include <math.h>
#include <stdio.h>
#include <assert.h>

#define WM8904_I2C_ADDR 0x1a

// register addresses
#define WM8904_REG_SWRESET              0x00
#define WM8904_REG_BIASCTL0             0x04
#define WM8904_REG_VMIDCTL0             0x05
#define WM8904_REG_MICBIASCTL0          0x06
#define WM8904_REG_PWRMGMT0             0x0C
#define WM8904_REG_PWRMGMT3             0x0F
#define WM8904_REG_PWRMGMT6             0x12
#define WM8904_REG_CLKRATE0             0x14
#define WM8904_REG_CLKRATE1             0x15
#define WM8904_REG_CLKRATE2             0x16
#define WM8904_REG_AIFACE0              0x18
#define WM8904_REG_AIFACE1              0x19
#define WM8904_REG_DACDIGI1             0x21
#define WM8904_REG_ANLEFTIN0            0x2C
#define WM8904_REG_ANRIGHTIN0           0x2D
#define WM8904_REG_ANLEFTIN1            0x2E
#define WM8904_REG_ANRIGHTIN1           0x2F
#define WM8904_REG_ANLEFTOUT2           0x3B
#define WM8904_REG_ANRIGHTOUT2          0x3C
#define WM8904_REG_DCSERVO0             0x43
#define WM8904_REG_DCSERVO1             0x44
#define WM8904_REG_ANLINEOUT0           0x5E
#define WM8904_REG_CHGPUMP0             0x62
#define WM8904_REG_CLASSW               0x68
#define WM8904_REG_WRITESEQ0            0x6C
#define WM8904_REG_WRITESEQ1            0x6D
#define WM8904_REG_WRITESEQ2            0x6E
#define WM8904_REG_WRITESEQ3            0x6F
#define WM8904_REG_WRITESEQ4            0x70
#define WM8904_REG_NOOP                 0xFF

// Cirrus Logic WM8904 stereo audio codec with ground-centered line & headphone outputs

enum class WM8904Input {
    line1,
    line2,
};

enum class WM8904InputPGAGain {
    _m1p5dB,
    _0dB,
    _3p2dB,
    _4p8dB,
    _6dB,
    _9p2dB
};

template <uint32_t SAMPLE_RATE,
            uint16_t MCLK_TO_FS_RATIO,
            uint8_t BIT_DEPTH,
            WM8904Input DEFAULT_INPUT,
            WM8904InputPGAGain DEFAULT_INPUT_PGA_GAIN,
            int8_t DAC_DIGITAL_VOL_DB,
            void (*DELAY_US)(uint32_t),
            void (*WRITE_I2C)(uint8_t, uint16_t),
            uint16_t (*READ_I2C)(uint8_t)>
class WM8904
{
public:

    static constexpr bool USE_SEQUENCER = true;

    // Assumed configuration:
    //   - MCLK supplied and used as SYSCLK source
    //   - MCLK may not be present until start() is called
    //   - I2S audio format
    //   - stereo ADC and DAC will be used
    //   - single-ended line inputs
    //   - single-ended output to line outputs
    void init()
    {
        // reset to default register values
        WRITE_I2C(WM8904_REG_SWRESET, 0);
        DELAY_US(10e3);

        uint16_t regVal = 0;

        // determine CLK_SYS_RATE register value
        switch (MCLK_TO_FS_RATIO) {
            case 64: regVal = 0x00; break;
            case 128: regVal = 0x01; break;
            case 192: regVal = 0x02; break;
            case 256: regVal = 0x03; break;
            case 384: regVal = 0x04; break;
            case 512: regVal = 0x05; break;
            case 768: regVal = 0x06; break;
            case 1024: regVal = 0x07; break;
            case 1408: regVal = 0x08; break;
            case 1536: regVal = 0x09; break;
            default: assert(0);
        }
        // shift CLK_SYS_RATE into position [13:10]
        regVal <<= 10;

        // determine SAMPLE_RATE register value
        switch (SAMPLE_RATE) {
            case 8000: regVal |= 0x00; break;
            case 11025:
            case 12000: regVal |= 0x01; break;
            case 16000: regVal |= 0x02; break;
            case 22050:
            case 24000: regVal |= 0x03; break;
            case 32000: regVal |= 0x04; break;
            case 44100:
            case 48000: regVal |= 0x05; break;
            default: assert(0);
        }
        WRITE_I2C(WM8904_REG_CLKRATE1, regVal);

        // determine AIF_WL register value
        regVal = 0;
        switch (BIT_DEPTH) {
            case 16: regVal = 0x00; break;
            case 20: regVal = 0x01; break;
            case 24: regVal = 0x02; break;
            case 32: regVal = 0x03; break;
            default: assert(0);
        }
        // shift the bit depth into position [3:2] and set the audio interface format to I2S
        regVal <<= 2;
        regVal |= 0x02;
        WRITE_I2C(WM8904_REG_AIFACE1, regVal);

        // // LINEOUTL_RMV_SHORT = 1, LINEOUTR_RMV_SHORT = 1
        // WRITE_I2C(WM8904_REG_ANLINEOUT0, 0x88);
        // DELAY_US(562);
    }

    void start()
    {
        // DELAY_US(100e3);

        // CLK_SYS_ENA = 1
        WRITE_I2C(WM8904_REG_CLKRATE2, 0x04);

        if constexpr (USE_SEQUENCER) {
            triggerStartupSequence();
        } else {

            printf("### Not using WM8904 write sequencer\n");
            // ISEL = 10b, BIAS_EN = 0
            WRITE_I2C(WM8904_REG_BIASCTL0, 0x1A);

            // VMID_BUF_ENA = 1, VMID_RES = 11, VMID_ENA = 1
            WRITE_I2C(WM8904_REG_VMIDCTL0, 0x47);
            DELAY_US(100e3);

            // VMID_RES = 01
            WRITE_I2C(WM8904_REG_VMIDCTL0, 0x43);
            DELAY_US(562);

            // BIAS_ENA = 1
            WRITE_I2C(WM8904_REG_BIASCTL0, 0x09);
            DELAY_US(562);

            // INL_ENA = 1, INR_ENA = 1
            // WRITE_I2C(WM8904_REG_PWRMGMT0, 0x03);
            // DELAY_US(562);

            // LINEOUTL_PGA_ENA = 1, LINEOUTR_PGA_ENA = 1
            WRITE_I2C(WM8904_REG_PWRMGMT3, 0x03);
            DELAY_US(562);

            // CLK_SYS_ENA = 1, CLK_DSP_ENA = 1
            WRITE_I2C(WM8904_REG_CLKRATE2, 0x06);
            DELAY_US(562);

            // DACL_ENA = 1, DACR_ENA = 1
            WRITE_I2C(WM8904_REG_PWRMGMT6, 0x0C);
            DELAY_US(3500);

            // CP_ENA = 1
            WRITE_I2C(WM8904_REG_CHGPUMP0, 0x01);
            DELAY_US(5000);

            // NOT enabling CP_DYN_PWR as it causes distortions with certain audio content
            // CP_DYN_PWR = 1
            // WRITE_I2C(WM8904_REG_CLASSW, 0x01);
            // DELAY_US(10e3);

            // BEGIN LINE OUT ENABLE SEQUENCE

            // LINEOUTL_ENA = 1, LINEOUTR_ENA = 1
            WRITE_I2C(WM8904_REG_ANLINEOUT0, 0x11);
            DELAY_US(562);

            // LINEOUTL_ENA_DLY = 1, LINEOUTR_ENA_DLY = 1
            WRITE_I2C(WM8904_REG_ANLINEOUT0, 0x33);
            DELAY_US(562);

            // DCS_ENA_CHAN_3 = 1, DCS_ENA_CHAN_2 = 1
            WRITE_I2C(WM8904_REG_DCSERVO0, 0x0C);
            DELAY_US(562);

            // trigger the DC servo startup measurement sequence
            // DCS_TRIG_STARTUP_3 = 1, DCS_TRIG_STARTUP_2 = 1
            WRITE_I2C(WM8904_REG_DCSERVO1, 0x0C);

            // wait for the DC servo to complete its startup calibration to remove any DC offset
            // TODO this could be faster by polling the DCS_STARTUP_COMPLETE bits
            DELAY_US(256500);

            // LINEOUTL_ENA_OUTP = 1, LINEOUTR_ENA_OUTP = 1
            WRITE_I2C(WM8904_REG_ANLINEOUT0, 0x77);
            DELAY_US(562);

            // LINEOUTL_RMV_SHORT = 1, LINEOUTR_RMV_SHORT = 1
            WRITE_I2C(WM8904_REG_ANLINEOUT0, 0xFF);
            DELAY_US(562);

            // LINE OUT ENABLE SEQUENCE COMPLETE

            // TODO uncommenting this causes write fails to the thing after it
            // DACL_ENA = 1, DACR_ENA = 1, ADCL_ENA = 1, ADCR_ENA = 1
            // WRITE_I2C(WM8904_REG_PWRMGMT6, 0x0F);
            // DELAY_US(10000);

            // LINMUTE = 0, LIN_VOL = 0dB
            WRITE_I2C(WM8904_REG_ANLEFTIN0, getInputPGAGainBits(DEFAULT_INPUT_PGA_GAIN));
            DELAY_US(562);

            // RINMUTE = 0, RIN_VOL = 0dB
            WRITE_I2C(WM8904_REG_ANRIGHTIN0, getInputPGAGainBits(DEFAULT_INPUT_PGA_GAIN));
            DELAY_US(3500);

            // setDigitalVol(DAC_DIGITAL_VOL_DB);
    
            // DAC_UNMUTE_RAMP = 1, DAC_OSR128 = 1, DAC_MUTE = 0
            WRITE_I2C(WM8904_REG_DACDIGI1, 0x240);
        }

    }

    void setDigitalVol(int8_t dacDigitalVoldB)
    {
        if (dacDigitalVoldB < -57) dacDigitalVoldB = -57;
        if (dacDigitalVoldB > 6) dacDigitalVoldB = 6;
        uint8_t volBits = (dacDigitalVoldB + 57);

        WRITE_I2C(WM8904_REG_ANLEFTOUT2, volBits);
        WRITE_I2C(WM8904_REG_ANRIGHTOUT2, volBits | 0x80);   // OR with volume update flag to trigger simultaneous left & right updates
    }

    void selectADCSource(WM8904Input input)
    {
        // for single-ended input, L_IP_SEL_N and R_IP_SEL_N are the only bits that matter for selection (inverting input), leave others as default
        // switch (input) {
        //     case Input::line1:
        //         WRITE_I2C(WM8904_REG_ANLEFTIN1, 0x04);
        //         WRITE_I2C(WM8904_REG_ANRIGHTIN1, 0x04);
        //         break;
        //     case Input::line2:
        //         WRITE_I2C(WM8904_REG_ANLEFTIN1, 0x14);
        //         WRITE_I2C(WM8904_REG_ANRIGHTIN1, 0x14);
        //         break;
        // }
    }

private:

    void modifyWriteSequenceInstruction(uint8_t wseqIndex, uint8_t regAddr, uint8_t startBit, uint8_t dataWidth, uint8_t data, uint8_t postDelay, bool eos)
    {
        // set the address of the write sequence index we want to modify (OR with 0x100 to keep write sequencer enabled)
        WRITE_I2C(WM8904_REG_WRITESEQ0, 0x100 | wseqIndex);

        // set WSEQ_DATA_WIDTH field
        uint16_t regVal = (dataWidth - 1) << 12;

        // set WSEQ_DATA_START field
        regVal |= (startBit << 8);

        // set the target register address, WSEQ_ADDR
        regVal |= regAddr;

        // write the modified instruction
        WRITE_I2C(WM8904_REG_WRITESEQ1, regVal);

        // now create the regVal for WM8904_REG_WRITESEQ1
        // set WSEQ_EOS
        regVal = eos << 14;

        // set WSEQ_DELAY
        regVal |= (postDelay << 8);

        // set WSEQ_DATA
        regVal |= data;

        // write the modified instruction
        WRITE_I2C(WM8904_REG_WRITESEQ2, regVal);
    }

    void triggerStartupSequence()
    {
        // enable the write sequencer
        WRITE_I2C(WM8904_REG_WRITESEQ0, 0x100);

        // modify default startup sequence for our use case:
        //   - No headphone output
        //   - Enable ADCs
        //                              ctlndex regAddr                 startBit    dataWidth   data    postDelay   eos
        // INL_ENA = 1, INR_ENA = 1
        modifyWriteSequenceInstruction( 4,      WM8904_REG_PWRMGMT0,    0,          2,          0x3,    0,          false);

        // DACL_ENA = 1, DACR_ENA = 1, ADCL_ENA = 1, ADCR_ENA = 1
        modifyWriteSequenceInstruction( 7,      WM8904_REG_PWRMGMT6,    0,          4,          0xF,    5,          false);

        modifyWriteSequenceInstruction( 9,      WM8904_REG_NOOP,        0,          1,          0,      0,          false);

        // Remove heaphone related stuff
        modifyWriteSequenceInstruction( 12,     WM8904_REG_NOOP,        0,          1,          0,      0,          false);
        modifyWriteSequenceInstruction( 14,     WM8904_REG_NOOP,        0,          1,          0,      0,          false);

        // DCS_ENA_CHAN_3 = 1, DCS_ENA_CHAN_2 = 1, only line out
        modifyWriteSequenceInstruction( 16,     WM8904_REG_DCSERVO0,    2,          2,          0x3,    0,          false);

        // DCS_TRIG_STARTUP_3 = 1, DCS_TRIG_STARTUP_2 = 1, only line out
        modifyWriteSequenceInstruction( 17,     WM8904_REG_DCSERVO1,    2,          2,          0x3,    0xC,        false);

        // set ADC PGA gains and unmute in previous HPL enable slots
        modifyWriteSequenceInstruction( 19,     WM8904_REG_ANLEFTIN0,   0,          8,
                                                        getInputPGAGainBits(DEFAULT_INPUT_PGA_GAIN),    0,          false);
        modifyWriteSequenceInstruction( 21,     WM8904_REG_ANRIGHTIN0,   0,         8,
                                                        getInputPGAGainBits(DEFAULT_INPUT_PGA_GAIN),    0,          false);

        // remove end of sequence flag from this instruction
        modifyWriteSequenceInstruction( 22,     WM8904_REG_ANLINEOUT0,  0,          8,          0xFF,   0,          false);

        // unmute DAC and set for high-quality oversampling to end, DAC_OSR128 = 1, DAC_MUTE = 0
        modifyWriteSequenceInstruction( 23,     WM8904_REG_DACDIGI1,    0,          8,          0x40,   0,          true);

        // start it
        WRITE_I2C(WM8904_REG_WRITESEQ3, 0x100);

        // uint16_t busyReg = READ_I2C(WM8904_REG_WRITESEQ4);
        // while (busyReg & 0x1) {
        //     printf("Codec sequencer busy on step %d\n", busyReg >> 4);
        //     DELAY_US(20000);
        //     busyReg = READ_I2C(WM8904_REG_WRITESEQ4);
        // }
        // printf("Finished sequence on step %d\n", busyReg >> 4);
    }

    static uint8_t getInputPGAGainBits(WM8904InputPGAGain gain)
    {
        switch (gain) {
            case WM8904InputPGAGain::_m1p5dB: return 0x00;
            case WM8904InputPGAGain::_0dB: return 0x05;
            case WM8904InputPGAGain::_3p2dB: return 0x0D;
            case WM8904InputPGAGain::_6dB: return 0x12;
            case WM8904InputPGAGain::_9p2dB: return 0x16;
            default: assert(0);
        }
    }
};