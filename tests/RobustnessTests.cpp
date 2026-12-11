#include "PluginProcessor.h"
#include "params/ParameterIds.h"
#include "TestHelpers.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>
#include <random>

namespace
{
    void setParam (RequiemAudioProcessor& processor, const char* id, float realValue)
    {
        auto* param = processor.apvts.getParameter (id);
        REQUIRE (param != nullptr);
        param->setValueNotifyingHost (param->convertTo0to1 (realValue));
    }
}

TEST_CASE ("Silence produces silence (and no NaN/Inf)", "[robustness]")
{
    RequiemAudioProcessor processor;
    processor.prepareToPlay (48000.0, 512);

    setParam (processor, ParamIDs::mix, 100.0f);
    setParam (processor, ParamIDs::decay, 5.0f);

    juce::AudioBuffer<float> buffer (2, 512);
    buffer.clear();

    juce::MidiBuffer midi;

    for (int i = 0; i < 8; ++i)
        CHECK_NOTHROW (processor.processBlock (buffer, midi));

    CHECK (TestHelpers::allSamplesFinite (buffer));
}

TEST_CASE ("Full-scale input at maximum decay/width/output produces no NaN/Inf", "[robustness]")
{
    RequiemAudioProcessor processor;
    processor.prepareToPlay (48000.0, 512);

    setParam (processor, ParamIDs::decay, 10.0f);
    setParam (processor, ParamIDs::preDelay, 250.0f);
    setParam (processor, ParamIDs::damping, 20000.0f);
    setParam (processor, ParamIDs::width, 200.0f);
    setParam (processor, ParamIDs::mix, 100.0f);
    setParam (processor, ParamIDs::output, 24.0f);

    juce::AudioBuffer<float> buffer (2, 512);
    TestHelpers::fillWithSine (buffer, 48000.0, 1000.0, 1.0f);

    juce::MidiBuffer midi;

    for (int i = 0; i < 8; ++i)
        CHECK_NOTHROW (processor.processBlock (buffer, midi));

    CHECK (TestHelpers::allSamplesFinite (buffer));
    CHECK (TestHelpers::peakAbsolute (buffer) < 1000.0f); // sane bound, not just "finite"
}

TEST_CASE ("Denormal-range input produces no NaN/Inf output", "[robustness]")
{
    RequiemAudioProcessor processor;
    processor.prepareToPlay (48000.0, 512);

    setParam (processor, ParamIDs::mix, 100.0f);

    constexpr int numSamples = 512;
    juce::AudioBuffer<float> buffer (2, numSamples);

    const auto denormalValue = std::numeric_limits<float>::denorm_min() * 4.0f;

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        auto* data = buffer.getWritePointer (channel);

        for (int sample = 0; sample < numSamples; ++sample)
            data[sample] = (sample % 2 == 0) ? denormalValue : -denormalValue;
    }

    juce::MidiBuffer midi;

    for (int i = 0; i < 8; ++i)
        CHECK_NOTHROW (processor.processBlock (buffer, midi));

    CHECK (TestHelpers::allSamplesFinite (buffer));
}

TEST_CASE ("Zero-sample buffer does not crash processBlock", "[robustness]")
{
    RequiemAudioProcessor processor;
    processor.prepareToPlay (48000.0, 512);

    juce::AudioBuffer<float> buffer (2, 0);
    juce::MidiBuffer midi;

    CHECK_NOTHROW (processor.processBlock (buffer, midi));
    CHECK (buffer.getNumSamples() == 0);
}

