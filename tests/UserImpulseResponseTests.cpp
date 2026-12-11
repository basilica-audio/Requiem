// Issues #51-#53: what a user impulse response does once it is loaded.
#include "dsp/ReverbEngine.h"
#include "TestHelpers.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace
{
    constexpr double hostRate = 96000.0;
    constexpr int blockSize = 512;

    // Stereo exponentially decaying noise: the same 2 s RT60 at any rate.
    juce::File writeDecayingNoise (double fileRate, double seconds)
    {
        const auto numSamples = static_cast<int> (fileRate * seconds);
        juce::AudioBuffer<float> noise (2, numSamples);
        juce::Random random (52);

        for (int i = 0; i < numSamples; ++i)
        {
            const auto envelope = static_cast<float> (std::exp (-6.907755 * i / (2.0 * fileRate)));

            for (int channel = 0; channel < 2; ++channel)
                noise.setSample (channel, i, 0.5f * envelope * (random.nextFloat() * 2.0f - 1.0f));
        }

        auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                        .getChildFile ("requiem_test_decay_" + juce::String (juce::Random::getSystemRandom().nextInt64()) + ".wav");

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        REQUIRE (stream != nullptr);
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                       .withSampleRate (fileRate)
                                                       .withNumChannels (2)
                                                       .withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (noise, 0, numSamples);
        writer.reset();
        return file;
    }

    // Wet only, no pre-delay or modulation, with `file` installed synchronously.
    void prepareWithUserIr (ReverbEngine& engine, ReverbEngine::EngineMode mode, const juce::File& file)
    {
        engine.setEngineMode (mode);
        engine.setMixProportion (1.0f);
        engine.setPreDelayMs (0.0f);
        engine.setTailModMode (FdnTail::ModulationMode::off);
        engine.setBloomAmount (1.0f);

        const juce::dsp::ProcessSpec spec { hostRate, static_cast<juce::uint32> (blockSize), 2 };
        engine.prepare (spec);
        REQUIRE (engine.loadUserImpulseResponse (file));
        REQUIRE (engine.waitForPendingRender());
        engine.prepare (spec);
    }

    juce::AudioBuffer<float> renderImpulse (ReverbEngine& engine, int numBlocks)
    {
        juce::AudioBuffer<float> output (2, numBlocks * blockSize);
        juce::AudioBuffer<float> block (2, blockSize);

        for (int b = 0; b < numBlocks; ++b)
        {
            block.clear();

            if (b == 0)
            {
                block.setSample (0, 0, 1.0f);
                block.setSample (1, 0, 1.0f);
            }

            juce::dsp::AudioBlock<float> audio (block);
            engine.process (audio);

            for (int channel = 0; channel < 2; ++channel)
                output.copyFrom (channel, b * blockSize, block, channel, 0, blockSize);
        }

        return output;
    }

    double energyDb (const juce::AudioBuffer<float>& buffer, double startSeconds, double lengthSeconds)
    {
        const auto start = static_cast<int> (startSeconds * hostRate);
        const auto length = static_cast<int> (lengthSeconds * hostRate);
        auto energy = 1.0e-30;

        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            for (int i = start; i < start + length; ++i)
                energy += std::pow (static_cast<double> (buffer.getSample (channel, i)), 2.0);

        return 10.0 * std::log10 (energy);
    }

    // How far the synthesised tail alone (Bloom minus Classic, which share the
    // same full convolution) falls between 0.5 s and 1.2 s.
    double bloomTailDropDb (const juce::File& file)
    {
        ReverbEngine classic, bloom;
        prepareWithUserIr (classic, ReverbEngine::EngineMode::classicConvolution, file);
        prepareWithUserIr (bloom, ReverbEngine::EngineMode::tailBloom, file);

        constexpr int numBlocks = 300; // 1.6 s
        auto tail = renderImpulse (bloom, numBlocks);
        const auto convolution = renderImpulse (classic, numBlocks);

        for (int channel = 0; channel < 2; ++channel)
            tail.addFrom (channel, 0, convolution, channel, 0, tail.getNumSamples(), -1.0f);

        // Silence on both sides would make any comparison of drops pass.
        REQUIRE (energyDb (tail, 0.5, 0.2) > -200.0);
        REQUIRE (energyDb (tail, 1.2, 0.2) > -200.0);

        return energyDb (tail, 0.5, 0.2) - energyDb (tail, 1.2, 0.2);
    }
}

