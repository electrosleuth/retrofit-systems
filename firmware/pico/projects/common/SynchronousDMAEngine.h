//
//  Created by Jay Coggin on 7/14/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "elog/elog.h"
#include "hardware/pio.h"
#include "hardware/dma.h"

#include <stdio.h>
#include <string.h>
#include <vector>
#include <memory>
#include <map>
#include <functional>

using namespace std;

class SynchronousDMAEngine;

static SynchronousDMAEngine* sSyncDMAEngine_IRQ0 = nullptr;
static SynchronousDMAEngine* sSyncDMAEngine_IRQ1 = nullptr;

// Allows for multiple in/out DMA channels that - in each DMA period - transmit a constant, integer number of words.
// A DMA "rearm" channel must complete after all other channels in a period. It's used to restart all channels for their next
// double-buffered period, plus calls up an IRQ to the app at each period completion, allowing the app to retrieve
// the latest completed buffer for each channel to refill or consume it.
class SynchronousDMAEngine
{
public:

    // the maximum number of Rx/Tx data channels we can support. RP2040 has 12 DMA channels,
    // and we need 4 of them internally for the triggering and double-buffering mechanism
    static constexpr uint8_t kMaxDataChannels = 8;

    // describes a channel of data to be sent or received
    struct DataChannel {

        // a unique identifier given by the client. Used to retrieve channel info at runtime (such as last completed buffer)
        uint8_t client_id;

        // the PIO instance and state machine associated with this channel
        PIO pio;
        uint pio_sm;

        // whether this channel is for transmitting or receiving
        bool is_tx;

        // the number of words per frame to be sent or received
        uint16_t words_per_frame;

        // true if the channel requires synchronized start/stop at runtime (to reload alternate PIO programs)
        bool requires_hot_swap;

        // (Tx Channels Only) the number of words to pre-fill the PIO's Tx FIFO with from the first frame
        // written before DMA starts (by calling writeInitialPrefillFrame()). This is useful so that Tx PIOs
        // still have data in their FIFOs to work from when a DMA period ends and the next transfer is waiting
        // to be rearmed by the rearm chain
        uint8_t num_tx_prefill_words;
    };

    struct Config {

        // to use one of the data channels as the rearm trigger, provide its client_id here
        // To use a dedicated PIO + DMA channel for rearming, set rearm_channel_client_id to -1 and provide pio_rearm and pio_sm_rearm
        int8_t rearm_channel_client_id;

        // The dedicated PIO and state machine to use for rearming all data channels, if used
        // Ignored if rearm_channel_client_id is not -1
        PIO pio_rearm;
        uint pio_sm_rearm;

        // The DMA IRQ number to use for this engine. RP2040 has 2 DMA IRQs, so options are 0 or 1
        uint8_t irq_num;

        // Number of DMA data channels
        uint8_t num_channels;
        uint16_t period_size_frames;
        bool enable_crc_channel;
        int8_t rearm_loop_dbg_pin;
        DataChannel channels[kMaxDataChannels];
        std::function<void()> onPeriodCompletion;
    };

