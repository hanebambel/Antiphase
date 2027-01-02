// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#include "SynthProcessor.h"
#include "Presets.h"

using antiphase::SynthParams;

// Everything that slides: its parameter, its place in the engine's settings, its range and where it starts.
// `since`: the version hint. Whatever a release adds takes a higher one than anything before it, and goes to the end:
// some hosts find automation by the order this makes.
struct Slider { const char* id; const char* name; double SynthParams::* member; float low, high, start; int since = 1; float step = 0; };
static const Slider sliders[] = {
    { "lfoRate", "LFO Rate", &SynthParams::lfoRate, 0, 1, 0.4f },
    { "lfoDelay", "LFO Delay", &SynthParams::lfoDelay, 0, 1, 0 },
    { "pitchLfo", "DCO LFO", &SynthParams::pitchLfo, 0, 1, 0 },
    { "pwm", "DCO PWM", &SynthParams::pwm, 0, 1, 0 },
    { "sub", "DCO Sub", &SynthParams::sub, 0, 1, 0 },
    { "noise", "DCO Noise", &SynthParams::noise, 0, 1, 0 },
    { "hpfSlide", "HPF Slide (Mk 1)", &SynthParams::hpf, 0, 1, 0 },
    { "cutoff", "VCF Freq", &SynthParams::cutoff, 0, 1, 0.6f },
    { "resonance", "VCF Res", &SynthParams::resonance, 0, 1, 0 },
    { "envToCutoff", "VCF Env", &SynthParams::envToCutoff, 0, 1, 0 },
    { "lfoToCutoff", "VCF LFO", &SynthParams::lfoToCutoff, 0, 1, 0 },
    { "keyToCutoff", "VCF Keyboard", &SynthParams::keyToCutoff, 0, 1, 0 },
    { "level", "VCA Level", &SynthParams::level, 0, 1, 0.76f },
    { "attack", "Attack", &SynthParams::attack, 0, 1, 0 },
    { "decay", "Decay", &SynthParams::decay, 0, 1, 0.4f },
    { "sustain", "Sustain", &SynthParams::sustain, 0, 1, 1 },
    { "release", "Release", &SynthParams::release, 0, 1, 0.1f },
    { "bendSemitones", "Bend Range", &SynthParams::bendSemitones, 0, 12, 2 },
    { "bendToCutoff", "Bend to VCF", &SynthParams::bendToCutoff, 0, 1, 0 },
    { "tune", "Tune", &SynthParams::tuneCents, -50, 50, 0 },
    { "volume", "Volume", &SynthParams::volumeDb, -24, 12, 0 },
    { "osc2Tune", "Osc 2 Tune", &SynthParams::osc2Tune, -7.5f, 7.5f, 0, 2 },
    { "osc3Tune", "Osc 3 Tune", &SynthParams::osc3Tune, -7.5f, 7.5f, 0, 2 },
    { "osc1Level", "Osc 1 Level", &SynthParams::osc1Level, 0, 1, 0.7f, 2 },
    { "osc2Level", "Osc 2 Level", &SynthParams::osc2Level, 0, 1, 0, 2 },
    { "osc3Level", "Osc 3 Level", &SynthParams::osc3Level, 0, 1, 0, 2 },
    { "monoNoise", "Noise Level", &SynthParams::monoNoise, 0, 1, 0, 2 },
    { "feedback", "Feedback", &SynthParams::feedback, 0, 1, 0, 2 },
    { "modMix", "Mod Mix", &SynthParams::modMix, 0, 1, 0, 2 },
    { "modDepth", "Mod Depth", &SynthParams::modDepth, 0, 1, 0, 2 },
    { "glide", "Glide", &SynthParams::glide, 0, 1, 0, 2 },
    { "monoCutoff", "Cutoff", &SynthParams::monoCutoff, -5, 5, 3, 2 },
    { "emphasis", "Emphasis", &SynthParams::emphasis, 0, 1, 0, 2 },
    { "contour", "Contour Amount", &SynthParams::contourAmount, 0, 1, 0, 2 },
    { "filterAttack", "Filter Attack", &SynthParams::filterAttack, 0, 1, 0, 2 },
    { "filterDecay", "Filter Decay", &SynthParams::filterDecay, 0, 1, 0.5f, 2 },
    { "filterSustain", "Filter Sustain", &SynthParams::filterSustain, 0, 1, 1, 2 },
    { "loudAttack", "Loudness Attack", &SynthParams::loudAttack, 0, 1, 0, 2 },
    { "loudDecay", "Loudness Decay", &SynthParams::loudDecay, 0, 1, 0.5f, 2 },
    { "loudSustain", "Loudness Sustain", &SynthParams::loudSustain, 0, 1, 1, 2 },
    { "osc1Pitch", "Osc 1 Frequency", &SynthParams::osc1Pitch, -36, 12, 0, 3, 1 },
    { "osc2Pitch", "Osc 2 Frequency", &SynthParams::osc2Pitch, -36, 12, 0, 3, 1 },
    { "osc2Fine", "Osc 2 Fine", &SynthParams::osc2Fine, 0, 1, 0, 3 },
    { "osc1Width", "Osc 1 Width", &SynthParams::osc1Width, 0, 1, 0.5f, 3 },
    { "osc2Width", "Osc 2 Width", &SynthParams::osc2Width, 0, 1, 0.5f, 3 },
    { "polyEnv", "Voice Mod Filter Env", &SynthParams::polyEnv, 0, 1, 0, 3 },
    { "polyOsc", "Voice Mod Osc 2", &SynthParams::polyOsc, 0, 1, 0, 3 },
    { "filterRelease", "Filter Release", &SynthParams::filterRelease, 0, 1, 0.1f, 3 },
    { "pulseWidth", "Osc 1 Pulse Width", &SynthParams::pulseWidth, 0, 1, 0, 4 },
    { "osc2Interval", "Osc 2 Interval", &SynthParams::osc2Interval, -13.4f, 13.4f, 0, 4 },
    { "hpCutoff", "High-pass Freq", &SynthParams::hpCutoff, 0, 1, 0, 4 },
    { "hpResonance", "High-pass Res", &SynthParams::hpResonance, 0, 1, 0, 4 },
    { "lfoToHp", "High-pass LFO", &SynthParams::lfoToHp, 0, 1, 0, 4 },
    { "envToHp", "High-pass Env", &SynthParams::envToHp, 0, 1, 0, 4 },
    { "lfoShape", "LFO Shape", &SynthParams::lfoShape, 0, 1, 0.5f, 4 },
    { "pitchDelay", "Pitch Env Delay", &SynthParams::pitchDelay, 0, 1, 0, 4 },
    { "pitchAttack", "Pitch Env Attack", &SynthParams::pitchAttack, 0, 1, 0, 4 },
    { "pitchRelease", "Pitch Env Release", &SynthParams::pitchRelease, 0, 1, 0, 4 },
    { "pitchEnv", "Pitch Env Depth", &SynthParams::pitchEnv, 0, 1, 0, 4 },
    { "hold", "Hold", &SynthParams::hold, 0, 1, 0, 4 },
    { "timbre", "Timbre", &SynthParams::timbre, 0, 1, 0.3f, 5 },
    { "symmetry", "Symmetry", &SynthParams::symmetry, 0, 1, 0.5f, 5 },
    { "order", "Order", &SynthParams::order, 0, 1, 0.5f, 5 },
    { "timbreEnv", "Timbre Env", &SynthParams::timbreEnv, 0, 1, 0, 5 },
    { "modPitch", "Mod Osc Frequency", &SynthParams::modPitch, -48, 48, 0, 5, 1 },
    { "index", "Mod Index", &SynthParams::index, 0, 1, 0, 5 },
};

static juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using Choice = juce::AudioParameterChoice;
    auto id = [] (const char* name) { return juce::ParameterID { name, 1 }; };
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<Choice> (id ("model"), "Model", juce::StringArray { "Mk 1", "Mk 2", "Mk 3", "Mk 4", "Mk 5", "Mk 6", "Mk 7" }, 2),
                std::make_unique<Choice> (id ("range"), "DCO Range", juce::StringArray { "16'", "8'", "4'" }, 1),
                std::make_unique<Choice> (id ("saw"), "DCO Saw", juce::StringArray { "Off", "On" }, 1),
                std::make_unique<Choice> (id ("pulse"), "DCO Pulse", juce::StringArray { "Off", "On" }, 0),
                std::make_unique<Choice> (id ("pwmSource"), "PWM Source", juce::StringArray { "LFO", "Manual", "Env" }, 1),
                std::make_unique<Choice> (id ("envInverted"), "VCF Env Polarity", juce::StringArray { "+", "-" }, 0),
                std::make_unique<Choice> (id ("gate"), "VCA Mode", juce::StringArray { "Env", "Gate" }, 0),
                // Named by what they do, so that the switch means the same on both: Mk 2 has the last four, Mk 3 the first.
                std::make_unique<Choice> (id ("hpf"), "HPF (Mk 2, 3)", juce::StringArray { "Bass boost", "Flat", "Low", "Middle", "High" }, 1),
                std::make_unique<Choice> (id ("chorus"), "Chorus", juce::StringArray { "Off", "I", "II", "I+II" }, 0));
    const auto slide = [&layout] (const Slider& s)
    {
        // Panel sliders read 0 to 10, as printed beside them; the rest in their own units.
        const float scale = s.high == 1.0f ? 10.0f : 1.0f;
        const bool sign = s.low < 0.0f;
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { s.id, s.since }, s.name, juce::NormalisableRange<float> (s.low, s.high, s.step), s.start,
            juce::AudioParameterFloatAttributes()
                .withLabel (s.member == &SynthParams::volumeDb ? "dB" : s.member == &SynthParams::tuneCents ? "ct" : s.member == &SynthParams::bendSemitones || s.member == &SynthParams::osc2Tune || s.member == &SynthParams::osc3Tune || s.member == &SynthParams::osc2Interval || s.step > 0.0f ? "st" : "")
                .withStringFromValueFunction ([=] (float v, int) { return (sign && scale * v >= 0.05f ? "+" : "") + juce::String (std::abs (scale * v) < 0.05f ? 0.0f : scale * v, s.step > 0.0f ? 0 : 1); })
                .withValueFromStringFunction ([=] (const juce::String& text) { return text.getFloatValue() / scale; })));
    };
    for (const auto& s : sliders)
        if (s.since < 3)
            slide (s);
    // Mk 4's switches.
    const juce::StringArray feet { "LO", "32'", "16'", "8'", "4'", "2'" };
    int since = 2;
    const auto add = [&] (const juce::String& name, const char* title, const juce::StringArray& positions, int start)
    {
        layout.add (std::make_unique<Choice> (juce::ParameterID { name, since }, title, positions, start));
    };
    add ("osc1Range", "Osc 1 Range", feet, 3);
    add ("osc2Range", "Osc 2 Range", feet, 3);
    add ("osc3Range", "Osc 3 Range", feet, 3);
    add ("osc1Wave", "Osc 1 Wave", { "Triangle", "Triangle-saw", "Saw", "Square", "Wide pulse", "Narrow pulse", "Round saw" }, 2);
    add ("osc2Wave", "Osc 2 Wave", { "Triangle", "Triangle-saw", "Saw", "Square", "Wide pulse", "Narrow pulse", "Round saw" }, 2);
    add ("osc3Wave", "Osc 3 Wave", { "Triangle", "Rising saw", "Saw", "Square", "Wide pulse", "Narrow pulse", "Round saw" }, 2);
    add ("osc3Control", "Osc 3 Keyboard", { "Off", "On" }, 1);
    add ("oscMod", "Mod to Oscillators", { "Off", "On" }, 0);
    add ("filterMod", "Mod to Filter", { "Off", "On" }, 0);
    add ("noiseColour", "Noise Colour", { "White", "Pink" }, 0);
    add ("follow", "Filter Keyboard", { "Off", "1/3", "2/3", "Full" }, 0);
    add ("monoRelease", "Release", { "Off", "On" }, 0);
    // What Mk 5 has of its own.
    for (const auto& s : sliders)
        if (s.since == 3)
            slide (s);
    since = 3;
    add ("sync", "Osc 1 Sync", { "Off", "On" }, 0);
    add ("osc2Saw", "Osc 2 Saw", { "Off", "On" }, 1);
    add ("osc2Triangle", "Osc 2 Triangle", { "Off", "On" }, 0);
    add ("osc2Pulse", "Osc 2 Pulse", { "Off", "On" }, 0);
    add ("osc2Low", "Osc 2 Low", { "Off", "On" }, 0);
    add ("osc2Keys", "Osc 2 Keyboard", { "Off", "On" }, 1);
    add ("polyPitch", "Voice Mod to Osc 1", { "Off", "On" }, 0);
    add ("polyWidth", "Voice Mod to Width 1", { "Off", "On" }, 0);
    add ("polyFilter", "Voice Mod to Filter", { "Off", "On" }, 0);
    add ("lfoSaw", "LFO Saw", { "Off", "On" }, 0);
    add ("lfoTriangle", "LFO Triangle", { "Off", "On" }, 1);
    add ("lfoSquare", "LFO Square", { "Off", "On" }, 0);
    add ("wheelPitch", "Mod to Pitch", { "Off", "1", "2", "Both" }, 3);
    add ("wheelWidth", "Mod to Width", { "Off", "1", "2", "Both" }, 0);
    add ("unison", "Unison", { "Off", "On" }, 0);
    // And Mk 6.
    for (const auto& s : sliders)
        if (s.since == 4)
            slide (s);
    since = 4;
    add ("osc1Form", "Osc 1 Form", { "Triangle", "Saw", "Pulse", "Noise" }, 1);
    add ("osc1Feet", "Osc 1 Scale", { "32'", "16'", "8'", "4'" }, 2);
    add ("osc2Form", "Osc 2 Form", { "Saw", "Square", "Narrow pulse", "Ring" }, 0);
    add ("osc2Feet", "Osc 2 Scale", { "16'", "8'", "4'", "2'" }, 1);
    // And Mk 7.
    for (const auto& s : sliders)
        if (s.since == 5)
            slide (s);
    since = 5;
    add ("foldWave", "Folding Osc Wave", { "Shaped", "Sine", "Square" }, 0);
    add ("modWave", "Mod Osc Wave", { "Triangle", "Square", "Saw" }, 0);
    add ("modRange", "Mod Osc Range", { "Low", "High" }, 1);
    add ("modKeys", "Mod Osc Keyboard", { "Off", "On" }, 1);
    add ("lock", "Mod Osc Lock", { "Off", "On" }, 0);
    add ("indexPitch", "Mod to Pitch of Folding Osc", { "Off", "On" }, 0);
    add ("indexTimbre", "Mod to Timbre", { "Off", "On" }, 1);
    add ("indexLevel", "Mod to Level", { "Off", "On" }, 0);
    add ("gateMode", "Gate Mode", { "Gate", "Low-pass" }, 1);   // as the others start: the envelope turns the loudness
    return layout;
}