TEST_CASE ("Generator parameters do not re-install a user impulse response", "[dsp][userir]")
{
    const auto file = writeDecayingNoise (48000.0, 1.0);

    for (const auto mode : { ReverbEngine::EngineMode::classicConvolution,
                             ReverbEngine::EngineMode::hybridTail,
                             ReverbEngine::EngineMode::tailBloom })
    {
        CAPTURE (static_cast<int> (mode));
        ReverbEngine engine;
        prepareWithUserIr (engine, mode, file);

        juce::AudioBuffer<float> buffer (2, blockSize);
        const auto run = [&]
        {
            TestHelpers::fillWithSine (buffer, hostRate, 440.0, 0.5f);
            juce::dsp::AudioBlock<float> audio (buffer);
            engine.process (audio);
        };

        run();
        auto swapped = false;

        engine.setDecaySeconds (7.0f);
        engine.setDampingHz (2000.0f);
        engine.setSize (0.9f);
        engine.setBassDecayMultiplier (1.7f);
        engine.setSpaceType (ReverbIR::SpaceType::cathedral);
        engine.setEarlyLateBalance (0.3f);
        engine.regenerateImpulseResponseIfNeeded();
        REQUIRE (engine.waitForPendingRender());

        for (int b = 0; b < 8; ++b)
        {
            run();
            swapped = swapped || ! engine.getMorphingConvolution().canAcceptKernel();
        }

        CHECK_FALSE (swapped);
    }

    file.deleteFile();
}

TEST_CASE ("The synthesised tail fits a user IR the same at any file sample rate", "[dsp][userir]")
{
    const auto at44k = writeDecayingNoise (44100.0, 3.0);
    const auto at96k = writeDecayingNoise (96000.0, 3.0);

    const auto drop44k = bloomTailDropDb (at44k);
    const auto drop96k = bloomTailDropDb (at96k);

    INFO ("tail drop 0.5 s -> 1.2 s: 44.1k file " << drop44k << " dB, 96k file " << drop96k << " dB");
    CHECK (std::abs (drop44k - drop96k) < 6.0);

    at44k.deleteFile();
    at96k.deleteFile();
}

TEST_CASE ("Hybrid Tail truncates a user impulse response at the mixing time", "[dsp][userir]")
{
    const auto file = writeDecayingNoise (48000.0, 3.0);

    ReverbEngine engine;
    prepareWithUserIr (engine, ReverbEngine::EngineMode::hybridTail, file);

    juce::AudioBuffer<float> buffer (2, blockSize);
    buffer.clear();
    juce::dsp::AudioBlock<float> audio (buffer);
    engine.process (audio);

    REQUIRE_FALSE (engine.hasLowAnalysisConfidence());
    const auto limit = (engine.getMixingTimeSeconds() + IrAnalysis::spliceFadeSeconds) * hostRate + 4.0;
    CHECK (engine.getMorphingConvolution().getLiveIrSize() <= static_cast<int> (limit));

    file.deleteFile();
}

TEST_CASE ("Classic convolution of a user IR matches juce::dsp::Convolution loading the file", "[dsp][userir]")
{
    const auto file = writeDecayingNoise (44100.0, 0.5);

    ReverbEngine engine;
    prepareWithUserIr (engine, ReverbEngine::EngineMode::classicConvolution, file);

    juce::dsp::Convolution plain;
    plain.loadImpulseResponse (file, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::yes, 0,
                               juce::dsp::Convolution::Normalise::yes);
    plain.prepare ({ hostRate, static_cast<juce::uint32> (blockSize), 2 });

    constexpr int numBlocks = 100;
    const auto actual = renderImpulse (engine, numBlocks);

    juce::AudioBuffer<float> block (2, blockSize);
    auto maxDifference = 0.0f;

    for (int b = 0; b < numBlocks; ++b)
    {
        block.clear();

        if (b == 0)
        {
            block.setSample (0, 0, 1.0f);
            block.setSample (1, 0, 1.0f);
        }

        juce::dsp::AudioBlock<float> audio (block);
        plain.process (juce::dsp::ProcessContextReplacing<float> (audio));

        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < blockSize; ++i)
                maxDifference = std::max (maxDifference, std::abs (block.getSample (channel, i)
                                                                    - actual.getSample (channel, b * blockSize + i)));
    }

    CHECK (maxDifference < 1.0e-5f);

    file.deleteFile();
}
