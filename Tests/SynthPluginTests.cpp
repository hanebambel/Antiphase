// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel

// The synth as a host sees it. The engine's own checks are in SynthTests.cpp.
#include "../Source/Presets.h"
#include "../Source/SynthProcessor.h"
#include <set>
#include <CoreFoundation/CoreFoundation.h>
#include <iostream>

static int failures = 0;
#define CHECK(x) do { if (! (x)) { ++failures; std::cout << "FAIL line " << __LINE__ << ": " << #x << "\n"; } } while (false)

using Midi = juce::MidiMessage;

// What the fifth model has of the others' controls; the newest ones are all its own.
static bool onFive (const juce::AudioProcessorParameter& q)
{
    static const std::set<juce::String> shared { "model", "bendSemitones", "tune", "volume", "saw", "pulse", "lfoRate", "cutoff", "resonance", "envToCutoff", "keyToCutoff",
                                                 "attack", "decay", "sustain", "release", "osc1Level", "osc2Level", "monoNoise", "filterAttack", "filterDecay", "filterSustain", "filterMod", "modMix", "modDepth", "glide" };
    return q.getVersionHint() == 3 || shared.count (dynamic_cast<const juce::AudioProcessorParameterWithID&> (q).paramID) > 0;
}

// And the sixth.
static bool onSix (const juce::AudioProcessorParameter& q)
{
    static const std::set<juce::String> shared { "model", "bendSemitones", "tune", "volume", "lfoRate", "pitchLfo", "cutoff", "resonance", "envToCutoff", "lfoToCutoff",
                                                 "attack", "decay", "sustain", "release", "osc1Level", "osc2Level", "glide" };
    return q.getVersionHint() == 4 || shared.count (dynamic_cast<const juce::AudioProcessorParameterWithID&> (q).paramID) > 0;
}

// And the seventh.
static bool onSeven (const juce::AudioProcessorParameter& q)
{
    static const std::set<juce::String> shared { "model", "bendSemitones", "tune", "volume", "cutoff", "resonance", "envToCutoff", "keyToCutoff",
                                                 "attack", "decay", "sustain", "release", "glide", "osc1Feet", "osc2Fine" };
    return q.getVersionHint() == 5 || shared.count (dynamic_cast<const juce::AudioProcessorParameterWithID&> (q).paramID) > 0;
}

static void set (SynthProcessor& p, const char* id, float value)
{
    auto* q = p.apvts.getParameter (id);
    if (q == nullptr) { ++failures; std::cout << "FAIL no parameter " << id << "\n"; return; }
    q->setValueNotifyingHost (q->convertTo0to1 (value));
}

// `seconds` of sound in blocks, with messages at sample positions counted from the start.
static juce::AudioBuffer<float> play (SynthProcessor& p, double seconds, const std::vector<std::pair<int, Midi>>& messages = {}, int block = 512, int channels = 2)
{
    const int total = (int) (seconds * p.getSampleRate());
    juce::AudioBuffer<float> all (channels, total);
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        juce::MidiBuffer midi;
        for (const auto& [at, m] : messages)
            if (at >= pos && at < pos + n)
                midi.addEvent (m, at - pos);
        juce::AudioBuffer<float> b (all.getArrayOfWritePointers(), channels, pos, n);
        p.processBlock (b, midi);
    }
    return all;
}

static std::unique_ptr<SynthProcessor> make (double rate = 48000.0, int block = 512)
{
    auto p = std::make_unique<SynthProcessor>();
    p->setRateAndBufferSizeDetails (rate, block);
    p->prepareToPlay (rate, block);
    return p;
}

static double pitch (const juce::AudioBuffer<float>& b, double rate, int from)
{
    double first = -1.0, last = 0.0;
    int n = -1;
    const float* x = b.getReadPointer (0);
    for (int i = from + 1; i < b.getNumSamples(); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            last = i - (double) x[i] / (x[i] - x[i - 1]);
            if (++n == 0) first = last;
        }
    return n > 0 ? n * rate / (last - first) : 0.0;
}

static int onset (const juce::AudioBuffer<float>& b, float level = 1.0e-3f)
{
    for (int i = 0; i < b.getNumSamples(); ++i)
        if (std::abs (b.getSample (0, i)) > level)
            return i;
    return -1;
}

static void testTiming()
{
    // A key lands where the host put it, not at the start of the block, and block sizes do not change the sound.
    auto a = make(), b = make();
    const auto early = play (*a, 0.1, { { 1000, Midi::noteOn (1, 60, 1.0f) } });
    const auto late = play (*b, 0.1, { { 1100, Midi::noteOn (1, 60, 1.0f) } });
    std::cout << "onsets " << onset (early) << " and " << onset (late) << ", latency " << a->getLatencySamples() << "\n";
    CHECK (std::abs (onset (late) - onset (early) - 100) <= 1);
    CHECK (std::abs (onset (early) - 1000 - a->getLatencySamples()) <= 48);   // a millisecond for the amplifier to open

    auto c = make (48000.0, 512), d = make (48000.0, 512);
    const std::vector<std::pair<int, Midi>> notes { { 0, Midi::noteOn (1, 48, 1.0f) }, { 700, Midi::noteOn (1, 55, 1.0f) }, { 3333, Midi::noteOff (1, 48) } };
    const auto x = play (*c, 0.2, notes, 512), y = play (*d, 0.2, notes, 512);
    auto e = make (48000.0, 512);
    const auto z = play (*e, 0.2, notes, 37);
    double same = 0.0, most = 0.0;
    for (int i = 0; i < x.getNumSamples(); ++i)
    {
        same = std::max (same, (double) std::abs (x.getSample (0, i) - y.getSample (0, i)));
        most = std::max (most, (double) std::abs (x.getSample (0, i) - z.getSample (0, i)));
    }
    std::cout << "two runs differ by " << same << ", blocks of 37 by " << most << "\n";
    CHECK (same == 0.0);
    CHECK (most < 1.0e-4);
}

static void testKeys()
{
    auto p = make();
    const auto x = play (*p, 0.5, { { 0, Midi::noteOn (1, 69, 0.1f) } });
    CHECK (std::abs (1200.0 * std::log2 (pitch (x, 48000.0, 4800) / 440.8)) < 3.0);
    // No touch sensitivity: a soft key is as loud as a hard one.
    auto q = make();
    const auto hard = play (*q, 0.5, { { 0, Midi::noteOn (1, 69, 1.0f) } });
    CHECK (std::abs (hard.getMagnitude (0, 24000) - x.getMagnitude (0, 24000)) < 1.0e-6f && hard.getMagnitude (0, 24000) > 0.03f);
    // Bend: two semitones by default, both ways.
    const auto up = play (*p, 0.5, { { 0, Midi::pitchWheel (1, 16383) } });
    CHECK (std::abs (1200.0 * std::log2 (pitch (up, 48000.0, 4800) / 440.8) - 200.0) < 5.0);
    play (*p, 0.1, { { 0, Midi::pitchWheel (1, 8192) } });
    // The pedal holds; letting go lets go.
    play (*p, 0.05, { { 0, Midi::controllerEvent (1, 64, 127) }, { 10, Midi::noteOff (1, 69) } });
    CHECK (play (*p, 0.5).getMagnitude (0, 20000, 4000) > 0.03f);
    play (*p, 1.0, { { 0, Midi::controllerEvent (1, 64, 0) } });
    CHECK (play (*p, 0.2).getMagnitude (0, 0, 9600) < 1.0e-4f);
    // The wheel brings vibrato, and all-notes-off ends everything, the pedal included.
    const auto still = play (*p, 0.5, { { 0, Midi::noteOn (1, 69, 1.0f) } });
    const auto moving = play (*p, 0.5, { { 0, Midi::controllerEvent (1, 1, 127) } });
    CHECK (std::abs (still.getSample (0, 20000) - moving.getSample (0, 20000)) > 0.0f);
    play (*p, 1.0, { { 0, Midi::controllerEvent (1, 64, 127) }, { 100, Midi::allNotesOff (1) } });
    CHECK (play (*p, 0.2).getMagnitude (0, 0, 9600) < 1.0e-4f);
}