SynthProcessor::SynthProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      PresetBank (apvts, presets, (int) std::size (presets), "Antiphase Synth", ".antiphase"),
      apvts (*this, nullptr, "state", createLayout())
{
    readPresets();
}

bool SynthProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const int out = layouts.getMainOutputChannels();
    return layouts.getMainInputChannels() == 0 && (out == 1 || out == 2);
}

SynthParams SynthProcessor::currentParams() const
{
    auto value = [this] (const char* id) { return (double) apvts.getRawParameterValue (id)->load(); };
    auto choice = [&] (const char* id) { return (int) std::lround (value (id)); };
    SynthParams p;
    for (const auto& s : sliders)
        p.*s.member = value (s.id);
    p.model = choice ("model");
    p.hpf = p.model == 0 ? 3.0 * p.hpf : p.model == 1 ? std::max (0, choice ("hpf") - 1) : std::min (3, choice ("hpf"));
    p.range = choice ("range");
    p.saw = choice ("saw") > 0;
    p.pulse = choice ("pulse") > 0;
    p.pwmSource = choice ("pwmSource");
    p.envInverted = choice ("envInverted") > 0;
    p.gate = choice ("gate") > 0;
    p.chorus = choice ("chorus");
    p.oscRange[0] = choice ("osc1Range"), p.oscRange[1] = choice ("osc2Range"), p.oscRange[2] = choice ("osc3Range");
    p.oscWave[0] = choice ("osc1Wave"), p.oscWave[1] = choice ("osc2Wave"), p.oscWave[2] = choice ("osc3Wave");
    p.osc3Control = choice ("osc3Control") > 0;
    p.oscMod = choice ("oscMod") > 0;
    p.filterMod = choice ("filterMod") > 0;
    p.pink = choice ("noiseColour") > 0;
    p.follow = choice ("follow");
    p.monoRelease = choice ("monoRelease") > 0;
    p.sync = choice ("sync") > 0;
    p.osc2Saw = choice ("osc2Saw") > 0, p.osc2Triangle = choice ("osc2Triangle") > 0, p.osc2Pulse = choice ("osc2Pulse") > 0;
    p.osc2Low = choice ("osc2Low") > 0, p.osc2Keys = choice ("osc2Keys") > 0;
    p.polyPitch = choice ("polyPitch") > 0, p.polyWidth = choice ("polyWidth") > 0, p.polyFilter = choice ("polyFilter") > 0;
    p.lfoSaw = choice ("lfoSaw") > 0, p.lfoTriangle = choice ("lfoTriangle") > 0, p.lfoSquare = choice ("lfoSquare") > 0;
    p.wheelPitch = choice ("wheelPitch"), p.wheelWidth = choice ("wheelWidth");
    p.unison = choice ("unison") > 0;
    p.osc1Form = choice ("osc1Form"), p.osc1Feet = choice ("osc1Feet"), p.osc2Form = choice ("osc2Form"), p.osc2Feet = choice ("osc2Feet");
    p.foldWave = choice ("foldWave"), p.modWave = choice ("modWave");
    p.modLow = choice ("modRange") == 0, p.modKeys = choice ("modKeys") > 0, p.lock = choice ("lock") > 0;
    p.indexPitch = choice ("indexPitch") > 0, p.indexTimbre = choice ("indexTimbre") > 0, p.indexLevel = choice ("indexLevel") > 0;
    p.lowpassOnly = choice ("gateMode") > 0;
    return p;
}

