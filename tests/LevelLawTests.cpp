#include "PluginProcessor.h"
#include "params/ParameterIds.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

// The dry/wet level law (schema 4): dry at unity up to Mix 50 %, wet lifted so
// the reverb is audible on insert, and the old law preserved for old states.
namespace
{
    constexpr double fs = 48000.0;
    constexpr int blockSize = 512;
    constexpr int numSamples = 4 * 48000;

    // Pink-ish noise (Paul Kellet's three-pole filter), independent per channel.
    juce::AudioBuffer<float> makePinkNoise()
    {
        juce::AudioBuffer<float> buffer (2, numSamples);
        juce::Random random (0x5EED);

        for (int channel = 0; channel < 2; ++channel)
        {
            float b0 = 0.0f, b1 = 0.0f, b2 = 0.0f;

            for (int i = 0; i < numSamples; ++i)
            {
                const auto white = random.nextFloat() * 2.0f - 1.0f;
                b0 = 0.99765f * b0 + white * 0.0990460f;
                b1 = 0.96300f * b1 + white * 0.2965164f;
                b2 = 0.57000f * b2 + white * 1.0526913f;
                buffer.setSample (channel, i, 0.05f * (b0 + b1 + b2 + white * 0.1848f));
            }
        }

        return buffer;
    }

    void setParam (RequiemAudioProcessor& processor, const char* id, float value)
    {
        auto* param = processor.apvts.getParameter (id);
        REQUIRE (param != nullptr);
        param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    // Renders the noise at the given Mix. A non-zero schema loads the current
    // state relabelled with that schema version first.
    juce::AudioBuffer<float> render (float mixPercent, int schema = 0)
    {
        RequiemAudioProcessor processor;
        setParam (processor, ParamIDs::mix, mixPercent);

        if (schema != 0)
        {
            juce::MemoryBlock state;
            processor.getStateInformation (state);
            const std::unique_ptr<juce::XmlElement> xml (juce::AudioProcessor::getXmlFromBinary (
                state.getData(), static_cast<int> (state.getSize())));
            REQUIRE (xml != nullptr);
            xml->setAttribute (StateKeys::stateSchema, schema);
            juce::MemoryBlock relabelled;
            juce::AudioProcessor::copyXmlToBinary (*xml, relabelled);
            processor.setStateInformation (relabelled.getData(), static_cast<int> (relabelled.getSize()));
        }

        processor.prepareToPlay (fs, blockSize);

        auto output = makePinkNoise();
        juce::MidiBuffer midi;

        for (int start = 0; start < numSamples; start += blockSize)
        {
            juce::AudioBuffer<float> block (output.getArrayOfWritePointers(), 2, start,
                                            juce::jmin (blockSize, numSamples - start));
            processor.processBlock (block, midi);
        }

        return output;
    }

    // RMS over the steady-state second half.
    double steadyRms (const juce::AudioBuffer<float>& buffer)
    {
        const auto half = numSamples / 2;
        const auto l = static_cast<double> (buffer.getRMSLevel (0, half, half));
        const auto r = static_cast<double> (buffer.getRMSLevel (1, half, half));
        return std::sqrt (0.5 * (l * l + r * r));
    }

    float maxResidual (const juce::AudioBuffer<float>& actual, const juce::AudioBuffer<float>& dry,
                       float dryGain, const juce::AudioBuffer<float>& wet, float wetGain)
    {
        auto result = 0.0f;

        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < numSamples; ++i)
                result = juce::jmax (result, std::abs (actual.getSample (channel, i)
                                                       - dryGain * dry.getSample (channel, i)
                                                       - wetGain * wet.getSample (channel, i)));

        return result;
    }
}

TEST_CASE ("Level law: at default Mix the insert is level-matched to bypass and the reverb is audible",
           "[level]")
{
    const auto input = makePinkNoise();
    const auto output = render (35.0f);
    const auto inputRms = steadyRms (input);

    const auto levelChangeDb = 20.0 * std::log10 (steadyRms (output) / inputRms);
    INFO ("output re input " << levelChangeDb << " dB");
    CHECK (std::abs (levelChangeDb) <= 1.0);

    // Dry is at unity, so what remains after subtracting it is the reverb.
    juce::AudioBuffer<float> wet;
    wet.makeCopyOf (output);

    for (int channel = 0; channel < 2; ++channel)
        wet.addFrom (channel, 0, input, channel, 0, numSamples, -1.0f);

    const auto wetRelativeDb = 20.0 * std::log10 (steadyRms (wet) / inputRms);
    INFO ("reverb re dry " << wetRelativeDb << " dB");
    CHECK (wetRelativeDb > -14.0); // pre-0.6: about -23 dB
    CHECK (wetRelativeDb < -5.0);
}

TEST_CASE ("Level law: dry stays at unity up to Mix 50 percent", "[level]")
{
    const auto input = makePinkNoise();
    const auto wetOnly = render (100.0f);

    for (const auto mix : { 0.0f, 15.0f, 35.0f, 50.0f, 75.0f })
    {
        const auto p = mix * 0.01f;
        const auto residual = maxResidual (render (mix), input, juce::jmin (1.0f, 2.0f * (1.0f - p)),
                                           wetOnly, juce::jmin (1.0f, 2.0f * p));
        INFO ("Mix " << mix << " residual " << residual);
        CHECK (residual < 1.0e-4f);
    }
}

TEST_CASE ("Level law: a schema 3 state keeps the linear law without make-up", "[level][state]")
{
    const auto input = makePinkNoise();
    const auto makeup = juce::Decibels::decibelsToGain (ReverbEngine::wetMakeupDb);
    const auto wetOnly = render (100.0f);

    const auto residual = maxResidual (render (35.0f, 3), input, 0.65f, wetOnly, 0.35f / makeup);
    INFO ("residual " << residual);
    CHECK (residual < 1.0e-4f);
}