    SynchronousDMAEngine(Config conf)
        : mConfig(conf)
    {
        assert(mConfig.num_channels <= kMaxDataChannels);

        // put our channel structs into the map
        for (uint8_t i = 0; i < mConfig.num_channels; i++) {
            mChannelMap[mConfig.channels[i].client_id] = mConfig.channels[i];
        }

        if (mConfig.irq_num == 0) {
            sSyncDMAEngine_IRQ0 = this;
        } else if (mConfig.irq_num == 0) {
            sSyncDMAEngine_IRQ1 = this;
        }
        mReloadValues.resize(2);

        // allocate all our internal DMA channels

        // we only allocate a dedicated rearm channel if a data channel is not being used as the rearm trigger
        if (mConfig.rearm_channel_client_id < 0) {
            mDMAC_Rearm = dma_claim_unused_channel(true);
        }
        mDMAC_Trig1_RegAddrSet = dma_claim_unused_channel(true);
        mDMAC_Trig2_RegValSet = dma_claim_unused_channel(true);
        mDMAC_Trig3_LoopCtl = dma_claim_unused_channel(true);
        if (mConfig.enable_crc_channel) {
            mDMAC_CRC = dma_claim_unused_channel(true);
        }

        if (mConfig.rearm_channel_client_id < 0) {
            // each frame from the rearm channel produces 1 word per frame, but the values themselves are not
            // used, so we can write to the same value continually, as long as we still maintain our double-buffering
            // so that we can tell where we are when the IRQ fires
            mRearmRxBuffer.resize(1);
            mRearmRxBufferPtr = &mRearmRxBuffer;
            addRearmRegisterAddressWrite(&dma_hw->ch[mDMAC_Rearm].al2_write_addr_trig, mRearmRxBuffer.bufferPtrs[0], mRearmRxBuffer.bufferPtrs[1]);
        }

        // if the client provided a debug pin, set it up for output
        if (mConfig.rearm_loop_dbg_pin >= 0) {
            gpio_init(mConfig.rearm_loop_dbg_pin);
            gpio_set_dir(mConfig.rearm_loop_dbg_pin, GPIO_OUT);
            gpio_put(mConfig.rearm_loop_dbg_pin, 0);

            mDebugGPIOMask = 1ul << mConfig.rearm_loop_dbg_pin;

            // our first entry in the reload list should be an entry to turn on the GPIO
            // addRearmRegisterValueWrite(&sio_hw->gpio_togl, mDebugGPIOMask, mDebugGPIOMask);
        }

        // loop over all channels - claim channel, allocate buffer, add to reg write list
        for (uint8_t i = 0; i < mConfig.num_channels; i++) {

            uint8_t clientId = mConfig.channels[i].client_id;
            mChannelCtxMap[clientId] = ChannelContext();
            mChannelCtxMap[clientId].channelNum = dma_claim_unused_channel(true);
            mChannelCtxMap[clientId].txPrefillCompliment = mConfig.channels[i].num_tx_prefill_words ? mConfig.channels[i].words_per_frame - mConfig.channels[i].num_tx_prefill_words : 0;
            mChannelCtxMap[clientId].buffer.resize(mConfig.period_size_frames * mConfig.channels[i].words_per_frame, mChannelCtxMap[clientId].txPrefillCompliment);
            mChannelCtxMap[clientId].txPrefillWrapAddr = mChannelCtxMap[clientId].buffer.bufferPtrs[1] + mConfig.channels[i].words_per_frame * mConfig.period_size_frames;
            uint32_t volatile* writeAddr = mConfig.channels[i].is_tx ? &dma_hw->ch[mChannelCtxMap[clientId].channelNum].al3_read_addr_trig : &dma_hw->ch[mChannelCtxMap[clientId].channelNum].al2_write_addr_trig;
            elogt("DMA client {}: buffer[0] = {}, buffer[1] = {}", clientId, static_cast<const void*>(mChannelCtxMap[clientId].buffer.bufferPtrs[0]), static_cast<const void*>(mChannelCtxMap[clientId].buffer.bufferPtrs[1]));
            addRearmRegisterAddressWrite(writeAddr, mChannelCtxMap[clientId].buffer.bufferPtrs[0], mChannelCtxMap[clientId].buffer.bufferPtrs[1]);
        }

        // if (mConfig.rearm_loop_dbg_pin >= 0) {
        //     // our last entry in the reload list should be an entry to turn off the GPIO
        //     addRearmRegisterValueWrite(&sio_hw->gpio_clr, mDebugGPIOMask, mDebugGPIOMask);
        // }

        finalizeRearmList();

        if (mConfig.rearm_channel_client_id < 0) {
            configureDedicatedRearmChannel();
        }
        configureTrigger1();
        configureTrigger2();
        configureTrigger3();
        if (mConfig.enable_crc_channel) {
            configureCRCChannel();
        }

        // configure all our data channels
        for (uint8_t i = 0; i < mConfig.num_channels; i++) {
            bool setupRearmTrigger = mConfig.rearm_channel_client_id >= 0 && mConfig.rearm_channel_client_id == mConfig.channels[i].client_id;
            if (setupRearmTrigger) {
                // save off our DMA channel that will be used for rearming for use in the IRQ
                mDMAC_Rearm = mChannelCtxMap[mConfig.channels[i].client_id].channelNum;
                mRearmRxBufferPtr = &mChannelCtxMap[mConfig.channels[i].client_id].buffer;
            }
            if (mConfig.channels[i].is_tx) {
                configurePIOTxChannel(mConfig.channels[i].pio, mConfig.channels[i].pio_sm, mChannelCtxMap[mConfig.channels[i].client_id].channelNum, i, setupRearmTrigger);
            } else {
                configurePIORxChannel(mConfig.channels[i].pio, mConfig.channels[i].pio_sm, mChannelCtxMap[mConfig.channels[i].client_id].channelNum, i, setupRearmTrigger);
            }
        }
    }

