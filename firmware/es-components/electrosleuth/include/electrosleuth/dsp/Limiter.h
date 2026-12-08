//
//  Limiter.h
//
//  Created by Jay Coggin on 9/25/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#if CONFIG_IDF_TARGET_ESP32
#include "sause/ESP32Allocators.h"
#else
#define intram_vector std::vector
#endif

#include "esp_dsp.h"
#include "../utility/CircularBuffer.h"
#include <stdint.h>

namespace es {

// PeakHold and ExponentialRelease classes below are from https://signalsmith-audio.co.uk/writing/2022/limiter/
// with small changes for internal RAM allocation on ESP32

/** Peak-hold filter.
	\diagram{peak-hold.svg}
	
	The size is variable, and can be changed instantly with `.set()`, or by using `.push()`/`.pop()` in an unbalanced way.

	This has complexity O(1) every sample when the length remains constant (balanced `.push()`/`.pop()`, or using `filter(v)`), and amortised O(1) complexity otherwise.  To avoid allocations while running, it pre-allocates a vector (not a `std::deque`) which determines the maximum length.
*/
template<typename Sample>
class PeakHold {
	static constexpr Sample lowest = std::numeric_limits<Sample>::lowest();
	int bufferMask;
	intram_vector<Sample> buffer;
	int backIndex = 0, middleStart = 0, workingIndex = 0, middleEnd = 0, frontIndex = 0;
	Sample frontMax = lowest, workingMax = lowest, middleMax = lowest;
	
public:
	PeakHold(int maxLength) {
		resize(maxLength);
	}
	int size() {
		return frontIndex - backIndex;
	}
	void resize(int maxLength) {
		int bufferLength = 1;
		while (bufferLength < maxLength) bufferLength *= 2;
		buffer.resize(bufferLength);
		bufferMask = bufferLength - 1;
		
		frontIndex = backIndex + maxLength;
		reset();
	}
	void reset(Sample fill=lowest) {
		int prevSize = size();
		buffer.assign(buffer.size(), fill);
		frontMax = workingMax = middleMax = lowest;
		middleEnd = workingIndex = frontIndex = 0;
		middleStart = middleEnd - (prevSize/2);
		backIndex = frontIndex - prevSize;
	}
	/** Sets the size immediately.
	Must be `0 <= newSize <= maxLength` (see constructor and `.resize()`).
	
	Shrinking doesn't destroy information, and if you expand again (with `preserveCurrentPeak=false`), you will get the same output as before shrinking.  Expanding when `preserveCurrentPeak` is enabled is destructive, re-writing its history such that the current output value is unchanged.*/
	void set(int newSize, bool preserveCurrentPeak=false) {
		while (size() < newSize) {
			Sample &backPrev = buffer[backIndex&bufferMask];
			--backIndex;
			Sample &back = buffer[backIndex&bufferMask];
			back = preserveCurrentPeak ? backPrev : std::max(back, backPrev);
		}
		while (size() > newSize) {
			pop();
		}
	}
	
	void push(Sample v) {
		buffer[frontIndex&bufferMask] = v;
		++frontIndex;
		frontMax = std::max(frontMax, v);
	}
	void pop() {
		if (backIndex == middleStart) {
			// Move along the maximums
			workingMax = lowest;
			middleMax = frontMax;
			frontMax = lowest;

			int prevFrontLength = frontIndex - middleEnd;
			int prevMiddleLength = middleEnd - middleStart;
			if (prevFrontLength <= prevMiddleLength + 1) {
				// Swap over simply
				middleStart = middleEnd;
				middleEnd = frontIndex;
				workingIndex = middleEnd;
			} else {
				// The front is longer than the middle - only happens if unbalanced
				// We don't move *all* of the front over, keeping half the surplus in the front
				int middleLength = (frontIndex - middleStart)/2;
				middleStart = middleEnd;
				middleEnd += middleLength;

				// Working index is close enough that it will be finished by the time the back is empty
				int backLength = middleStart - backIndex;
				int workingLength = std::min(backLength, middleEnd - middleStart);
				workingIndex = middleStart + workingLength;

				// Since the front was not completely consumed, we re-calculate the front's maximum
				for (int i = middleEnd; i != frontIndex; ++i) {
					frontMax = std::max(frontMax, buffer[i&bufferMask]);
				}
				// The index might not start at the end of the working block - compute the last bit immediately
				for (int i = middleEnd - 1; i != workingIndex - 1; --i) {
					buffer[i&bufferMask] = workingMax = std::max(workingMax, buffer[i&bufferMask]);
				}
			}

			// Is the new back (previous middle) empty? Only happens if unbalanced
			if (backIndex == middleStart) {
					// swap over again (front's empty, no change)
				workingMax = lowest;
				middleMax = frontMax;
				frontMax = lowest;
				middleStart = workingIndex = middleEnd;

				if (backIndex == middleStart) {
					--backIndex; // Only happens if you pop from an empty list - fail nicely
				}
			}
			
			buffer[frontIndex&bufferMask] = lowest; // In case of length 0, when everything points at this value
		}

		++backIndex;
		if (workingIndex != middleStart) {
			--workingIndex;
			buffer[workingIndex&bufferMask] = workingMax = std::max(workingMax, buffer[workingIndex&bufferMask]);
		}
	}
	Sample read() {
		Sample backMax = buffer[backIndex&bufferMask];
		return std::max(backMax, std::max(middleMax, frontMax));
	}
	
