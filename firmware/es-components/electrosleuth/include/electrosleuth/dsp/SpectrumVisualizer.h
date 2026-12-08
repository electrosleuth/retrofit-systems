//
//  VoiceProcessing.h
//
//  Created by Jay Coggin on 6/11/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "../utility/CircularBuffer.h"
#include "sause/GainSmoother.h"
#include "AudioFFT.h"
#include "esp_dsp.h"

#include <vector>
#include <memory>

namespace es {

class SpectrumVisualizer
{
public:
    struct Config {

        // sets the frequencies at which the bands are divided. Total number of bands is the size of this vector + 1
        std::vector<float> bandFreqDivisions;

        // sets the dB values where the magnitude bins are divided. Total number of bins is the size of this vector + 1
        std::vector<float> magLinDivisions;

        // number of real samples per FFT
        uint16_t fftSize;

        uint32_t sampleRate;
    };

    SpectrumVisualizer(Config const& conf)
        : mConfig(conf)
        , mAudioBuffer(1, conf.fftSize * 2 + 1)
        , mFFTInBuffer(conf.fftSize)
        , mSpecOutReBuffer(audiofft::AudioFFT::ComplexSize(conf.fftSize))
        , mSpecOutImBuffer(audiofft::AudioFFT::ComplexSize(conf.fftSize))
        , mBinnedSpectrum(getNumBands())
        , mBandSums(getNumBands())
        , mBandWidths(getNumBands())
        , mWindow(conf.fftSize)
        , mLevelSmoother(sause::LevelDetector::Config({
            .algorithm = sause::LevelDetector::Algorithm::abs,
            .numChannels = getNumBands(),
            .attackTC = 0.001f,
            .releaseTC = 0.7f,
            .scratchBuffer = &mLevelSmootherScratch
        }))
        , mLevelSmootherInBuffer(getNumBands())
    {
        mOutputSpectrumFFT.init(conf.fftSize);

        for (int i = 0; i < getNumBands(); ++i) {
            mBandWidths[i] = mConfig.bandFreqDivisions[i + 1] - mConfig.bandFreqDivisions[i];
        }

        // generate a hanning window we'll apply to the time domain data before FFT
        for (int i = 0; i < conf.fftSize; i++) {
            mWindow[i] = 0.5 * (1.0 - cos(2.0 * M_PI * (double)i / (double)(conf.fftSize - 1)));
        }

        // point our 2D level smoother inputs to band sum outputs which will be constant
        for (size_t i = 0; i < mBandSums.size(); ++i) {
            mLevelSmootherInBuffer[i] = &mBandSums[i];
        }
    }

    uint8_t getNumBands() const { return mConfig.bandFreqDivisions.size() - 1; }

    void writeAudioData(float const* samples, uint16_t numSamples)
    {
        float const* pSamps[1];
        pSamps[0] = samples;
        mAudioBuffer.writeWithNonBlockingPolicy(numSamples, pSamps);
    }

