// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#include "EffectsPanel.h"
#include "Widgets.h"

// The effects' panel. Everything on it is drawn here in code: no images and no bundled fonts.
// A row per block: filter and chorus share the first, then delay, overdrive, saturation and compressor; phaser and reverb share one, and the bands stand below them. The last row is
// what comes out of them all. The boxes in the header are the nine blocks in their order, dragged to change it.
namespace
{
using namespace widgets;

// What the selected low-pass and the high-pass switch do to a small signal, drawn from the circuits' own
// equations: the same closed forms the tests hold the running filters to.
struct ResponseView final : juce::Component
{
    explicit ResponseView (juce::AudioProcessorValueTreeState& state)
        : cutoff (*state.getRawParameterValue ("cutoff")), resonance (*state.getRawParameterValue ("resonance")),
          hpf (*state.getRawParameterValue ("hpf")), filter (*state.getRawParameterValue ("filter")),
          channels (*state.getRawParameterValue ("channels")), filterOn (*state.getRawParameterValue ("filterOn")),
          readout (*state.getParameter ("cutoff"))
    {
        setInterceptsMouseClicks (false, false);
    }

    void refresh()
    {
        const float now[6] = { cutoff.load(), resonance.load(), hpf.load(), filter.load(), channels.load(), filterOn.load() };
        if (! std::equal (now, now + 6, shown))
        {
            std::copy (now, now + 6, shown);
            repaint();
        }
    }