    // call during a DMA period completion callback to obtain the buffer that was just completed, meaning it was just finished
    // being consumed for Tx, or it was just finished being filled for Rx
    uint32_t* getLastCompletedBuffer(uint8_t client_idx)
    {
        assert(mChannelCtxMap.find(client_idx) != mChannelCtxMap.end());
        return mChannelCtxMap[client_idx].lastCompletedBuffer + mChannelCtxMap[client_idx].txPrefillCompliment;
    }

    uint32_t* getBuffer(uint8_t client_idx, uint8_t buffer_idx)
    {
        assert(mChannelCtxMap.find(client_idx) != mChannelCtxMap.end());
        return mChannelCtxMap[client_idx].buffer.bufferPtrs[buffer_idx] + mChannelCtxMap[client_idx].txPrefillCompliment;
    }

    void postProcessPrefilledChannel(uint8_t client_idx)
    {
        assert(mChannelMap.find(client_idx) != mChannelMap.end());
        if (mChannelCtxMap[client_idx].lastCompletedBuffer == mChannelCtxMap[client_idx].buffer.bufferPtrs[1]) {
            memcpy(mChannelCtxMap[client_idx].buffer.bufferPtrs[0],
                mChannelCtxMap[client_idx].txPrefillWrapAddr,
                mChannelCtxMap[client_idx].txPrefillCompliment * sizeof(uint32_t));
        }
    }

    void writeInitialPrefillFrame(uint8_t client_idx, uint32_t const* frameData)
    {
        assert(mChannelMap.find(client_idx) != mChannelMap.end());

        // take the first tx prefill number of words and put them in the PIO's Tx FIFO
        for (uint8_t i = 0; i < mChannelMap[client_idx].num_tx_prefill_words; i++) {
            pio_sm_put_blocking(mChannelMap[client_idx].pio, mChannelMap[client_idx].pio_sm, frameData[i]);
        }

        // put the remaining words at the start of the buffer
        memcpy(mChannelCtxMap[client_idx].buffer.bufferPtrs[0],
            frameData + mChannelMap[client_idx].num_tx_prefill_words,
            mChannelCtxMap[client_idx].txPrefillCompliment * sizeof(uint32_t));
    }

    void start()
    {
        dma_channel_start(mDMAC_Trig1_RegAddrSet);
    }

    uint32_t calculateCRC32(uint32_t const* data, uint32_t len)
    {
        // reset our sniff data
        dma_hw->sniff_data = 0;

        // update our read address
        dma_hw->ch[mDMAC_CRC].al1_read_addr = (uint32_t)data;

        // update the transfer count and trigger
        dma_hw->ch[mDMAC_CRC].al1_transfer_count_trig = len;

        // wait until the transfer completes
        while (dma_channel_is_busy(mDMAC_CRC)) {
            tight_loop_contents();
        }

        // once the transfer is complete, the CRC value will be in the sniff_data register
        return dma_hw->sniff_data;
    }

private:

