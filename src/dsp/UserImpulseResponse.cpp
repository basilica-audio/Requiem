#include "UserImpulseResponse.h"

#include <cmath>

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

    fileSampleRate = reader->sampleRate;
    return true;
}