void SynthProcessor::prepareToPlay (double sampleRate, int blockSize)
{
    // The voices run at 176.4 kHz or more: four times the host's rate at 44.1 and 48 kHz, twice at 96.
    int doublings = 0;
    while (doublings < 4 && sampleRate * (1 << doublings) < 176400.0)
        ++doublings;
    maxBlock = juce::jmax (1, blockSize);
    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
        2, (size_t) doublings, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, false);
    oversampling->initProcessing ((size_t) maxBlock);
    scratch.setSize (2, maxBlock);

    // How late the way down alone is: JUCE only tells there and back. One click through it, and where its middle is.
    double sum = 0.0, moment = 0.0;
    for (int i = 0; i < 512; ++i)
    {
        scratch.clear();
        juce::dsp::AudioBlock<float> one (scratch.getArrayOfWritePointers(), 2, 1);
        auto up = oversampling->processSamplesUp (one);
        up.clear();
        if (i == 0)
            up.setSample (0, 0, 1.0f);
        oversampling->processSamplesDown (one);
        sum += one.getSample (0, 0);
        moment += i * (double) one.getSample (0, 0);
    }
    oversampling->reset();
    setLatencySamples (juce::roundToInt (moment / sum));

    previous = currentParams();
    const auto ready = [&] (auto& engine) { engine.setParams (previous); engine.prepare (sampleRate * (1 << doublings)); };
    ready (synth), ready (mono), ready (five), ready (semi), ready (gated);
}