	// For simple use as a constant-length filter
	Sample operator ()(Sample v) {
		push(v);
		pop();
		return read();
	}
};

struct ExponentialRelease {
	float releaseSlew;
	float output = 1;
	
	ExponentialRelease(float releaseSamples) {
		// The exact value is `1 - exp(-1/releaseSamples)`
		// but this is a decent approximation
		releaseSlew = 1/(releaseSamples + 1);
	}
	
	float step(float input) {
		// Move towards input
		output += (input - output)*releaseSlew;
		output = std::min(output, input);
		return output;
	}
};

// Implements an efficient moving average or box filter. Order parameter allows the overall filter length to be split equally
// into multiple smaller moving averages for smoother changing without additional delay.
class BoxFilter
{
public:
	struct Config {
		uint32_t filterLen = 256;
		uint8_t order = 1;
	};

	BoxFilter(Config const& config)
		: mConfig(config)
		, mSubFilterLen(config.filterLen / config.order)
		, mDelayBuffers(config.order, intram_vector<float>(mSubFilterLen - 1, 0.f))
		, mScaleFactor(1.f / (float)mSubFilterLen)
	{

	}

	void process(float* ioBuffer, uint16_t numFrames, float* scratch, uint16_t scratchSize)
	{
		uint16_t maxFramesPerBlock = mSubFilterLen - 1;
		assert(scratchSize >= mSubFilterLen + maxFramesPerBlock);

		for (uint8_t sf = 0; sf < mConfig.order; sf++) {

			uint16_t numFramesLeft = numFrames;
			uint16_t offset = 0;

			while (numFramesLeft) {
				uint16_t numFramesToProcess = std::min(numFramesLeft, maxFramesPerBlock);

				// We exploit 2 facts here to be fast:
				// - we're doing block-based processing
				// - all FIR coefficients for a box filter are the same (= 1/len)
				// Because of these, we can save on MAC operations by computing one portion that goes backwards (into our delay buffers),
				// and another portion that goes forward (into our new samples passed in). By moving reverse & forwards from "now", we can
				// compute the MACs of all possible ranges extending away from now in one pass each, then just sum the appropriate forward and
				// reverse sub-sums and apply scaling to get our final output.

				float reverseSum = 0.f;
				float* pReverseSumBuffer = scratch;
				float* pTotalSumBuffer = scratch + mSubFilterLen;

				// compute reverse sum of history buffer and write to scratch
				for (int16_t s = mDelayBuffers[sf].size() - 1; s >= 0; s--) {
					reverseSum += mDelayBuffers[sf][s];
					pReverseSumBuffer[s] = reverseSum;
				}

				float forwardSum = 0.f;
				for (uint16_t f = 0; f < numFramesToProcess; f++) {
					forwardSum += ioBuffer[offset + f];
					pTotalSumBuffer[f] = forwardSum + pReverseSumBuffer[f];
					// printf("Total sum f=%d = %.4f\n", f, pTotalSumBuffer[f]);
				}

				// shift old data left in our history buffer
				uint32_t transitionPoint = mSubFilterLen - numFramesToProcess - 1;
				for (uint16_t s = 0; s < transitionPoint; s++) {
					mDelayBuffers[sf][s] = mDelayBuffers[sf][s + numFramesToProcess];
				}
				// printf("LEN= %d NFL= %d, THISTIME = %d TP = %d\n", mConfig.filterLen, numFramesLeft, numFramesToProcess, transitionPoint);
				// shift new data into our history buffer
				uint16_t i = 0;
				for (uint16_t s = transitionPoint; s < transitionPoint + numFramesToProcess; s++) {
					mDelayBuffers[sf][s] = ioBuffer[offset + i];
					i++;
				}

				// copy our total sum buffer into our output buffer
				for (uint16_t f = 0; f < numFramesToProcess; f++) {
					ioBuffer[offset + f] = pTotalSumBuffer[f] * mScaleFactor;
					// printf("Scaled sum f=%d = %.4f\n", f, ioBuffer[offset + f]);
				}

				offset += numFramesToProcess;
				numFramesLeft -= numFramesToProcess;
			}
		}
	}

private:
	Config const mConfig;
	uint16_t mSubFilterLen;
	intram_vector<intram_vector<float>> mDelayBuffers;
	float mScaleFactor = 1.f;
};

template <typename T>
class DelayLine
{
public:
    struct Config {
        uint32_t delaySamples;
        uint32_t blockSize;
    };
    DelayLine(Config const conf)
        : mConfig(conf)
    {
        mBuffer = intram_make_unique<CircularBuffer<T, ESP32InternalMemoryAllocator<T>>>(1, conf.delaySamples + conf.blockSize);
        reset();
    }