static void testRates()
{
    for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        auto p = make (rate);
        const auto x = play (*p, 1.2, { { 0, Midi::noteOn (1, 69, 1.0f) } });
        const double got = pitch (x, rate, (int) (0.7 * rate));   // once the new note's offset has drained: it moves the crossings
        std::cout << "(from 0.1 s: " << pitch (x, rate, (int) (0.1 * rate)) << ") ";
        const int start = onset (x);
        std::cout << rate << " Hz: A4 at " << got << " Hz, peak " << x.getMagnitude (0, x.getNumSamples()) << ", latency " << p->getLatencySamples() << ", first sound " << start << "\n";
        CHECK (std::abs (1200.0 * std::log2 (got / 440.8)) < 3.0);
        CHECK (std::abs (start - p->getLatencySamples()) < 0.001 * rate);
    }
    // One channel gets both sides summed.
    SynthProcessor p;
    juce::AudioProcessor::BusesLayout mono;
    mono.outputBuses.add (juce::AudioChannelSet::mono());
    CHECK (p.setBusesLayout (mono));
    p.setRateAndBufferSizeDetails (48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    CHECK (play (p, 0.3, { { 0, Midi::noteOn (1, 69, 1.0f) } }, 512, 1).getMagnitude (0, 14400) > 0.03f);
}

static void testState()
{
    // Every default survives being set and read back: Apple's validator warns when one does not.
    {
        auto fresh = make();
        for (auto* q : fresh->getParameters())
        {
            const float normal = q->getDefaultValue();
            q->setValue (normal);
            if (! juce::exactlyEqual (q->getValue(), normal))
                std::cout << q->getName (40) << " reads back " << q->getValue() - normal << " off its default\n";
            CHECK (juce::exactlyEqual (q->getValue(), normal));
        }
    }

    auto p = make();
    juce::Random random (7);
    for (auto* q : p->getParameters())
        q->setValueNotifyingHost (random.nextFloat());
    juce::MemoryBlock block;
    p->getStateInformation (block);
    auto q = make();
    q->setStateInformation (block.getData(), (int) block.getSize());
    for (int i = 0; i < p->getParameters().size(); ++i)
        CHECK (std::abs (p->getParameters()[i]->getValue() - q->getParameters()[i]->getValue()) < 1.0e-5f);
    q->setStateInformation ("rubbish", 7);
    CHECK (std::abs (p->getParameters()[1]->getValue() - q->getParameters()[1]->getValue()) < 1.0e-5f);

    // A project saved before there was a fourth model: its settings come back as they were, the new ones at their start.
    juce::XmlElement old ("state");
    for (auto [id, value] : { std::pair { "model", 2.0 }, { "cutoff", 0.25 }, { "range", 2.0 }, { "chorus", 3.0 }, { "volume", -6.0 } })
    {
        auto* e = old.createNewChildElement ("PARAM");
        e->setAttribute ("id", id);
        e->setAttribute ("value", value);
    }
    juce::AudioProcessor::copyXmlToBinary (old, block);
    q->setStateInformation (block.getData(), (int) block.getSize());
    const auto now = [&] (const char* id) { return q->apvts.getRawParameterValue (id)->load(); };
    for (auto [id, value] : { std::pair { "model", 2.0f }, { "cutoff", 0.25f }, { "range", 2.0f }, { "chorus", 3.0f }, { "volume", -6.0f } })
        CHECK (std::abs (now (id) - value) < 1.0e-5f);
    auto fresh = make();
    for (const char* id : { "monoCutoff", "osc1Level", "osc3Control", "loudSustain", "osc1Width", "osc2Saw", "unison", "hpCutoff", "osc1Form", "lfoShape", "timbre", "index", "lock" })
        CHECK (std::abs (now (id) - fresh->apvts.getRawParameterValue (id)->load()) < 1.0e-6f);
    // The model switch is stored by position, not by share of its way: the fourth of four is the fourth of seven.
    old.getChildByAttribute ("id", "model")->setAttribute ("value", 3.0);
    juce::AudioProcessor::copyXmlToBinary (old, block);
    q->setStateInformation (block.getData(), (int) block.getSize());
    CHECK (q->apvts.getParameter ("model")->getCurrentValueAsText() == "Mk 4");
    // What was there keeps its place and its version, for hosts that go by either; what is new comes after.
    int newest = 0;
    for (int i = 0; i < p->getParameters().size(); ++i)
    {
        CHECK (p->getParameters()[i]->getVersionHint() == (i < 30 ? 1 : i < 61 ? 2 : i < 84 ? 3 : i < 100 ? 4 : 5));
        CHECK (p->getParameters()[i]->getVersionHint() >= newest);
        newest = p->getParameters()[i]->getVersionHint();
    }
    CHECK (dynamic_cast<juce::AudioProcessorParameterWithID*> (p->getParameters()[29])->paramID == "volume");
    CHECK (dynamic_cast<juce::AudioProcessorParameterWithID*> (p->getParameters()[60])->paramID == "monoRelease");
    CHECK (dynamic_cast<juce::AudioProcessorParameterWithID*> (p->getParameters()[83])->paramID == "unison");
    CHECK (dynamic_cast<juce::AudioProcessorParameterWithID*> (p->getParameters()[99])->paramID == "osc2Feet");
}