TEST_CASE ("Extreme parameter values at both range edges produce no NaN/Inf", "[robustness]")
{
    RequiemAudioProcessor processor;
    processor.prepareToPlay (44100.0, 256);

    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;

    for (bool useMinimum : { true, false })
    {
        setParam (processor, ParamIDs::decay, useMinimum ? 0.1f : 10.0f);
        setParam (processor, ParamIDs::preDelay, useMinimum ? 0.0f : 250.0f);
        setParam (processor, ParamIDs::damping, useMinimum ? 500.0f : 20000.0f);
        setParam (processor, ParamIDs::width, useMinimum ? 0.0f : 200.0f);
        setParam (processor, ParamIDs::mix, useMinimum ? 0.0f : 100.0f);
        setParam (processor, ParamIDs::output, useMinimum ? -24.0f : 24.0f);
        setParam (processor, ParamIDs::space, useMinimum ? 0.0f : 2.0f); // Cathedral / Chamber
        setParam (processor, ParamIDs::earlyLateBalance, useMinimum ? 0.0f : 100.0f);
        setParam (processor, ParamIDs::modulation, useMinimum ? 0.0f : 100.0f);
        setParam (processor, ParamIDs::freeze, useMinimum ? 0.0f : 1.0f);

        // Let the real ~20 Hz message-thread Timer actually fire and drive
        // ReverbEngine::regenerateImpulseResponseIfNeeded() (see issue #11
        // item 2). Without this, the Space/Early-Late-Balance/Freeze
        // extremes set above only ever update atomics; the "no NaN/Inf"
        // assertions below would only ever be exercising whatever IR
        // prepareToPlay() originally generated from the defaults, not the
        // regenerated-IR content for these specific extreme values.
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);

        TestHelpers::fillWithSine (buffer, 44100.0, 440.0, 0.8f);

        CHECK_NOTHROW (processor.processBlock (buffer, midi));
        CHECK (TestHelpers::allSamplesFinite (buffer));
    }
}

TEST_CASE ("Rapid parameter automation across many blocks produces no NaN/Inf", "[robustness]")
{
    RequiemAudioProcessor processor;
    processor.prepareToPlay (48000.0, 256);

    std::mt19937 rng (1234);
    std::uniform_real_distribution<float> unit (0.0f, 1.0f);

    juce::MidiBuffer midi;

    for (int block = 0; block < 100; ++block)
    {
        setParam (processor, ParamIDs::decay, 0.1f + unit (rng) * 9.9f);
        setParam (processor, ParamIDs::preDelay, unit (rng) * 250.0f);
        setParam (processor, ParamIDs::damping, 500.0f + unit (rng) * 19500.0f);
        setParam (processor, ParamIDs::width, unit (rng) * 200.0f);
        setParam (processor, ParamIDs::mix, unit (rng) * 100.0f);
        setParam (processor, ParamIDs::output, -24.0f + unit (rng) * 48.0f);

        juce::AudioBuffer<float> buffer (2, 256);
        TestHelpers::fillWithSine (buffer, 48000.0, 200.0 + unit (rng) * 4000.0, 0.7f);

        CHECK_NOTHROW (processor.processBlock (buffer, midi));
        CHECK (TestHelpers::allSamplesFinite (buffer));
    }
}

TEST_CASE ("reset() followed by processBlock does not crash", "[robustness]")
{
    RequiemAudioProcessor processor;
    processor.prepareToPlay (48000.0, 512);

    setParam (processor, ParamIDs::decay, 3.0f);
    setParam (processor, ParamIDs::mix, 100.0f);

    juce::AudioBuffer<float> buffer (2, 512);
    TestHelpers::fillWithSine (buffer, 48000.0, 1000.0, 0.6f);
    juce::MidiBuffer midi;

    processor.processBlock (buffer, midi);

    CHECK_NOTHROW (processor.reset());

    TestHelpers::fillWithSine (buffer, 48000.0, 1000.0, 0.6f);
    CHECK_NOTHROW (processor.processBlock (buffer, midi));
    CHECK (TestHelpers::allSamplesFinite (buffer));
}

//==============================================================================
// Issue #55: one non-finite sample must not latch in the FDN, the wet filters
// or the ducker. No reset() is called anywhere below.
namespace
{
    constexpr int guardBlockSize = 512;