    void reset()
    {
        mBuffer->clear();
        std::vector<T> initialZeros(mConfig.delaySamples, 0);
        T* inData[1];
        inData[0] = initialZeros.data();
        mBuffer->writeWithNonBlockingPolicy(mConfig.delaySamples, inData);
    }

    void process(T const* in, T* out, uint32_t numFrames)
    {
        T* pOut[1];
        pOut[0] = out;
        mBuffer->read(numFrames, pOut);

        T const* pIn[1];
        pIn[0] = in;
        mBuffer->writeWithNonBlockingPolicy(numFrames, pIn);
    }

private:
    Config const mConfig;
    std::unique_ptr<CircularBuffer<T, ESP32InternalMemoryAllocator<T>>> mBuffer;
};

// Implements a stereo limiter similar to the one described here: https://signalsmith-audio.co.uk/writing/2022/limiter/
// It initially started as the signalsmith limiter, and we still use the SS peakhold class above, but have modified it
// for stereo and to be more performant for block-based processing (optimized box filter, delay lines, gain application, etc)
class StereoLimiter
{
public:
    struct Config
    {
        uint32_t sampleRateHz = 48000;
		uint32_t blockSize = 384;

        float thresholddB = -0.1f;
        float attackTimeMs = 5.f;
        float holdTimeMs = 10.f;
        float releaseTimeMs = 20.f;
    };

    StereoLimiter(Config const& conf)
        : mAttackSamples(conf.attackTimeMs * 0.001 * conf.sampleRateHz)
		, mRelease(conf.releaseTimeMs * 0.001 * conf.sampleRateHz)
		, mFilter(BoxFilter::Config({
			.filterLen = mAttackSamples,
			.order = 2
		}))
		, mDelayL(DelayLine<float>::Config({
			.delaySamples = mAttackSamples,
			.blockSize = conf.blockSize
		}))
		, mDelayR(DelayLine<float>::Config({
			.delaySamples = mAttackSamples,
			.blockSize = conf.blockSize
		}))
    {
        mGainLimitLin = powf(10.f, conf.thresholddB / 20.f);
		uint32_t holdSamples = conf.holdTimeMs * 0.001 * (float)conf.sampleRateHz;

		mPeakHold.resize(mAttackSamples + holdSamples);
    }

	void process(float** ioStereo, uint16_t numFrames, float* scratch, uint16_t scratchSize, float* outGains = nullptr)
	{
		assert(scratchSize >= numFrames * 2);
		for (uint16_t i = 0; i < numFrames; ++i) {

			// get the max abs of either of the channels for this frame, which determines what our min gain would need to be
			float absV = std::max(std::abs(ioStereo[0][i]), std::abs(ioStereo[1][i]));

			// compute the moving minimum hold + release of the gain required to stay below our thresh
			scratch[i] = getMovingMinGain(absV);
		}

		// smooth the gain curve through our moving-average box filter (2nd order)
		mFilter.process(scratch, numFrames, scratch + numFrames, scratchSize - numFrames);

		// send left channel through delay line to compensate filter delay above, then apply the smoothed gain
		mDelayL.process(ioStereo[0], scratch + numFrames, numFrames);
		dsps_mul_f32(scratch, scratch + numFrames, ioStereo[0], numFrames, 1, 1, 1);

		// repeat for right channel
		mDelayR.process(ioStereo[1], scratch + numFrames, numFrames);
		dsps_mul_f32(scratch, scratch + numFrames, ioStereo[1], numFrames, 1, 1, 1);

		if (outGains) {
			std::copy(scratch, scratch + numFrames, outGains);
		}
	}

	int getLatencyFrames() {
		return mAttackSamples;
	}

private:

    float getMovingMinGain(float absV) {
		float maxGain = 1.f;
		if (absV > mGainLimitLin) {
			maxGain = mGainLimitLin / absV;
		}
		float movingMin = -mPeakHold(-maxGain);
		return mRelease.step(movingMin);
	}

	uint32_t mAttackSamples;
	float mGainLimitLin = 1.f;

	ExponentialRelease mRelease;
	PeakHold<float> mPeakHold{0};
	BoxFilter mFilter;
	DelayLine<float> mDelayL;
	DelayLine<float> mDelayR;
};

}