static void testMono()
{
    // The fourth model: one key at a time, the lowest, and no contour again while one is down.
    auto p = make();
    set (*p, "model", 3.0f);
    play (*p, 0.3, { { 0, Midi::noteOn (1, 69, 0.2f) } });
    CHECK (std::abs (1200.0 * std::log2 (pitch (play (*p, 0.5), 48000.0, 0) / 440.0)) < 5.0);
    play (*p, 0.3, { { 0, Midi::noteOn (1, 57, 1.0f) } });
    CHECK (std::abs (1200.0 * std::log2 (pitch (play (*p, 0.5), 48000.0, 0) / 220.0)) < 5.0);
    play (*p, 0.3, { { 0, Midi::noteOff (1, 57) } });
    CHECK (std::abs (1200.0 * std::log2 (pitch (play (*p, 0.5), 48000.0, 0) / 440.0)) < 5.0);
    // The wheel brings the third oscillator to the first's pitch.
    set (*p, "oscMod", 1.0f);
    set (*p, "osc3Control", 0.0f);
    set (*p, "osc3Range", 0.0f);
    const auto still = pitch (play (*p, 0.05), 48000.0, 0);
    double most = 0.0;
    play (*p, 0.01, { { 0, Midi::controllerEvent (1, 1, 127) } });
    for (int i = 0; i < 20; ++i)
        most = std::max (most, std::abs (1200.0 * std::log2 (pitch (play (*p, 0.05), 48000.0, 0) / still)));
    std::cout << "the wheel moves the pitch by up to " << most << " cents\n";
    CHECK (most > 400.0);
    play (*p, 1.0, { { 0, Midi::allNotesOff (1) } });
    CHECK (play (*p, 0.2).getMagnitude (0, 0, 9600) < 1.0e-3f);

    // A key held while the switch goes from model to model sounds on each.
    auto q = make();
    play (*q, 0.1, { { 0, Midi::noteOn (1, 57, 1.0f) } });
    for (float model : { 3.0f, 0.0f, 4.0f, 6.0f, 5.0f, 3.0f, 6.0f, 5.0f, 4.0f, 2.0f, 6.0f })
    {
        set (*q, "model", model);
        CHECK (play (*q, 0.2).getMagnitude (0, 4800, 4800) > 0.03f);
    }
}

static void testFive()
{
    // The fifth model: five keys at once, the bend, unison with its glide, and the sync that moves the timbre and not the pitch.
    auto p = make();
    set (*p, "model", 4.0f);
    set (*p, "cutoff", 1.0f);   // open, so that every key is as loud
    play (*p, 0.3, { { 0, Midi::noteOn (1, 69, 0.2f) } });
    CHECK (std::abs (1200.0 * std::log2 (pitch (play (*p, 0.5), 48000.0, 0) / 440.0)) < 3.0);
    const float one = play (*p, 0.3).getRMSLevel (0, 0, 14400);
    std::vector<std::pair<int, Midi>> more;
    for (int note : { 43, 48, 52, 61 }) more.push_back ({ 0, Midi::noteOn (1, note, 1.0f) });
    play (*p, 0.1, more);
    const float five = play (*p, 1.0).getRMSLevel (0, 0, 48000);
    std::cout << "five keys against one: " << juce::Decibels::gainToDecibels (five / one) << " dB\n";
    CHECK (std::abs (juce::Decibels::gainToDecibels (five / one) - 7.0f) < 1.5f);   // five that do not know of each other
    play (*p, 1.0, { { 0, Midi::allNotesOff (1) } });
    CHECK (play (*p, 0.2).getMagnitude (0, 0, 9600) < 1.0e-3f);

    set (*p, "bendSemitones", 7.0f);
    play (*p, 0.3, { { 0, Midi::pitchWheel (1, 16383) }, { 1, Midi::noteOn (1, 57, 1.0f) } });
    CHECK (std::abs (1200.0 * std::log2 (pitch (play (*p, 0.5), 48000.0, 0) / 220.0) - 700.0) < 3.0);
    play (*p, 1.0, { { 0, Midi::pitchWheel (1, 8192) }, { 1, Midi::noteOff (1, 57) } });

    auto q = make();
    set (*q, "model", 4.0f);
    set (*q, "sync", 1.0f);
    set (*q, "osc1Pitch", 9.0f);
    play (*q, 0.3, { { 0, Midi::noteOn (1, 57, 1.0f) } });
    // The second one's period, whatever the first is tuned to: a period later it is the same again.
    const auto locked = play (*q, 0.5);
    double same = 0.0, off = 0.0, half = 0.0;
    for (int i = 0; i < 12000; ++i)
    {
        const float x = locked.getSample (0, i);
        same += x * x, off += std::pow (x - locked.getSample (0, i + 2400), 2.0), half += std::pow (x - locked.getSample (0, i + 109), 2.0);   // 11 periods; half of one
    }
    std::cout << "synced, 11 periods later: " << 10.0 * std::log10 (off / same) << " dB of a difference, half a period later " << 10.0 * std::log10 (half / same) << "\n";
    CHECK (off < 0.03 * same && half > 0.3 * same);

    // Its frequency knobs go in semitones, and say so.
    auto* knob = q->apvts.getParameter ("osc1Pitch");
    knob->setValueNotifyingHost (knob->convertTo0to1 (-11.6f));
    CHECK (std::abs (q->apvts.getRawParameterValue ("osc1Pitch")->load() + 12.0f) < 1.0e-4f && knob->getCurrentValueAsText() == "-12");
}

static void testSix()
{
    // The sixth model: one key at a time, the highest; the bend; the hold that outlasts the key; a filter that is played alone.
    auto p = make();
    set (*p, "model", 5.0f);
    set (*p, "cutoff", 1.0f);
    const auto heard = [&] { play (*p, 0.1); return 1200.0 * std::log2 (pitch (play (*p, 0.4), 48000.0, 0) / 440.0); };
    play (*p, 0.1, { { 0, Midi::noteOn (1, 69, 0.2f) } });
    CHECK (std::abs (heard()) < 3.0);
    play (*p, 0.1, { { 0, Midi::noteOn (1, 57, 1.0f) } });
    CHECK (std::abs (heard()) < 3.0);
    play (*p, 0.1, { { 0, Midi::noteOff (1, 69) } });
    CHECK (std::abs (heard() + 1200.0) < 3.0);
    set (*p, "bendSemitones", 5.0f);
    play (*p, 0.1, { { 0, Midi::pitchWheel (1, 16383) } });
    CHECK (std::abs (heard() + 700.0) < 3.0);
    set (*p, "hold", 0.4f);   // a second and a half
    play (*p, 0.1);
    CHECK (play (*p, 1.0, { { 0, Midi::noteOff (1, 57) } }).getMagnitude (0, 40000, 8000) > 0.03f);
    play (*p, 1.5);
    CHECK (play (*p, 0.2).getMagnitude (0, 0, 9600) < 1.0e-3f);

    auto q = make();
    for (auto [name, value] : { std::pair { "model", 5.0f }, { "osc1Level", 0.0f }, { "cutoff", 0.5f }, { "resonance", 1.0f } })
        set (*q, name, value);
    play (*q, 1.0, { { 0, Midi::noteOn (1, 69, 1.0f) } });
    const double alone = pitch (play (*q, 0.5), 48000.0, 0);
    std::cout << "the low-pass alone, its knob at 5: " << alone << " Hz\n";
    CHECK (std::abs (alone - 500.0) < 5.0);
}

