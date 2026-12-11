#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>

// Bounds for user impulse-response files (issue #54). A file header is
// untrusted input: its sample rate, channel count and data length decide how
// much memory a decode allocates, so all three are checked before any of them
// is used. Not real-time safe.
namespace UserImpulseResponse
{
    inline constexpr double maxSeconds = 30.0;
    inline constexpr double minSampleRate = 8000.0;
    inline constexpr double maxSampleRate = 768000.0;
    inline constexpr unsigned int maxFileChannels = 64;

    // Upper bound on the frames of any accepted file. Also passed to
    // juce::dsp::Convolution, which re-opens the file on its own thread.
    inline constexpr size_t maxFrames = static_cast<size_t> (maxSeconds * maxSampleRate);

    // Returns a reader for `file` only if its header is within bounds, else
    // nullptr.
    std::unique_ptr<juce::AudioFormatReader> open (juce::AudioFormatManager& formats, const juce::File& file);

    // open(), then decode the first one or two channels. Returns false, leaving
    // `destination` unspecified, if the file is rejected, cannot be read or
    // contains NaN/Inf samples.
    bool read (juce::AudioFormatManager& formats, const juce::File& file,
               juce::AudioBuffer<float>& destination, double& fileSampleRate);
}
