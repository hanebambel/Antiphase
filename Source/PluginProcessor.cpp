// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#include "PluginProcessor.h"

// The note values of the synced delay, by length, in quarter notes.
static const double noteBeats[] = { 0.125, 1.0 / 6.0, 0.25, 1.0 / 3.0, 0.375, 0.5, 2.0 / 3.0, 0.75, 1.0, 1.5, 2.0 };
static const char* const noteNames[] = { "1/32", "1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4", "1/4.", "1/2" };

static juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using Float = juce::AudioParameterFloat;
    using Choice = juce::AudioParameterChoice;
    using Range = juce::NormalisableRange<float>;
    auto id = [] (const char* name) { return juce::ParameterID { name, 1 }; };
    // Added with the delay. An Audio Unit host keeps its automation in order only if later parameters count higher.
    auto added = [] (const char* name) { return juce::ParameterID { name, 2 }; };
    auto addedLater = [] (const char* name) { return juce::ParameterID { name, 3 }; };   // the filter's off switch, and tempo sync
    auto addedFourth = [] (const char* name) { return juce::ParameterID { name, 4 }; };  // the ladder's overload loop
    auto addedFifth = [] (const char* name) { return juce::ParameterID { name, 5 }; };   // the overdrive
    auto addedSixth = [] (const char* name) { return juce::ParameterID { name, 6 }; };   // auto gain
    auto addedSeventh = [] (const char* name) { return juce::ParameterID { name, 7 }; };   // the saturation
    auto addedEighth = [] (const char* name) { return juce::ParameterID { name, 8 }; };   // the limiter
    auto addedNinth = [] (const char* name) { return juce::ParameterID { name, 9 }; };   // the compressor
    // Values read the way a person would write them, here and on the panel: "+6.0" (dB), "1.25 kHz", "62" (%).
    auto decibels = [] (bool bottomIsOff)
    {
        return juce::AudioParameterFloatAttributes().withLabel ("dB")
            .withStringFromValueFunction ([bottomIsOff] (float v, int)
            {
                if (bottomIsOff && v <= -59.95f)
                    return juce::String ("off");
                return std::abs (v) < 0.05f ? juce::String ("0.0") : (v > 0.0f ? "+" : "") + juce::String (v, 1);
            })
            .withValueFromStringFunction ([] (const juce::String& text) { return text.containsIgnoreCase ("off") ? -60.0f : text.getFloatValue(); });
    };
    const auto hertz = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction ([] (float v, int) { return v < 999.5f ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.0f, 2) + " kHz"; })
        .withValueFromStringFunction ([] (const juce::String& text) { return text.getFloatValue() * (text.containsIgnoreCase ("k") ? 1000.0f : 1.0f); });
    const auto percent = juce::AudioParameterFloatAttributes().withLabel ("%")
        .withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (100.0f * v)); })
        .withValueFromStringFunction ([] (const juce::String& text) { return text.getFloatValue() / 100.0f; });
    const Range octaves (10.0f, 40000.0f,
                         [] (float lo, float hi, float t) { return lo * std::pow (hi / lo, t); },
                         [] (float lo, float hi, float v) { return std::log (v / lo) / std::log (hi / lo); });
    // 4096 clock periods of 10 to 148 us. Kept to hundredths of a millisecond, so that a value set through the
    // knob's scale and read back is the same value (Apple's validator checks the default that way).
    const Range echoTime (41.0f, 606.0f,
                          [] (float lo, float hi, float t) { return lo * std::pow (hi / lo, t); },
                          [] (float lo, float hi, float v) { return std::log (v / lo) / std::log (hi / lo); },
                          [] (float lo, float hi, float v) { return juce::jlimit (lo, hi, std::round (100.0f * v) / 100.0f); });
    const auto milliseconds = juce::AudioParameterFloatAttributes().withLabel ("ms")
        .withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v)); });
    // The compressor's: a knob's place, read as the ratio it gives far over the threshold; and times spread evenly in octaves.
    const auto ratio = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction ([] (float v, int)
        {
            const double r = antiphase::Compressor::ratioFor (v);
            return r < 0.0 || r > 30.0 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x9e:1")) : juce::String (r, 1) + ":1";
        })
        .withValueFromStringFunction ([] (const juce::String& text)
        {
            const double wanted = text.getDoubleValue();
            double lo = 0.0, hi = 1.0;
            for (int i = 0; i < 30 && wanted > 0.0; ++i)
            {
                const double r = antiphase::Compressor::ratioFor (0.5 * (lo + hi));
                (r > 0.0 && r < wanted ? lo : hi) = 0.5 * (lo + hi);
            }
            return (float) (wanted > 0.0 ? lo : 1.0);
        });
    const auto even = [] (float least, float most)
    {
        return Range (least, most, [] (float lo, float hi, float t) { return lo * std::pow (hi / lo, t); },
                      [] (float lo, float hi, float v) { return std::log (v / lo) / std::log (hi / lo); },
                      [] (float lo, float hi, float v) { return juce::jlimit (lo, hi, std::round (100.0f * v) / 100.0f); });
    };
    const auto shortTimes = juce::AudioParameterFloatAttributes().withLabel ("ms")
        .withStringFromValueFunction ([] (float v, int) { return juce::String (v, v < 9.95f ? 1 : 0); });
    return {
        std::make_unique<Float> (id ("drive"), "Drive", Range (-24.0f, 24.0f), 0.0f, decibels (false)),
        std::make_unique<Float> (id ("cutoff"), "Cutoff", octaves, 40000.0f, hertz),
        std::make_unique<Float> (id ("resonance"), "Resonance", Range (0.0f, 1.0f), 0.0f, percent),
        std::make_unique<Choice> (id ("hpf"), "HPF", juce::StringArray { "0 Bass boost", "1 Flat", "2 (225 Hz)", "3 (720 Hz)" }, 1),
        std::make_unique<Choice> (id ("chorus"), "Chorus", juce::StringArray { "Off", "I", "II", "I+II" }, 0),
        std::make_unique<Float> (id ("noise"), "Hiss", Range (-60.0f, 40.0f), 0.0f, decibels (true)),
        std::make_unique<Float> (id ("output"), "Output", Range (-24.0f, 24.0f), 0.0f, decibels (false)),
        std::make_unique<Choice> (id ("channels"), "Channels", juce::StringArray { "Matched", "Apart" }, 0),
        std::make_unique<Choice> (id ("filter"), "Filter", juce::StringArray { "OTA", "Ladder", "Current", "Two-pole" }, 0),
        std::make_unique<Choice> (added ("delay"), "Delay", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Float> (added ("delayTime"), "Delay Time", echoTime, 300.0f, milliseconds),
        std::make_unique<Float> (added ("delayRepeats"), "Delay Repeats", Range (0.0f, 1.0f), 0.3f, percent),
        std::make_unique<Float> (added ("delayLevel"), "Delay Level", Range (-30.0f, 10.0f), -6.0f, decibels (false)),
        std::make_unique<Choice> (added ("order"), "Order", juce::StringArray { "Filter > Chorus > Delay", "Filter > Delay > Chorus", "Chorus > Filter > Delay",
                                                                                "Chorus > Delay > Filter", "Delay > Filter > Chorus", "Delay > Chorus > Filter" }, 0),
        std::make_unique<Choice> (addedLater ("filterOn"), "Filter On", juce::StringArray { "Off", "On" }, 1),
        std::make_unique<Choice> (addedLater ("delaySync"), "Delay Sync", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Choice> (addedLater ("delayNote"), "Delay Note", juce::StringArray (noteNames, 11), 8),
        std::make_unique<Float> (addedFourth ("overload"), "Overload", Range (0.0f, 1.0f), 0.0f, percent),
        std::make_unique<Choice> (addedFifth ("overdrive"), "Overdrive", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Float> (addedFifth ("overdriveGain"), "Overdrive Gain", Range (0.0f, 1.0f), 0.5f, percent),
        std::make_unique<Float> (addedFifth ("overdriveTone"), "Overdrive Tone", Range (0.0f, 1.0f), 0.5f, percent),
        std::make_unique<Float> (addedFifth ("overdriveVolume"), "Overdrive Volume", Range (0.0f, 1.0f), 1.0f, percent),
        std::make_unique<Choice> (addedFifth ("overdriveMode"), "Overdrive Mode", juce::StringArray { "Soft", "Hard" }, 0),
        // Where it stands among the other three blocks, whose own order is the parameter above.
        std::make_unique<Choice> (addedFifth ("overdrivePlace"), "Overdrive Place", juce::StringArray { "1st", "2nd", "3rd", "4th" }, 0),
        std::make_unique<Choice> (addedSixth ("autoGain"), "Auto Gain", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Choice> (addedSeventh ("saturation"), "Saturation", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Float> (addedSeventh ("saturationInput"), "Saturation Input", Range (-6.0f, 12.0f), 0.0f, decibels (false)),
        std::make_unique<Float> (addedSeventh ("saturationAmount"), "Saturation Amount", Range (0.0f, 1.0f), 0.5f, percent),
        std::make_unique<Float> (addedSeventh ("saturationCurve"), "Saturation Curve", Range (-50.0f, 50.0f), 0.0f, juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { const int n = juce::roundToInt (v); return (n > 0 ? "+" : "") + juce::String (n); })
            .withValueFromStringFunction ([] (const juce::String& text) { return text.getFloatValue(); })),
        std::make_unique<Choice> (addedSeventh ("saturationClip"), "Saturation Clip", juce::StringArray { "Off", "On" }, 1),
        std::make_unique<Choice> (addedSeventh ("saturationBands"), "Saturation Bands", juce::StringArray { "One", "Three" }, 0),
        std::make_unique<Float> (addedSeventh ("saturationOutput"), "Saturation Output", Range (-12.0f, 0.0f), 0.0f, decibels (false)),
        // Where it stands among all five blocks; the two parameters above order the other four.
        std::make_unique<Choice> (addedSeventh ("saturationPlace"), "Saturation Place", juce::StringArray { "1st", "2nd", "3rd", "4th", "5th" }, 4),
        std::make_unique<Choice> (addedEighth ("limiter"), "Limiter", juce::StringArray { "Off", "Limit", "Clip" }, 0),
        std::make_unique<Float> (addedEighth ("ceiling"), "Ceiling", Range (-24.0f, 0.0f), -1.0f, decibels (false)),
        std::make_unique<Choice> (addedNinth ("compressor"), "Compressor", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Choice> (addedNinth ("compressorMode"), "Compressor Mode", juce::StringArray { "Peak", "RMS" }, 0),
        std::make_unique<Choice> (addedNinth ("compressorKnee"), "Compressor Knee", juce::StringArray { "Hard", "Soft" }, 0),
        std::make_unique<Float> (addedNinth ("compressorThreshold"), "Compressor Threshold", Range (-58.0f, 2.0f), -20.0f, decibels (false)),
        std::make_unique<Float> (addedNinth ("compressorRatio"), "Compressor Ratio", Range (0.0f, 1.0f), 0.6f, ratio),
        std::make_unique<Float> (addedNinth ("compressorAttack"), "Compressor Attack", even (0.1f, 200.0f), 1.0f, shortTimes),
        std::make_unique<Float> (addedNinth ("compressorRelease"), "Compressor Release", even (50.0f, 3000.0f), 200.0f, shortTimes),
        std::make_unique<Float> (addedNinth ("compressorOutput"), "Compressor Output", Range (-20.0f, 20.0f), 0.0f, decibels (false)),
        // Where it stands among all six blocks; the three parameters above order the other five.
        std::make_unique<Choice> (addedNinth ("compressorPlace"), "Compressor Place", juce::StringArray { "1st", "2nd", "3rd", "4th", "5th", "6th" }, 5),
    };
}

AntiphaseProcessor::AntiphaseProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "state", createLayout())
{
}

// Mono or stereo out; in the same, or mono into stereo.
bool AntiphaseProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const int in = layouts.getMainInputChannels(), out = layouts.getMainOutputChannels();
    return (out == 1 || out == 2) && (in == out || in == 1);
}

antiphase::Params AntiphaseProcessor::currentParams() const
{
    auto value = [this] (const char* id) { return (double) apvts.getRawParameterValue (id)->load(); };
    return { value ("drive"), value ("cutoff"), value ("resonance"), (int) std::lround (value ("hpf")),
             (int) std::lround (value ("chorus")), value ("noise"), value ("output"), value ("channels") > 0.5,
             (int) std::lround (value ("filter")), value ("delay") > 0.5,
             value ("delaySync") > 0.5 ? syncedMs (tempo, (int) std::lround (value ("delayNote"))) : value ("delayTime"),
             value ("delayRepeats"), value ("delayLevel"), (int) std::lround (value ("order")), value ("filterOn") > 0.5, value ("overload"),
             value ("overdrive") > 0.5, value ("overdriveGain"), value ("overdriveTone"), value ("overdriveVolume"), value ("overdriveMode") > 0.5,
             (int) std::lround (value ("overdrivePlace")), value ("autoGain") > 0.5,
             value ("saturation") > 0.5, value ("saturationInput"), value ("saturationAmount"), value ("saturationCurve"), value ("saturationOutput"),
             value ("saturationClip") > 0.5, value ("saturationBands") > 0.5, (int) std::lround (value ("saturationPlace")),
             (int) std::lround (value ("limiter")), value ("ceiling"),
             value ("compressor") > 0.5, value ("compressorMode") > 0.5, value ("compressorKnee") > 0.5, value ("compressorThreshold"), value ("compressorRatio"),
             value ("compressorAttack"), value ("compressorRelease"), value ("compressorOutput"), (int) std::lround (value ("compressorPlace")) };
}

// The settings a fraction `t` of the way from one block's to the next's: the sliders travel (cutoff in octaves),
// the switches are already where they are going.
double AntiphaseProcessor::noteMs (double bpm, int note)
{
    if (! (bpm >= 1.0 && bpm <= 2000.0))   // none given, or nonsense
        bpm = 120.0;
    return 60000.0 / bpm * noteBeats[juce::jlimit (0, 10, note)];
}

double AntiphaseProcessor::syncedMs (double bpm, int note)
{
    double ms = noteMs (bpm, note);
    // The unit's delay runs from 41 to 606 ms. A note longer or shorter than that is played at half or double
    // its length, which stays in time.
    while (ms > 606.0)
        ms *= 0.5;
    while (ms < 41.0)
        ms *= 2.0;
    return ms;
}

static antiphase::Params between (const antiphase::Params& from, const antiphase::Params& to, double t)
{
    auto mix = [t] (double a, double b) { return a + t * (b - a); };
    return { mix (from.driveDb, to.driveDb), from.cutoffHz * std::pow (to.cutoffHz / from.cutoffHz, t),
             mix (from.resonance, to.resonance), to.hpf, to.chorus, mix (from.noiseDb, to.noiseDb), mix (from.outputDb, to.outputDb), to.apart, to.filter,
             to.delay, from.delayMs * std::pow (to.delayMs / from.delayMs, t), mix (from.repeats, to.repeats), mix (from.levelDb, to.levelDb), to.order,
             to.filterOn, mix (from.overload, to.overload), to.overdrive, mix (from.overdriveGain, to.overdriveGain), mix (from.overdriveTone, to.overdriveTone),
             mix (from.overdriveVolume, to.overdriveVolume), to.overdriveHard, to.place, to.autoGain,
             to.saturation, mix (from.saturationInputDb, to.saturationInputDb), mix (from.saturationAmount, to.saturationAmount),
             mix (from.saturationCurve, to.saturationCurve), mix (from.saturationOutputDb, to.saturationOutputDb), to.saturationClip, to.saturationBands, to.saturationPlace,
             to.limiter, mix (from.ceilingDb, to.ceilingDb),
             to.compressor, to.compressorRms, to.compressorSoft, mix (from.compressorThresholdDb, to.compressorThresholdDb), mix (from.compressorRatio, to.compressorRatio),
             from.compressorAttackMs * std::pow (to.compressorAttackMs / from.compressorAttackMs, t),
             from.compressorReleaseMs * std::pow (to.compressorReleaseMs / from.compressorReleaseMs, t), mix (from.compressorOutputDb, to.compressorOutputDb), to.compressorPlace };
}

void AntiphaseProcessor::prepareToPlay (double sampleRate, int blockSize)
{
    // The circuit runs at 352.8 kHz or more: the smallest power-of-two multiple of the host's rate that gets
    // there (8x at 44.1 and 48 kHz, 4x at 96, 2x at 192). JUCE's oversampler stops at 16x.
    int doublings = 0;
    while (doublings < 4 && sampleRate * (1 << doublings) < 352800.0)
        ++doublings;
    maxBlock = juce::jmax (1, blockSize);
    outputWave.rate = sampleRate;
    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
        2, (size_t) doublings, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, false);
    oversampling->initProcessing ((size_t) maxBlock);
    scratch.setSize (2, maxBlock);
    // The way up and back is late by a fraction of a sample. A host can only make up for whole ones, and JUCE's own
    // way of filling up the rest is a filter that turns the phase at the top (24 degrees at 19 kHz). At the high rate
    // the rest is a whole number of samples, and a plain delay does it.
    const double late = oversampling->getLatencyInSamples(), whole = std::ceil (late - 1.0e-3);
    padding.prepare ({ sampleRate * (1 << doublings), (juce::uint32) (maxBlock << doublings), 2 });
    padding.setDelay ((float) std::lround (juce::jmax (0.0, whole - late) * (1 << doublings)));
    setLatencySamples ((int) whole);

    for (auto& side : dry)
        side.assign ((size_t) getLatencySamples(), 0.0f);
    dryPos = 0;

    previous = currentParams();
    engine.setParams (previous);   // so that it starts at the current settings instead of gliding to them
    engine.prepare (sampleRate * (1 << doublings));
    limiter.prepare (sampleRate);
}

void AntiphaseProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int ins = getTotalNumInputChannels(), outs = getTotalNumOutputChannels(), total = buffer.getNumSamples();
    if (oversampling == nullptr || ins < 1 || outs < 1 || total == 0)
        return;

    // The host hands over slider positions once per block. Taken as they come, a sweep would move in steps at
    // the buffer rate, so the sliders travel from where the last block left them to where they are now over
    // the length of this one, in short pieces. The same pieces keep within what the oversampler was built for,
    // should the host hand over more than it announced.
    if (auto* head = getPlayHead())   // the tempo, for a delay that keeps time with it
        if (const auto position = head->getPosition())
            if (const auto bpm = position->getBpm())
                tempo = *bpm;
    tempoBpm = (float) tempo;
    const auto target = currentParams();
    for (int pos = 0; pos < total;)
    {
        const int count = juce::jmin (32, maxBlock, total - pos);
        const auto now = between (previous, target, (double) (pos + count) / total);
        engine.setParams (now);
        for (int ch = 0; ch < 2; ++ch)
        {
            const float* from = buffer.getReadPointer (juce::jmin (ch, ins - 1), pos);
            float* to = scratch.getWritePointer (ch);
            for (int i = 0; i < count; ++i)
            {
                to[i] = std::isfinite (from[i]) ? from[i] : 0.0f;   // NaN or infinity from upstream counts as silence
                if (! dry[ch].empty())                               // kept so that a bypass can pick up mid-stream
                    dry[ch][(dryPos + (size_t) i) % dry[ch].size()] = to[i];
            }
        }
        dryPos = dry[0].empty() ? 0 : (dryPos + (size_t) count) % dry[0].size();

        juce::dsp::AudioBlock<float> block (scratch.getArrayOfWritePointers(), 2, (size_t) count);
        auto up = oversampling->processSamplesUp (block);
        engine.process (up.getChannelPointer (0), up.getChannelPointer (1), (int) up.getNumSamples());
        padding.process (juce::dsp::ProcessContextReplacing<float> (up));
        oversampling->processSamplesDown (block);
        if (now.limiter != 0)
            holdCeiling (now.ceilingDb, count);
        else
            limiter.reset();

        if (outs == 1)   // the instrument's MONO jack: both sides summed
        {
            float* to = buffer.getWritePointer (0, pos);
            for (int i = 0; i < count; ++i)
                to[i] = 0.5f * (scratch.getSample (0, i) + scratch.getSample (1, i));
        }
        else
            for (int ch = 0; ch < 2; ++ch)
                buffer.copyFrom (ch, pos, scratch, ch, 0, count);
        pos += count;
    }
    previous = target;

    for (int line = 0; line < 4; ++line)
        chorusDelayMs[line] = (float) (1000.0 * engine.chorusDelaySeconds (line));
    compressorGain = juce::jmin (compressorGain.load(), (float) engine.takeCompressionDb());
    show (buffer);
}