    void addRearmRegisterAddressWrite(volatile uint32_t* regAddr, uint32_t* ptr0, uint32_t* ptr1)
    {
        addRearmRegisterValueWrite(regAddr, reinterpret_cast<uint32_t>(ptr0), reinterpret_cast<uint32_t>(ptr1));
    }

    void addRearmRegisterValueWrite(volatile uint32_t* regAddr, uint32_t val0, uint32_t val1)
    {
        // add the register address to write to to the addr list
        mWriteRegAddrList[mWriteRegEntryCount] = reinterpret_cast<uint32_t>(regAddr);

        // write the multi-DMA restart value to the list (the last value in the list will be modified to be a 0 later)
        mWriteRegRestartList[mWriteRegEntryCount] = (1 << mDMAC_Trig1_RegAddrSet);

        // add our two alternate values to write to the register
        mReloadValues[0].push_back(val0);
        mReloadValues[1].push_back(val1);

        mWriteRegEntryCount++;
    }

    void finalizeRearmList()
    {
        // static allocation of DMA buffers for alignment requires a max number of register writes set
        assert(mWriteRegEntryCount <= kMaxRegWriteEntries);

        // the number of actual register write entries we have, before padding to the next power of 2
        uint8_t const actualEntryCount = mWriteRegEntryCount;

        // get the next power of 2 above our count
        uint32_t rearmRegListLen = 1;
        while (rearmRegListLen < actualEntryCount) {
            rearmRegListLen <<= 1;
        }

        elogd("Num rearm registers to write: {}, list length: {}", actualEntryCount, rearmRegListLen);

        // pad the list with dummy values
        int i = actualEntryCount;
        while (i < rearmRegListLen) {
            addRearmRegisterAddressWrite(&mDummyRegister, &mDummyValue, &mDummyValue);
            i++;
        }

        // at this point mWriteRegEntryCount has now been padded to the next power of 2

        // the last value in the restart list should be 0 so that the rearm loop stops once we've set all registers for the current period
        mWriteRegRestartList[mWriteRegEntryCount - 1] = 0;

        // print the final list of hex values in reg pick addrs
        for (uint32_t i = 0; i < mWriteRegEntryCount; i++) {
            elogi("Regaddr {}: {:X}", i, mWriteRegAddrList[i]);
        }

        uint8_t regValFillCount = 0;

        // our list of values to write to the registers (mWriteRegValuesList) will be twice as long with mReloadValues[0] (plus pads) followed by mReloadValues[1] (plus pads)
        // insert the buffer at mReloadValues[0] onto the end of mWriteRegValuesList
        std::copy(mReloadValues[0].begin(), mReloadValues[0].end(), mWriteRegValuesList);

        regValFillCount = mReloadValues[0].size();

        // add the dummy value to the end of the list to get to our half-way point
        while (regValFillCount < actualEntryCount) {
            mWriteRegValuesList[regValFillCount++] = mDummyValue;
        }

        // insert the buffer at mReloadValues[1] onto the end of mWriteRegValuesList
        std::copy(mReloadValues[1].begin(), mReloadValues[1].end(), mWriteRegValuesList + regValFillCount);

        regValFillCount += mReloadValues[1].size();

        // and pad the rest of the list to the next power of 2
        while (regValFillCount < actualEntryCount * 2) {
            mWriteRegValuesList[regValFillCount++] = mDummyValue;
        }

        for (uint32_t i = 0; i < mWriteRegEntryCount * 2; i++) {
            elogt("Regval {}: {:X}", i, mWriteRegValuesList[i]);
        }
        for (uint32_t i = 0; i < mWriteRegEntryCount; i++) {
            elogt("Regrestart {}: {:X}", i, mWriteRegRestartList[i]);
        }

        elogt("RegAddr start: {:X}, value start: {:X}", (uint32_t)mWriteRegAddrList.data(), (uint32_t)mWriteRegValuesList.data());

        // this is no longer needed
        mReloadValues.clear();
    }

