#include "UserImpulseResponse.h"

#include <cmath>

namespace
{
    const float silenceThreshold = juce::Decibels::decibelsToGain (-80.0f);
}

std::unique_ptr<juce::AudioFormatReader> UserImpulseResponse::open (juce::AudioFormatManager& formats,
                                                                    const juce::File& file)
{
    if (! file.existsAsFile())
        return nullptr;

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr
         || reader->numChannels == 0 || reader->numChannels > maxFileChannels
         || ! (reader->sampleRate >= minSampleRate && reader->sampleRate <= maxSampleRate)
         || reader->lengthInSamples <= 0
         || static_cast<double> (reader->lengthInSamples) > maxSeconds * reader->sampleRate)
        return nullptr;

    // Uncompressed containers need at least one byte per frame, so a longer
    // claim means a truncated or lying data chunk.
    const auto format = reader->getFormatName();

    if ((format.startsWith ("WAV") || format.startsWith ("AIFF")) && reader->lengthInSamples > file.getSize())
        return nullptr;

    return reader;
}

bool UserImpulseResponse::read (juce::AudioFormatManager& formats, const juce::File& file,
                                juce::AudioBuffer<float>& destination, double& fileSampleRate)
{
    const auto reader = open (formats, file);

    if (reader == nullptr)
        return false;

    const auto numFrames = static_cast<int> (reader->lengthInSamples);
    destination.setSize (juce::jmin (2, static_cast<int> (reader->numChannels)), numFrames);

    if (! reader->read (&destination, 0, numFrames, 0, true, destination.getNumChannels() > 1))
        return false;

    for (int channel = 0; channel < destination.getNumChannels(); ++channel)
    {
        const auto* data = destination.getReadPointer (channel);

        for (int i = 0; i < numFrames; ++i)
            if (! std::isfinite (data[i]))
                return false;
    }

    if (destination.getMagnitude (0, numFrames) < silenceThreshold)
        return false;

    fileSampleRate = reader->sampleRate;
    return true;
}

void UserImpulseResponse::conformToHost (juce::AudioBuffer<float>& impulseResponse, double fileSampleRate,
                                         double hostSampleRate, int hostChannels)
{
    const auto numChannels = juce::jmin (impulseResponse.getNumChannels(), hostChannels >= 2 ? 2 : 1);
    const auto numSamples = impulseResponse.getNumSamples();

    // Trim: the range spanned by any channel's samples above the threshold.
    auto first = numSamples;
    auto end = 0;

    for (int channel = 0; channel < numChannels; ++channel)
    {
        const auto* data = impulseResponse.getReadPointer (channel);

        for (int i = 0; i < numSamples; ++i)
        {
            if (std::abs (data[i]) >= silenceThreshold)
            {
                first = juce::jmin (first, i);
                end = juce::jmax (end, i + 1);
            }
        }
    }

    juce::AudioBuffer<float> trimmed (numChannels, juce::jmax (1, end - first));
    trimmed.clear();

    if (end > first)
        for (int channel = 0; channel < numChannels; ++channel)
            trimmed.copyFrom (channel, 0, impulseResponse, channel, first, end - first);

    if (juce::approximatelyEqual (fileSampleRate, hostSampleRate))
    {
        impulseResponse = std::move (trimmed);
        return;
    }

    const auto ratio = fileSampleRate / hostSampleRate;
    const auto resampledLength = juce::roundToInt (juce::jmax (1.0, trimmed.getNumSamples() / ratio));

    juce::MemoryAudioSource source (trimmed, false);
    juce::ResamplingAudioSource resampler (&source, false, numChannels);
    resampler.setResamplingRatio (ratio);
    resampler.prepareToPlay (resampledLength, fileSampleRate);

    juce::AudioBuffer<float> resampled (numChannels, resampledLength);
    resampler.getNextAudioBlock ({ &resampled, 0, resampledLength });
    impulseResponse = std::move (resampled);
}
