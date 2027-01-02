// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#include "Effects.h"

// The note values of the synced delay, by length, in quarter notes.
static const double noteBeats[] = { 0.125, 1.0 / 6.0, 0.25, 1.0 / 3.0, 0.375, 0.5, 2.0 / 3.0, 0.75, 1.0, 1.5, 2.0 };
static const char* const noteNames[] = { "1/32", "1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4", "1/4.", "1/2" };

template <typename... One> static std::vector<std::unique_ptr<juce::RangedAudioParameter>> list (std::unique_ptr<One>... one)
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> all;
    (all.push_back (std::move (one)), ...);
    return all;
}

std::vector<std::unique_ptr<juce::RangedAudioParameter>> Effects::parameters (const juce::String& before, int later, bool filterOn, const char* hissId)
{
    using Float = juce::AudioParameterFloat;
    using Choice = juce::AudioParameterChoice;
    using Range = juce::NormalisableRange<float>;
    auto id = [later] (const char* name) { return juce::ParameterID { name, later + 1 }; };
    // Added with the delay. An Audio Unit host keeps its automation in order only if later parameters count higher.
    auto added = [later] (const char* name) { return juce::ParameterID { name, later + 2 }; };
    auto addedLater = [later] (const char* name) { return juce::ParameterID { name, later + 3 }; };   // the filter's off switch, and tempo sync
    auto addedFourth = [later] (const char* name) { return juce::ParameterID { name, later + 4 }; };  // the ladder's overload loop
    auto addedFifth = [later] (const char* name) { return juce::ParameterID { name, later + 5 }; };   // the overdrive
    auto addedSixth = [later] (const char* name) { return juce::ParameterID { name, later + 6 }; };   // auto gain
    auto addedSeventh = [later] (const char* name) { return juce::ParameterID { name, later + 7 }; };   // the saturation
    auto addedEighth = [later] (const char* name) { return juce::ParameterID { name, later + 8 }; };   // the limiter
    auto addedNinth = [later] (const char* name) { return juce::ParameterID { name, later + 9 }; };   // the compressor
    auto addedTenth = [later] (const char* name) { return juce::ParameterID { name, later + 10 }; };   // the reverb
    auto addedTwelfth = [later] (const char* name) { return juce::ParameterID { name, later + 12 }; };   // the dry signal beside two of the blocks
    auto addedThirteenth = [later] (const char* name) { return juce::ParameterID { name, later + 13 }; };   // the overdrive's second pedal
    auto addedFourteenth = [later] (const char* name) { return juce::ParameterID { name, later + 14 }; };   // the delay's second model
    auto addedEleventh = [later] (const char* name) { return juce::ParameterID { name, later + 11 }; };   // the compressor's second model
    auto addedFifteenth = [later] (const char* name) { return juce::ParameterID { name, later + 15 }; };   // the phaser
    auto addedSeventeenth = [later] (const char* name) { return juce::ParameterID { name, later + 17 }; };   // the bands. No sixteenth
    auto addedEighteenth = [later] (const char* name) { return juce::ParameterID { name, later + 18 }; };   // the gate's light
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
        .withStringFromValueFunction ([] (float v, int) { return hertzText (v); })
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
    const auto microseconds = juce::AudioParameterFloatAttributes().withLabel (juce::String::fromUTF8 ("\xc2\xb5s")).withStringFromValueFunction ([] (float v, int) { return juce::String (v, 0); });
    const auto seconds = juce::AudioParameterFloatAttributes().withLabel ("s").withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1); });
    const auto sweeps = juce::AudioParameterFloatAttributes().withLabel ("Hz").withStringFromValueFunction ([] (float v, int) { return juce::String (v, v < 9.95f ? 2 : 1); });
    const auto bandLevel = juce::AudioParameterFloatAttributes().withLabel ("dB")
        .withStringFromValueFunction ([] (float v, int)
        {
            return v <= (float) antiphase::bands::leastDb + 0.05f ? juce::String ("off") : std::abs (v) < 0.05f ? juce::String ("0.0") : (v > 0.0f ? "+" : "") + juce::String (v, 1);
        })
        .withValueFromStringFunction ([] (const juce::String& text) { return text.containsIgnoreCase ("off") ? (float) antiphase::bands::leastDb : text.getFloatValue(); });
    const auto window = juce::AudioParameterFloatAttributes()   // a knob's place, read as the frequency it puts in the middle of a narrow window
        .withStringFromValueFunction ([] (float v, int) { return hertzText (bandsHz (v)); })
        .withValueFromStringFunction ([] (const juce::String& text)
        {
            const double wanted = text.getDoubleValue() * (text.containsIgnoreCase ("k") ? 1000.0 : 1.0);
            double lo = 0.0, hi = 1.0;
            for (int i = 0; i < 30; ++i)
                (bandsHz (0.5 * (lo + hi)) < wanted ? lo : hi) = 0.5 * (lo + hi);
            return (float) lo;
        });
    auto all = list (
        std::make_unique<Float> (id ("drive"), before + "Drive", Range (-24.0f, 24.0f), 0.0f, decibels (false)),
        std::make_unique<Float> (id ("cutoff"), before + "Cutoff", octaves, 40000.0f, hertz),
        std::make_unique<Float> (id ("resonance"), before + "Resonance", Range (0.0f, 1.0f), 0.0f, percent),
        std::make_unique<Choice> (id ("hpf"), before + "HPF", juce::StringArray { "0 Bass boost", "1 Flat", "2 (225 Hz)", "3 (720 Hz)" }, 1),
        std::make_unique<Choice> (id ("chorus"), before + "Chorus", juce::StringArray { "Off", "I", "II", "I+II" }, 0),
        std::make_unique<Float> (id (hissId), before + "Hiss", Range (-60.0f, 40.0f), 0.0f, decibels (true)),
        std::make_unique<Float> (id ("output"), before + "Output", Range (-24.0f, 24.0f), 0.0f, decibels (false)),
        std::make_unique<Choice> (id ("channels"), before + "Channels", juce::StringArray { "Matched", "Apart" }, 0),
        std::make_unique<Choice> (id ("filter"), before + "Filter", juce::StringArray { "OTA", "Ladder", "Current", "Two-pole", "Gate", "Gate low-pass" }, 0),
        std::make_unique<Choice> (added ("delay"), before + "Delay", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Float> (added ("delayTime"), before + "Delay Time", echoTime, 300.0f, milliseconds),
        std::make_unique<Float> (added ("delayRepeats"), before + "Delay Repeats", Range (0.0f, 1.0f), 0.3f, percent),
        std::make_unique<Float> (added ("delayLevel"), before + "Delay Level", Range (-30.0f, 10.0f), -6.0f, decibels (false)),
        std::make_unique<Choice> (added ("order"), before + "Order", juce::StringArray { "Filter > Chorus > Delay", "Filter > Delay > Chorus", "Chorus > Filter > Delay",
                                                                                "Chorus > Delay > Filter", "Delay > Filter > Chorus", "Delay > Chorus > Filter" }, 0),
        std::make_unique<Choice> (addedLater ("filterOn"), before + "Filter On", juce::StringArray { "Off", "On" }, filterOn ? 1 : 0),
        std::make_unique<Choice> (addedLater ("delaySync"), before + "Delay Sync", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Choice> (addedLater ("delayNote"), before + "Delay Note", juce::StringArray (noteNames, 11), 8),
        std::make_unique<Float> (addedFourth ("overload"), before + "Overload", Range (0.0f, 1.0f), 0.0f, percent),
        std::make_unique<Choice> (addedFifth ("overdrive"), before + "Overdrive", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Float> (addedFifth ("overdriveGain"), before + "Overdrive Gain", Range (0.0f, 1.0f), 0.5f, percent),
        std::make_unique<Float> (addedFifth ("overdriveTone"), before + "Overdrive Tone", Range (0.0f, 1.0f), 0.5f, percent),
        std::make_unique<Float> (addedFifth ("overdriveVolume"), before + "Overdrive Volume", Range (0.0f, 1.0f), 1.0f, percent),
        std::make_unique<Choice> (addedFifth ("overdriveMode"), before + "Overdrive Mode", juce::StringArray { "Soft", "Hard", "Saw" }, 0),
        // Where it stands among the other three blocks, whose own order is the parameter above.
        std::make_unique<Choice> (addedFifth ("overdrivePlace"), before + "Overdrive Place", juce::StringArray { "1st", "2nd", "3rd", "4th" }, 0),
        std::make_unique<Choice> (addedSixth ("autoGain"), before + "Auto Gain", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Choice> (addedSeventh ("saturation"), before + "Saturation", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Float> (addedSeventh ("saturationInput"), before + "Saturation Input", Range (-6.0f, 12.0f), 0.0f, decibels (false)),
        std::make_unique<Float> (addedSeventh ("saturationAmount"), before + "Saturation Amount", Range (0.0f, 1.0f), 0.5f, percent),
        std::make_unique<Float> (addedSeventh ("saturationCurve"), before + "Saturation Curve", Range (-50.0f, 50.0f), 0.0f, juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { const int n = juce::roundToInt (v); return (n > 0 ? "+" : "") + juce::String (n); })
            .withValueFromStringFunction ([] (const juce::String& text) { return text.getFloatValue(); })),
        std::make_unique<Choice> (addedSeventh ("saturationClip"), before + "Saturation Clip", juce::StringArray { "Off", "On" }, 1),
        std::make_unique<Choice> (addedSeventh ("saturationBands"), before + "Saturation Bands", juce::StringArray { "One", "Three" }, 0),
        std::make_unique<Float> (addedSeventh ("saturationOutput"), before + "Saturation Output", Range (-12.0f, 0.0f), 0.0f, decibels (false)),
        // Where it stands among all five blocks; the two parameters above order the other four.
        std::make_unique<Choice> (addedSeventh ("saturationPlace"), before + "Saturation Place", juce::StringArray { "1st", "2nd", "3rd", "4th", "5th" }, 4),
        std::make_unique<Choice> (addedEighth ("limiter"), before + "Limiter", juce::StringArray { "Off", "Limit", "Clip" }, 0),
        std::make_unique<Float> (addedEighth ("ceiling"), before + "Ceiling", Range (-24.0f, 0.0f), -1.0f, decibels (false)),
        std::make_unique<Choice> (addedNinth ("compressor"), before + "Compressor", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Choice> (addedNinth ("compressorMode"), before + "Compressor Mode", juce::StringArray { "Peak", "RMS" }, 0),
        std::make_unique<Choice> (addedNinth ("compressorKnee"), before + "Compressor Knee", juce::StringArray { "Hard", "Soft" }, 0),
        std::make_unique<Float> (addedNinth ("compressorThreshold"), before + "Compressor Threshold", Range (-58.0f, 2.0f), -20.0f, decibels (false)),
        std::make_unique<Float> (addedNinth ("compressorRatio"), before + "Compressor Ratio", Range (0.0f, 1.0f), 0.6f, ratio),
        std::make_unique<Float> (addedNinth ("compressorAttack"), before + "Compressor Attack", even (0.1f, 200.0f), 1.0f, shortTimes),
        std::make_unique<Float> (addedNinth ("compressorRelease"), before + "Compressor Release", even (50.0f, 3000.0f), 200.0f, shortTimes),
        std::make_unique<Float> (addedNinth ("compressorOutput"), before + "Compressor Output", Range (-20.0f, 20.0f), 0.0f, decibels (false)),
        // Where it stands among the first six blocks; the three parameters above order the other five.
        std::make_unique<Choice> (addedNinth ("compressorPlace"), before + "Compressor Place", juce::StringArray { "1st", "2nd", "3rd", "4th", "5th", "6th" }, 5),
        std::make_unique<Choice> (addedTenth ("reverb"), before + "Reverb", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Float> (addedTenth ("reverbDecay"), before + "Reverb Decay", Range (0.3f, (float) antiphase::verb::longest), 1.8f, seconds),
        std::make_unique<Float> (addedTenth ("reverbLow"), before + "Reverb Low", Range (-9.7f, 0.0f), 0.0f, decibels (false)),
        std::make_unique<Float> (addedTenth ("reverbHigh"), before + "Reverb High", Range (-8.9f, 0.0f), 0.0f, decibels (false)),
        std::make_unique<Float> (addedTenth ("reverbMix"), before + "Reverb Mix", Range (0.0f, 1.0f), 0.3f, percent),
        // Where it stands among the first seven blocks; the four parameters above order the other six.
        std::make_unique<Choice> (addedTenth ("reverbPlace"), before + "Reverb Place", juce::StringArray { "1st", "2nd", "3rd", "4th", "5th", "6th", "7th" }, 6),
        // The compressor's second model: its own controls, but for the output, which both share.
        std::make_unique<Choice> (addedEleventh ("compressorModel"), before + "Compressor Model", juce::StringArray { "VCA", "FET" }, 0),
        std::make_unique<Float> (addedEleventh ("compressorInput"), before + "Compressor Input", Range (-20.0f, 30.0f), 0.0f, decibels (false)),
        std::make_unique<Choice> (addedEleventh ("compressorButtons"), before + "Compressor Buttons", juce::StringArray { "4:1", "8:1", "12:1", "20:1", "All" }, 0),
        std::make_unique<Float> (addedEleventh ("compressorFetAttack"), before + "Compressor FET Attack", even ((float) antiphase::fet::attackUs[0], (float) antiphase::fet::attackUs[1]), 200.0f, microseconds),
        std::make_unique<Float> (addedEleventh ("compressorFetRelease"), before + "Compressor FET Release", even ((float) antiphase::fet::releaseMs[0], (float) antiphase::fet::releaseMs[1]), 300.0f, shortTimes),
        std::make_unique<Float> (addedTwelfth ("overdriveMix"), before + "Overdrive Mix", Range (0.0f, 1.0f), 1.0f, percent),
        std::make_unique<Float> (addedTwelfth ("compressorMix"), before + "Compressor Mix", Range (0.0f, 1.0f), 1.0f, percent),
        std::make_unique<Float> (addedThirteenth ("overdriveLow"), before + "Overdrive Low", Range (0.0f, 1.0f), 0.5f, percent),
        std::make_unique<Float> (addedThirteenth ("overdriveHigh"), before + "Overdrive High", Range (0.0f, 1.0f), 0.5f, percent),
        // The delay's second model: its memory's length, how fast that is read, and its freeze. Repeats and level both share.
        std::make_unique<Choice> (addedFourteenth ("delayModel"), before + "Delay Model", juce::StringArray { "BBD", "PCM" }, 0),
        std::make_unique<Choice> (addedFourteenth ("delayRange"), before + "Delay Range", juce::StringArray { "50 ms", "200 ms", "800 ms" }, 2),
        std::make_unique<Float> (addedFourteenth ("delayTurn"), before + "Delay PCM Time", Range (0.0f, 1.0f), 0.5f, percent),
        std::make_unique<Choice> (addedFourteenth ("delayHold"), before + "Delay Hold", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Choice> (addedFifteenth ("phaser"), before + "Phaser", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Float> (addedFifteenth ("phaserSpeed"), before + "Phaser Speed", even ((float) antiphase::phase::slowest, (float) antiphase::phase::fastest), 0.5f, sweeps),
        std::make_unique<Float> (addedFifteenth ("phaserFeedback"), before + "Phaser Feedback", Range (0.0f, 1.0f), 0.5f, percent),
        // Where it stands among the first eight blocks; the five parameters above order the other seven.
        std::make_unique<Choice> (addedFifteenth ("phaserPlace"), before + "Phaser Place", juce::StringArray { "1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th" }, 7),
        std::make_unique<Choice> (addedSeventeenth ("bands"), before + "Bands", juce::StringArray { "Off", "On" }, 0),
        std::make_unique<Float> (addedSeventeenth ("bandsFrequency"), before + "Bands Frequency", Range (0.0f, 1.0f), 0.5f, window),
        std::make_unique<Float> (addedSeventeenth ("bandsWidth"), before + "Bands Width", Range (0.0f, 1.0f), 1.0f, percent),
        std::make_unique<Choice> (addedSeventeenth ("bandsTransfer"), before + "Bands Transfer", juce::StringArray { "Off", "Odd to even", "Even to odd", "Both" }, 0),
        std::make_unique<Choice> (addedSeventeenth ("bandsDecay"), before + "Bands Decay", juce::StringArray { "Short", "Medium", "Long" }, 1),
        std::make_unique<Float> (addedSeventeenth ("bandsSweep"), before + "Bands Sweep", Range (0.0f, 1.0f), 0.0f, percent),
        std::make_unique<Float> (addedSeventeenth ("bandsSpeed"), before + "Bands Speed", even (0.02f, 10.0f), 0.2f, sweeps),
        std::make_unique<Choice> (addedSeventeenth ("bandsSplit"), before + "Bands Split", juce::StringArray { "Off", "Bands", "Sweep" }, 0),
        std::make_unique<Float> (addedSeventeenth ("bandsMix"), before + "Bands Mix", Range (0.0f, 1.0f), 1.0f, percent),
        // Where they stand among all nine blocks; the six parameters above order the other eight.
        std::make_unique<Choice> (addedSeventeenth ("bandsPlace"), before + "Bands Place", juce::StringArray { "1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th", "9th" }, 8));
    for (int i = 0; i < antiphase::bands::count; ++i)
        all.push_back (std::make_unique<Float> (addedSeventeenth (bandIds[i]), before + "Band " + juce::String (i + 1) + (i == 0 ? juce::String (" (under 100 Hz)") : i == 15 ? juce::String (" (over 10 kHz)") : " (" + juce::String (juce::roundToInt (antiphase::bands::hz[i])) + " Hz)"),
                                                Range ((float) antiphase::bands::leastDb, (float) antiphase::bands::mostDb), 0.0f, bandLevel));
    all.push_back (std::make_unique<Float> (addedEighteenth ("follow"), before + "Filter Follow", Range (0.0f, 1.0f), 0.0f, percent));
    return all;
}

juce::String Effects::hertzText (double hz) { return hz < 999.5 ? juce::String (juce::roundToInt (hz)) + " Hz" : juce::String (hz / 1000.0, 2) + " kHz"; }

double Effects::bandsHz (double place, double width)   // between two bands as they lie in octaves, and beyond the last ones as far as it goes on
{
    using namespace antiphase;
    const double at = Bands::middle (place, width);
    const int below = juce::jlimit (0, bands::count - 2, (int) std::floor (at));
    return bands::hz[below] * std::pow (bands::hz[below + 1] / bands::hz[below], at - below);
}

antiphase::Params Effects::currentParams() const
{
    auto value = [this] (const char* id) { return (double) settings.getRawParameterValue (id)->load(); };
    antiphase::BandSettings band { {}, value ("bandsFrequency"), value ("bandsWidth"), (int) std::lround (value ("bandsTransfer")), (int) std::lround (value ("bandsDecay")),
                                   value ("bandsSweep"), value ("bandsSpeed"), (int) std::lround (value ("bandsSplit")), value ("bandsMix") };
    for (int i = 0; i < antiphase::bands::count; ++i)
        band.levelDb[i] = value (bandIds[i]);
    const auto digital = digitalTime ((int) std::lround (value ("delayRange")), value ("delayTurn"), value ("delayHold") > 0.5, value ("delaySync") > 0.5, tempo, (int) std::lround (value ("delayNote")));
    return { value ("drive"), value ("cutoff"), value ("resonance"), (int) std::lround (value ("hpf")),
             (int) std::lround (value ("chorus")), value (hissId), value ("output"), value ("channels") > 0.5,
             (int) std::lround (value ("filter")), value ("delay") > 0.5,
             value ("delaySync") > 0.5 ? syncedMs (tempo, (int) std::lround (value ("delayNote"))) : value ("delayTime"),
             value ("delayRepeats"), value ("delayLevel"), (int) std::lround (value ("order")), value ("filterOn") > 0.5, value ("overload"),
             value ("overdrive") > 0.5, value ("overdriveGain"), value ("overdriveTone"), value ("overdriveVolume"), (int) std::lround (value ("overdriveMode")),
             (int) std::lround (value ("overdrivePlace")), value ("autoGain") > 0.5,
             value ("saturation") > 0.5, value ("saturationInput"), value ("saturationAmount"), value ("saturationCurve"), value ("saturationOutput"),
             value ("saturationClip") > 0.5, value ("saturationBands") > 0.5, (int) std::lround (value ("saturationPlace")),
             (int) std::lround (value ("limiter")), value ("ceiling"),
             value ("compressor") > 0.5, value ("compressorMode") > 0.5, value ("compressorKnee") > 0.5, value ("compressorThreshold"), value ("compressorRatio"),
             value ("compressorAttack"), value ("compressorRelease"), value ("compressorOutput"), (int) std::lround (value ("compressorPlace")),
             value ("reverb") > 0.5, value ("reverbDecay"), value ("reverbLow"), value ("reverbHigh"), value ("reverbMix"), (int) std::lround (value ("reverbPlace")),
             value ("compressorModel") > 0.5, value ("compressorInput"), (int) std::lround (value ("compressorButtons")), value ("compressorFetAttack"), value ("compressorFetRelease"),
             value ("overdriveMix"), value ("compressorMix"), value ("overdriveLow"), value ("overdriveHigh"),
             value ("delayModel") > 0.5, digital.range, digital.turn, value ("delayHold") > 0.5,
             value ("phaser") > 0.5, value ("phaserSpeed"), value ("phaserFeedback"), (int) std::lround (value ("phaserPlace")),
             value ("bands") > 0.5, band, (int) std::lround (value ("bandsPlace")), value ("follow") };
}

// The settings a fraction `t` of the way from one block's to the next's: the sliders travel (cutoff in octaves),
// the switches are already where they are going.
double Effects::noteMs (double bpm, int note)
{
    if (! (bpm >= 1.0 && bpm <= 2000.0))   // none given, or nonsense
        bpm = 120.0;
    return 60000.0 / bpm * noteBeats[juce::jlimit (0, 10, note)];
}

double Effects::syncedMs (double bpm, int note, double least, double most)
{
    double ms = noteMs (bpm, note);
    while (ms > most)
        ms *= 0.5;
    while (ms < least)
        ms *= 2.0;
    return ms;
}

Effects::DigitalTime Effects::digitalTime (int range, double turn, bool hold, bool sync, double bpm, int note)
{
    using antiphase::Digital;
    if (hold)   // the whole memory goes round
        range = 2;
    if (sync)   // the shortest memory the note fits into
    {
        const double seconds = 1.0e-3 * syncedMs (bpm, note, 1.0e3 * Digital::secondsAt (hold ? 2 : 0, 0.0), 1.0e3 * Digital::secondsAt (2, 1.0));
        range = hold ? 2 : seconds <= Digital::secondsAt (0, 1.0) ? 0 : seconds <= Digital::secondsAt (1, 1.0) ? 1 : 2;
        turn = Digital::turnFor (range, seconds);
    }
    return { range, turn, 1.0e3 * Digital::secondsAt (range, turn) };
}

static antiphase::Params between (const antiphase::Params& from, const antiphase::Params& to, double t)
{
    auto mix = [t] (double a, double b) { return a + t * (b - a); };
    auto band = to.band;
    for (int i = 0; i < antiphase::bands::count; ++i)
        band.levelDb[i] = mix (from.band.levelDb[i], to.band.levelDb[i]);
    band.place = mix (from.band.place, to.band.place);
    band.width = mix (from.band.width, to.band.width);
    band.sweep = mix (from.band.sweep, to.band.sweep);
    band.speedHz = from.band.speedHz * std::pow (to.band.speedHz / from.band.speedHz, t);
    band.mix = mix (from.band.mix, to.band.mix);
    return { mix (from.driveDb, to.driveDb), from.cutoffHz * std::pow (to.cutoffHz / from.cutoffHz, t),
             mix (from.resonance, to.resonance), to.hpf, to.chorus, mix (from.noiseDb, to.noiseDb), mix (from.outputDb, to.outputDb), to.apart, to.filter,
             to.delay, from.delayMs * std::pow (to.delayMs / from.delayMs, t), mix (from.repeats, to.repeats), mix (from.levelDb, to.levelDb), to.order,
             to.filterOn, mix (from.overload, to.overload), to.overdrive, mix (from.overdriveGain, to.overdriveGain), mix (from.overdriveTone, to.overdriveTone),
             mix (from.overdriveVolume, to.overdriveVolume), to.overdriveMode, to.place, to.autoGain,
             to.saturation, mix (from.saturationInputDb, to.saturationInputDb), mix (from.saturationAmount, to.saturationAmount),
             mix (from.saturationCurve, to.saturationCurve), mix (from.saturationOutputDb, to.saturationOutputDb), to.saturationClip, to.saturationBands, to.saturationPlace,
             to.limiter, mix (from.ceilingDb, to.ceilingDb),
             to.compressor, to.compressorRms, to.compressorSoft, mix (from.compressorThresholdDb, to.compressorThresholdDb), mix (from.compressorRatio, to.compressorRatio),
             from.compressorAttackMs * std::pow (to.compressorAttackMs / from.compressorAttackMs, t),
             from.compressorReleaseMs * std::pow (to.compressorReleaseMs / from.compressorReleaseMs, t), mix (from.compressorOutputDb, to.compressorOutputDb), to.compressorPlace,
             to.reverb, mix (from.reverbSeconds, to.reverbSeconds), mix (from.reverbLowDb, to.reverbLowDb), mix (from.reverbHighDb, to.reverbHighDb),
             mix (from.reverbMix, to.reverbMix), to.reverbPlace,
             to.compressorFet, mix (from.fetInputDb, to.fetInputDb), to.fetButton, from.fetAttackUs * std::pow (to.fetAttackUs / from.fetAttackUs, t),
             from.fetReleaseMs * std::pow (to.fetReleaseMs / from.fetReleaseMs, t),
             mix (from.overdriveMix, to.overdriveMix), mix (from.compressorMix, to.compressorMix),
             mix (from.overdriveLow, to.overdriveLow), mix (from.overdriveHigh, to.overdriveHigh),
             to.delayPcm, to.delayRange, mix (from.delayTurn, to.delayTurn), to.delayHold,
             to.phaser, from.phaserHz * std::pow (to.phaserHz / from.phaserHz, t), mix (from.phaserFeedback, to.phaserFeedback), to.phaserPlace,
             to.bands, band, to.bandsPlace, mix (from.follow, to.follow) };
}

int Effects::prepare (double sampleRate, int blockSize)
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
    latency = (int) whole;

    for (auto& side : dry)
        side.assign ((size_t) latency, 0.0f);
    dryPos = 0;

    previous = currentParams();
    engine.setParams (previous);   // so that it starts at the current settings instead of gliding to them
    engine.prepare (sampleRate * (1 << doublings));
    limiter.prepare (sampleRate);
    limiterLevel = previous.limiter != 0 ? 1.0 : 0.0;
    return latency;
}

void Effects::reset()
{
    oversampling->reset();
    padding.reset();
    for (auto& side : dry)
        std::fill (side.begin(), side.end(), 0.0f);
    previous = currentParams();
    engine.setParams (previous);
    engine.reset();
    limiter.reset();
    limiterLevel = previous.limiter != 0 ? 1.0 : 0.0;
}

void Effects::keepTime (juce::AudioPlayHead* head)   // the tempo, for a delay that keeps time with it
{
    if (head != nullptr)
        if (const auto position = head->getPosition())
            if (const auto bpm = position->getBpm())
                tempo = *bpm;
    tempoBpm = (float) tempo;
}

void Effects::process (juce::AudioBuffer<float>& buffer, int ins, int outs, const antiphase::Params& target)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    if (oversampling == nullptr || ins < 1 || outs < 1 || total == 0)
        return;

    // The host hands over slider positions once per block. Taken as they come, a sweep would move in steps at
    // the buffer rate, so the sliders travel from where the last block left them to where they are now over
    // the length of this one, in short pieces. The same pieces keep within what the oversampler was built for,
    // should the host hand over more than it announced.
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
        if (now.limiter != 0 || limiterLevel > 0.0)
            holdCeiling (now.ceilingDb, now.limiter != 0 ? 1.0 : 0.0, count);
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
    for (int side = 0; side < 2; ++side)
    {
        phaserSweep[side] = (float) engine.phaserSweep (side);
        for (int band = 0; band < antiphase::bands::count; ++band)
            bandOpen[side][band] = (float) engine.bandOpen (side, band);
    }
    compressorGain = juce::jmin (compressorGain.load(), (float) engine.takeCompressionDb());
    show (buffer, outs);
}

// The last word on `count` samples of the scratch buffer: none leaves over the ceiling. Switched on or off it comes in
// and goes out as the engine's blocks do; `goal` is 1 or 0.
void Effects::holdCeiling (double ceilingDb, double goal, int count)
{
    const double ceiling = std::pow (10.0, ceilingDb / 20.0);
    const float most = (float) ceiling;
    float* side[2] = { scratch.getWritePointer (0), scratch.getWritePointer (1) };
    const double step = 1.0 / (antiphase::Engine::fadeSeconds * outputWave.rate);
    double least = 1.0;
    for (int i = 0; i < count; ++i)
    {
        limiterLevel = goal > 0.5 ? juce::jmin (1.0, limiterLevel + step) : juce::jmax (0.0, limiterLevel - step);
        const double gain = limiter.next (juce::jmax (std::abs (side[0][i]), std::abs (side[1][i])), ceiling);
        least = juce::jmin (least, gain);
        for (float* s : side)
        {
            const float held = juce::jlimit (-most, most, (float) (gain * s[i]));   // a last digit's rounding
            s[i] = limiterLevel >= 1.0 ? held : s[i] + (float) limiterLevel * (held - s[i]);
        }
    }
    limiterGain = juce::jmin (limiterGain.load(), (float) (least * engine.cut));
    engine.cut = 1.0;
}

void Effects::show (const juce::AudioBuffer<float>& buffer, int outs)
{
    const int last = outs - 1, total = buffer.getNumSamples();
    for (int side = 0; side < 2; ++side)
        outputPeak[side] = juce::jmax (outputPeak[side].load(), buffer.getMagnitude (juce::jmin (side, last), 0, total));
    outputWave.push (buffer.getReadPointer (0), buffer.getReadPointer (juce::jmin (1, last)), total);
}

// Bypassed by the host: the input comes back as late as the processed signal would have, so that switching
// does not shift the track against the rest of the mix, and a mono input still reaches both sides.
void Effects::bypass (juce::AudioBuffer<float>& buffer, int ins, int outs)
{
    const int total = buffer.getNumSamples();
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
    show (buffer, outs);
}