void SynthProcessor::reset()
{
    if (oversampling != nullptr)
        oversampling->reset();
    synth.reset();
    mono.reset();
    five.reset();
    semi.reset();
    gated.reset();
}

void SynthProcessor::midi (const juce::MidiMessage& m)
{
    const auto all = [this] (auto&& tell) { tell (synth); tell (mono); tell (five); tell (semi); tell (gated); };
    // No velocity: the instruments' keys are switches.
    if (m.isNoteOn())
        all ([&] (auto& s) { s.noteOn (m.getNoteNumber()); });
    else if (m.isNoteOff())
        all ([&] (auto& s) { s.noteOff (m.getNoteNumber()); });
    else if (m.isPitchWheel())
        all ([&] (auto& s) { s.setBend (juce::jlimit (-1.0, 1.0, (m.getPitchWheelValue() - 8192) / 8191.0)); });
    else if (m.isControllerOfType (1))
        all ([&] (auto& s) { s.setWheel (m.getControllerValue() / 127.0); });
    else if (m.isSustainPedalOn() || m.isSustainPedalOff())
        all ([&] (auto& s) { s.setHold (m.isSustainPedalOn()); });
    else if (m.isAllNotesOff() || m.isAllSoundOff())
        all ([] (auto& s)
        {
            s.setHold (false);
            for (int note = 0; note < 128; ++note)
                s.noteOff (note);
        });
}

void SynthProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& messages)
{
    juce::ScopedNoDenormals noDenormals;
    const int outs = getTotalNumOutputChannels(), total = buffer.getNumSamples();
    keys.processNextMidiBuffer (messages, 0, total, true);   // adds what is played on the panel
    if (oversampling == nullptr || outs < 1 || total == 0)
        return;

    // As in the effect, the sliders travel over the block from where the last one left them, in short pieces. A
    // piece also ends where the next message is due.
    const auto target = currentParams();
    auto next = messages.begin();
    for (int pos = 0; pos < total;)
    {
        for (; next != messages.end() && (*next).samplePosition <= pos; ++next)
            midi ((*next).getMessage());
        int count = juce::jmin (32, maxBlock, total - pos);
        if (next != messages.end())
            count = juce::jmin (count, (*next).samplePosition - pos);

        auto now = target;
        const double t = (double) (pos + count) / total;
        for (const auto& s : sliders)
            now.*s.member = previous.*s.member + t * (target.*s.member - previous.*s.member);
        if (target.model > 0 || previous.model > 0)   // a switch there: nothing in between
            now.hpf = target.hpf;
        const auto chosen = [&] (auto&& tell) { now.model == 6 ? tell (gated) : now.model == 5 ? tell (semi) : now.model == 4 ? tell (five) : now.model == 3 ? tell (mono) : tell (synth); };
        chosen ([&] (auto& engine) { engine.setParams (now); });

        scratch.clear();
        juce::dsp::AudioBlock<float> block (scratch.getArrayOfWritePointers(), 2, (size_t) count);
        auto up = oversampling->processSamplesUp (block);   // ponytail: raises silence only to get at its buffer; a way down of our own if that ever costs
        float* left = up.getChannelPointer (0);
        float* right = up.getChannelPointer (1);
        chosen ([&] (auto& engine)
        {
            for (size_t i = 0; i < up.getNumSamples(); ++i)
            {
                double l = 0.0, r = 0.0;
                engine.process (l, r);
                left[i] = (float) l;
                right[i] = (float) r;
            }
        });
        oversampling->processSamplesDown (block);

        if (outs == 1)
        {
            buffer.copyFrom (0, pos, scratch.getReadPointer (0), count, 0.5f);
            buffer.addFrom (0, pos, scratch, 1, 0, count, 0.5f);
        }
        else
            for (int ch = 0; ch < 2; ++ch)
                buffer.copyFrom (ch, pos, scratch, ch, 0, count);
        pos += count;
    }
    for (; next != messages.end(); ++next)   // none should be left, but a key up that is lost sounds for ever
        midi ((*next).getMessage());
    previous = target;
    for (int side = 0; side < 2; ++side)
        outputPeak[side] = juce::jmax (outputPeak[side].load(), buffer.getMagnitude (juce::jmin (side, outs - 1), 0, total));
}

void SynthProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
    {
        putInto (*xml);
        copyXmlToBinary (*xml, dest);
    }
}

void SynthProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (apvts.state.getType()))
    {
        takeFrom (*xml);
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SynthProcessor();
}
