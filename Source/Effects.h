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

// The engine and all that stands round it in a plugin: its parameters, the way up to its rate and back, the ceiling, and what a panel
// shows of it.
class Effects
{
public:
    // Every parameter, for the plugin's own list. `before` goes in front of each name, `later` on top of each version hint.
    static std::vector<std::unique_ptr<juce::RangedAudioParameter>> parameters (const juce::String& before = {}, int later = 0, bool filterOn = true, const char* hissId = "noise");
    static constexpr const char* bandIds[antiphase::bands::count] = { "band1", "band2", "band3", "band4", "band5", "band6", "band7", "band8", "band9", "band10", "band11", "band12", "band13", "band14", "band15", "band16" };
    static juce::String hertzText (double hz);
    static double bandsHz (double place, double width = 0.0);   // the frequency in the middle of the window, for where its knobs stand, 0 to 1
    explicit Effects (juce::AudioProcessorValueTreeState& state, const char* hiss = "noise") : settings (state), hissId (hiss)
    {
        for (auto& side : bandOpen)
            for (auto& band : side)
                band = 1.0f;
    }

    int prepare (double sampleRate, int blockSize);   // how many samples late it is
    void reset();                                      // at rest, at the settings as they stand
    void keepTime (juce::AudioPlayHead*);
    void process (juce::AudioBuffer<float>&, int ins, int outs, const antiphase::Params&);   // the sliders travel to these over the block
    void process (juce::AudioBuffer<float>& buffer, int ins, int outs, juce::AudioPlayHead* head) { if (buffer.getNumSamples() > 0) keepTime (head); process (buffer, ins, outs, currentParams()); }
    void bypass (juce::AudioBuffer<float>&, int ins, int outs);
    void show (const juce::AudioBuffer<float>&, int outs);   // tells the panel what has just gone out
    antiphase::Params currentParams() const;

    juce::AudioProcessorValueTreeState& settings;
    const char* const hissId;   // the parameter behind the chorus's hiss

    // For the panel, written by the audio thread: where each delay line's clock stands, and the largest
    // output sample per side since the panel last looked (it resets them to zero).
    std::atomic<float> chorusDelayMs[4] {}, outputPeak[2] {};   // lines 2 and 3: the second pair, in use in I+II
    std::atomic<float> phaserSweep[2] { 1.0f, 1.0f };   // where each side's phaser stands: its current against the middle of the sweep
    std::atomic<float> bandOpen[2][16] {};             // how far each band is open, its slider left out
    std::atomic<float> limiterGain { 1.0f };   // the furthest the limiter turned down, or the clipper cut, since the panel last looked
    std::atomic<float> compressorGain { 0.0f };   // decibels: the furthest the compressor turned down since the panel last looked
    OutputWave outputWave;
    std::atomic<float> tempoBpm { 120.0f };   // what the host last said; 120 until it says anything

    // The delay time of a note value (0 a thirty-second ... 10 a half, by length) at a tempo, halved or doubled
    // until it is one the unit can do: 41 to 606 ms with the bucket brigade.
    static double syncedMs (double bpm, int note, double least = 41.0, double most = 606.0);
    static double noteMs (double bpm, int note);   // the note's own length, before any halving or doubling

    // Where the second delay's memory switch and time knob stand, and the milliseconds that makes. By note, the switch goes to
    // the shortest memory that holds it; on hold it is the longest whatever it says.
    struct DigitalTime { int range; double turn, ms; };
    static DigitalTime digitalTime (int range, double turn, bool hold, bool sync, double bpm, int note);

private:
    void holdCeiling (double ceilingDb, double goal, int count);

    antiphase::Engine engine;
    antiphase::Limiter limiter;
    double limiterLevel = 0.0;   // how much of it is heard
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> padding { 16 };   // at the circuit's rate: makes the latency whole
    juce::AudioBuffer<float> scratch;   // always stereo: a mono input feeds both sides
    int maxBlock = 0, latency = 0;
    antiphase::Params previous;          // the settings the last block ended on
    double tempo = 120.0;                // beats a minute, as the host last gave them
    std::vector<float> dry[2];          // the last `latency` input samples per side, for a bypassed block
    size_t dryPos = 0;
};