    uint8_t getPowerOf2(uint32_t val)
    {
        uint8_t shift = 0;
        while (val >>= 1) {
            shift++;
        }
        return shift;
    }


    void configureDedicatedRearmChannel()
    {
        // setup our rearm channel
        dma_channel_config dmaConf = dma_channel_get_default_config(mDMAC_Rearm);

        // always read from PIO Rx FIFO and write to our same buffer location for the whole period
        channel_config_set_read_increment(&dmaConf, false);
        channel_config_set_write_increment(&dmaConf, false);
        channel_config_set_transfer_data_size(&dmaConf, DMA_SIZE_32);
        channel_config_set_dreq(&dmaConf, pio_get_dreq(mConfig.pio_rearm, mConfig.pio_sm_rearm, false));

        // our rearm channel is what is chained to our trigger channels that restart DMA transfers on all the data channels again
        // since a special PIO program drives this channel and only pushes up its word for the frame _after_ everything else would complete, it ensures that this
        // channel will always finish last among all transfers, so we know that the trigger sequence will start new transfers on all
        // channels (writing to trigger registers is ignored if a transfer is still in progress). We chain this to the first trigger channel, RegAddrSet
        channel_config_set_chain_to(&dmaConf, mDMAC_Trig1_RegAddrSet);

        dma_channel_configure(mDMAC_Rearm,
            &dmaConf,
            nullptr,                                                // Initial write address set by initial trigger
            &mConfig.pio_rearm->rxf[mConfig.pio_sm_rearm],          // Reads from PIO Rx FIFO
            mConfig.period_size_frames,                             // 1 word per frame
            false                                                   // Don't start yet
        );

        // this is also the channel that trigger's our single DMA IRQ to callout to the client with the completed buffers
        if (mConfig.irq_num == 0) {
            dma_channel_set_irq0_enabled(mDMAC_Rearm, true);
            irq_set_exclusive_handler(DMA_IRQ_0, sDMATriggered_IRQ0);
            irq_set_enabled(DMA_IRQ_0, true);
        } else if (mConfig.irq_num == 1) {
            dma_channel_set_irq1_enabled(mDMAC_Rearm, true);
            irq_set_exclusive_handler(DMA_IRQ_1, sDMATriggered_IRQ1);
            irq_set_enabled(DMA_IRQ_1, true);
        }
    }

    void configureTrigger1()
    {
        dma_channel_config dmaConf = dma_channel_get_default_config(mDMAC_Trig1_RegAddrSet);

        // the RegPick channel read address should increment by a word each time
        channel_config_set_read_increment(&dmaConf, true);
        channel_config_set_transfer_data_size(&dmaConf, DMA_SIZE_32);

        // compute the number of bits to a 1 to the left to get to our power-of-2 address wrap size in bytes
        uint32_t regAddrWrapBits = getPowerOf2(mWriteRegEntryCount * sizeof(uint32_t));
        channel_config_set_ring(&dmaConf, false, regAddrWrapBits);

        // our write address should not increment
        channel_config_set_write_increment(&dmaConf, false);

        dma_channel_configure(mDMAC_Trig1_RegAddrSet,
            &dmaConf,
            &dma_hw->ch[mDMAC_Trig2_RegValSet].al2_write_addr_trig,
            mWriteRegAddrList,
            1,                          // transfer 1 word per trigger
            false
        );
    }

    void configureTrigger2()
    {
        dma_channel_config dmaConf = dma_channel_get_default_config(mDMAC_Trig2_RegValSet);

        // the RegMove channel read address increments and pulls from our mWriteRegValuesList 
        channel_config_set_read_increment(&dmaConf, true);
        channel_config_set_transfer_data_size(&dmaConf, DMA_SIZE_32);

        // compute the number of bits we need to shift a 1 to the left to get to our power-of-2 wrap size
        uint32_t regValWrapBits = getPowerOf2(mWriteRegEntryCount * 2 * sizeof(uint32_t));
        channel_config_set_ring(&dmaConf, false, regValWrapBits);

        // our write address should not increment
        channel_config_set_write_increment(&dmaConf, false);

        channel_config_set_chain_to(&dmaConf, mDMAC_Trig3_LoopCtl);

        dma_channel_configure(mDMAC_Trig2_RegValSet,
            &dmaConf,
            nullptr,                // initial write address set by trigger 1
            mWriteRegValuesList,
            1,
            false
        );
    }