static void testSeven()
{
    // The seventh model: six keys at once, the bend, the wheel as INDEX, a strike that dies away by itself, and the lock.
    auto p = make();
    set (*p, "model", 6.0f);
    set (*p, "cutoff", 1.0f);
    set (*p, "foldWave", 1.0f);
    play (*p, 0.3, { { 0, Midi::noteOn (1, 69, 0.2f) } });
    CHECK (std::abs (1200.0 * std::log2 (pitch (play (*p, 0.5), 48000.0, 0) / 440.0)) < 3.0);
    const float one = play (*p, 0.3).getRMSLevel (0, 0, 14400);
    std::vector<std::pair<int, Midi>> more;
    for (int note : { 43, 48, 52, 61, 65 }) more.push_back ({ 0, Midi::noteOn (1, note, 1.0f) });
    play (*p, 0.1, more);
    const float six = play (*p, 1.0).getRMSLevel (0, 0, 48000);
    std::cout << "six keys against one: " << juce::Decibels::gainToDecibels (six / one) << " dB\n";
    CHECK (std::abs (juce::Decibels::gainToDecibels (six / one) - 7.8f) < 1.5f);
    play (*p, 1.0, { { 0, Midi::allNotesOff (1) } });
    CHECK (play (*p, 0.2).getMagnitude (0, 0, 9600) < 1.0e-3f);

    set (*p, "bendSemitones", 7.0f);
    play (*p, 0.3, { { 0, Midi::pitchWheel (1, 16383) }, { 1, Midi::noteOn (1, 57, 1.0f) } });
    CHECK (std::abs (1200.0 * std::log2 (pitch (play (*p, 0.5), 48000.0, 0) / 220.0) - 700.0) < 3.0);

    // A struck gate closes under a held key.
    auto q = make();
    for (auto [name, value] : { std::pair { "model", 6.0f }, { "gateMode", 0.0f }, { "cutoff", 0.0f }, { "envToCutoff", 1.0f }, { "decay", 0.2f }, { "sustain", 0.0f } })
        set (*q, name, value);
    play (*q, 0.1);
    const auto struck = play (*q, 2.0, { { 0, Midi::noteOn (1, 57, 1.0f) } });
    CHECK (struck.getMagnitude (0, 0, 9600) > 0.05f && struck.getMagnitude (0, 86400, 9600) < 1.0e-3f);

    // Locked to a unison it repeats with every period of the first; free, a quarter of a semitone off, it does not.
    for (float lock : { 0.0f, 1.0f })
    {
        auto r = make();
        for (auto [name, value] : { std::pair { "model", 6.0f }, { "cutoff", 1.0f }, { "osc2Fine", 0.25f }, { "index", 0.7f }, { "lock", lock } })
            set (*r, name, value);
        play (*r, 0.5, { { 0, Midi::noteOn (1, 57, 1.0f) } });
        const auto x = play (*r, 1.0);
        double off = 0.0, all = 0.0;
        const int later = (int) std::lround (34.0 * 48000.0 / (220.0 * std::exp2 (0.3 / 1200.0)));   // half a beat of the two; the first voice is that much sharp
        for (int i = 0; i < 24000; ++i)
            off += std::pow (x.getSample (0, i) - x.getSample (0, i + later), 2.0), all += std::pow (x.getSample (0, i), 2.0);
        std::cout << (lock > 0.0f ? "locked" : "free") << ", 34 periods later: " << 10.0 * std::log10 (off / all) << " dB of a difference\n";
        CHECK (lock > 0.0f ? off < 0.03 * all : off > 0.1 * all);
    }
}

static void testSwitch()
{
    // Every parameter reaches the sound on at least one of the seven.
    const auto any = make();   // outlives the loop over its list
    CHECK (any->getParameters().size() > 60);
    for (auto* moved : any->getParameters())
    {
        const auto id = dynamic_cast<juce::AudioProcessorParameterWithID*> (moved)->paramID;
        double most = 0.0;
        for (float model : { 0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f })
        {
            juce::AudioBuffer<float> out[2];
            for (int run = 0; run < 2; ++run)
            {
                auto p = make();
                // Something of everything, so that each has something to act on.
                for (auto [name, value] : { std::pair { "model", model }, { "pwm", 0.5f }, { "sub", 0.5f }, { "noise", 0.2f }, { "pulse", 1.0f }, { "cutoff", 0.5f }, { "resonance", 0.3f }, { "envToCutoff", 0.3f },
                                            { "pitchLfo", 0.3f }, { "lfoToCutoff", 0.3f }, { "keyToCutoff", 0.5f }, { "sustain", 0.5f }, { "pwmSource", 0.0f }, { "bendToCutoff", 0.5f },
                                            { "osc1Level", 0.6f }, { "osc2Level", 0.5f }, { "osc3Level", 0.5f }, { "monoNoise", 0.3f }, { "feedback", 0.4f }, { "monoCutoff", 1.0f }, { "contour", 0.3f }, { "emphasis", 0.3f },
                                            { "modDepth", 0.5f }, { "modMix", 0.4f }, { "oscMod", 1.0f }, { "filterMod", 1.0f }, { "glide", 0.3f }, { "filterSustain", 0.5f }, { "loudSustain", 0.5f },
                                            { "osc2Pulse", 1.0f }, { "polyEnv", 0.4f }, { "polyOsc", 0.4f }, { "polyPitch", 1.0f }, { "polyWidth", 1.0f }, { "polyFilter", 1.0f }, { "wheelWidth", 3.0f },
                                            { "osc2Form", 3.0f }, { "pulseWidth", 0.3f }, { "hpCutoff", 0.3f }, { "hpResonance", 0.3f }, { "lfoToHp", 0.3f }, { "envToHp", 0.3f }, { "pitchEnv", 0.4f }, { "pitchRelease", 0.2f }, { "release", 0.3f },
                                            { "index", 0.6f }, { "indexPitch", 1.0f }, { "indexLevel", 1.0f }, { "timbreEnv", 0.3f }, { "modPitch", 5.0f } })
                    set (*p, name, value);
                auto* q = p->apvts.getParameter (id);
                const float step = q->getNumSteps() == 2 ? 1.0f : 0.4f;   // a switch goes all the way, or it falls back
                if (run == 1) q->setValueNotifyingHost (q->getValue() < 0.5f ? q->getValue() + step : q->getValue() - step);
                out[run] = play (*p, 0.3, { { 0, Midi::pitchWheel (1, 12000) }, { 10, Midi::noteOn (1, 57, 1.0f) }, { 7000, Midi::noteOff (1, 57) } });
            }
            for (int i = 0; i < out[0].getNumSamples(); ++i)
                most = std::max (most, (double) std::abs (out[0].getSample (0, i) - out[1].getSample (0, i)));
            if (most >= 1.0e-3)
                break;
        }
        if (most < 1.0e-3) { ++failures; std::cout << "FAIL does nothing: " << id << "\n"; }
    }
}

// Each control that MK 7 has does something there, whatever it does elsewhere.
static void testActs()
{
    const auto any = make();
    for (auto* moved : any->getParameters())
    {
        const auto id = dynamic_cast<juce::AudioProcessorParameterWithID*> (moved)->paramID;
        if (! onSeven (*moved) || id == "model")
            continue;
        juce::AudioBuffer<float> out[2];
        for (int run = 0; run < 2; ++run)
        {
            auto p = make();
            for (auto [name, value] : { std::pair { "model", 6.0f }, { "cutoff", 0.4f }, { "envToCutoff", 0.8f }, { "keyToCutoff", 0.5f }, { "gateMode", 0.0f }, { "decay", 0.1f }, { "sustain", 0.2f }, { "release", 0.1f }, { "glide", 0.3f },
                                        { "index", 0.6f }, { "indexPitch", 1.0f }, { "indexLevel", 1.0f }, { "timbreEnv", 0.3f }, { "modPitch", 5.0f } })
                set (*p, name, value);
            auto* q = p->apvts.getParameter (id);
            const float step = q->getNumSteps() == 2 ? 1.0f : 0.4f;
            if (run == 1) q->setValueNotifyingHost (q->getValue() < 0.5f ? q->getValue() + step : q->getValue() - step);
            out[run] = play (*p, 0.5, { { 0, Midi::pitchWheel (1, 12000) }, { 10, Midi::noteOn (1, 52, 1.0f) }, { 9000, Midi::noteOn (1, 69, 1.0f) }, { 16000, Midi::noteOff (1, 69) } });
        }
        double most = 0.0;
        for (int i = 0; i < out[0].getNumSamples(); ++i)
            most = std::max (most, (double) std::abs (out[0].getSample (0, i) - out[1].getSample (0, i)));
        if (most < 1.0e-3) { ++failures; std::cout << "FAIL does nothing on the seventh: " << id << "\n"; }
    }
}

