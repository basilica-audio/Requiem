#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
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

    // Returns a reader for `file` only if its header is within bounds, else
    // nullptr.
    std::unique_ptr<juce::AudioFormatReader> open (juce::AudioFormatManager& formats, const juce::File& file);

    // open(), then decode the first one or two channels. Returns false, leaving
    // `destination` unspecified, if the file is rejected, cannot be read,
    // contains NaN/Inf samples or is silent (nothing above -80 dBFS).
    bool read (juce::AudioFormatManager& formats, const juce::File& file,
               juce::AudioBuffer<float>& destination, double& fileSampleRate);

    // Turns a decoded file into the kernel the engine uses: drops the second
    // channel for a mono layout, trims leading/trailing samples below -80 dBFS
    // and resamples to the host rate. This is what juce::dsp::Convolution does
    // to a file it loads itself, so the Classic engine sounds the same, while
    // analysis, splice and convolution now all see the same samples.
    void conformToHost (juce::AudioBuffer<float>& impulseResponse, double fileSampleRate,
                        double hostSampleRate, int hostChannels);
}