    void configureTrigger3()
    {
        dma_channel_config dmaConf = dma_channel_get_default_config(mDMAC_Trig3_LoopCtl);

        // read address should increment by a word each time and copy our restart mask into the DMA restart trigger register.
        // This will cause trigger 1 to restart a transfer to set another register value until the very end of the list, where
        // no trigger happens and we wait for the DMA period to complete, which will trigger trigger 1
        channel_config_set_read_increment(&dmaConf, true);
        channel_config_set_transfer_data_size(&dmaConf, DMA_SIZE_32);

        // compute the number of bits we need to shift a 1 to the left to get to our power-of-2 wrap size
        uint32_t regRestartValWrapBits = getPowerOf2(mWriteRegEntryCount * sizeof(uint32_t));
        channel_config_set_ring(&dmaConf, false, regRestartValWrapBits);

        // our write address should not increment
        channel_config_set_write_increment(&dmaConf, false);

        dma_channel_configure(mDMAC_Trig3_LoopCtl,
            &dmaConf,
            &dma_hw->multi_channel_trigger,
            mWriteRegRestartList,
            1,
            false
        );
    }

    void configureCRCChannel()
    {
        dma_channel_config dmaConf = dma_channel_get_default_config(mDMAC_CRC);

        channel_config_set_read_increment(&dmaConf, true);
        channel_config_set_transfer_data_size(&dmaConf, DMA_SIZE_32);
        channel_config_set_write_increment(&dmaConf, false);

        dma_channel_configure(mDMAC_CRC,
            &dmaConf,
            &mCRCTransferDummyDest,             // transfer words to our dummy destination, just transferring causes the CRC to be calculated
            nullptr,                            // we don't know this until requested to calculate      
            1,
            false
        );

        // set sniffing enabled on this channel to calculate a CRC-16-CCITT
        dma_sniffer_enable(mDMAC_CRC, 0x2, true);
    }

    void configurePIOTxChannel(PIO pioNum, uint8_t pioSM, uint8_t dmaChannel, uint8_t chIdx, bool triggerRearm)
    {
        dma_channel_config dmaConf = dma_channel_get_default_config(dmaChannel);
        channel_config_set_read_increment(&dmaConf, true);
        channel_config_set_write_increment(&dmaConf, false);
        channel_config_set_transfer_data_size(&dmaConf, DMA_SIZE_32);
        channel_config_set_dreq(&dmaConf, pio_get_dreq(pioNum, pioSM, true));
        if (triggerRearm) {
            channel_config_set_chain_to(&dmaConf, mDMAC_Trig1_RegAddrSet);
        }
        dma_channel_configure(dmaChannel,
            &dmaConf,
            &pioNum->txf[pioSM],                                                    // Write to PIO Tx FIFO
            nullptr,                                                                // Initial read address set by initial trigger
            mConfig.channels[chIdx].words_per_frame * mConfig.period_size_frames,   // Number of transfers per DMA period
            false                                                                   // Don't start yet
        );

        if (triggerRearm) {
            // this is also the channel that trigger's our single DMA IRQ to callout to the client with the completed buffers
            if (mConfig.irq_num == 0) {
                dma_channel_set_irq0_enabled(dmaChannel, true);
                irq_set_exclusive_handler(DMA_IRQ_0, sDMATriggered_IRQ0);
                irq_set_enabled(DMA_IRQ_0, true);
            } else if (mConfig.irq_num == 1) {
                dma_channel_set_irq1_enabled(dmaChannel, true);
                irq_set_exclusive_handler(DMA_IRQ_1, sDMATriggered_IRQ1);
                irq_set_enabled(DMA_IRQ_1, true);
            }
        }
    }