static void testAlike()
{
    // Flipping the switch on the settings the plugin opens with changes the character, not the balance: all seven start
    // with the high-pass out of the way and are about as loud, low keys included.
    for (int note : { 33, 57 })
    {
        double loud[7], low[7];
        for (int model = 0; model < 7; ++model)
        {
            auto p = make();
            set (*p, "model", (float) model);
            set (*p, "cutoff", 1.0f);   // where a slider's scale puts the filter is each model's own
            set (*p, "monoCutoff", 5.0f);
            const auto x = play (*p, 1.0, { { 0, Midi::noteOn (1, note, 1.0f) } });
            loud[model] = juce::Decibels::gainToDecibels ((double) x.getRMSLevel (0, 30000, 18000));
            double re = 0.0, im = 0.0;
            for (int i = 30000; i < 48000; ++i)
            {
                const double w = 2.0 * juce::MathConstants<double>::pi * 440.0 * std::exp2 ((note - 69) / 12.0) * i / 48000.0;
                re += x.getSample (0, i) * std::cos (w); im += x.getSample (0, i) * std::sin (w);
            }
            low[model] = juce::Decibels::gainToDecibels (std::hypot (re, im) / 9000.0);
        }
        std::cout << "key " << note << ": " << loud[0] << ", " << loud[1] << ", " << loud[2] << ", " << loud[3] << ", " << loud[4] << ", " << loud[5] << ", " << loud[6] << " dB rms, fundamentals " << low[0] << ", " << low[1] << ", " << low[2] << ", " << low[3] << ", " << low[4] << ", " << low[5] << ", " << low[6] << "\n";
        CHECK (std::abs (loud[6] - loud[2]) < 1.5);   // a wave of its own kind: as loud, but not the same share of it in the fundamental
        for (int model : { 0, 1, 3, 4, 5 })
        {
            // The sixth one's amplifier lifts what is low, by up to 6 dB under 170 Hz: that is its character.
            const double lift = model != 5 ? 0.0 : note == 33 ? 1.8 : 0.4;
            CHECK (std::abs (loud[model] - loud[2] - (note == 33 ? lift : 0.0)) < 0.5);
            CHECK (std::abs (low[model] - low[2] - lift) < 1.0);
        }
    }
}

static void testWild()
{
    // Anything a host may do to it, changing models under held keys included, stays finite and within reason.
    juce::Random random (11);
    auto p = make (44100.0, 256);
    double most = 0.0;
    bool finite = true;
    for (int i = 0; i < 1500; ++i)
    {
        for (int k = 0; k < 3; ++k)
            p->getParameters()[random.nextInt (p->getParameters().size())]->setValueNotifyingHost (random.nextFloat());
        set (*p, "volume", 0.0f);
        juce::MidiBuffer midi;
        for (int k = random.nextInt (4); k > 0; --k)
            midi.addEvent (random.nextBool() ? Midi::noteOn (1, random.nextInt (128), 1.0f) : random.nextInt (4) > 0 ? Midi::noteOff (1, random.nextInt (128)) : Midi::controllerEvent (1, random.nextBool() ? 64 : 1, random.nextInt (128)), random.nextInt (256));
        juce::AudioBuffer<float> b (2, 1 + random.nextInt (400));   // more than was announced, too
        p->processBlock (b, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < b.getNumSamples(); ++n)
            {
                finite = finite && std::isfinite (b.getSample (ch, n));
                most = std::max (most, (double) std::abs (b.getSample (ch, n)));
            }
    }
    std::cout << "wildest sample " << most << "\n";
    CHECK (finite);
    CHECK (most < 8.0);
    p->reset();
    CHECK (play (*p, 0.2).getMagnitude (0, 0, 8820) < 1.0e-3f);
}

static juce::Component* find (juce::Component& in, const juce::String& id)
{
    for (auto* c : in.getChildren())
    {
        if (c->getComponentID() == id) return c;
        if (auto* deeper = find (*c, id)) return deeper;
    }
    return nullptr;
}

static bool usable (const juce::Component& c)   // shown and switched on, and all it sits in
{
    const auto* above = c.getParentComponent();
    return above == nullptr || (c.isVisible() && c.isEnabled() && usable (*above));
}

static bool works (juce::Component& in, const juce::String& id)   // any control of that name: the high-pass has one per model
{
    for (auto* c : in.getChildren())
        if ((c->getComponentID() == id && usable (*c)) || works (*c, id))
            return true;
    return false;
}

static std::unique_ptr<juce::AudioProcessorEditor> panel (SynthProcessor& p)
{
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    if (auto* t = dynamic_cast<juce::Timer*> (e.get())) t->timerCallback();
    return e;
}

static void testPanel()
{
    auto p = make();
    // Every parameter has its control, on every model it means something on; the rest are switched off.
    for (int model = 0; model < 7; ++model)
    {
        set (*p, "model", (float) model);
        auto e = panel (*p);
        for (auto* q : p->getParameters())
        {
            const auto id = dynamic_cast<juce::AudioProcessorParameterWithID*> (q)->paramID;
            const bool there = works (*e, id) || works (*e, id + "0") || works (*e, id + "1");
            const bool shared = id == "model" || id == "bendSemitones" || id == "tune" || id == "volume";
            const bool meant = shared || (model == 6 ? onSeven (*q) : model == 5 ? onSix (*q) : model == 4 ? onFive (*q) : q->getVersionHint() < 3 && (model == 3) == (q->getVersionHint() == 2) && (model != 0 || (id != "level" && id != "hpf")) && (model == 0 || id != "hpfSlide"));
            if (there != meant) { ++failures; std::cout << "FAIL control for " << id << " on model " << model << "\n"; }
        }
        CHECK (works (*e, "hpfSlide") == (model == 0));              // sliding on the first, a switch on the others
        CHECK (works (*e, "hpf1") == (model == 1 || model == 2));
        CHECK (works (*e, "hpf0") == (model == 2));                  // the bass boost
        CHECK (works (*e, "hpf4") == (model == 1));
        CHECK (works (*e, "pwmSource2") == (model < 2));
        CHECK (works (*e, "chorus3") == (model < 2));
        for (auto* c : e->getChildren())
            CHECK (e->getLocalBounds().contains (c->getBounds()));
    }
    auto e = panel (*p);
    if (auto* key = dynamic_cast<juce::Button*> (find (*e, "chorus2")))
        key->setToggleState (true, juce::sendNotificationSync);
    CHECK (std::lround (p->apvts.getRawParameterValue ("chorus")->load()) == 2);
    // A key on the panel sounds.
    p->keys.noteOn (1, 60, 1.0f);
    CHECK (play (*p, 0.2).getMagnitude (0, 9600) > 0.03f);
}