    void paint (Graphics& g) override
    {
        using namespace antiphase;
        const bool off = shown[5] < 0.5f;   // the block is switched off: the curve is what it would do
        const auto frame = getLocalBounds().toFloat();
        drawCard (g, frame);
        // With the channels apart each side has its own curve, a hair either way of this one.
        write (g, shown[4] > 0.5f ? "RESPONSE BETWEEN L AND R" : "RESPONSE", frame.reduced (16.0f, 10.0f).removeFromTop (14.0f), ink::dim, caps(),
               juce::Justification::centredLeft);

        const auto plot = frame.withTrimmedLeft (44.0f).withTrimmedRight (16.0f).withTrimmedTop (32.0f).withTrimmedBottom (26.0f);
        const double lowest = 10.0, highest = 40000.0, top = 24.0, bottom = -48.0, hearing = 20000.0;
        const auto xOf = [&] (double hz) { return plot.getX() + plot.getWidth() * (float) (std::log (hz / lowest) / std::log (highest / lowest)); };
        const auto yOf = [&] (double db) { return plot.getY() + plot.getHeight() * (float) ((top - db) / (top - bottom)); };

        {   // beyond hearing: hatched, because what the filter does up there is not heard but still there
            Graphics::ScopedSaveState saved (g);
            const auto beyond = plot.withLeft (xOf (hearing));
            g.reduceClipRegion (beyond.toNearestInt());
            g.setColour (ink::edge.withAlpha (0.7f));
            for (float x = beyond.getX() - plot.getHeight(); x < beyond.getRight(); x += 7.0f)
                g.drawLine (x, beyond.getBottom(), x + plot.getHeight(), beyond.getY(), 1.0f);
        }
        for (const auto& [hz, name] : { std::pair<double, const char*> { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" } })
        {
            g.setColour (ink::edge);
            g.drawVerticalLine (juce::roundToInt (xOf (hz)), plot.getY(), plot.getBottom());
            write (g, name, Rectangle<float> (40.0f, 14.0f).withCentre ({ xOf (hz), plot.getBottom() + 11.0f }), ink::dim, type (10.5f));
        }
        write (g, "20k", Rectangle<float> (40.0f, 14.0f).withCentre ({ xOf (hearing), plot.getBottom() + 11.0f }), ink::dim, type (10.5f));
        for (const auto& [db, name] : { std::pair<double, const char*> { 0.0, "0 dB" }, { -24.0, "-24" } })
        {
            g.setColour (db == 0.0 ? ink::dim.withAlpha (0.6f) : ink::edge);
            g.drawHorizontalLine (juce::roundToInt (yOf (db)), plot.getX(), plot.getRight());
            write (g, name, Rectangle<float> (frame.getX() + 6.0f, yOf (db) - 7.0f, 34.0f, 14.0f), ink::dim, type (10.5f), juce::Justification::centredRight);
        }

        // The dial is tuned by the pitch the filter sings at, as the factory does it. For the first filter
        // and the fourth that puts the corner a little above the dial; the ladder carries its trims inside, and the third sings at its corner.
        const double dial = shown[0], amount = shown[1], corner = dial * circuit::vcfFrequencyTrim;
        const int which = juce::roundToInt (shown[3]);
        const int position = juce::roundToInt (shown[2]), points = juce::roundToInt (plot.getWidth());
        juce::Path curve;
        for (int i = 0; i <= points; ++i)
        {
            const double hz = lowest * std::pow (highest / lowest, (double) i / points);
            const double gain = std::abs (Hpf::response (position, hz))
                                * (which == 1 ? std::abs (Ladder::response (hz, dial, amount)) / ladderOpen
                                 : which == 2 ? std::abs (Current::response (hz, dial, Current::siemens (amount))) / currentOpen
                                 : which == 3 ? std::abs (TwoPole::response (false, hz, dial * twopole::tuning, amount)) / twoPoleOpen
                                 : which >= 4 ? std::abs (LowpassGate<double>::response (which == 4, hz, dial)) / gateOpen[which - 4]   // with its lamp as FREQUENCY has it
                                              : std::abs (LowPass::response (hz, corner, amount)) * circuit::vcfRin / circuit::vcfRf);
            const float px = plot.getX() + (float) i, py = yOf (juce::jlimit (bottom - 6.0, top + 6.0, 20.0 * std::log10 (juce::jmax (gain, 1.0e-9))));
            i == 0 ? curve.startNewSubPath (px, py) : curve.lineTo (px, py);
        }
        const bool sings = which < 4 && amount >= (which == 1 ? Ladder::singsFrom (dial) : which == 2 ? currentSings : which == 3 ? twoPoleSings : singsFrom), unheard = sings && dial > hearing;
        {
            Graphics::ScopedSaveState saved (g);
            g.reduceClipRegion (plot.toNearestInt());
            auto under = curve;
            under.lineTo (plot.getRight(), plot.getBottom() + 8.0f);
            under.lineTo (plot.getX(), plot.getBottom() + 8.0f);
            under.closeSubPath();
            g.setGradientFill (juce::ColourGradient (ink::amber.withAlpha (0.28f), 0.0f, plot.getY(), ink::amber.withAlpha (0.0f), 0.0f, plot.getBottom(), false));
            g.fillPath (under);
            const auto stroke = [] (float thickness) { return juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); };
            g.setColour (ink::amber.withAlpha (0.16f));
            g.strokePath (curve, juce::PathStrokeType (7.0f));   // plain joints: round ones leave a blob where the curve changes its bend
            g.setColour (ink::amber);
            g.strokePath (curve, stroke (2.0f));

            // Where the dial stands. Lit when the filter sings there by itself.
            const float at = xOf (dial);
            if (sings)
            {
                g.setColour ((unheard ? ink::red : ink::amber).withAlpha (0.25f));
                g.fillRect (at - 4.0f, plot.getY(), 8.0f, plot.getHeight());
            }
            const float dashes[] = { 3.0f, 4.0f };
            g.setColour (unheard ? ink::red : ink::text.withAlpha (sings ? 0.9f : 0.45f));
            g.drawDashedLine ({ at, plot.getY(), at, plot.getBottom() }, dashes, 2, 1.0f);
        }

        if (off)
        {
            g.setColour (ink::card.withAlpha (0.72f));
            g.fillRect (plot.expanded (2.0f, 2.0f));
        }
        auto header = frame.reduced (16.0f, 9.0f).removeFromTop (16.0f);
        write (g, off ? juce::String ("off") : readout.getCurrentValueAsText(), header, off ? ink::dim : ink::text, type (12.5f), juce::Justification::centredRight);
        if (sings && ! off)
        {
            const juce::String note = unheard ? "SINGING ABOVE HEARING" : "SINGING";   // how loud, the meter says: it depends on the session's rate
            const auto colour = unheard ? ink::red : ink::amber;
            const float width = juce::GlyphArrangement::getStringWidth (caps(), note) + 18.0f;
            const auto chip = Rectangle<float> (width, 18.0f).withCentre ({ frame.getCentreX(), header.getCentreY() });
            g.setColour (colour.withAlpha (0.16f));
            g.fillRoundedRectangle (chip, 9.0f);
            write (g, note, chip, colour, caps());
        }
    }

    std::atomic<float>& cutoff;
    std::atomic<float>& resonance;
    std::atomic<float>& hpf;
    std::atomic<float>& filter;
    std::atomic<float>& channels;
    std::atomic<float>& filterOn;
    juce::RangedAudioParameter& readout;
    const double singsFrom = antiphase::LowPass::singsFrom();
    const double ladderOpen = std::abs (antiphase::Ladder::response (1000.0, 40000.0, 0.0));   // what the engine scales the ladder by
    const double currentOpen = std::abs (antiphase::Current::response (1000.0, 40000.0, 0.0)), currentSings = antiphase::Current::singsFrom();
    const double twoPoleOpen = std::abs (antiphase::TwoPole::response (false, 1000.0, 40000.0, 0.0)), twoPoleSings = antiphase::TwoPole::singsFrom();
    const double gateOpen[2] = { std::abs (antiphase::LowpassGate<double>::response (true, 1000.0, 40000.0)), std::abs (antiphase::LowpassGate<double>::response (false, 1000.0, 40000.0)) };
    float shown[6] = { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f };
};

// The delay lines: where each one's clock stands on a scale of milliseconds, left and right moving against each
// other. In I+II a second pair, swept at Chorus II's rate, shows beside the first.
struct ChorusView final : juce::Component
{
    explicit ChorusView (Effects& p) : processor (p), mode (*p.settings.getRawParameterValue ("chorus"))
    {
        setInterceptsMouseClicks (false, false);
        antiphase::Chorus model;   // asked once for the sweep rates its component values give
        for (int m = 1; m <= 2; ++m)
        {
            model.setMode (m);
            rate[m] = model.sweepHz();
        }
    }

    void refresh()
    {
        const float now[5] = { mode.load(), processor.chorusDelayMs[0].load(), processor.chorusDelayMs[1].load(), processor.chorusDelayMs[2].load(),
                               processor.chorusDelayMs[3].load() };
        const bool on = juce::roundToInt (now[0]) != 0, switched = juce::roundToInt (now[0]) != juce::roundToInt (shown[0]);
        if (switched || (on && ! std::equal (now + 1, now + 5, shown + 1)))
        {
            std::copy (now, now + 5, shown);
            repaint();
        }
    }

    void paint (Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat();
        drawCard (g, frame);
        const int which = juce::jlimit (0, 3, juce::roundToInt (shown[0]));
        const bool on = which != 0;
        auto header = frame.reduced (16.0f, 9.0f).removeFromTop (16.0f);
        write (g, "DELAY LINES", header, ink::dim, caps(), juce::Justification::centredLeft);
        write (g, which == 3 ? juce::String (rate[1], 2) + " + " + juce::String (rate[2], 2) + " Hz" : on ? juce::String (rate[which], 2) + " Hz" : juce::String ("off"),
               header, on ? ink::text : ink::dim, type (12.5f), juce::Justification::centredRight);

        const float longest = 6.0f;   // ms across the scale
        const auto scale = frame.withTrimmedLeft (38.0f).withTrimmedRight (58.0f).withTrimmedTop (46.0f).withTrimmedBottom (34.0f);
        const auto xOf = [&] (float ms) { return scale.getX() + scale.getWidth() * ms / longest; };
        const float sweepFrom = xOf ((float) (1000.0 * antiphase::Chorus::delayAt (-1.0))), sweepTo = xOf ((float) (1000.0 * antiphase::Chorus::delayAt (1.0)));

        for (int ms = 0; ms <= (int) longest; ms += 2)
        {
            g.setColour (ink::edge);
            g.drawVerticalLine (juce::roundToInt (xOf ((float) ms)), scale.getY() - 8.0f, scale.getBottom() + 8.0f);
            write (g, juce::String (ms), Rectangle<float> (30.0f, 14.0f).withCentre ({ xOf ((float) ms), scale.getBottom() + 19.0f }), ink::dim, type (10.5f));
        }
        write (g, "ms", Rectangle<float> (30.0f, 14.0f).withCentre ({ scale.getRight() + 26.0f, scale.getBottom() + 19.0f }), ink::dim, type (10.5f));

        for (int line = 0; line < 2; ++line)
        {
            const float y = scale.getY() + scale.getHeight() * (line == 0 ? 0.22f : 0.78f), ms = shown[1 + line];
            write (g, line == 0 ? "L" : "R", Rectangle<float> (frame.getX() + 12.0f, y - 8.0f, 18.0f, 16.0f), ink::dim, caps());
            g.setColour (ink::edge);
            g.fillRoundedRectangle (scale.getX(), y - 1.0f, scale.getWidth(), 2.0f, 1.0f);
            g.setColour (ink::teal.withAlpha (on ? 0.30f : 0.10f));   // the stretch the sweep covers
            g.fillRoundedRectangle (sweepFrom, y - 3.0f, sweepTo - sweepFrom, 6.0f, 3.0f);
            const auto dot = [&] (float at, Colour colour)
            {
                g.setColour (colour.withAlpha (0.25f));
                g.fillEllipse (Rectangle<float> (20.0f, 20.0f).withCentre ({ xOf (at), y }));
                g.setColour (colour);
                g.fillEllipse (Rectangle<float> (10.0f, 10.0f).withCentre ({ xOf (at), y }));
            };
            if (which == 3 && shown[3 + line] > 0.0f)   // the second pair's line on this side
                dot (shown[3 + line], ink::teal.interpolatedWith (ink::text, 0.6f));
            if (on && ms > 0.0f)
            {
                dot (ms, ink::teal);
                if (which != 3)   // one number has room, two have not
                    write (g, juce::String (ms, 2), Rectangle<float> (scale.getRight() + 6.0f, y - 8.0f, 44.0f, 16.0f), ink::text, type (12.0f), juce::Justification::centredRight);
            }
        }
    }

    Effects& processor;
    std::atomic<float>& mode;
    double rate[3] {};
    float shown[5] = { -1.0f, 0.0f, 0.0f, 0.0f, 0.0f };
};

// The delay's echoes as they will fall: one bar per repeat on a scale of seconds, left side up and right side
// down, each as tall as its level against the dry sound (the bar at zero). Drawn from the controls alone.
// Repeats at 100 % is where the unit starts to sing at its longest delay; a bar row that does not shrink says so.
// ponytail: each repeat is drawn falling by the Repeats setting alone. The circuit's loop has up to 2.6 dB more
// gain than that at shorter delays (and more at the top of its range, where it sings from Repeats 41 % at 41 ms).
// If the display should show that: the figures per Time setting come out of ./build/Tests --trim-delay.
struct EchoView final : juce::Component
{
    explicit EchoView (Effects& p)
        : processor (p), note (*p.settings.getParameter ("delayNote")),
          values { p.settings.getRawParameterValue ("delay"), p.settings.getRawParameterValue ("delayTime"), p.settings.getRawParameterValue ("delayRepeats"),
                   p.settings.getRawParameterValue ("delayLevel"), p.settings.getRawParameterValue ("channels"), p.settings.getRawParameterValue ("delaySync"),
                   p.settings.getRawParameterValue ("delayNote"), p.settings.getRawParameterValue ("delayModel"), p.settings.getRawParameterValue ("delayRange"),
                   p.settings.getRawParameterValue ("delayTurn"), p.settings.getRawParameterValue ("delayHold") }
    {
        setInterceptsMouseClicks (false, false);
    }

    void refresh()
    {
        float now[12];
        for (int i = 0; i < 11; ++i)
            now[i] = values[i]->load();
        now[11] = processor.tempoBpm.load();
        if (! std::equal (now, now + 12, shown))
        {
            std::copy (now, now + 12, shown);
            repaint();
        }
    }

    void paint (Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat();
        drawCard (g, frame);
        const bool on = shown[0] > 0.5f, apart = shown[4] > 0.5f, synced = shown[5] > 0.5f;
        const int which = juce::roundToInt (shown[6]);
        const double bpm = shown[11];
        const bool pcm = shown[7] > 0.5f, held = pcm && shown[10] > 0.5f;
        const auto digital = Effects::digitalTime (juce::roundToInt (shown[8]), shown[9], held, synced, bpm, which);
        const float ms = pcm ? (float) digital.ms : synced ? (float) Effects::syncedMs (bpm, which) : shown[1];
        const float repeats = held ? 1.0f : pcm ? (float) antiphase::Digital::repeatGain (shown[2]) : shown[2], level = shown[3];   // held, every round is as loud as the last
        auto header = frame.reduced (16.0f, 9.0f).removeFromTop (16.0f);
        write (g, "ECHOES", header, ink::dim, caps(), juce::Justification::centredLeft);
        // Synced: the note and the tempo it is taken at, and whether it had to be halved or doubled to fit the unit.
        // Then the delay chips' clock: 4096 of its periods make the delay. The digital one's memory has one of three lengths.
        juce::String text;
        if (held)
            text << "held, ";
        if (synced)
        {
            const double straight = Effects::noteMs (bpm, which);
            text << note.getCurrentValueAsText() << " at " << juce::String (bpm, std::abs (bpm - std::round (bpm)) < 0.05 ? 0 : 1) << " bpm";
            const int folds = juce::roundToInt (std::log2 (straight / ms));   // halved that often to fit the unit; negative: doubled
            if (folds != 0)
                text << (folds > 0 ? ", halved" : ", doubled")
                     << (std::abs (folds) == 1 ? juce::String() : std::abs (folds) == 2 ? juce::String (" twice") : " " + juce::String (std::abs (folds)) + " times");
            text << ": ";
        }
        text << juce::roundToInt (ms) << " ms, clock " << juce::String ((float) (pcm ? antiphase::circuit::digitalLengths[digital.range] : 4096) / ms, 1) << " kHz";
        write (g, on ? text : juce::String ("off"), header, on ? ink::text : ink::dim, type (12.5f), juce::Justification::centredRight);

        const float longest = 2.5f;   // seconds across the scale
        const auto scale = frame.withTrimmedLeft (38.0f).withTrimmedRight (20.0f).withTrimmedTop (28.0f).withTrimmedBottom (22.0f);
        const auto xOf = [&] (float seconds) { return scale.getX() + scale.getWidth() * seconds / longest; };
        const float middle = scale.getCentreY(), reach = 0.5f * scale.getHeight() - 2.0f;
        const auto heightOf = [&] (float db) { return reach * juce::jlimit (0.0f, 1.0f, (db + 36.0f) / 48.0f); };   // -36 to +12 dB
        for (int tick = 0; tick <= 2; ++tick)
        {
            g.setColour (ink::edge);
            g.drawVerticalLine (juce::roundToInt (xOf ((float) tick)), scale.getY(), scale.getBottom());
            write (g, juce::String (tick) + (tick == 2 ? " s" : ""), Rectangle<float> (30.0f, 14.0f).withCentre ({ xOf ((float) tick), scale.getBottom() + 10.0f }), ink::dim, type (10.5f));
        }
        g.setColour (ink::edge);
        g.fillRect (scale.getX(), middle - 0.5f, scale.getWidth(), 1.0f);
        write (g, "L", Rectangle<float> (frame.getX() + 12.0f, middle - reach, 18.0f, 16.0f), ink::dim, caps());
        write (g, "R", Rectangle<float> (frame.getX() + 12.0f, middle + reach - 16.0f, 18.0f, 16.0f), ink::dim, caps());
        g.setColour (ink::text.withAlpha (0.85f));   // the dry sound
        g.fillRoundedRectangle (xOf (0.0f) - 1.5f, middle - heightOf (0.0f), 3.0f, 2.0f * heightOf (0.0f), 1.5f);
        if (! on)
            return;
        for (int side = 0; side < 2; ++side)
        {
            const float seconds = 0.001f * ms * (apart ? 1.0f + (side == 0 ? -1.0f : 1.0f) * (float) antiphase::circuit::apartEchoClock : 1.0f);
            for (int k = 1; (float) k * seconds < longest; ++k)
            {
                const float db = level + (float) (k - 1) * juce::Decibels::gainToDecibels (juce::jmax (repeats, 0.001f));
                if (db < -36.0f)
                    break;
                const float h = heightOf (db), x = xOf ((float) k * seconds);
                g.setColour (ink::violet.withAlpha (k == 1 ? 1.0f : 0.75f));
                g.fillRoundedRectangle (x - 1.5f, side == 0 ? middle - h : middle, 3.0f, h, 1.5f);
            }
        }
    }

    Effects& processor;
    juce::RangedAudioParameter& note;
    std::atomic<float>* values[11];
    float shown[12] = { -1.0f };
};

// What the overdrive makes of a tone: one cycle of 220 Hz at a quarter of full scale as it goes in (thin) and as
// it comes out (bold), from the model the sound runs through, run again whenever one of its controls has moved.
struct ShapeView final : juce::Component
{
    explicit ShapeView (juce::AudioProcessorValueTreeState& state)
        : values { state.getRawParameterValue ("overdrive"), state.getRawParameterValue ("overdriveGain"), state.getRawParameterValue ("overdriveTone"),
                   state.getRawParameterValue ("overdriveVolume"), state.getRawParameterValue ("overdriveMode"),
                   state.getRawParameterValue ("overdriveLow"), state.getRawParameterValue ("overdriveHigh") }
    {
        setInterceptsMouseClicks (false, false);
    }

    void refresh()
    {
        float now[7];
        for (int i = 0; i < 7; ++i)
            now[i] = values[i]->load();
        if (std::equal (now, now + 7, shown))
            return;
        std::copy (now, now + 7, shown);
        // Twelve cycles from rest, the last one kept: by then the pedal has settled into the tone.
        // ponytail: at 56 kHz, a seventh of the rate the sound runs at. A picture 300 points wide does not show it.
        const auto run = [this] (auto& model, double makeupDb)
        {
            model.prepare (220.0 * points);
            for (int i = 0; i < 12 * points; ++i)
                cycle[i % points] = (float) (model.process (level * antiphase::circuit::odFullScaleVolts * std::sin (2.0 * juce::MathConstants<double>::pi * i / points))
                                             * juce::Decibels::decibelsToGain (makeupDb) / antiphase::circuit::odFullScaleVolts);
        };
        if (now[4] > 1.5f)
        {
            antiphase::Saw model;
            model.set (now[1], now[5], now[6], now[3]);
            run (model, antiphase::saw::makeupDb);
        }
        else
        {
            antiphase::Overdrive model;
            model.setHard (now[4] > 0.5f);
            model.setGain (now[1]);
            model.setTone (now[2]);
            model.setVolume (now[3]);
            run (model, antiphase::circuit::odMakeupDb);
        }
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat();
        drawCard (g, frame);
        const bool on = shown[0] > 0.5f;
        auto header = frame.reduced (16.0f, 9.0f).removeFromTop (16.0f);
        write (g, "SHAPE", header, ink::dim, caps(), juce::Justification::centredLeft);
        write (g, on ? juce::String ("220 Hz at -12 dB") : juce::String ("off"), header, on ? ink::text : ink::dim, type (12.5f), juce::Justification::centredRight);

        const auto plot = frame.withTrimmedLeft (38.0f).withTrimmedRight (20.0f).withTrimmedTop (34.0f).withTrimmedBottom (14.0f);
        float reach = 0.6f;   // of full scale, top and bottom; more where low and high push it over
        for (float value : cycle)
            reach = std::max (reach, 1.1f * std::abs (value));
        const auto yOf = [&] (float value) { return plot.getCentreY() - 0.5f * plot.getHeight() * juce::jlimit (-1.0f, 1.0f, value / reach); };
        g.setColour (ink::edge);
        g.fillRect (plot.getX(), plot.getCentreY() - 0.5f, plot.getWidth(), 1.0f);
        g.drawVerticalLine (juce::roundToInt (plot.getCentreX()), plot.getY(), plot.getBottom());
        juce::Path in, out;
        for (int i = 0; i <= points; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (float) i / (float) points;
            const float dry = level * std::sin (2.0f * pi * (float) i / (float) points);
            i == 0 ? in.startNewSubPath (x, yOf (dry)) : in.lineTo (x, yOf (dry));
            i == 0 ? out.startNewSubPath (x, yOf (cycle[0])) : out.lineTo (x, yOf (cycle[i % points]));
        }
        g.setColour (ink::dim.withAlpha (0.7f));
        g.strokePath (in, juce::PathStrokeType (1.0f));
        const auto stroke = juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour (ink::rose.withAlpha (on ? 0.16f : 0.05f));
        g.strokePath (out, juce::PathStrokeType (7.0f));
        g.setColour (on ? ink::rose : ink::dim.withAlpha (0.5f));   // off: what it would do
        g.strokePath (out, stroke);
    }

    static constexpr int points = 256;
    static constexpr float level = 0.25f;
    std::atomic<float>* values[7];
    float shown[7] = { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f }, cycle[points] {};
};

// What the saturation makes of a level: the sample that goes in across, the one that comes out up, its three level
// controls included. The thin line is the sound left alone.
struct CurveView final : juce::Component
{
    explicit CurveView (juce::AudioProcessorValueTreeState& state)
    {
        const char* const ids[] = { "saturation", "saturationInput", "saturationAmount", "saturationCurve", "saturationOutput", "saturationClip", "saturationBands" };
        for (int i = 0; i < 7; ++i)
            values[i] = state.getRawParameterValue (ids[i]);
        setInterceptsMouseClicks (false, false);
    }

    void refresh()
    {
        float now[7];
        for (int i = 0; i < 7; ++i)
            now[i] = values[i]->load();
        if (std::equal (now, now + 7, shown))
            return;
        std::copy (now, now + 7, shown);
        antiphase::Saturation block;
        block.prepare (48000.0);
        block.set (now[1], now[2], now[3], now[4], now[5] > 0.5f, false);   // of one band, where the sound is split in three
        block.reset();
        for (int i = 0; i <= points; ++i)
            out[i] = (float) block.process (level (i));
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat();
        drawCard (g, frame);
        const bool on = shown[0] > 0.5f;
        auto header = frame.reduced (16.0f, 9.0f).removeFromTop (16.0f);
        write (g, "CURVE", header, ink::dim, caps(), juce::Justification::centredLeft);
        write (g, ! on ? "off" : shown[6] > 0.5f ? "out against in, each of three bands" : "out against in", header, on ? ink::text : ink::dim, type (12.5f), juce::Justification::centredRight);

        const auto plot = frame.withTrimmedLeft (38.0f).withTrimmedRight (20.0f).withTrimmedTop (32.0f).withTrimmedBottom (12.0f);
        const auto at = [&] (float x, float y) { return juce::Point<float> (plot.getCentreX() + 0.5f * plot.getWidth() * x / reach, plot.getCentreY() - 0.5f * plot.getHeight() * juce::jlimit (-1.0f, 1.0f, y / reach)); };
        g.setColour (ink::edge);
        g.fillRect (plot.getX(), plot.getCentreY() - 0.5f, plot.getWidth(), 1.0f);
        g.fillRect (plot.getCentreX() - 0.5f, plot.getY(), 1.0f, plot.getHeight());
        for (float full : { -1.0f, 1.0f })   // full scale, both ways
        {
            const auto p = at (full, full);
            const float dash[] = { 3.0f, 3.0f };
            g.drawDashedLine ({ p.x, plot.getY(), p.x, plot.getBottom() }, dash, 2);
            g.drawDashedLine ({ plot.getX(), p.y, plot.getRight(), p.y }, dash, 2);
        }
        g.setColour (ink::dim.withAlpha (0.7f));
        g.drawLine ({ at (-reach, -reach), at (reach, reach) }, 1.0f);
        juce::Path line;
        for (int i = 0; i <= points; ++i)
            i == 0 ? line.startNewSubPath (at (level (i), out[i])) : line.lineTo (at (level (i), out[i]));
        g.setColour (ink::leaf.withAlpha (on ? 0.16f : 0.05f));
        g.strokePath (line, juce::PathStrokeType (7.0f));
        g.setColour (on ? ink::leaf : ink::dim.withAlpha (0.5f));   // off: what it would do
        g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    static constexpr int points = 200;
    static constexpr float reach = 1.25f;   // of full scale
    static float level (int i) { return reach * (2.0f * (float) i / (float) points - 1.0f); }
    std::atomic<float>* values[7];
    float shown[7] = { -1.0f, -99.0f, -1.0f, -99.0f, -99.0f, -1.0f, -1.0f }, out[points + 1] {};
};

// The waveform that leaves the plugin, both sides over each other. It fits its height to the sound in steps of 6 dB and
// says how loud its edge is.
struct ScopeView final : juce::Component
{
    explicit ScopeView (const OutputWave& output) : wave (output)
    {
        setComponentID ("scope");
        setInterceptsMouseClicks (false, false);
    }

    void refresh()
    {
        const auto now = wave.written.load();
        still = now == seen ? still + 1 : 0;   // the host has stopped asking for sound: after a moment the line goes flat
        seen = now;
        if (still > 0 && still != 10)
            return;
        const auto count = (size_t) juce::jlimit (2, (int) OutputWave::size / 4, juce::roundToInt (seconds * wave.rate.load()));
        for (auto& side : sides)
            side.assign (count, 0.0f);
        if (still == 0)
            wave.latest (sides[0].data(), sides[1].data(), (int) count);

        float peak = 0.0f;
        for (const auto& side : sides)
            for (float x : side)
                peak = juce::jmax (peak, std::abs (x));
        const int wanted = juce::jlimit (-7, 2, (int) std::ceil (std::log2 (juce::jmax (peak, 1.0e-6f)) - 0.001f));
        lower = wanted < step ? lower + 1 : 0;
        const bool rescaled = wanted > step || lower > 30;   // up at once, down when it has been quieter for a second
        if (rescaled)
            step = wanted;
        const bool silent = peak < 1.0e-5f;   // 100 dB down
        if (rescaled || ! silent || ! wasSilent)
            repaint();
        wasSilent = silent;
    }

    void paint (Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat();
        drawCard (g, frame);
        auto header = frame.reduced (16.0f, 9.0f).removeFromTop (16.0f);
        write (g, "WAVEFORM", header, ink::dim, caps(), juce::Justification::centredLeft);
        write (g, juce::String (juce::roundToInt (1000.0 * seconds)) + " ms, edge at " + (step > 0 ? "+" : "") + juce::String (6 * step) + " dB",
               header, ink::text, type (12.5f), juce::Justification::centredRight);

        const auto plot = frame.withTrimmedLeft (38.0f).withTrimmedRight (20.0f).withTrimmedTop (30.0f).withTrimmedBottom (10.0f);
        const float edge = std::exp2 ((float) step);
        const auto yOf = [&] (float value) { return plot.getCentreY() - 0.5f * plot.getHeight() * juce::jlimit (-1.0f, 1.0f, value / edge); };
        g.setColour (ink::edge);
        for (int i = 0; i <= 6; ++i)   // a line every 5 ms
            g.drawVerticalLine (juce::roundToInt (plot.getX() + plot.getWidth() * (float) i / 6.0f), plot.getY(), plot.getBottom());
        g.fillRect (plot.getX(), plot.getCentreY() - 0.5f, plot.getWidth(), 1.0f);
        if (step >= 0)   // full scale
        {
            const float dash[] = { 3.0f, 3.0f };
            g.setColour (ink::dim.withAlpha (0.6f));
            for (float full : { -1.0f, 1.0f })
                g.drawDashedLine ({ plot.getX(), yOf (full), plot.getRight(), yOf (full) }, dash, 2);
        }
        for (int side = 1; side >= 0; --side)   // the left one on top
        {
            const auto& samples = sides[side];
            if (samples.empty())
                continue;
            // One stroke up and down per half point, from the smallest to the largest sample in it.
            juce::Path line;
            const int columns = juce::jmin ((int) samples.size() - 1, 2 * juce::roundToInt (plot.getWidth()));
            for (int c = 0; c <= columns; ++c)
            {
                const auto from = samples.begin() + (long) samples.size() * c / (columns + 1), to = samples.begin() + (long) samples.size() * (c + 1) / (columns + 1);
                const auto [low, high] = std::minmax_element (from, to);
                const float x = plot.getX() + plot.getWidth() * (float) c / (float) columns;
                const float a = yOf (low < high ? *low : *high), b = yOf (low < high ? *high : *low);   // in the order they came
                c == 0 ? line.startNewSubPath (x, a) : line.lineTo (x, a);
                if (! juce::exactlyEqual (a, b))
                    line.lineTo (x, b);
            }
            g.setColour (side == 0 ? ink::text : ink::teal.withAlpha (0.65f));
            g.strokePath (line, juce::PathStrokeType (1.5f, juce::PathStrokeType::beveled));
        }
        write (g, "L", Rectangle<float> (frame.getX() + 12.0f, plot.getY(), 18.0f, 16.0f), ink::text, caps());
        write (g, "R", Rectangle<float> (frame.getX() + 12.0f, plot.getBottom() - 16.0f, 18.0f, 16.0f), ink::teal, caps());
    }

    static constexpr double seconds = 0.03;
    const OutputWave& wave;
    std::vector<float> sides[2];
    juce::uint32 seen = 0;
    int step = 0, lower = 0, still = 0;   // the edge in steps of 6 dB from full scale; for how many looks: it could be lower, nothing came
    bool wasSilent = false;
};

// How far the compressor turned down over the last three seconds, newest at the right: the pumping, to be seen.
struct ReductionView final : juce::Component
{
    explicit ReductionView (Effects& p) : gain (p.compressorGain), on (*p.settings.getRawParameterValue ("compressor"))
    {
        setComponentID ("reduction");
        setInterceptsMouseClicks (false, false);
    }

    void refresh()   // 30 times a second
    {
        const float now = on.load() > 0.5f ? gain.exchange (0.0f) : 0.0f;
        const bool lit = on.load() > 0.5f, flat = juce::approximatelyEqual (*std::min_element (past, past + points), 0.0f);
        std::rotate (past, past + 1, past + points);
        past[points - 1] = juce::jmin (now, 0.0f);
        if (lit != wasOn || ! flat || now < 0.0f)
            repaint();
        wasOn = lit;
    }

    void paint (Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat();
        drawCard (g, frame);
        auto header = frame.reduced (16.0f, 9.0f).removeFromTop (16.0f);
        write (g, "REDUCTION", header, ink::dim, caps(), juce::Justification::centredLeft);
        const float most = *std::min_element (past + points - 15, past + points);   // of the last half second, to be read
        write (g, wasOn ? (most > -0.05f ? juce::String ("0.0") : juce::String (most, 1)) + " dB" : juce::String ("off"), header, wasOn ? ink::text : ink::dim, type (12.5f),
               juce::Justification::centredRight);

        const auto plot = frame.withTrimmedLeft (38.0f).withTrimmedRight (20.0f).withTrimmedTop (30.0f).withTrimmedBottom (10.0f);
        const auto yOf = [&] (float db) { return plot.getY() + plot.getHeight() * juce::jlimit (0.0f, 1.0f, -db / 24.0f); };
        for (int db : { 0, 12, 24 })
        {
            g.setColour (ink::edge);
            g.fillRect (plot.getX(), yOf ((float) -db) - 0.5f, plot.getWidth(), 1.0f);
            write (g, juce::String (-db), Rectangle<float> (frame.getX() + 8.0f, yOf ((float) -db) - 7.0f, 24.0f, 14.0f), ink::dim, type (10.5f), juce::Justification::centredRight);
        }
        juce::Path line;
        for (int i = 0; i < points; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (float) i / (float) (points - 1);
            i == 0 ? line.startNewSubPath (x, yOf (past[i])) : line.lineTo (x, yOf (past[i]));
        }
        auto under = line;
        under.lineTo (plot.getTopRight());
        under.lineTo (plot.getTopLeft());
        under.closeSubPath();
        g.setColour (ink::sky.withAlpha (wasOn ? 0.18f : 0.05f));
        g.fillPath (under);
        g.setColour (wasOn ? ink::sky : ink::dim.withAlpha (0.5f));
        g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    static constexpr int points = 90;
    std::atomic<float>& gain;   // written by the audio thread
    std::atomic<float>& on;
    float past[points] {};
    bool wasOn = false;
};

// The reverb as it will die away: the eight places one hears, left side up and right side down, against the dry sound (the
// bar at zero), and the tail behind them, down to 60 dB under full scale. Drawn from the controls alone, for the middle of
// the range: Low and High make their ends shorter.
struct TailView final : juce::Component
{
    explicit TailView (juce::AudioProcessorValueTreeState& state)
        : values { state.getRawParameterValue ("reverb"), state.getRawParameterValue ("reverbDecay"), state.getRawParameterValue ("reverbMix") }
    {
        setComponentID ("tail");
        setInterceptsMouseClicks (false, false);
    }

    void refresh()
    {
        const float now[3] = { values[0]->load(), values[1]->load(), values[2]->load() };
        if (! std::equal (now, now + 3, shown))
        {
            std::copy (now, now + 3, shown);
            repaint();
        }
    }

    void paint (Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat();
        drawCard (g, frame);
        const bool on = shown[0] > 0.5f;
        auto header = frame.reduced (16.0f, 9.0f).removeFromTop (16.0f);
        write (g, "TAIL", header, ink::dim, caps(), juce::Justification::centredLeft);
        write (g, on ? "60 dB down in " + juce::String (shown[1], 1) + " s" : juce::String ("off"), header, on ? ink::text : ink::dim, type (12.5f), juce::Justification::centredRight);

        const float longest = (float) antiphase::verb::longest;
        const auto scale = frame.withTrimmedLeft (38.0f).withTrimmedRight (20.0f).withTrimmedTop (28.0f).withTrimmedBottom (22.0f);
        const auto xOf = [&] (float seconds) { return scale.getX() + scale.getWidth() * seconds / longest; };
        const float middle = scale.getCentreY(), reach = 0.5f * scale.getHeight();
        const auto heightOf = [&] (float db) { return reach * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };
        for (int tick = 0; tick <= 3; ++tick)
        {
            g.setColour (ink::edge);
            g.drawVerticalLine (juce::roundToInt (xOf ((float) tick)), scale.getY(), scale.getBottom());
            write (g, juce::String (tick) + (tick == 3 ? " s" : ""), Rectangle<float> (30.0f, 14.0f).withCentre ({ xOf ((float) tick), scale.getBottom() + 10.0f }), ink::dim, type (10.5f));
        }
        g.fillRect (scale.getX(), middle - 0.5f, scale.getWidth(), 1.0f);
        write (g, "L", Rectangle<float> (frame.getX() + 12.0f, middle - reach, 18.0f, 16.0f), ink::dim, caps());
        write (g, "R", Rectangle<float> (frame.getX() + 12.0f, middle + reach - 16.0f, 18.0f, 16.0f), ink::dim, caps());
        const float mix = on ? shown[2] : 0.0f;
        const float dry = heightOf (juce::Decibels::gainToDecibels (juce::jmin (1.0f, 2.0f * (1.0f - mix)))), wet = juce::Decibels::gainToDecibels (juce::jmin (1.0f, 2.0f * mix));
        g.setColour (ink::text.withAlpha (0.85f));
        g.fillRoundedRectangle (xOf (0.0f) - 1.5f, middle - dry, 3.0f, 2.0f * dry, 1.5f);
        if (! on || heightOf (wet) <= 0.0f)
            return;
        const float from = 0.001f * (float) antiphase::verb::stillMs[0], to = juce::jmin (longest, from + shown[1] * (wet + 60.0f) / 60.0f);
        const float end = heightOf (wet - 60.0f * (to - from) / shown[1]);
        juce::Path tail;
        tail.addQuadrilateral (xOf (from), middle - heightOf (wet), xOf (to), middle - end, xOf (to), middle + end, xOf (from), middle + heightOf (wet));
        g.setColour (ink::straw.withAlpha (0.20f));
        g.fillPath (tail);
        g.setColour (ink::straw);
        for (int i = 0; i < antiphase::verb::still; ++i)
        {
            const float at = 0.001f * (float) antiphase::verb::stillMs[i], h = heightOf (wet - 60.0f * (at - from) / shown[1]);
            g.fillRoundedRectangle (xOf (at) - 1.0f, i % 2 == 0 ? middle - h : middle, 2.0f, h, 1.0f);
        }
    }

    std::atomic<float>* values[3];
    float shown[3] = { -1.0f, 0.0f, 0.0f };
};

// What the phaser does to a small signal at the moment, its holes and its peaks: the closed form the tests hold the running model
// to, at the sweep the audio thread reports. Two lines when each side has a sweep of its own.
struct NotchView final : juce::Component
{
    explicit NotchView (Effects& p)
        : processor (p), on (*p.settings.getRawParameterValue ("phaser")), feedback (*p.settings.getRawParameterValue ("phaserFeedback")), channels (*p.settings.getRawParameterValue ("channels"))
    {
        setComponentID ("notches");
        setInterceptsMouseClicks (false, false);
    }

    void refresh()
    {
        const bool running = on.load() > 0.5f;   // off, it stands in the middle of its sweep
        const float now[5] = { on.load(), feedback.load(), channels.load(), running ? processor.phaserSweep[0].load() : 1.0f, running ? processor.phaserSweep[1].load() : 1.0f };
        if (! std::equal (now, now + 5, shown))
        {
            std::copy (now, now + 5, shown);
            repaint();
        }
    }

    void paint (Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat();
        drawCard (g, frame);
        const bool lit = shown[0] > 0.5f, two = lit && shown[2] > 0.5f;
        auto header = frame.reduced (14.0f, 9.0f).removeFromTop (16.0f);
        write (g, "NOTCHES", header, ink::dim, caps(), juce::Justification::centredLeft);
        if (! lit)
            write (g, "off", header, ink::dim, type (12.5f), juce::Justification::centredRight);

        const float bottom = 50.0f, top = 20000.0f, least = -36.0f, most = 18.0f;
        const auto scale = frame.reduced (14.0f, 0.0f).withTrimmedTop (28.0f).withTrimmedBottom (20.0f);
        const auto xOf = [&] (float hz) { return scale.getX() + scale.getWidth() * std::log (hz / bottom) / std::log (top / bottom); };
        const auto yOf = [&] (float db) { return scale.getBottom() - scale.getHeight() * (juce::jlimit (least, most, db) - least) / (most - least); };
        g.setColour (ink::edge);
        g.fillRect (scale.getX(), yOf (0.0f) - 0.5f, scale.getWidth(), 1.0f);
        for (const auto& [hz, name] : { std::pair<float, const char*> { 100.0f, "100" }, { 1000.0f, "1k" }, { 10000.0f, "10k" } })
        {
            g.setColour (ink::edge);
            g.drawVerticalLine (juce::roundToInt (xOf (hz)), scale.getY(), scale.getBottom());
            write (g, name, Rectangle<float> (30.0f, 14.0f).withCentre ({ xOf (hz), scale.getBottom() + 9.0f }), ink::dim, type (10.5f));
        }
        const double wiper = antiphase::Phaser::wiperFor (shown[1]);
        for (int side = two ? 1 : 0; side >= 0; --side)
        {
            juce::Path curve;
            const int points = juce::roundToInt (scale.getWidth());
            for (int i = 0; i <= points; ++i)
            {
                const float hz = bottom * std::pow (top / bottom, (float) i / (float) points);
                const float y = yOf ((float) juce::Decibels::gainToDecibels (std::abs (antiphase::PhaserPath::response (hz, shown[3 + side], wiper)), -100.0));
                if (i == 0)
                    curve.startNewSubPath (scale.getX(), y);
                else
                    curve.lineTo (scale.getX() + (float) i, y);
            }
            g.setColour (! lit ? ink::dim.withAlpha (0.6f) : side == 0 ? ink::clay : ink::clay.interpolatedWith (ink::text, 0.7f).withAlpha (0.7f));
            g.strokePath (curve, juce::PathStrokeType (1.6f));
        }
    }

    Effects& processor;
    std::atomic<float>&on, &feedback, &channels;
    float shown[5] = { -1.0f, 0.0f, 0.0f, 1.0f, 1.0f };
};

// How far the limiter turns down, or the clipper cuts, at the moment.
struct TakenView final : juce::Component
{
    explicit TakenView (Effects& p) : gain (p.limiterGain), mode (*p.settings.getRawParameterValue ("limiter"))
    {
        setComponentID ("limiterTaken");
        setInterceptsMouseClicks (false, false);
    }

    void refresh()
    {
        const float now = juce::Decibels::gainToDecibels (gain.exchange (1.0f));
        taken = juce::jmin (now, taken + 0.5f, 0.0f);   // comes back 15 dB a second, to be read
        const auto next = juce::roundToInt (mode.load()) == 0 ? juce::String() : (taken > -0.05f ? juce::String ("0.0") : juce::String (taken, 1)) + " dB";
        if (next != text)
        {
            text = next;
            repaint();
        }
    }

    void paint (Graphics& g) override { write (g, text, getLocalBounds().toFloat(), taken > -0.05f ? ink::dim : ink::text, type (13.5f)); }

    std::atomic<float>& gain;   // written by the audio thread
    std::atomic<float>& mode;
    float taken = 0.0f;
    juce::String text;
};

// The sixteen bands: a slider each, drawn in with the mouse, and behind them how far each band is open at the moment, its left half for
// the left side and its right half for the right one. The sliders are real ones, for hosts and screen readers; only the mouse is handled here.
struct BandsView final : juce::Component
{
    explicit BandsView (Effects& p)
        : processor (p), on (*p.settings.getRawParameterValue ("bands")), place (*p.settings.getRawParameterValue ("bandsFrequency")),
          width (*p.settings.getRawParameterValue ("bandsWidth")), split (*p.settings.getRawParameterValue ("bandsSplit"))
    {
        setComponentID ("levels");
        setTitle ("Levels of the sixteen bands");
        for (int i = 0; i < count; ++i)
        {
            auto* bar = bars.add (new Bar);
            bar->setComponentID (Effects::bandIds[i]);
            bar->setTitle (p.settings.getParameter (Effects::bandIds[i])->getName (40));
            bar->setSliderStyle (juce::Slider::LinearBarVertical);
            bar->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            bar->setInterceptsMouseClicks (false, false);
            bar->onValueChange = [this] { repaint(); };
            addAndMakeVisible (bar);
            attachments.add (new juce::AudioProcessorValueTreeState::SliderAttachment (p.settings, Effects::bandIds[i], *bar));
        }
    }

    void refresh()
    {
        const bool running = on.load() > 0.5f;   // off, it shows what the window would let through
        float now[2 * count + 2] = { on.load(), split.load() };
        for (int i = 0; i < 2 * count; ++i)
            now[2 + i] = running ? processor.bandOpen[i / count][i % count].load() : (float) antiphase::Bands::openAt (antiphase::Bands::under (i % count, place.load(), width.load()));
        if (! std::equal (now, now + 2 * count + 2, shown))
        {
            std::copy (now, now + 2 * count + 2, shown);
            repaint();
        }
    }

    Rectangle<float> plot() const { return getLocalBounds().toFloat().withTrimmedLeft (12.0f).withTrimmedRight (12.0f).withTrimmedTop (24.0f).withTrimmedBottom (17.0f); }
    int bandAt (float x) const { return juce::jlimit (0, count - 1, (int) ((x - plot().getX()) * (float) count / plot().getWidth())); }
    float heightOf (double db) const { return plot().getHeight() * (float) juce::jlimit (0.0, 1.0, (db - least) / (most - least)); }

    void mouseMove (const juce::MouseEvent& e) override { point (bandAt (e.position.x)); }
    void mouseExit (const juce::MouseEvent&) override { point (-1); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        drawing = true;
        last = e.position;
        mouseDrag (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! drawing)
            return;
        // A quick hand skips bands between two of these: each one on the way gets its height on the straight line there.
        const int from = bandAt (last.x), to = bandAt (e.position.x);
        for (int i = juce::jmin (from, to); i <= juce::jmax (from, to); ++i)
        {
            const float part = i == to ? 1.0f : juce::jlimit (0.0f, 1.0f, (plot().getX() + ((float) i + 0.5f) * plot().getWidth() / (float) count - last.x) / (e.position.x - last.x));
            const float y = last.y + part * (e.position.y - last.y);
            const double db = juce::jlimit (least, most, least + (most - least) * (double) ((plot().getBottom() - y) / plot().getHeight()));
            put (i, std::abs (db) < 0.8 ? 0.0 : db);   // 0 dB holds on to the hand a little
        }
        last = e.position;
        point (to);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        drawing = false;
        for (auto& one : held)
            one.reset();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        put (bandAt (e.position.x), 0.0);
        mouseUp (e);   // it has come up before this
    }

    void resized() override
    {
        const auto area = plot();
        for (int i = 0; i < count; ++i)
            bars[i]->setBounds (area.withWidth (area.getWidth() / (float) count).translated ((float) i * area.getWidth() / (float) count, 0.0f).toNearestInt());
    }

    void paint (Graphics& g) override
    {
        static const char* const names[count] = { "<100", "150", "250", "350", "500", "630", "800", "1k", "1.3k", "1.6k", "2k", "2.6k", "3.5k", "5k", "8k", ">10k" };
        const auto frame = getLocalBounds().toFloat(), area = plot();
        drawCard (g, frame);
        const bool lit = shown[0] > 0.5f, apart = juce::roundToInt (shown[1]) == 1;
        const auto header = frame.reduced (14.0f, 5.0f).removeFromTop (16.0f);
        write (g, "LEVELS", header, ink::dim, caps(), juce::Justification::centredLeft);
        write (g, pointed >= 0 ? juce::String (names[pointed]) + (pointed > 6 ? "Hz: " : " Hz: ") + text (pointed) : lit ? juce::String() : juce::String ("off"), header, lit ? ink::text : ink::dim, type (12.5f), juce::Justification::centredRight);
        const float step = area.getWidth() / (float) count, zero = area.getBottom() - heightOf (0.0);
        const auto colour = lit ? ink::orchid : ink::dim;
        for (int i = 0; i < count; ++i)
        {
            const auto slot = Rectangle<float> (area.getX() + step * (float) i, area.getY(), step, area.getHeight()).reduced (1.5f, 0.0f);
            const double level = bars[i]->getValue();
            g.setColour (i == pointed ? ink::edge.brighter (0.12f) : ink::edge.withAlpha (0.6f));
            g.fillRect (slot);
            g.setColour (colour.withAlpha (0.16f));
            g.fillRect (slot.withTop (slot.getBottom() - heightOf (level)));
            for (int side = 0; side < 2; ++side)
            {
                const float open = shown[2 + side * count + i];
                if (level <= least || open <= 0.0f || (apart && i % 2 != side))   // the first, third, fifth ... go left
                    continue;
                g.setColour (colour.withAlpha (lit ? 0.8f : 0.4f));
                const auto half = slot.withWidth (0.5f * slot.getWidth()).translated (side == 0 ? 0.0f : 0.5f * slot.getWidth(), 0.0f);
                g.fillRect (half.withTop (half.getBottom() - heightOf (level + 20.0 * std::log10 ((double) open))));
            }
            g.setColour (lit ? ink::text : ink::dim);
            g.fillRect (slot.getX(), slot.getBottom() - heightOf (level) - 1.0f, slot.getWidth(), 2.0f);
            write (g, names[i], Rectangle<float> (step + 4.0f, 12.0f).withCentre ({ slot.getCentreX(), area.getBottom() + 8.0f }), i == pointed ? ink::text : ink::dim, type (8.5f));
        }
        g.setColour (ink::dim.withAlpha (0.5f));
        g.drawHorizontalLine (juce::roundToInt (zero), area.getX(), area.getRight());
    }

private:
    struct Bar final : juce::Slider { void paint (Graphics&) override {} };   // drawn above, all at once

    juce::String text (int band) const
    {
        const auto said = processor.settings.getParameter (Effects::bandIds[band])->getCurrentValueAsText();
        return said == "off" ? said : said + " dB";
    }

    void point (int band)
    {
        if (std::exchange (pointed, band) != band)
            repaint();
    }

    void put (int band, double db)
    {
        if (held[band] == nullptr)   // one gesture per band, from the first touch until the button comes up
            held[band] = std::make_unique<juce::Slider::ScopedDragNotification> (*bars[band]);
        bars[band]->setValue (db, juce::sendNotificationSync);
    }

    static constexpr int count = antiphase::bands::count;
    static constexpr double least = antiphase::bands::leastDb, most = antiphase::bands::mostDb;
    Effects& processor;
    std::atomic<float>& on;
    std::atomic<float>& place;
    std::atomic<float>& width;
    std::atomic<float>& split;
    float shown[2 * count + 2] = { -1.0f };
    juce::OwnedArray<Bar> bars;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> attachments;   // after the sliders: they have to go first
    std::unique_ptr<juce::Slider::ScopedDragNotification> held[count];
    juce::Point<float> last;
    int pointed = -1;
    bool drawing = false;
};

// The order of the nine blocks: a box each, left to right as the signal meets them. A box is dragged to another
// place and the others make room. A click on a box switches its block off or on; an off block's box is dimmed.
// Seven parameters between them hold the order: the one the filter, the chorus and the delay stand in, the overdrive's
// place among those three, the saturation's among those four, the compressor's among those five, the reverb's among those six, the phaser's among those seven and the bands' among those eight.
struct OrderStrip final : juce::Component
{
    explicit OrderStrip (juce::AudioProcessorValueTreeState& state)
        : switches { state.getParameter ("filterOn"), state.getParameter ("chorus"), state.getParameter ("delay"), state.getParameter ("overdrive"), state.getParameter ("saturation"), state.getParameter ("compressor"), state.getParameter ("reverb"), state.getParameter ("phaser"), state.getParameter ("bands") },
          attachment (*state.getParameter ("order"), [this] (float position) { order = juce::jlimit (0, 5, juce::roundToInt (position)); repaint(); }),
          placing (*state.getParameter ("overdrivePlace"), [this] (float position) { place = juce::jlimit (0, 3, juce::roundToInt (position)); repaint(); }),
          placingLast (*state.getParameter ("saturationPlace"), [this] (float position) { last = juce::jlimit (0, 4, juce::roundToInt (position)); repaint(); }),
          placingSixth (*state.getParameter ("compressorPlace"), [this] (float position) { sixth = juce::jlimit (0, 5, juce::roundToInt (position)); repaint(); }),
          placingSeventh (*state.getParameter ("reverbPlace"), [this] (float position) { seventh = juce::jlimit (0, 6, juce::roundToInt (position)); repaint(); }),
          placingEighth (*state.getParameter ("phaserPlace"), [this] (float position) { eighth = juce::jlimit (0, 7, juce::roundToInt (position)); repaint(); }),
          placingNinth (*state.getParameter ("bandsPlace"), [this] (float position) { ninth = juce::jlimit (0, 8, juce::roundToInt (position)); repaint(); })
    {
        setComponentID ("order");
        setTitle ("Order of filter, chorus, delay, overdrive, saturation, compressor, reverb, phaser and bands");
        setDescription ("Drag a box to another place to change the order. Click a box to switch its block off or on.");
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        attachment.sendInitialUpdate();
        placing.sendInitialUpdate();
        placingLast.sendInitialUpdate();
        placingSixth.sendInitialUpdate();
        placingSeventh.sendInitialUpdate();
        placingEighth.sendInitialUpdate();
        placingNinth.sendInitialUpdate();
    }

    void refresh()
    {
        bool now[9];
        for (int i = 0; i < 9; ++i)
            now[i] = switches[i]->getValue() > 0.0f;
        if (! std::equal (now, now + 9, lit))
        {
            std::copy (now, now + 9, lit);
            repaint();
        }
    }

    std::array<int, 9> blocks() const { return antiphase::Engine::chain (order, place, last, sixth, seventh, eighth, ninth); }

    Rectangle<float> slot (int at) const
    {
        const float width = (float) getWidth() / 9.0f;
        return Rectangle<float> (width * (float) at, 0.0f, width, (float) getHeight()).reduced (2.0f, 0.0f);
    }

    int placeAt (float x) const { return juce::jlimit (0, 8, (int) (9.0f * x / (float) getWidth())); }

    int placeOf (int block) const
    {
        const auto all = blocks();
        return (int) (std::find (all.begin(), all.end(), block) - all.begin());
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int at = placeAt (e.position.x);
        held = blocks()[(size_t) at];
        heldX = slot (at).getX();
        grip = e.position.x - heldX;
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (held < 0)
            return;
        heldX = juce::jlimit (slot (0).getX(), slot (8).getX(), e.position.x - grip);
        const int from = placeOf (held), to = placeAt (heldX + 0.5f * slot (0).getWidth());
        if (to != from)
        {
            auto all = blocks();
            if (from < to)
                std::rotate (all.begin() + from, all.begin() + from + 1, all.begin() + to + 1);
            else
                std::rotate (all.begin() + to, all.begin() + from, all.begin() + from + 1);
            if (! std::exchange (moving, true))
            {
                attachment.beginGesture();
                placing.beginGesture();
                placingLast.beginGesture();
                placingSixth.beginGesture();
                placingSeventh.beginGesture();
                placingEighth.beginGesture();
                placingNinth.beginGesture();
            }
            // Taken apart again: where the bands are now, where the phaser is among the other eight, the reverb among the seven, the compressor among the six
            // that leaves, the saturation among five and the overdrive among four, and the order of the three that are left.
            placingNinth.setValueAsPartOfGesture ((float) (std::find (all.begin(), all.end(), 8) - all.begin()));
            const auto eight = std::remove (all.begin(), all.end(), 8);
            placingEighth.setValueAsPartOfGesture ((float) (std::find (all.begin(), eight, 7) - all.begin()));
            const auto seven = std::remove (all.begin(), eight, 7);
            placingSeventh.setValueAsPartOfGesture ((float) (std::find (all.begin(), seven, 6) - all.begin()));
            const auto six = std::remove (all.begin(), seven, 6);
            placingSixth.setValueAsPartOfGesture ((float) (std::find (all.begin(), six, 5) - all.begin()));
            const auto five = std::remove (all.begin(), six, 5);
            placingLast.setValueAsPartOfGesture ((float) (std::find (all.begin(), five, 4) - all.begin()));
            const auto four = std::remove (all.begin(), five, 4);
            placing.setValueAsPartOfGesture ((float) (std::find (all.begin(), four, 3) - all.begin()));
            const auto* others = all.data();
            std::ignore = std::remove (all.begin(), four, 3);
            for (int i = 0; i < 6; ++i)
                if (std::equal (others, others + 3, antiphase::Engine::orders[i]))
                    attachment.setValueAsPartOfGesture ((float) i);
        }
        repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (held < 0)
            return;
        if (std::exchange (moving, false))
        {
            attachment.endGesture();
            placing.endGesture();
            placingLast.endGesture();
            placingSixth.endGesture();
            placingSeventh.endGesture();
            placingEighth.endGesture();
            placingNinth.endGesture();
        }
        if (! e.mouseWasDraggedSinceMouseDown())   // a click: the block's own switch
        {
            auto& parameter = *switches[held];
            const float now = parameter.convertFrom0to1 (parameter.getValue());
            if (held == 1 && now > 0.5f)   // the chorus has three ways of being on: it comes back in the one it was in
                chorusWas = now;
            parameter.beginChangeGesture();
            parameter.setValueNotifyingHost (parameter.convertTo0to1 (now > 0.5f ? 0.0f : held == 1 ? chorusWas : 1.0f));
            parameter.endChangeGesture();
        }
        held = -1;
        refresh();
        repaint();
    }

    void paint (Graphics& g) override
    {
        static const char* const names[9] = { "FILTER", "CHORUS", "DELAY", "OVERDRIVE", "SATURATION", "COMPRESSOR", "REVERB", "PHASER", "BANDS" };
        const Colour colours[9] = { ink::amber, ink::teal, ink::violet, ink::rose, ink::leaf, ink::sky, ink::straw, ink::clay, ink::orchid };
        const auto box = [&] (int block, Rectangle<float> area, bool carried)
        {
            area = area.reduced (0.5f);
            if (carried)   // it passes over the others
            {
                g.setColour (ink::card);
                g.fillRoundedRectangle (area, 5.0f);
            }
            g.setColour (lit[block] ? colours[block].withAlpha (carried ? 0.34f : 0.16f) : ink::back.withAlpha (0.55f));
            g.fillRoundedRectangle (area, 5.0f);
            g.setColour (lit[block] ? colours[block].withAlpha (0.85f) : carried ? ink::dim : ink::edge);
            g.drawRoundedRectangle (area, 5.0f, carried ? 1.5f : 1.0f);
            write (g, names[block], area, lit[block] ? ink::text : ink::dim, caps());
        };
        const auto all = blocks();
        for (int at = 0; at < 9; ++at)
        {
            const int block = all[(size_t) at];
            if (block != held)
                box (block, slot (at), false);
            else   // the place it would land in
            {
                g.setColour (ink::edge.withAlpha (0.6f));
                g.drawRoundedRectangle (slot (at).reduced (0.5f), 5.0f, 1.0f);
            }
        }
        if (held >= 0)
            box (held, slot (0).withX (heldX), true);
    }

    juce::RangedAudioParameter* switches[9];   // what switches each block: eight off/on switches, and the chorus's mode
    int order = 0, place = 0, last = 4, sixth = 5, seventh = 6, eighth = 7, ninth = 8, held = -1;   // `held`: the block being carried, or none
    float heldX = 0.0f, grip = 0.0f, chorusWas = 1.0f;
    bool lit[9] = { true, false, false, false, false, false, false, false, false }, moving = false;
    juce::ParameterAttachment attachment, placing, placingLast, placingSixth, placingSeventh, placingEighth, placingNinth;   // after what their callbacks use
};

struct Panel final : EffectsPanel
{
    Panel (Effects& p, const juce::String& name)
        : title (name), response (p.settings), delays (p), echoes (p), shape (p.settings), curves (p.settings), reduction (p), tail (p.settings), notches (p), levels (p), order (p.settings), taken (p), meter (p.outputPeak), scope (p.outputWave),
          synced (*p.settings.getRawParameterValue ("delaySync")), line (*p.settings.getRawParameterValue ("delayModel")), frozen (*p.settings.getRawParameterValue ("delayHold")), ladder (*p.settings.getRawParameterValue ("filter")), watching (*p.settings.getRawParameterValue ("compressorMode")), model (*p.settings.getRawParameterValue ("compressorModel")), pedal (*p.settings.getRawParameterValue ("overdriveMode")),
          drive (p.settings, "drive", "DRIVE", ink::text, 60),
          cutoff (p.settings, "cutoff", "CUTOFF", ink::amber, 90),
          resonance (p.settings, "resonance", "RESONANCE", ink::amber, 74),
          overload (p.settings, "overload", "OVERLOAD", ink::amber, 54),
          follow (p.settings, "follow", "FOLLOW", ink::amber, 54),
          hiss (p.settings, p.hissId, "HISS", ink::teal, 54),
          output (p.settings, "output", "OUTPUT", ink::text, 50),
          autoGain (p.settings, "autoGain", "AUTO GAIN", { "OFF", "ON" }, ink::text),
          limiter (p.settings, "limiter", "LIMITER", { "OFF", "LIMIT", "CLIP" }, ink::text),
          ceiling (p.settings, "ceiling", "CEILING", ink::text, 50),
          hpf (p.settings, "hpf", "HIGH-PASS", { "BASS +", "FLAT", "225 Hz", "720 Hz" }, ink::amber),
          chorus (p.settings, "chorus", "CHORUS", { "OFF", "I", "II", "I+II" }, ink::teal),
          filter (p.settings, "filter", "FILTER", { "OTA", "LADDER", "CURRENT", "2-POLE", "GATE", "GATE LP" }, ink::amber),
          channels (p.settings, "channels", "CHANNELS", { "MATCHED", "APART" }, ink::text),
          delay (p.settings, "delay", "DELAY", { "OFF", "ON" }, ink::violet),
          sync (p.settings, "delaySync", "SYNC", { "OFF", "ON" }, ink::violet),
          time (p.settings, "delayTime", "TIME", ink::violet, 50),
          note (p.settings, "delayNote", "TIME", ink::violet, 50),
          repeats (p.settings, "delayRepeats", "REPEATS", ink::violet, 50),
          level (p.settings, "delayLevel", "LEVEL", ink::violet, 50),
          chips (p.settings, "delayModel", "MODEL", { "BBD", "PCM" }, ink::violet),
          range (p.settings, "delayRange", "RANGE", { "50", "200", "800" }, ink::violet),
          turned (p.settings, "delayTurn", "TIME", ink::violet, 50),
          hold (p.settings, "delayHold", "HOLD", { "OFF", "ON" }, ink::violet),
          overdrive (p.settings, "overdrive", "OVERDRIVE", { "OFF", "ON" }, ink::rose),
          mode (p.settings, "overdriveMode", "MODE", { "SOFT", "HARD", "SAW" }, ink::rose),
          gain (p.settings, "overdriveGain", "GAIN", ink::rose, 50),
          tone (p.settings, "overdriveTone", "TONE", ink::rose, 50),
          volume (p.settings, "overdriveVolume", "VOLUME", ink::rose, 50),
          saturation (p.settings, "saturation", "SATURATION", { "OFF", "ON" }, ink::leaf),
          clip (p.settings, "saturationClip", "CLIP", { "OFF", "ON" }, ink::leaf),
          bands (p.settings, "saturationBands", "BANDS", { "1", "3" }, ink::leaf),
          into (p.settings, "saturationInput", "INPUT", ink::leaf, 50),
          amount (p.settings, "saturationAmount", "AMOUNT", ink::leaf, 50),
          bend (p.settings, "saturationCurve", "CURVE", ink::leaf, 50),
          outOf (p.settings, "saturationOutput", "OUTPUT", ink::leaf, 50),
          compressor (p.settings, "compressor", "COMPRESSOR", { "OFF", "ON" }, ink::sky),
          detector (p.settings, "compressorMode", "DETECT", { "PEAK", "RMS" }, ink::sky),
          knee (p.settings, "compressorKnee", "KNEE", { "HARD", "SOFT" }, ink::sky),
          threshold (p.settings, "compressorThreshold", "THRESH", ink::sky, 50),
          ratio (p.settings, "compressorRatio", "RATIO", ink::sky, 50),
          attack (p.settings, "compressorAttack", "ATTACK", ink::sky, 50),
          release (p.settings, "compressorRelease", "RELEASE", ink::sky, 50),
          pressed (p.settings, "compressorOutput", "OUTPUT", ink::sky, 50),
          cell (p.settings, "compressorModel", "MODEL", { "VCA", "FET" }, ink::sky),
          buttons (p.settings, "compressorButtons", "RATIO", { "4", "8", "12", "20", "ALL" }, ink::sky),
          pushed (p.settings, "compressorInput", "INPUT", ink::sky, 50),
          fetAttack (p.settings, "compressorFetAttack", "ATTACK", ink::sky, 50),
          fetRelease (p.settings, "compressorFetRelease", "RELEASE", ink::sky, 50),
          squeezed (p.settings, "compressorMix", "MIX", ink::sky, 50),
          driven (p.settings, "overdriveMix", "MIX", ink::rose, 50),
          pedalLow (p.settings, "overdriveLow", "LOW", ink::rose, 50),
          pedalHigh (p.settings, "overdriveHigh", "HIGH", ink::rose, 50),
          reverb (p.settings, "reverb", "REVERB", { "OFF", "ON" }, ink::straw),
          decay (p.settings, "reverbDecay", "DECAY", ink::straw, 50),
          low (p.settings, "reverbLow", "LOW", ink::straw, 50),
          high (p.settings, "reverbHigh", "HIGH", ink::straw, 50),
          balance (p.settings, "reverbMix", "MIX", ink::straw, 50),
          phaser (p.settings, "phaser", "PHASER", { "OFF", "ON" }, ink::clay),
          speed (p.settings, "phaserSpeed", "SPEED", ink::clay, 50),
          around (p.settings, "phaserFeedback", "FEEDBACK", ink::clay, 50),
          bandsOn (p.settings, "bands", "BANDS", { "OFF", "ON" }, ink::orchid),
          bandsTransfer (p.settings, "bandsTransfer", "TRANSFER", { "OFF", "1>2", "2>1", "ALL" }, ink::orchid),
          bandsDecay (p.settings, "bandsDecay", "DECAY", { "S", "M", "L" }, ink::orchid),
          bandsSplit (p.settings, "bandsSplit", "SPLIT", { "OFF", "BAND", "SWEEP" }, ink::orchid),
          bandsFrequency (p.settings, "bandsFrequency", "FREQ", ink::orchid, 44),
          bandsWidth (p.settings, "bandsWidth", "WIDTH", ink::orchid, 44),
          bandsSweep (p.settings, "bandsSweep", "SWEEP", ink::orchid, 44),
          bandsSpeed (p.settings, "bandsSpeed", "SPEED", ink::orchid, 44),
          bandsMix (p.settings, "bandsMix", "MIX", ink::orchid, 44)
    {
        setLookAndFeel (&look);
        turned.says = [&p]
        {
            auto at = [&p] (const char* id) { return p.settings.getRawParameterValue (id)->load(); };
            const double ms = Effects::digitalTime (juce::roundToInt (at ("delayRange")), at ("delayTurn"), at ("delayHold") > 0.5f, false, 120.0, 0).ms;
            return (ms < 99.5 ? juce::String (ms, 1) : juce::String (juce::roundToInt (ms))) + " ms";
        };
        bandsFrequency.says = [&p] { return Effects::hertzText (Effects::bandsHz (p.settings.getRawParameterValue ("bandsFrequency")->load(), p.settings.getRawParameterValue ("bandsWidth")->load())); };
        bandsWidth.slider.onValueChange = [this] { bandsWidth.repaint(); bandsFrequency.repaint(); };   // a wider window's middle is nearer that of all bands
        for (juce::Component* part : std::initializer_list<juce::Component*> { &response, &delays, &meter, &scope, &drive, &cutoff, &resonance, &overload, &follow, &hiss, &output, &autoGain, &limiter, &taken, &ceiling, &hpf, &chorus,
                                                                                 &filter, &channels, &echoes, &order, &delay, &sync, &time, &note, &chips, &range, &turned, &hold, &repeats,
                                                                                 &level, &shape, &overdrive, &mode, &gain, &tone, &volume,
                                                                                 &curves, &saturation, &clip, &bands, &into, &amount, &bend, &outOf,
                                                                                 &reduction, &compressor, &detector, &knee, &threshold, &ratio, &attack, &release, &pressed,
                                                                                 &cell, &buttons, &pushed, &fetAttack, &fetRelease, &squeezed, &driven, &pedalLow, &pedalHigh,
                                                                                 &tail, &reverb, &decay, &low, &high, &balance, &notches, &phaser, &speed, &around,
                                                                                 &levels, &bandsOn, &bandsTransfer, &bandsDecay, &bandsSplit, &bandsFrequency, &bandsWidth, &bandsSweep, &bandsSpeed, &bandsMix })
            addAndMakeVisible (part);
        setSize (1040, 900);   // no higher: a 14-inch laptop has about 910 points for it
        refresh();
    }

    ~Panel() override { setLookAndFeel (nullptr); }

    void refresh() override
    {
        response.refresh();
        delays.refresh();
        echoes.refresh();
        shape.refresh();
        curves.refresh();
        reduction.refresh();
        tail.refresh();
        notches.refresh();
        levels.refresh();
        const bool follows = bandsTransfer.parameter.getValue() > 0.0f, narrow = bandsWidth.parameter.getValue() < 1.0f;   // what has nothing to do at the moment
        bandsDecay.setAlpha (follows ? 1.0f : 0.3f);
        for (auto* part : { &bandsFrequency, &bandsSweep })
            part->setAlpha (narrow ? 1.0f : 0.3f);
        for (juce::Component* part : std::initializer_list<juce::Component*> { &bandsSpeed, bandsSplit.keys[2] })
            part->setAlpha (narrow && bandsSweep.parameter.getValue() > 0.0f ? 1.0f : 0.3f);
        const bool byKnobs = watching.load() < 0.5f;   // in RMS the detector keeps its own time, as in the unit
        for (auto* part : { &attack, &release })
        {
            part->setEnabled (byKnobs);
            part->setAlpha (byKnobs ? 1.0f : 0.3f);
        }
        const bool fet = model.load() > 0.5f;   // one row for two compressors: each shows what it has
        for (juce::Component* part : std::initializer_list<juce::Component*> { &detector, &knee, &threshold, &ratio, &attack, &release })
            part->setVisible (! fet);
        for (juce::Component* part : std::initializer_list<juce::Component*> { &buttons, &pushed, &fetAttack, &fetRelease })
            part->setVisible (fet);
        const bool saw = pedal.load() > 1.5f;   // and one for two pedals
        tone.setVisible (! saw);
        pedalLow.setVisible (saw);
        pedalHigh.setVisible (saw);
        order.refresh();
        const bool byNote = synced.load() > 0.5f;   // one knob's place for two: milliseconds, or a note at the host's tempo
        const bool pcm = line.load() > 0.5f;
        if (pcm == spread)
            resized();
        const bool held = frozen.load() > 0.5f;   // and one row for two delays
        time.setVisible (! byNote && ! pcm);
        turned.setVisible (! byNote && pcm);
        note.setVisible (byNote);
        range.setVisible (pcm);
        hold.setVisible (pcm);
        range.setEnabled (! byNote && ! held);   // a note finds its own; held, it is the longest
        range.setAlpha (range.isEnabled() ? 1.0f : 0.3f);
        repeats.setEnabled (! pcm || ! held);
        repeats.setAlpha (repeats.isEnabled() ? 1.0f : 0.3f);
        turned.repaint();   // what it says hangs on the switches beside it
        const bool wired = juce::roundToInt (ladder.load()) == 1;   // the other filters' instruments have no input to patch back into
        overload.setEnabled (wired);
        overload.setAlpha (wired ? 1.0f : 0.3f);
        const bool lamp = ladder.load() > 3.5f;   // the gate has no resonance but a light that fades, and something to light it
        overload.setVisible (! lamp);
        follow.setVisible (lamp);
        if (const juce::String name (lamp ? "FALL" : "RESONANCE"); name != resonance.name)
        {
            resonance.name = name;
            resonance.repaint();
        }
        taken.refresh();
        meter.refresh();
        scope.refresh();
    }

    void paint (Graphics& g) override
    {
        const auto all = getLocalBounds().toFloat();
        g.setGradientFill (juce::ColourGradient (Colour (0xff191c22), 0.0f, 0.0f, ink::back, 0.0f, all.getBottom(), false));
        g.fillAll();

        auto header = all.reduced (22.0f, 0.0f).withHeight (52.0f);
        write (g, title, header, ink::text, type (21.0f, "Demi Bold").withExtraKerningFactor (0.26f), juce::Justification::centredLeft);
        write (g, JucePlugin_VersionString, header.translated (0.0f, 2.0f), ink::dim, type (12.5f), juce::Justification::centredRight);
        write (g, "ORDER", order.getBounds().toFloat().translated (-64.0f, 1.0f).withWidth (56.0f), ink::dim, caps(), juce::Justification::centredRight);

        drawCard (g, controls.toFloat());
        drawCard (g, delayControls.toFloat());
        drawCard (g, overdriveControls.toFloat());
        drawCard (g, saturationControls.toFloat());
        drawCard (g, compressorControls.toFloat());
        drawCard (g, reverbControls.toFloat());
        drawCard (g, phaserControls.toFloat());
        drawCard (g, bandsControls.toFloat());
        drawCard (g, outputControls.toFloat());
        g.setColour (ink::edge);
        for (int x : dividers)
            g.drawVerticalLine (x, (float) controls.getY() + 16.0f, (float) controls.getBottom() - 16.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (20, 0).withTrimmedTop (50).withTrimmedBottom (8);
        const int gap = 5, height = 80, edge = 1;
        auto outputRow = area.removeFromBottom (height);
        area.removeFromBottom (gap);
        outputControls = outputRow.removeFromLeft (472);
        scope.setBounds (outputRow.withTrimmedLeft (12));
        auto fifth = outputControls.reduced (0, edge);
        output.setBounds (fifth.removeFromLeft (96));
        autoGain.setBounds (fifth.removeFromLeft (92));
        limiter.setBounds (fifth.removeFromLeft (132));
        taken.setBounds (limiter.getBounds().removeFromBottom (20));
        ceiling.setBounds (fifth.removeFromLeft (90));
        meter.setBounds (fifth.withTrimmedRight (6));
        order.setBounds (getWidth() - 72 - 738, 11, 738, 28);
        auto bandsRow = area.removeFromBottom (height + 8);   // a little higher, for the hand that draws in it
        area.removeFromBottom (gap);
        levels.setBounds (bandsRow.removeFromRight (318));
        bandsControls = bandsRow.withTrimmedRight (12);
        auto ninth = bandsControls.reduced (4, edge + 4);
        bandsOn.setBounds (ninth.removeFromLeft (72));
        bandsTransfer.setBounds (ninth.removeFromLeft (142));
        bandsDecay.setBounds (ninth.removeFromLeft (88));
        bandsSplit.setBounds (ninth.removeFromLeft (132));
        for (juce::Component* part : std::initializer_list<juce::Component*> { &bandsFrequency, &bandsWidth, &bandsSweep, &bandsSpeed, &bandsMix })
            part->setBounds (ninth.removeFromLeft (45));
        auto reverbRow = area.removeFromBottom (height);
        area.removeFromBottom (gap);
        phaserControls = reverbRow.removeFromLeft (226);   // two short blocks in one row
        notches.setBounds (reverbRow.removeFromLeft (212).withTrimmedLeft (12));
        reverbRow.removeFromLeft (12);
        auto eighth = phaserControls.reduced (4, edge);
        phaser.setBounds (eighth.removeFromLeft (77));
        speed.setBounds (eighth.removeFromLeft (68));
        around.setBounds (eighth);
        tail.setBounds (reverbRow.removeFromRight (222));
        reverbControls = reverbRow.withTrimmedRight (12);
        auto seventh = reverbControls.reduced (4, edge);
        reverb.setBounds (seventh.removeFromLeft (77));
        for (juce::Component* part : std::initializer_list<juce::Component*> { &decay, &low, &high, &balance })
            part->setBounds (seventh.removeFromLeft (57));
        auto compressorRow = area.removeFromBottom (height);
        area.removeFromBottom (gap);
        reduction.setBounds (compressorRow.removeFromRight (360));   // narrower than the others: six knobs
        compressorControls = compressorRow.withTrimmedRight (12);
        auto sixth = compressorControls.reduced (4, edge);
        for (juce::Component* part : std::initializer_list<juce::Component*> { &compressor, &cell, &detector, &knee })
            part->setBounds (sixth.removeFromLeft (77));
        buttons.setBounds (detector.getBounds().getUnion (knee.getBounds()));
        auto fetKnobs = sixth;
        for (juce::Component* part : std::initializer_list<juce::Component*> { &threshold, &ratio, &attack, &release, &pressed, &squeezed })
            part->setBounds (sixth.removeFromLeft (52));
        fetKnobs.setRight (pressed.getX());
        for (juce::Component* part : std::initializer_list<juce::Component*> { &pushed, &fetAttack, &fetRelease })
            part->setBounds (fetKnobs.removeFromLeft (69));
        auto saturationRow = area.removeFromBottom (height);
        area.removeFromBottom (gap);
        curves.setBounds (saturationRow.removeFromRight (400));
        saturationControls = saturationRow.withTrimmedRight (12);
        auto fourth = saturationControls.reduced (4, edge);
        for (juce::Component* part : std::initializer_list<juce::Component*> { &saturation, &clip, &bands })
            part->setBounds (fourth.removeFromLeft (84));
        for (juce::Component* part : std::initializer_list<juce::Component*> { &into, &amount, &bend, &outOf })
            part->setBounds (fourth.removeFromLeft (82));
        auto overdriveRow = area.removeFromBottom (height);
        area.removeFromBottom (gap);
        shape.setBounds (overdriveRow.removeFromRight (400));
        overdriveControls = overdriveRow.withTrimmedRight (12);
        auto third = overdriveControls.reduced (0, edge);
        overdrive.setBounds (third.removeFromLeft (108));
        mode.setBounds (third.removeFromLeft (132));
        for (juce::Component* part : std::initializer_list<juce::Component*> { &gain, &pedalLow, &pedalHigh, &volume, &driven })
            part->setBounds (third.removeFromLeft (69));
        tone.setBounds (pedalLow.getBounds().getUnion (pedalHigh.getBounds()));
        auto delayRow = area.removeFromBottom (height);
        area.removeFromBottom (gap);
        echoes.setBounds (delayRow.removeFromRight (400));
        delayControls = delayRow.withTrimmedRight (12);
        auto second = delayControls.reduced (0, edge);
        second.reduce (4, 0);
        for (juce::Component* part : std::initializer_list<juce::Component*> { &delay, &chips, &sync })
            part->setBounds (second.removeFromLeft (77));
        spread = line.load() < 0.5f;
        if (! spread)   // the second model has two switches more
        {
            range.setBounds (second.removeFromLeft (112));
            hold.setBounds (second.removeFromLeft (70));
        }
        for (juce::Component* part : std::initializer_list<juce::Component*> { &turned, &repeats, &level })
            part->setBounds (second.removeFromLeft (spread ? 114 : 56));
        time.setBounds (turned.getBounds());
        note.setBounds (turned.getBounds());
        auto displays = area.removeFromTop (area.getHeight() - gap - 127);
        delays.setBounds (displays.removeFromRight (256));
        response.setBounds (displays.withTrimmedRight (12));
        controls = area.withTrimmedTop (gap);

        auto row = controls.withTrimmedTop (2).withTrimmedBottom (5);
        const auto take = [&] (juce::Component& part, int width, bool dividerAfter)
        {
            part.setBounds (row.removeFromLeft (width));
            if (dividerAfter)
                dividers.add (row.getX());
        };
        const auto stack = [&] (juce::Component& upper, juce::Component& lower, int width, bool dividerAfter)
        {
            auto column = row.removeFromLeft (width);
            upper.setBounds (column.removeFromTop (column.getHeight() / 2));
            lower.setBounds (column);
            if (dividerAfter)
                dividers.add (row.getX());
        };
        dividers.clear();
        take (drive, 88, true);
        take (cutoff, 122, false);
        take (resonance, 100, false);
        take (overload, 86, true);
        follow.setBounds (overload.getBounds());
        stack (filter, hpf, 356, true);
        stack (chorus, channels, 168, false);
        take (hiss, 80, false);
    }

    juce::String title;
    Look look;   // first, so that it outlives everything drawn with it
    ResponseView response;
    ChorusView delays;
    EchoView echoes;
    ShapeView shape;
    CurveView curves;
    ReductionView reduction;
    TailView tail;
    NotchView notches;
    BandsView levels;
    OrderStrip order;
    TakenView taken;
    Meter meter;
    ScopeView scope;
    std::atomic<float>& synced;
    std::atomic<float>& line;
    std::atomic<float>& frozen;
    std::atomic<float>& ladder;
    std::atomic<float>& watching;
    std::atomic<float>& model;
    std::atomic<float>& pedal;
    Knob drive, cutoff, resonance, overload, follow, hiss, output;
    Selector autoGain, limiter;
    Knob ceiling;
    Selector hpf, chorus, filter, channels, delay, sync;
    Knob time, note, repeats, level;
    Selector chips, range;
    Knob turned;
    Selector hold;
    Selector overdrive, mode;
    Knob gain, tone, volume;
    Selector saturation, clip, bands;
    Knob into, amount, bend, outOf;
    Selector compressor, detector, knee;
    Knob threshold, ratio, attack, release, pressed;
    Selector cell, buttons;
    Knob pushed, fetAttack, fetRelease, squeezed, driven, pedalLow, pedalHigh;
    Selector reverb;
    Knob decay, low, high, balance;
    Selector phaser;
    Knob speed, around;
    Selector bandsOn, bandsTransfer, bandsDecay, bandsSplit;
    Knob bandsFrequency, bandsWidth, bandsSweep, bandsSpeed, bandsMix;
    Rectangle<int> controls, delayControls, overdriveControls, saturationControls, compressorControls, reverbControls, phaserControls, bandsControls, outputControls;
    juce::Array<int> dividers;
    bool spread = true;   // the delay's three knobs have the row to themselves
};
}

std::unique_ptr<EffectsPanel> makeEffectsPanel (Effects& effects, const juce::String& title)
{
    return std::make_unique<Panel> (effects, title);
}