    uint16_t* computeMagnitudeSpectrum()
    {
        if (mAudioBuffer.getNumReady() < mConfig.fftSize) {
            return nullptr;
        }

        float* timeData[1];
        timeData[0] = mFFTInBuffer.data();
        mAudioBuffer.read(mConfig.fftSize, timeData);

        // apply our windowing function
        dsps_mul_f32(mFFTInBuffer.data(), mWindow.data(), mFFTInBuffer.data(), mFFTInBuffer.size(), 1, 1, 1);

        // compute the FFT
        mOutputSpectrumFFT.fft(mFFTInBuffer.data(), mSpecOutReBuffer.data(), mSpecOutImBuffer.data());

        // square the real and imaginary parts in place
        dsps_mul_f32(mSpecOutReBuffer.data(), mSpecOutReBuffer.data(), mSpecOutReBuffer.data(), mSpecOutReBuffer.size(), 1, 1, 1);
        dsps_mul_f32(mSpecOutImBuffer.data(), mSpecOutImBuffer.data(), mSpecOutImBuffer.data(), mSpecOutReBuffer.size(), 1, 1, 1);

        // sum the squared real and imaginary parts into the real part
        dsps_add_f32(mSpecOutReBuffer.data(), mSpecOutImBuffer.data(), mSpecOutReBuffer.data(), mSpecOutReBuffer.size(), 1, 1, 1);

        // iterate through the sum of squares and square root in place to get the linear magnitude
        for (uint16_t i = 0; i < mSpecOutReBuffer.size(); i++) {
            mSpecOutReBuffer[i] = sqrtf(mSpecOutReBuffer[i]);
        }

        computeFrequencyBands(mSpecOutReBuffer.data(), mConfig.fftSize, mConfig.bandFreqDivisions.data(), getNumBands());

        // send our band sums computed above though the one-pole smoother
        mLevelSmoother.process(mLevelSmootherInBuffer.data(), 1);

        // update our band sums vector with the smoothed levels
        for (size_t i = 0; i < mBandSums.size(); ++i) {
            mBandSums[i] = mLevelSmoother.getLeveldB(i);
        }

        // pass the smoothed levels to be vertically binned into a bar height
        computeLevelBins(mBandSums, mConfig.magLinDivisions, mBinnedSpectrum);

        return mBinnedSpectrum.data();
    }

private:

    void computeFrequencyBands(float* magnitudes, int N, float const* boundaries, int numBands) {
        // Initialize an array to store the sums of magnitudes for each band
        std::fill(mBandSums.begin(), mBandSums.end(), 0.0f);

        // Compute the sum of magnitudes for each band
        int numFFTPoints = N / 2 + 1;
        int bandIndex = 0;
        float currentBinFrequency = 0.0f;
        float freqIncrement = (float)mConfig.sampleRate / (float)N;
        float maxBandSum = 0;
        for (int i = 0; i < numFFTPoints; ++i) {
            // Get the frequency of the current FFT bin
            // currentBinFrequency = (float)i / N * mConfig.sampleRate; // Assuming sampleRate is defined somewhere
            
            // If the current bin frequency is beyond the current band boundary
            // move to the next band and reset the bin index
            if (currentBinFrequency > boundaries[bandIndex + 1]) {
                bandIndex++;

                // If we have reached the last band, break out of the loop
                if (bandIndex == numBands) {
                    break;
                }
            }

            // Add the magnitude of the current bin to the sum of the current band
            mBandSums[bandIndex] += magnitudes[i];

            if (mBandSums[bandIndex] > maxBandSum) {
                maxBandSum = mBandSums[bandIndex];
            }

            // Move to the next bin in the current band
            currentBinFrequency += freqIncrement;
        }
    }

    void computeLevelBins(const std::vector<float>& bandSums, const std::vector<float>& levelBoundaries, std::vector<uint16_t>& levelBins) {

        // Map the sums in each band to one of the level bins
        for (size_t i = 0; i < bandSums.size(); ++i) {
            // Find the level bin for the current band sum
            auto it = std::upper_bound(levelBoundaries.begin(), levelBoundaries.end(), bandSums[i]);
            
            // Calculate the index of the level bin
            int binIndex = static_cast<int>(std::distance(levelBoundaries.begin(), it)) - 1;

            // Ensure that the bin index is within the valid range
            binIndex = std::max(0, std::min(binIndex, static_cast<int>(levelBoundaries.size())));

            // Assign the bin index to the current band sum
            levelBins[i] = binIndex;
        }
    }

    Config const mConfig;
    CircularBuffer<float> mAudioBuffer;

    audiofft::AudioFFT mOutputSpectrumFFT;
    std::vector<float> mFFTInBuffer;
    std::vector<float> mSpecOutReBuffer;
    std::vector<float> mSpecOutImBuffer;
    std::vector<uint16_t> mBinnedSpectrum;
    std::vector<float> mBandSums;
    std::vector<float> mBandWidths;
    std::vector<float> mWindow;
    float mLevelSmootherScratch;
    sause::LevelDetector mLevelSmoother;
    std::vector<float*> mLevelSmootherInBuffer;
};

}   // namespace es