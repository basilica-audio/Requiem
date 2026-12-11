#pragma once

#include <juce_dsp/juce_dsp.h>

#include <cmath>

// Keeps NaN/Inf out of recursive DSP state (issue #55): one such sample would
// otherwise circulate in a delay line, filter or envelope follower until the
// host calls reset(). Both functions are allocation-free.
namespace NonFiniteGuard
{
    // Replaces every non-finite sample with 0; finite samples are not touched.
    inline void scrub (juce::dsp::AudioBlock<float>& block) noexcept
    {
        for (size_t channel = 0; channel < block.getNumChannels(); ++channel)
        {
            auto* data = block.getChannelPointer (channel);

            for (size_t i = 0; i < block.getNumSamples(); ++i)
                if (! std::isfinite (data[i]))
                    data[i] = 0.0f;
        }
    }

    inline bool isFinite (const juce::dsp::AudioBlock<float>& block) noexcept
    {
        for (size_t channel = 0; channel < block.getNumChannels(); ++channel)
        {
            const auto* data = block.getChannelPointer (channel);

            for (size_t i = 0; i < block.getNumSamples(); ++i)
                if (! std::isfinite (data[i]))
                    return false;
        }

        return true;
    }
}