static int screenshot (const char* path, int program)
{
    auto p = make();
    p->setCurrentProgram (program);
    auto e = panel (*p);
    juce::File file (path);
    file.deleteFile();
    juce::FileOutputStream out (file);
    return juce::PNGImageFormat().writeImageToStream (e->createComponentSnapshot (e->getLocalBounds(), true, 2.0f), out) ? 0 : 1;
}

// The presets: every line of their table means what it says, choosing one sets the whole panel, and its controls are its own model's.
static void testPresets()
{
    auto p = make();
    const auto now = [&] (const char* id) { return p->apvts.getRawParameterValue (id)->load(); };
    CHECK (p->getNumPrograms() == (int) std::size (presets));
    CHECK (p->getCurrentProgram() == 0 && p->atProgram());   // the first is the panel as it starts
    std::set<juce::String> names;
    for (int i = 0; i < p->getNumPrograms(); ++i)
    {
        const auto& preset = presets[i];
        CHECK (p->getProgramName (i) == preset.name);
        CHECK (names.insert (preset.name).second);
        CHECK (i < 2 || juce::String (preset.model) >= presets[i - 1].model);   // the menu has one heading for each
        // Each setting is a parameter, once, and a value that parameter has.
        std::set<juce::String> seen;
        for (const auto& [id, text] : settingsOf (preset))
        {
            auto* q = p->apvts.getParameter (id);
            const bool good = q != nullptr && id != "tune" && id != "model" && seen.insert (id).second;
            const auto back = q != nullptr ? q->getText (q->getValueForText (text), 64) : juce::String();
            // Numbers are shown with one place, and may be set finer.
            const bool number = dynamic_cast<juce::AudioParameterChoice*> (q) == nullptr;
            if (! good || (number ? std::abs (back.getFloatValue() - text.getFloatValue()) > 0.051f : back != text))
                { ++failures; std::cout << "FAIL preset " << preset.name << ": " << id << " " << text << " (" << back << ")\n"; }
            // It belongs to the instrument the preset is for.
            const bool shared = id == "bendSemitones" || id == "volume";
            const juce::String mark (preset.model);
            if (q != nullptr && ! shared && (mark == "Mk 7" ? ! onSeven (*q) : mark == "Mk 6" ? ! onSix (*q) : mark == "Mk 5" ? ! onFive (*q) : q->getVersionHint() != (mark == "Mk 4" ? 2 : 1)))
                { ++failures; std::cout << "FAIL preset " << preset.name << ": " << id << " is not on " << preset.model << "\n"; }
        }
        // Whatever the panel was set to before, it stands as the table says after. The master tuning is the player's.
        juce::Random random (i);
        for (auto* q : p->getParameters())
            q->setValueNotifyingHost (random.nextFloat());
        const float tune = now ("tune");
        p->setCurrentProgram (i);
        CHECK (p->getCurrentProgram() == i && p->atProgram());
        CHECK (std::abs (now ("tune") - tune) < 1.0e-6f);
        CHECK (p->apvts.getParameter ("model")->getCurrentValueAsText() == preset.model);
        auto fresh = make();
        for (auto* q : p->getParameters())
        {
            const auto id = dynamic_cast<juce::AudioProcessorParameterWithID*> (q)->paramID;
            if (id != "tune" && id != "model" && seen.count (id) == 0)
                CHECK (std::abs (q->getValue() - fresh->apvts.getParameter (id)->getValue()) < 1.0e-6f);
        }
        // Every control it names is there and works on its own instrument, at the position it is given.
        auto shown = panel (*p);
        for (const auto& [id, text] : settingsOf (preset))
        {
            const auto position = juce::String (juce::roundToInt (p->apvts.getRawParameterValue (id)->load()));
            if (! works (*shown, id) && ! works (*shown, id + position)) { ++failures; std::cout << "FAIL preset " << preset.name << ": no " << id << " " << text << " on " << preset.model << "\n"; }
        }
    }
    p->setCurrentProgram (-1);
    p->setCurrentProgram (p->getNumPrograms());
    CHECK (p->getCurrentProgram() == p->getNumPrograms() - 1);

    // A project keeps the preset's name beside the settings, and the settings are what counts.
    const int third = 3;
    p->setCurrentProgram (third);
    set (*p, "volume", -11.0f);
    CHECK (! p->atProgram());
    juce::MemoryBlock block;
    p->getStateInformation (block);
    auto q = make();
    q->setStateInformation (block.getData(), (int) block.getSize());
    CHECK (q->getCurrentProgram() == third && ! q->atProgram());
    CHECK (std::abs (q->apvts.getRawParameterValue ("volume")->load() + 11.0f) < 1.0e-5f);
    // One from before there were any, or with one that is gone: the settings, and no preset's name.
    for (const char* name : { "", "No such sound" })
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
        if (*name == 0) xml->removeAttribute ("preset"); else xml->setAttribute ("preset", name);
        juce::MemoryBlock other;
        juce::AudioProcessor::copyXmlToBinary (*xml, other);
        q->setCurrentProgram (2);
        q->setStateInformation (other.getData(), (int) other.getSize());
        CHECK (q->getCurrentProgram() == 0 && ! q->atProgram());
        CHECK (std::abs (q->apvts.getRawParameterValue ("volume")->load() + 11.0f) < 1.0e-5f);
    }

    // The host hears of a preset chosen on the panel, and not of the one it chose itself: VST3 would answer in the middle of it.
    struct Host final : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& what) override { told += what.programChanged ? 1 : 0; }
        int told = 0;
    } host;
    p->addListener (&host);
    p->setCurrentProgram (4);
    CHECK (host.told == 0);

    // The panel's menu: it has them all, it follows, and a sound that was changed can be chosen again.
    p->setCurrentProgram (1);
    auto e = panel (*p);
    auto* menu = dynamic_cast<juce::ComboBox*> (find (*e, "preset"));
    CHECK (menu != nullptr);
    if (menu == nullptr)
        return;
    const auto look = [&] { dynamic_cast<juce::Timer&> (*e).timerCallback(); };
    CHECK (menu->getNumItems() >= p->getNumPrograms());   // and the player's own
    CHECK (menu->getSelectedId() == 2);
    menu->setSelectedId (3, juce::sendNotificationSync);
    CHECK (p->getCurrentProgram() == 2 && p->atProgram());
    CHECK (host.told == 1);
    set (*p, "volume", -11.0f);
    look();
    CHECK (menu->getSelectedId() == 0 && menu->getText() == juce::String (presets[2].name) + " *");
    menu->setSelectedId (3, juce::sendNotificationSync);
    CHECK (p->atProgram());
    look();
    CHECK (menu->getText() == presets[2].name);
    p->removeListener (&host);
}