    void configurePIORxChannel(PIO pioNum, uint8_t pioSM, uint8_t dmaChannel, uint8_t chIdx, bool triggerRearm)
    {
        dma_channel_config dmaConf = dma_channel_get_default_config(dmaChannel);
        channel_config_set_read_increment(&dmaConf, false);
        channel_config_set_write_increment(&dmaConf, true);
        channel_config_set_transfer_data_size(&dmaConf, DMA_SIZE_32);
        channel_config_set_dreq(&dmaConf, pio_get_dreq(pioNum, pioSM, false));
        if (triggerRearm) {
            channel_config_set_chain_to(&dmaConf, mDMAC_Trig1_RegAddrSet);
        }
        dma_channel_configure(dmaChannel,
            &dmaConf,
            nullptr,                                                                // Initial write address set by initial trigger
            &pioNum->rxf[pioSM],                                                    // Read from PIO Rx FIFO
            mConfig.channels[chIdx].words_per_frame * mConfig.period_size_frames,   // Number of transfers per DMA period
            false                                                                   // Don't start yet
        );

        if (triggerRearm) {
            // this is also the channel that trigger's our single DMA IRQ to callout to the client with the completed buffers
            if (mConfig.irq_num == 0) {
                dma_channel_set_irq0_enabled(dmaChannel, true);
                irq_set_exclusive_handler(DMA_IRQ_0, sDMATriggered_IRQ0);
                irq_set_enabled(DMA_IRQ_0, true);
            } else if (mConfig.irq_num == 1) {
                dma_channel_set_irq1_enabled(dmaChannel, true);
                irq_set_exclusive_handler(DMA_IRQ_1, sDMATriggered_IRQ1);
                irq_set_enabled(DMA_IRQ_1, true);
            }
        }
    }

    static void sDMATriggered_IRQ0()
    {
        // by the time this IRQ fires, the DMA trigger channels have already updated the registers for the next period
        // check our rearm channel write address to see where it's currently writing. If it's writing in the second half of the buffer,
        // the first half of all buffers just completed, otherwsie the second half just completed
        if ((uint32_t*)dma_hw->ch[sSyncDMAEngine_IRQ0->mDMAC_Rearm].write_addr >= sSyncDMAEngine_IRQ0->mRearmRxBufferPtr->bufferPtrs[1]) {
            for (uint8_t c = 0; c < sSyncDMAEngine_IRQ0->mConfig.num_channels; c++) {
                sSyncDMAEngine_IRQ0->mChannelCtxMap[sSyncDMAEngine_IRQ0->mConfig.channels[c].client_id].lastCompletedBuffer =
                    sSyncDMAEngine_IRQ0->mChannelCtxMap[sSyncDMAEngine_IRQ0->mConfig.channels[c].client_id].buffer.bufferPtrs[0];
            }
        } else {
            for (uint8_t c = 0; c < sSyncDMAEngine_IRQ0->mConfig.num_channels; c++) {
                sSyncDMAEngine_IRQ0->mChannelCtxMap[sSyncDMAEngine_IRQ0->mConfig.channels[c].client_id].lastCompletedBuffer =
                    sSyncDMAEngine_IRQ0->mChannelCtxMap[sSyncDMAEngine_IRQ0->mConfig.channels[c].client_id].buffer.bufferPtrs[1];
            }
        }
        sSyncDMAEngine_IRQ0->mConfig.onPeriodCompletion();

        // clear the interrupt
        dma_hw->ints0 = 1u << sSyncDMAEngine_IRQ0->mDMAC_Rearm;
    }

