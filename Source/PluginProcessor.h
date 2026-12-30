// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Engine.h"

// The last stretch of what the plugin put out, for the panel's oscilloscope. The audio thread writes, the panel reads.
// ponytail: nothing keeps the writer from passing the reader; at half a second and more of room that spoils one picture at worst.
struct OutputWave
{
    void push (const float* left, const float* right, int count)
    {
        const auto from = written.load (std::memory_order_relaxed);
        for (int i = 0; i < count; ++i)
        {
            ring[0][(from + (juce::uint32) i) % size].store (left[i], std::memory_order_relaxed);
            ring[1][(from + (juce::uint32) i) % size].store (right[i], std::memory_order_relaxed);
        }
        written.store (from + (juce::uint32) count, std::memory_order_release);
    }

    // The latest `count` samples that begin where the louder side rises through zero, so that a steady tone stands
    // still. It has to have been at its lowest since the last such rise: a wave that wriggles counts once a cycle.
    void latest (float* left, float* right, int count) const
    {
        const auto end = written.load (std::memory_order_acquire), oldest = end - 2 * (juce::uint32) count;
        const auto at = [this] (int side, juce::uint32 i) { return ring[side][i % size].load (std::memory_order_relaxed); };
        float lowest[2] {}, highest[2] {};
        for (int side = 0; side < 2; ++side)
            for (auto i = oldest; i != end; ++i)
            {
                lowest[side] = juce::jmin (lowest[side], at (side, i));
                highest[side] = juce::jmax (highest[side], at (side, i));
            }
        const int side = highest[1] - lowest[1] > 2.0f * (highest[0] - lowest[0]) ? 1 : 0;   // the left one unless it is much the quieter
        auto start = end - (juce::uint32) count;
        bool armed = false;
        for (auto i = oldest; i != end - (juce::uint32) count + 1; ++i)
        {
            const float x = at (side, i);
            armed = armed || x < 0.95f * lowest[side];
            if (armed && x >= 0.0f)
            {
                start = i;
                armed = false;
            }
        }
        for (int i = 0; i < count; ++i)
        {
            left[i] = at (0, start + (juce::uint32) i);
            right[i] = at (1, start + (juce::uint32) i);
        }
    }

    static constexpr juce::uint32 size = 1 << 15;
    std::atomic<float> ring[2][size] {};
    std::atomic<juce::uint32> written { 0 };
    std::atomic<double> rate { 48000.0 };
};

class AntiphaseProcessor : public juce::AudioProcessor
{
public:
    AntiphaseProcessor();

    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    // The filter can sing and the chorus hisses with nothing coming in: there is no point at which it is done.
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

    // For the panel, written by the audio thread: where each delay line's clock stands, and the largest
    // output sample per side since the panel last looked (it resets them to zero).
    std::atomic<float> chorusDelayMs[4] {}, outputPeak[2] {};   // lines 2 and 3: the second pair, in use in I+II
    std::atomic<float> limiterGain { 1.0f };   // the furthest the limiter turned down, or the clipper cut, since the panel last looked
    std::atomic<float> compressorGain { 0.0f };   // decibels: the furthest the compressor turned down since the panel last looked
    OutputWave outputWave;
    std::atomic<float> tempoBpm { 120.0f };   // what the host last said; 120 until it says anything

    // The delay time of a note value (0 a thirty-second ... 10 a half, by length) at a tempo, halved or doubled
    // until it is one the unit can do.
    static double syncedMs (double bpm, int note);
    static double noteMs (double bpm, int note);   // the note's own length, before any halving or doubling

private:
    antiphase::Params currentParams() const;
    void holdCeiling (double ceilingDb, int count);
    void show (const juce::AudioBuffer<float>&);   // tells the panel what has just gone out

    antiphase::Engine engine;
    antiphase::Limiter limiter;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> padding { 16 };   // at the circuit's rate: makes the latency whole
    juce::AudioBuffer<float> scratch;   // always stereo: a mono input feeds both sides
    int maxBlock = 0;
    antiphase::Params previous;          // the settings the last block ended on
    double tempo = 120.0;                // beats a minute, as the host last gave them
    std::vector<float> dry[2];          // the last `latency` input samples per side, for a bypassed block
    size_t dryPos = 0;
};