    void prepareWithEveryRecursivePathActive (RequiemAudioProcessor& processor, int engineMode, float duckPercent)
    {
        setParam (processor, ParamIDs::engineMode, static_cast<float> (engineMode));
        setParam (processor, ParamIDs::decay, 0.5f);
        setParam (processor, ParamIDs::preDelay, 0.0f);
        setParam (processor, ParamIDs::mix, 100.0f);
        setParam (processor, ParamIDs::lowCut, 200.0f);
        setParam (processor, ParamIDs::highCut, 8000.0f);
        setParam (processor, ParamIDs::duckAmount, duckPercent);
        processor.prepareToPlay (48000.0, guardBlockSize);
    }
}

TEST_CASE ("Non-finite input is treated as silence and does not latch", "[robustness][nonfinite]")
{
    for (int engineMode = 0; engineMode < 3; ++engineMode)
    {
        CAPTURE (engineMode);

        RequiemAudioProcessor poisoned, reference;
        prepareWithEveryRecursivePathActive (poisoned, engineMode, 80.0f);
        prepareWithEveryRecursivePathActive (reference, engineMode, 80.0f);

        juce::AudioBuffer<float> actual (2, guardBlockSize), expected (2, guardBlockSize);
        juce::MidiBuffer midi;
        auto allFinite = true;
        auto maxDifference = 0.0f;

        for (int block = 0; block < 200; ++block)
        {
            TestHelpers::fillWithSine (actual, 48000.0, 440.0, 0.5f, block * guardBlockSize);
            expected.makeCopyOf (actual);

            // Blocks 10-12 are wholly NaN / +Inf / -Inf; the reference instance
            // gets silence there, which is what the guard must turn them into.
            if (block >= 10 && block <= 12)
            {
                const float poison = block == 10 ? std::numeric_limits<float>::quiet_NaN()
                                     : block == 11 ? std::numeric_limits<float>::infinity()
                                                   : -std::numeric_limits<float>::infinity();

                for (int channel = 0; channel < 2; ++channel)
                    juce::FloatVectorOperations::fill (actual.getWritePointer (channel), poison, guardBlockSize);

                expected.clear();
            }

            poisoned.processBlock (actual, midi);
            reference.processBlock (expected, midi);

            allFinite = allFinite && TestHelpers::allSamplesFinite (actual);

            for (int channel = 0; channel < 2; ++channel)
                for (int i = 0; i < guardBlockSize; ++i)
                    maxDifference = std::max (maxDifference,
                                              std::abs (actual.getSample (channel, i) - expected.getSample (channel, i)));
        }

        CHECK (allFinite);
        CHECK (maxDifference < 1.0e-6f);
        CHECK (TestHelpers::rms (expected) > 1.0e-3);
    }
}

TEST_CASE ("An internal overflow resets the engine instead of latching", "[robustness][nonfinite]")
{
    for (int engineMode = 0; engineMode < 3; ++engineMode)
    {
        CAPTURE (engineMode);

        RequiemAudioProcessor processor;
        prepareWithEveryRecursivePathActive (processor, engineMode, 0.0f);

        juce::AudioBuffer<float> buffer (2, guardBlockSize);
        juce::MidiBuffer midi;
        auto allFinite = true;

        for (int block = 0; block < 200; ++block)
        {
            TestHelpers::fillWithSine (buffer, 48000.0, 440.0, 0.5f, block * guardBlockSize);

            // Finite, so the input scrub keeps it, but large enough to overflow.
            if (block == 10)
                for (int channel = 0; channel < 2; ++channel)
                    juce::FloatVectorOperations::fill (buffer.getWritePointer (channel), 3.0e38f, guardBlockSize);

            processor.processBlock (buffer, midi);
            allFinite = allFinite && TestHelpers::allSamplesFinite (buffer);
        }

        CHECK (allFinite);
        CHECK (TestHelpers::rms (buffer) > 1.0e-3);
    }
}