    static void sDMATriggered_IRQ1()
    {
        // by the time this IRQ fires, the DMA trigger channels have already updated the registers for the next period
        // check our rearm channel write address to see where it's currently writing. If it's writing in the second half of the buffer,
        // the first half of all buffers just completed, otherwsie the second half just completed
        if ((uint32_t*)dma_hw->ch[sSyncDMAEngine_IRQ1->mDMAC_Rearm].write_addr >= sSyncDMAEngine_IRQ1->mRearmRxBufferPtr->bufferPtrs[1]) {
            for (uint8_t c = 0; c < sSyncDMAEngine_IRQ1->mConfig.num_channels; c++) {
                sSyncDMAEngine_IRQ1->mChannelCtxMap[sSyncDMAEngine_IRQ1->mConfig.channels[c].client_id].lastCompletedBuffer =
                    sSyncDMAEngine_IRQ1->mChannelCtxMap[sSyncDMAEngine_IRQ1->mConfig.channels[c].client_id].buffer.bufferPtrs[0];
            }
        } else {
            for (uint8_t c = 0; c < sSyncDMAEngine_IRQ1->mConfig.num_channels; c++) {
                sSyncDMAEngine_IRQ1->mChannelCtxMap[sSyncDMAEngine_IRQ1->mConfig.channels[c].client_id].lastCompletedBuffer =
                    sSyncDMAEngine_IRQ1->mChannelCtxMap[sSyncDMAEngine_IRQ1->mConfig.channels[c].client_id].buffer.bufferPtrs[1];
            }
        }
        sSyncDMAEngine_IRQ1->mConfig.onPeriodCompletion();

        // clear the interrupt
        dma_hw->ints0 = 1u << sSyncDMAEngine_IRQ1->mDMAC_Rearm;
    }

    Config const mConfig;

    uint mDMAC_Rearm = -1;
    uint mDMAC_Trig1_RegAddrSet = -1;
    uint mDMAC_Trig2_RegValSet = -1;
    uint mDMAC_Trig3_LoopCtl = -1;
    uint mDMAC_CRC = -1;

    struct DMADoubleBuffer {
        vector<uint32_t> buffer;
        uint32_t* bufferPtrs[2];

        void resize(uint32_t dmaBufferSize, uint16_t extraLen = 0)
        {
            buffer.resize(dmaBufferSize * 2 + extraLen);
            bufferPtrs[0] = buffer.data();
            bufferPtrs[1] = buffer.data() + dmaBufferSize;

            clear();
        }

        void clear()
        {
            std::fill(buffer.begin(), buffer.end(), 0);
        }
    };

    struct ChannelContext {
        uint8_t channelNum = 0;
        DMADoubleBuffer buffer;
        uint32_t* lastCompletedBuffer = nullptr;
        uint8_t txPrefillCompliment = 0;
        uint32_t* txPrefillWrapAddr = nullptr;
    };
    std::map<uint8_t, DataChannel> mChannelMap;
    std::map<uint8_t, ChannelContext> mChannelCtxMap;

    DMADoubleBuffer mRearmRxBuffer;
    DMADoubleBuffer* mRearmRxBufferPtr;

    // the maximum number of register writes we can support at the end of a DMA period. Arbitrary, just affects size of buffers below
    // must be a power of 2
    static constexpr uint8_t kMaxRegWriteEntries = 16;

    // these buffers are read from by DMA and are configured to auto-wrap their read address
    // this means they need to be aligned to whatever the wrap size is so the address wrapping/masking works properly
    // also found that an additional x2 factor in the alignment size is needed, not sure why...
    uint32_t mWriteRegAddrList[kMaxRegWriteEntries]         __attribute__((aligned(kMaxRegWriteEntries * 2)));
    uint32_t mWriteRegValuesList[kMaxRegWriteEntries * 2]   __attribute__((aligned(kMaxRegWriteEntries * 4)));
    uint32_t mWriteRegRestartList[kMaxRegWriteEntries]      __attribute__((aligned(kMaxRegWriteEntries * 2)));

    uint8_t mWriteRegEntryCount = 0;
    uint32_t mDummyRegister;
    uint32_t mDummyValue;
    vector<vector<uint32_t>> mReloadValues;
    uint8_t mRegEntryCount = 0;
    uint32_t mCRCTransferDummyDest;

    uint32_t mDebugGPIOMask = 0;
};