// The player's own presets: files in a folder, beside the built-in ones and never in their place.
static void testOwn()
{
    const juce::TemporaryFile place { juce::String() };
    const auto folder = place.getFile();
    const auto with = [&] { auto p = make(); p->presetFolder = folder; return p; };
    CHECK (make()->presetFolder == juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Audio/Presets/Antiphase/Antiphase Synth"));
    const auto now = [] (SynthProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); };
    auto p = with();
    CHECK (p->ownPresets().isEmpty() && ! folder.exists());   // nothing is written before something is saved

    // Saved: the menu has it, the panel stands as it says, and every value comes back as it was, not as it reads.
    p->setCurrentProgram (30);
    juce::Random random (5);
    for (auto* q : p->getParameters())
        q->setValueNotifyingHost (random.nextFloat());
    std::vector<float> was;
    for (auto* q : p->getParameters())
        was.push_back (q->getValue());
    CHECK (! p->atProgram());
    CHECK (p->savePreset (folder.getChildFile ("Mine 2.5.antiphase")));
    CHECK (p->ownPresets() == juce::StringArray { "Mine 2.5" });
    CHECK (p->presetName() == "Mine 2.5" && p->atProgram());
    CHECK (p->getNumPrograms() == (int) std::size (presets) && p->getCurrentProgram() == 30);   // the host's list is as it was
    set (*p, "cutoff", 0.123f);
    set (*p, "tune", 7.0f);
    CHECK (! p->atProgram());

    // Another instance finds it, and the tuning stays the player's.
    auto q = with();
    CHECK (q->ownPresets().size() == 1);
    for (auto* synth : { p.get(), q.get() })
    {
        set (*synth, "tune", 7.0f);
        CHECK (synth->loadPreset ("Mine 2.5"));
        CHECK (synth->presetName() == "Mine 2.5" && synth->atProgram());
        for (int i = 0; i < (int) was.size(); ++i)
            if (dynamic_cast<juce::AudioProcessorParameterWithID*> (synth->getParameters()[i])->paramID != "tune")
                CHECK (std::abs (synth->getParameters()[i]->getValue() - was[(size_t) i]) < 1.0e-5f);
        CHECK (std::abs (now (*synth, "tune") - 7.0f) < 1.0e-4f);
    }

    // Saved again under its name, and one in a folder of its own.
    set (*p, "volume", -3.0f);
    CHECK (p->savePreset (folder.getChildFile ("Mine 2.5.antiphase")) && p->atProgram());
    CHECK (q->loadPreset ("Mine 2.5") && std::abs (now (*q, "volume") + 3.0f) < 1.0e-4f);
    CHECK (p->savePreset (folder.getChildFile ("Basses/Low.antiphase")) && p->presetName() == "Basses/Low");
    CHECK (p->ownPresets() == juce::StringArray ({ "Basses/Low", "Mine 2.5" }));

    // A project keeps its name and its settings, with the file there or gone.
    CHECK (p->loadPreset ("Mine 2.5"));
    juce::MemoryBlock clean, edited;
    p->getStateInformation (clean);
    set (*p, "volume", -5.0f);
    p->getStateInformation (edited);
    q->setStateInformation (clean.getData(), (int) clean.getSize());
    CHECK (q->presetName() == "Mine 2.5" && q->atProgram() && q->getCurrentProgram() == 30);
    q->setStateInformation (edited.getData(), (int) edited.getSize());
    CHECK (q->presetName() == "Mine 2.5" && ! q->atProgram() && std::abs (now (*q, "volume") + 5.0f) < 1.0e-4f);
    auto elsewhere = make();
    elsewhere->presetFolder = folder.getChildFile ("none");
    elsewhere->setStateInformation (clean.getData(), (int) clean.getSize());
    CHECK (elsewhere->presetName() == "Mine 2.5" && ! elsewhere->atProgram() && std::abs (now (*elsewhere, "volume") + 3.0f) < 1.0e-4f);

    // A built-in one after it, also the one that was current before.
    q->setCurrentProgram (30);
    CHECK (q->presetName() == presets[30].name && q->atProgram());

    // What is no preset is refused and changes nothing; what is missing or impossible in one is not taken.
    folder.getChildFile ("Junk.antiphase").replaceWithText ("rubbish");
    folder.getChildFile ("Odd.antiphase").replaceWithText ("<state><PARAM id=\"cutoff\" value=\"nan\"/><PARAM id=\"level\" value=\"rubbish\"/><PARAM id=\"volume\" value=\"900\"/><PARAM id=\"nothing\" value=\"1\"/><PARAM id=\"model\" value=\"1\"/></state>");
    folder.getSiblingFile (folder.getFileName() + "x.antiphase").replaceWithText ("<state/>");
    for (const auto& name : { juce::String ("Junk"), juce::String ("Not there"), juce::String(), "../" + folder.getFileName() + "x" })
        CHECK (! q->loadPreset (name) && q->presetName() == presets[30].name && q->atProgram());
    folder.getSiblingFile (folder.getFileName() + "x.antiphase").deleteFile();
    CHECK (q->loadPreset ("Odd") && q->atProgram());
    CHECK (now (*q, "volume") == 12.0f && std::abs (now (*q, "cutoff") - 0.6f) < 1.0e-5f && std::abs (now (*q, "level") - 0.76f) < 1.0e-5f && now (*q, "model") == 1.0f);
    // One that cannot be written says so. One saved elsewhere is written, and is not what the menu shows.
    CHECK (! q->savePreset (folder.getChildFile ("Junk.antiphase/Deeper.antiphase")) && q->presetName() == "Odd");
    const juce::TemporaryFile outside (".antiphase");
    CHECK (q->savePreset (outside.getFile()) && outside.getFile().existsAsFile() && q->presetName() == "Odd");

    // The menu: they come after the built-in ones and can be chosen; a new one is there when it opens.
    auto e = panel (*q);
    auto* menu = dynamic_cast<juce::ComboBox*> (find (*e, "preset"));
    CHECK (menu != nullptr && works (*e, "savePreset"));
    const auto idOf = [&] (const juce::String& name) { for (int i = menu->getNumItems(); --i >= 0;) if (menu->getItemText (i) == name) return menu->getItemId (i); return 0; };
    const auto look = [&] { dynamic_cast<juce::Timer&> (*e).timerCallback(); };
    CHECK (menu->getText() == "Odd");
    menu->setSelectedId (idOf ("Mine 2.5"), juce::sendNotificationSync);
    CHECK (q->presetName() == "Mine 2.5" && q->atProgram());
    set (*q, "volume", 1.0f);
    look();
    CHECK (menu->getText() == "Mine 2.5 *" && menu->getSelectedId() == 0);
    CHECK (q->savePreset (folder.getChildFile ("Brand new.antiphase")));
    look();
    CHECK (menu->getText() == "Brand new");
    menu->setSelectedId (3, juce::sendNotificationSync);
    CHECK (q->presetName() == presets[2].name);
    // As a click does it: the menu tells of the choice a moment later, and the panel may look in between.
    for (const char* name : { "Mine 2.5", presets[7].name })
    {
        menu->setSelectedId (idOf (name));
        look();
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.05, false);   // the messages that wait
        CHECK (q->presetName() == name && menu->getText() == name);
    }

    // What the save dialog comes back with: nothing, a name without the ending beside one that has it, a place elsewhere.
    auto& saver = dynamic_cast<PresetSaver&> (*e);
    const auto count = q->ownPresets().size();
    CHECK (saver.saveTo ({}).isEmpty() && q->ownPresets().size() == count && q->presetName() == presets[7].name);
    CHECK (saver.saveTo (folder.getChildFile ("Plain")).isEmpty() && q->presetName() == "Plain" && menu->getText() == "Plain");
    CHECK (saver.saveTo (folder.getChildFile ("Plain")).isEmpty() && q->ownPresets().size() == count + 2);   // not over the first
    CHECK (saver.saveTo (outside.getFile()).startsWith ("Saved"));
    CHECK (saver.saveTo (folder.getChildFile ("Junk.antiphase/Deeper.antiphase")).startsWith ("The preset was not saved"));
    folder.deleteRecursively();
}