// The last word on `count` samples of the scratch buffer: none leaves over the ceiling.
void AntiphaseProcessor::holdCeiling (double ceilingDb, int count)
{
    const double ceiling = std::pow (10.0, ceilingDb / 20.0);
    const float most = (float) ceiling;
    float* side[2] = { scratch.getWritePointer (0), scratch.getWritePointer (1) };
    double least = 1.0;
    for (int i = 0; i < count; ++i)
    {
        const double gain = limiter.next (juce::jmax (std::abs (side[0][i]), std::abs (side[1][i])), ceiling);
        least = juce::jmin (least, gain);
        for (float* s : side)
            s[i] = juce::jlimit (-most, most, (float) (gain * s[i]));   // a last digit's rounding
    }
    limiterGain = juce::jmin (limiterGain.load(), (float) (least * engine.cut));
    engine.cut = 1.0;
}

void AntiphaseProcessor::show (const juce::AudioBuffer<float>& buffer)
{
    const int last = getTotalNumOutputChannels() - 1, total = buffer.getNumSamples();
    for (int side = 0; side < 2; ++side)
        outputPeak[side] = juce::jmax (outputPeak[side].load(), buffer.getMagnitude (juce::jmin (side, last), 0, total));
    outputWave.push (buffer.getReadPointer (0), buffer.getReadPointer (juce::jmin (1, last)), total);
}

// Bypassed by the host: the input comes back as late as the processed signal would have, so that switching
// does not shift the track against the rest of the mix, and a mono input still reaches both sides.
void AntiphaseProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const int ins = getTotalNumInputChannels(), outs = getTotalNumOutputChannels(), total = buffer.getNumSamples();
    if (ins < 1 || outs < 1)
        return;
    for (int i = 0; i < total; ++i)
    {
        float x[2] = { buffer.getSample (0, i), buffer.getSample (juce::jmin (1, ins - 1), i) };
        if (! dry[0].empty())
        {
            std::swap (x[0], dry[0][dryPos]);
            std::swap (x[1], dry[1][dryPos]);
            dryPos = (dryPos + 1) % dry[0].size();
        }
        for (int ch = 0; ch < juce::jmin (2, outs); ++ch)
            buffer.setSample (ch, i, x[ch]);
    }
    show (buffer);
}

void AntiphaseProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void AntiphaseProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AntiphaseProcessor();
}