// Each one played where it is meant to be: heard, about as loud as the others, never too loud, and quiet again after.
static void hearPresets (const char* model, int odd = -1)
{
    for (int i = 1; i < (int) std::size (presets); ++i)
    {
        const auto& preset = presets[i];
        if (juce::String (preset.model) != model || (odd >= 0 && i % 2 != odd))
            continue;
        const bool mono = juce::String (model) == "Mk 4" || juce::String (model) == "Mk 6";
        const auto chord = [&] (std::initializer_list<int> steps, double seconds)
        {
            auto s = make();
            s->setCurrentProgram (i);
            play (*s, 0.1);   // the knobs take a buffer to get there
            std::vector<std::pair<int, Midi>> notes;
            for (int step : steps)
                if (step == 0 || ! mono)
                    notes.push_back ({ 0, Midi::noteOn (1, preset.key + step, 1.0f) }), notes.push_back ({ 192000, Midi::noteOff (1, preset.key + step) });
            return play (*s, seconds, notes);
        };
        const auto sound = chord ({ 0, 7, 12 }, 10.0);
        double most = 0.0;   // the loudest 0.4 s, 0.1 s apart
        for (int at = 0; at + 19200 <= 192000; at += 4800)
            most = std::max (most, (double) std::max (sound.getRMSLevel (0, at, 19200), sound.getRMSLevel (1, at, 19200)));
        const auto dB = [] (double x) { return juce::Decibels::gainToDecibels (x); };
        const double level = dB (most), after = dB (sound.getRMSLevel (0, sound.getNumSamples() - 24000, 24000));
        const double peak = dB (chord ({ 0, 3, 7, 10, 12, 15 }, 4.0).getMagnitude (0, 192000));   // as many keys as it has voices
        std::cout << model << "  " << juce::String (preset.name).paddedRight (' ', 22) << juce::String (level, 1) << " dB rms, peak " << juce::String (peak, 1) << ", at the end " << juce::String (after, 1) << "\n";
        CHECK (peak < -1.0);
        CHECK (level < -19.0);
        CHECK (level > -21.0 || peak > -3.0);   // a short one is as loud as its peaks allow
        CHECK (after < -50.0);
    }
}

// Not a test: every preset's sound as raw stereo floats at 48 kHz, for the ear or a measurement. 4 s down, 4 s after.
static int render (const juce::File& folder, int first)   // every fourth from there, for four at a time
{
    for (int i = first; i < (int) std::size (presets); i += 4)
    {
        auto s = make();
        s->setCurrentProgram (i);
        play (*s, 0.1);
        const auto sound = play (*s, 8.0, { { 0, Midi::noteOn (1, presets[i].key, 1.0f) }, { 192000, Midi::noteOff (1, presets[i].key) } });
        std::vector<float> both;
        for (int n = 0; n < sound.getNumSamples(); ++n)
            both.push_back (sound.getSample (0, n)), both.push_back (sound.getSample (1, n));
        folder.getChildFile (juce::String (presets[i].name) + ".f32").replaceWithData (both.data(), both.size() * sizeof (float));
    }
    return 0;
}

static void testCost()
{
    for (float model : { 0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f })
    {
        auto p = make();
        for (auto [name, value] : { std::pair { "model", model }, { "resonance", 1.0f }, { "chorus", 1.0f }, { "pulse", 1.0f }, { "sub", 1.0f }, { "osc2Level", 0.7f }, { "osc3Level", 0.7f }, { "monoNoise", 0.5f }, { "feedback", 0.5f }, { "emphasis", 1.0f }, { "index", 0.7f }, { "indexPitch", 1.0f }, { "indexLevel", 1.0f }, { "lock", 1.0f }, { "timbreEnv", 0.5f }, { "gateMode", 0.0f }, { "modDepth", 1.0f }, { "oscMod", 1.0f }, { "filterMod", 1.0f }, { "contour", 1.0f }, { "hpResonance", 1.0f }, { "hpCutoff", 0.5f }, { "lfoToHp", 0.5f } })
            set (*p, name, value);
        std::vector<std::pair<int, Midi>> chord;
        for (int n = 0; n < 6; ++n) chord.push_back ({ 0, Midi::noteOn (1, 40 + 7 * n, 1.0f) });
        const double start = juce::Time::getMillisecondCounterHiRes();
        play (*p, 4.0, chord);
        const double busy = (juce::Time::getMillisecondCounterHiRes() - start) / 4000.0;
        auto idle = make();
        set (*idle, "model", model);
        const double again = juce::Time::getMillisecondCounterHiRes();
        play (*idle, 2.0);
        std::cout << "model " << model << ": six keys take " << busy << " of a core, none " << (juce::Time::getMillisecondCounterHiRes() - again) / 2000.0 << "\n";
        CHECK (busy < 0.6);
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc >= 3 && juce::String (argv[1]) == "--screenshot")
        return screenshot (argv[2], argc >= 4 ? juce::String (argv[3]).getIntValue() : 0);
    if (argc >= 4 && juce::String (argv[1]) == "--render")
        return render (juce::File (argv[2]), juce::String (argv[3]).getIntValue());
    const std::pair<const char*, void (*)()> tests[] = { { "timing", testTiming }, { "keys", testKeys }, { "rates", testRates }, { "state", testState }, { "switch", testSwitch }, { "acts", testActs }, { "wild", testWild }, { "alike", testAlike }, { "mono", testMono }, { "five", testFive }, { "six", testSix }, { "seven", testSeven }, { "panel", testPanel }, { "presets", testPresets }, { "own", testOwn }, { "hear1", [] { hearPresets ("Mk 1"); } }, { "hear2", [] { hearPresets ("Mk 2", 0); } }, { "hear2b", [] { hearPresets ("Mk 2", 1); } }, { "hear3", [] { hearPresets ("Mk 3"); } }, { "hear4", [] { hearPresets ("Mk 4", 0); } }, { "hear4b", [] { hearPresets ("Mk 4", 1); } }, { "hear5", [] { hearPresets ("Mk 5", 0); } }, { "hear5b", [] { hearPresets ("Mk 5", 1); } }, { "hear6", [] { hearPresets ("Mk 6", 0); } }, { "hear6b", [] { hearPresets ("Mk 6", 1); } }, { "hear7", [] { hearPresets ("Mk 7"); } }, { "cost", testCost } };
    int ran = 0;
    for (const auto& [name, test] : tests)
        if (argc < 2 || juce::String (argv[1]) == name)
        {
            test();
            ++ran;
        }
    CHECK (ran > 0);
    std::cout << (failures == 0 ? "ALL TESTS PASSED" : "FAILED") << "\n";
    return failures == 0 ? 0 : 1;
}
