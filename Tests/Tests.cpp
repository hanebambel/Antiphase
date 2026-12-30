// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel

// Self-check: each circuit block against its reference figures, then the real processor rendered offline.
// Run with: cmake --build build --target Tests && ./build/Tests
#include "../Source/PluginProcessor.h"
#include "../Source/Hpf.h"
#include "../Source/Filter.h"
#include "../Source/Ladder.h"
#include "../Source/TwoPole.h"
#include "../Source/Chorus.h"
#include "../Source/Delay.h"
#include "../Source/Overdrive.h"
#include "../Source/Saturation.h"
#include "../Source/Compressor.h"
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>

using namespace antiphase;

static int failures = 0;
#define CHECK(cond) \
    do { if (! (cond)) { ++failures; std::cout << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (false)

static constexpr double pi = 3.14159265358979323846;
static constexpr double internalRate = 384000.0;   // what the plugin runs the circuit at for a 48 kHz host

static double dB (double x) { return 20.0 * std::log10 (std::max (std::abs (x), 1.0e-300)); }
static double degrees (std::complex<double> h) { return std::arg (h) * 180.0 / pi; }

// An ngspice "wrdata" table from spice/ref: one header line, then rows of numbers.
static std::vector<std::vector<double>> loadTable (const std::string& name)
{
    std::ifstream file (std::string (ANTIPHASE_SPICE_REF) + "/" + name);
    std::vector<std::vector<double>> rows;
    std::string line;
    std::getline (file, line);
    while (std::getline (file, line))
    {
        std::istringstream in (line);
        std::vector<double> row;
        for (double v; in >> v;)
            row.push_back (v);
        if (! row.empty())
            rows.push_back (row);
    }
    return rows;
}

// Steady-state gain and phase of a per-sample processor at one frequency: lets it settle, then correlates
// against the input over a whole number of cycles.
template <typename Process>
static std::complex<double> measure (Process&& process, double hz, double rate, double amp, double settleSeconds, double seconds)
{
    const auto settle = (long) (settleSeconds * rate);
    const auto cycles = std::max (1.0, std::round (seconds * hz));
    const auto count = (long) std::round (cycles * rate / hz);
    std::complex<double> sum = 0.0;
    for (long i = 0; i < settle + count; ++i)
    {
        const double phase = 2.0 * pi * hz * (double) i / rate;
        const double y = process (amp * std::sin (phase));
        if (i >= settle)
            sum += y * std::complex<double> (std::sin (phase), std::cos (phase));
    }
    return 2.0 * sum / ((double) count * amp);
}

struct Rendered { std::vector<float> left, right; };

// Renders a mono signal, fed to every input channel, through the real processor. `blocks` cycles through
// block sizes; empty means the prepared size throughout. `right` is the last output channel.
// Every call prepares the plugin, which starts it from rest, unless `fresh` is false: then it plays on.
static Rendered render (AntiphaseProcessor& p, const std::vector<float>& in, double rate, int prepared, const std::vector<int>& blocks = {},
                        bool fresh = true)
{
    if (fresh)
    {
        p.setRateAndBufferSizeDetails (rate, prepared);
        p.prepareToPlay (rate, prepared);
    }
    const int ins = p.getTotalNumInputChannels(), channels = std::max (ins, p.getTotalNumOutputChannels());
    Rendered out;
    juce::MidiBuffer midi;
    for (size_t pos = 0, turn = 0; pos < in.size(); ++turn)
    {
        const int n = (int) std::min ((size_t) (blocks.empty() ? prepared : blocks[turn % blocks.size()]), in.size() - pos);
        juce::AudioBuffer<float> buf (channels, n);
        buf.clear();
        for (int ch = 0; ch < ins; ++ch)
            buf.copyFrom (ch, 0, in.data() + pos, n);
        p.processBlock (buf, midi);
        out.left.insert (out.left.end(), buf.getReadPointer (0), buf.getReadPointer (0) + n);
        out.right.insert (out.right.end(), buf.getReadPointer (channels - 1), buf.getReadPointer (channels - 1) + n);
        pos += (size_t) n;
    }
    return out;
}

static void set (AntiphaseProcessor& p, const char* id, double value)
{
    auto* parameter = p.apvts.getParameter (id);
    CHECK (parameter != nullptr);
    if (parameter != nullptr)
        parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) value));
}

// Level in dB of the component at `hz` over the last `seconds` of a rendering, against a sine of amplitude `amp`.
static double toneDb (const std::vector<float>& y, double hz, double rate, double amp, double seconds)
{
    const auto count = (size_t) std::round (std::round (seconds * hz) * rate / hz);
    if (y.size() < count)
        return -300.0;
    std::complex<double> sum = 0.0;
    for (size_t i = y.size() - count; i < y.size(); ++i)
        sum += (double) y[i] * std::polar (1.0, -2.0 * pi * hz * (double) i / rate);
    return dB (2.0 * std::abs (sum) / ((double) count * amp));
}

static bool allFinite (const Rendered& r)
{
    return std::all_of (r.left.begin(), r.left.end(), [] (float v) { return std::isfinite (v); })
        && std::all_of (r.right.begin(), r.right.end(), [] (float v) { return std::isfinite (v); });
}

static double rms (const std::vector<float>& y, size_t from)
{
    double sum = 0.0;
    for (size_t i = from; i < y.size(); ++i)
        sum += (double) y[i] * y[i];
    return std::sqrt (sum / (double) std::max<size_t> (1, y.size() - from));
}

// Pitch of a steady tone from its rising zero crossings, from sample `from` on.
static double pitchHz (const std::vector<float>& y, size_t from, double rate)
{
    double first = -1.0, last = -1.0;
    int crossings = 0;
    for (size_t i = from + 1; i < y.size(); ++i)
        if (y[i - 1] < 0.0f && y[i] >= 0.0f)
        {
            last = (double) (i - 1) + y[i - 1] / (y[i - 1] - y[i]);
            first = crossings++ == 0 ? last : first;
        }
    return crossings < 2 ? 0.0 : (crossings - 1) * rate / (last - first);
}

static std::vector<float> sine (double hz, double rate, double seconds, double amp)
{
    std::vector<float> x ((size_t) (rate * seconds));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = (float) (amp * std::sin (2.0 * pi * hz * (double) i / rate));
    return x;
}

static void testHpfCorners()
{
    // 1 / (2 pi (47 k + 125) C): 15 nF and 4.7 nF. The 1 M resistors move them by a hair.
    CHECK (std::abs (dB (std::abs (Hpf::response (2, 225.2))) + 3.01) < 0.05);
    CHECK (std::abs (dB (std::abs (Hpf::response (3, 718.7))) + 3.01) < 0.05);
    CHECK (std::abs (dB (std::abs (Hpf::response (1, 1000.0))) + 0.023) < 0.005);   // flat: 47 k / (47 k + 125)
}

static void testHpfBoost()
{
    // Summing gain 1 + (47/220) * 11 at DC; the input coupling takes it away again below a few hertz.
    CHECK (std::abs (dB (std::abs (Hpf::response (0, 30.0))) - 9.6) < 0.3);
    CHECK (std::abs (dB (std::abs (Hpf::response (0, 100.0))) - 5.6) < 0.4);
    CHECK (std::abs (dB (std::abs (Hpf::response (0, 20000.0))) - 1.31) < 0.05);
}

static void testHpfMatchesSpice()
{
    const auto rows = loadTable ("hpf.txt");
    CHECK (rows.size() > 60);
    double worstDb = 0.0, worstDeg = 0.0;
    for (const auto& row : rows)
        for (int pos = 0; pos < 4; ++pos)
        {
            const auto h = Hpf::response (pos, row[0]);
            worstDb = std::max (worstDb, std::abs (dB (std::abs (h)) - row[(size_t) (1 + 2 * pos)]));
            worstDeg = std::max (worstDeg, std::abs (degrees (h) - row[(size_t) (2 + 2 * pos)]));
        }
    std::cout << "hpf vs ngspice: worst " << worstDb << " dB, " << worstDeg << " deg\n";
    CHECK (worstDb < 0.1);
    CHECK (worstDeg < 1.0);
}

static void testHpfDiscrete()
{
    double worst = 0.0;
    for (int pos = 0; pos < 4; ++pos)
        for (double hz : { 50.0, 226.0, 720.0, 5000.0, 20000.0 })
        {
            Hpf hpf;
            hpf.prepare (internalRate);
            hpf.setPosition (pos);
            const auto h = measure ([&] (double v) { return hpf.process (v); }, hz, internalRate, 1.0, 3.0, 0.2);
            worst = std::max (worst, std::abs (dB (std::abs (h)) - dB (std::abs (Hpf::response (pos, hz)))));
        }
    std::cout << "hpf discrete vs analytic: worst " << worst << " dB\n";
    CHECK (worst < 0.05);
}

// The filter's small-signal response worked out again from the component values, independently of Filter.h:
// input coupling, stage 1 (gain 68 k / 10 k, its pole lowered by the 10 k loading its pin), three more stages.
static double lowPassSmallSignal (double hz, double cutoffHz)
{
    using namespace circuit;
    const double rp1 = 1.0 / (1.0 / vcfRin + 1.0 / vcfRf + 1.0 / vcfRs), rp = 1.0 / (2.0 / vcfRf + 1.0 / vcfRs);
    const double load = 1.0 / (1.0 / (vcfRin + rp1) + 1.0 / (vcfRdivTop + vcfRdivBottom));
    const std::complex<double> s (0.0, hz), coupling = s / (s + 1.0 / (2.0 * pi * vcfCin * load));
    const auto stage1 = (vcfRf / vcfRin) / (1.0 + s / (cutoffHz * rp1 / rp)), stage = 1.0 / (1.0 + s / cutoffHz);
    return std::abs (coupling * stage1 * stage * stage * stage);
}

static void testLowPassSmallSignal()
{
    CHECK (std::abs (lowPassSmallSignal (100.0, 20000.0) - 6.8) < 0.01);   // passband gain 68 k / 10 k
    // Up to 10 kHz the model follows the component values to a few hundredths of a dB. Beyond that the
    // trapezoidal rule's frequency warping shows: 0.44 dB at 24 kHz, where the response is already 72 dB down.
    double worst = 0.0, worstAbove = 0.0;
    for (double cutoff : { 250.0, 3000.0 })
        for (double ratio : { 0.2, 1.0, 2.0, 4.0, 8.0 })
        {
            LowPass lp;
            lp.prepare (internalRate);
            lp.setCutoffHz (cutoff);
            lp.setResonance (0.0);
            lp.reset();
            const double hz = cutoff * ratio;
            const auto h = measure ([&] (double v) { return lp.process (v); }, hz, internalRate, 0.02, 0.5, 0.2);
            const double error = std::abs (dB (std::abs (h)) - dB (lowPassSmallSignal (hz, cutoff)));
            (hz <= 10000.0 ? worst : worstAbove) = std::max (hz <= 10000.0 ? worst : worstAbove, error);
        }
    std::cout << "low-pass small signal vs component values: worst " << worst << " dB to 10 kHz, " << worstAbove << " dB above\n";
    CHECK (worst < 0.05);
    CHECK (worstAbove < 0.5);
    // -12.25 dB at the nominal cutoff (three stages at -3.01 and the first, 4.5 % lower, at -3.22), 24 dB/octave above.
    CHECK (std::abs (dB (lowPassSmallSignal (250.0, 250.0) / 6.8) + 12.25) < 0.02);
    CHECK (std::abs (dB (lowPassSmallSignal (8000.0, 250.0) / lowPassSmallSignal (4000.0, 250.0)) + 24.0) < 0.3);
}

static void testLowPassResponse()
{
    // The curve the panel draws is the circuit's small-signal response in closed form, resonance included.
    // The running filter, fed a sine small enough to stay on the straight part of every curve, has to trace it.
    double worst = 0.0;
    for (double resonance : { 0.0, 0.4, 0.8 })
        for (double ratio : { 0.1, 0.5, 0.9, 1.0, 1.2, 2.0, 4.0 })
        {
            LowPass lp;
            lp.prepare (internalRate);
            lp.setCutoffHz (1000.0);
            lp.setResonance (resonance);
            lp.reset();
            const double hz = 1000.0 * ratio;
            const auto h = measure ([&] (double v) { return lp.process (v); }, hz, internalRate, 0.002, 0.5, 0.2);
            worst = std::max (worst, std::abs (dB (std::abs (h)) - dB (std::abs (LowPass::response (hz, 1000.0, resonance)))));
        }
    // Where that linear circuit turns unstable is where the model starts to sing by itself.
    const double edge = LowPass::singsFrom();
    std::cout << "low-pass response formula vs the running filter: worst " << worst << " dB; sings from resonance " << edge << "\n";
    CHECK (worst < 0.1);
    CHECK (edge > 0.8 && edge < 0.95);
    for (double offset : { -0.03, 0.03 })
    {
        LowPass lp;
        lp.prepare (internalRate);
        lp.setCutoffHz (1000.0);
        lp.setResonance (edge + offset);
        lp.reset();
        double peak = 0.0;
        for (long i = 0; i < (long) internalRate; ++i)
        {
            const double y = lp.process (0.0);
            peak = i > (long) (0.8 * internalRate) ? std::max (peak, std::abs (y)) : peak;
        }
        CHECK ((peak > 0.1) == (offset > 0.0));
    }
}

struct Oscillation { double peakToPeak, hz, thirdDb; };

// Lets the filter run with no input and measures what it settles to over the last quarter second.
template <typename Filter>
static Oscillation selfOscillation (Filter& lp, double seconds)
{
    const auto total = (long) (seconds * internalRate), from = total - (long) (0.25 * internalRate);
    std::vector<double> y;
    for (long i = 0; i < total; ++i)
    {
        const double v = lp.process (0.0);
        if (i >= from)
            y.push_back (v);
    }
    double lo = 0.0, hi = 0.0, first = -1.0, last = -1.0;
    int crossings = 0;
    for (size_t i = 1; i < y.size(); ++i)
    {
        lo = std::min (lo, y[i]);
        hi = std::max (hi, y[i]);
        if (y[i - 1] < 0.0 && y[i] >= 0.0)
        {
            last = (double) (i - 1) + y[i - 1] / (y[i - 1] - y[i]);
            if (first < 0.0)
                first = last;
            ++crossings;
        }
    }
    if (crossings < 3)
        return { hi - lo, 0.0, 0.0 };
    const double hz = (crossings - 1) * internalRate / (last - first);
    std::complex<double> a1 = 0.0, a3 = 0.0;
    for (auto i = (size_t) std::ceil (first); (double) i < last; ++i)
    {
        const double phase = 2.0 * pi * hz * ((double) i - first) / internalRate;
        a1 += y[i] * std::polar (1.0, -phase);
        a3 += y[i] * std::polar (1.0, -3.0 * phase);
    }
    return { hi - lo, hz, dB (std::abs (a3) / std::abs (a1)) };
}

static void testLowPassMatchesSpice()
{
    // Driven hard with two tones (spice/vcf_driven.cir): the same samples, one by one.
    const auto rows = loadTable ("vcf_driven.txt");
    CHECK (rows.size() > 7000);
    LowPass lp;
    lp.prepare (internalRate);
    lp.setCutoffHz (1000.0);
    lp.setResonanceAmps (150.0e-6);
    lp.reset();
    double worst = 0.0, peak = 0.0;
    int iterations = 0;
    for (size_t n = 0; n < rows.size(); ++n)
    {
        const double t = (double) n / internalRate;
        const double y = lp.process (0.5 * std::sin (2.0 * pi * 220.0 * t) + 0.7 * std::sin (2.0 * pi * 3100.0 * t));
        iterations = std::max (iterations, lp.lastIterations());
        worst = std::max (worst, std::abs (y - rows[n][1]));
        peak = std::max (peak, std::abs (rows[n][1]));
    }
    std::cout << "low-pass vs ngspice, driven: worst error " << 100.0 * worst / peak << " % of a " << peak
              << " V peak, at most " << iterations << " Newton iterations\n";
    CHECK (worst < 0.01 * peak);

    // Self-oscillating at a fixed resonance current (spice/vcf_selfosc.cir): amplitude and pitch.
    const auto ref = loadTable ("vcf_selfosc.txt");
    CHECK (ref.size() == 1);
    LowPass osc;
    osc.prepare (internalRate);
    osc.setCutoffHz (248.0);
    osc.setResonanceAmps (240.0e-6);
    osc.reset();
    const auto o = selfOscillation (osc, 2.0);
    std::cout << "low-pass vs ngspice, self-oscillating at 240 uA: " << o.peakToPeak << " V p-p at " << o.hz
              << " Hz (ngspice " << ref[0][0] << " V at " << ref[0][1] << " Hz)\n";
    CHECK (std::abs (o.peakToPeak / ref[0][0] - 1.0) < 0.01);
    CHECK (std::abs (o.hz / ref[0][1] - 1.0) < 0.002);
}

static void testLowPassSelfOscillation()
{
    // The factory trim: resonance at maximum reads 4.8 V peak-to-peak at the filter output with C4 held (248 Hz).
    LowPass lp;
    lp.prepare (internalRate);
    lp.setCutoffHz (248.0);
    lp.setResonance (1.0);
    lp.reset();
    const auto o = selfOscillation (lp, 2.0);
    std::cout << "self-oscillation at the trim point: " << o.peakToPeak << " V p-p, " << o.hz << " Hz for a 248 Hz stage cutoff, third harmonic "
              << o.thirdDb << " dB\n";
    CHECK (std::abs (o.peakToPeak - 4.8) < 0.05);
    // The factory's other trim: the oscillation is tuned to 248 Hz. The model's stage corner has to sit this much higher.
    CHECK (std::abs (o.hz * circuit::vcfFrequencyTrim / 248.0 - 1.0) < 0.002);

    for (double cutoff : { 112.0, 1000.0, 5000.0, 14000.0 })
    {
        LowPass wide;
        wide.prepare (internalRate);
        wide.setCutoffHz (cutoff);
        wide.setResonance (1.0);
        wide.reset();
        const auto w = selfOscillation (wide, 3.0);
        std::cout << "  cutoff " << cutoff << " Hz: " << w.peakToPeak << " V p-p (" << dB (w.peakToPeak / o.peakToPeak) << " dB re trim point), "
                  << w.hz << " Hz, third harmonic " << w.thirdDb << " dB\n";
        CHECK (std::abs (dB (w.peakToPeak / o.peakToPeak)) < 0.02);   // the same level wherever the filter is tuned
    }
}

// ---- The second filter: a transistor ladder, against a transistor-level ngspice run of its whole board ----

// The third low-pass. ngspice has it with every printed part in absolute volts, bias resistors and all; the running filter only
// has what is left of that once the resting point is taken away. So this checks that reduction as well as the solver.
static void testCurrentMatchesSpice()
{
    double worst = 0.0;
    for (const auto& [name, gm] : { std::pair<const char*, double> { "current_ac_0.txt", 0.0 }, { "current_ac_300.txt", 300.0e-6 } })
    {
        const auto rows = loadTable (name);
        CHECK (rows.size() > 20);
        for (const auto& row : rows)
        {
            const std::complex<double> spice (row[1], row[2]), formula = Current::response (row[0], 1000.0, gm);
            worst = std::max (worst, std::abs (spice - formula) / std::abs (spice));
        }
    }
    std::cout << "current filter, formula vs ngspice: worst " << 100.0 * worst << " %\n";
    CHECK (worst < 0.002);

    struct Case { const char* name; double corner, gm, low, high, hz; };
    for (const auto& c : { Case { "current_driven.txt", 1000.0, 350.0e-6, 20.0e-6, 15.0e-6, 220.0 }, Case { "current_over.txt", 4000.0, 350.0e-6, 90.0e-6, 30.0e-6, 110.0 } })
    {
        const auto rows = loadTable (c.name);
        CHECK (rows.size() > 7000);
        Current f;
        f.swing = f.rail = 100.0;   // the netlist has no such limits
        f.prepare (internalRate);
        f.setCutoffHz (c.corner);
        f.setResonanceSiemens (c.gm);
        f.reset();
        double off = 0.0, peak = 0.0;
        int iterations = 0;
        for (size_t n = 0; n < rows.size(); ++n)
        {
            const double t = (double) n / internalRate;
            const double y = f.process (c.low * std::sin (2.0 * pi * c.hz * t) + c.high * std::sin (2.0 * pi * 3100.0 * t));
            iterations = std::max (iterations, f.lastIterations());
            off = std::max (off, std::abs (y - rows[n][1]));
            peak = std::max (peak, std::abs (rows[n][1]));
        }
        std::cout << "current filter vs ngspice, " << c.name << ": worst error " << 100.0 * off / peak << " % of a " << peak << " V peak, at most " << iterations << " iterations\n";
        CHECK (off < 0.01 * peak);
        CHECK (iterations <= 12);
    }
}

// What the factory's test page prints about it: it starts to sing with the knob between 7 and 9.5, and it is a sine through
// the whole range of the cutoff.
static void testCurrentSings()
{
    const double from = 10.0 * Current::singsFrom();
    std::cout << "current filter sings from " << from << " on the knob";
    CHECK (from > 7.0 && from < 9.5);
    for (double by : { -0.4, 0.4 })
    {
        Current f;
        f.prepare (internalRate);
        f.setCutoffHz (440.0);
        f.setResonance (0.1 * (from + by));
        f.reset();
        for (int i = 0; i < 200; ++i)
            f.process (1.0e-5);
        const double swing = selfOscillation (f, 1.5).peakToPeak;
        CHECK (by < 0.0 ? swing < 0.01 : swing > 0.5);
    }
    const auto ref = loadTable ("current_selfosc.txt");
    CHECK (ref.size() == 2);
    double cents = 0.0, third = -200.0, least = 100.0, most = 0.0;
    for (double hz : { 16.0, 65.0, 440.0, 1760.0, 8400.0 })
    {
        Current f;
        f.prepare (internalRate);
        f.setCutoffHz (hz);
        f.setResonance (1.0);
        f.reset();
        const auto o = selfOscillation (f, hz < 100.0 ? 12.0 : 2.0);
        if (hz > 100.0)
            cents = std::max (cents, std::abs (1200.0 * std::log2 (std::max (o.hz, 1.0) / hz)));
        third = std::max (third, o.thirdDb);
        if (hz > 400.0)
            least = std::min (least, o.peakToPeak), most = std::max (most, o.peakToPeak);
        if (ref.size() == 2 && (hz < 17.0 || std::abs (hz - 440.0) < 1.0))
        {
            const auto& row = ref[hz < 17.0 ? 1 : 0];
            CHECK (std::abs (o.peakToPeak / row[0] - 1.0) < 0.01);
            CHECK (std::abs (1200.0 * std::log2 (std::max (o.hz, 1.0) / row[1])) < (hz < 17.0 ? 10.0 : 1.0));   // four periods to go by, down there
        }
    }
    std::cout << "; at 10 " << least << " to " << most << " V p-p, third harmonic " << third << " dB, " << cents << " cents off\n";
    CHECK (least > 2.6 && most < 3.6);   // the manual's photograph: 3.1 divisions, taken as volts
    CHECK (third < -40.0);
    CHECK (cents < 8.0);

    // Nothing makes it blow up or stop: a source far beyond any the instrument has, the corner thrown about at every sample.
    Current f;
    f.prepare (internalRate);
    f.setResonance (1.0);
    WhiteNoise dice;
    double peak = 0.0;
    int iterations = 0;
    for (int i = 0; i < 400000; ++i)
    {
        f.moveCutoffHz (1000.0 * std::exp2 (4.0 * dice()));
        peak = std::max (peak, std::abs (f.process (1.0e-3 * dice())));
        iterations = std::max (iterations, f.lastIterations());
        if (! std::isfinite (peak))
            break;
    }
    std::cout << "thrown about: peak " << peak << " V, at most " << iterations << " iterations\n";
    CHECK (std::isfinite (peak) && peak <= 13.5 && iterations < 50);
}

// The two-pole filter, low-pass and high-pass. ngspice has its board with every printed part, its followers as transistors and
// its diodes as diodes; the running filter has two states, an amplifier with a limiter and followers that let go at once.
static void testTwoPoleMatchesSpice()
{
    for (bool high : { false, true })
    {
        const juce::String kind = high ? "high" : "low";
        double worst = 0.0;
        for (const auto& [name, knob] : { std::pair<const char*, double> { "_0.txt", 0.0 }, { "_5.txt", 0.5 } })
        {
            const auto rows = loadTable (("twopole_ac_" + kind + name).toStdString());
            CHECK (rows.size() > 20);
            for (const auto& row : rows)
            {
                const std::complex<double> spice (row[1], row[2]), formula = TwoPole::response (high, row[0], 1000.0, knob);
                worst = std::max (worst, std::abs (spice - formula) / std::abs (spice));
            }
        }
        std::cout << "two-pole " << kind << "-pass, formula vs ngspice: worst " << 100.0 * worst << " %\n";
        CHECK (worst < 0.035);   // right at the peak; a hundredth elsewhere. Each follower is one transistor here and two in the netlist

        struct Case { const char* name; double corner, knob, low, high, allowed; };
        for (const auto& c : { Case { "twopole_driven_", 1000.0, 0.6, 0.6, 0.4, 0.01 }, Case { "twopole_over_", 4000.0, 0.65, 4.8, 3.2, 0.01 } })
        {
            const auto rows = loadTable ((c.name + kind + ".txt").toStdString());
            CHECK (rows.size() > 7000);
            TwoPole f (high);
            f.prepare (internalRate);
            f.setCutoffHz (c.corner);
            f.setResonance (c.knob);
            f.reset();
            double off = 0.0, all = 0.0;
            int iterations = 0;
            for (size_t n = 0; n < rows.size(); ++n)
            {
                const double t = (double) n / internalRate;
                const double y = f.process (c.low * std::sin (2.0 * pi * 220.0 * t) + c.high * std::sin (2.0 * pi * 3100.0 * t));
                iterations = std::max (iterations, f.lastIterations());
                off += (y - rows[n][1]) * (y - rows[n][1]);
                all += rows[n][1] * rows[n][1];
            }
            std::cout << "two-pole " << kind << "-pass vs ngspice, " << c.name << ": error " << 100.0 * std::sqrt (off / all) << " % of "
                      << std::sqrt (all / (double) rows.size()) << " V rms, at most " << iterations << " iterations\n";
            CHECK (std::sqrt (off / all) < c.allowed);
            CHECK (iterations <= 15);
        }
    }
}

static void testTwoPoleSings()
{
    const auto ref = loadTable ("twopole_selfosc.txt");   // knob, trimmer, volts peak to peak, hertz
    CHECK (ref.size() == 5);
    for (const auto& row : ref)
    {
        TwoPole f (false);
        f.trimOhms = row[1];
        f.prepare (internalRate);
        f.setCutoffHz (500.0);
        f.setResonance (row[0]);
        f.reset();
        const auto o = selfOscillation (f, 1.0);
        std::cout << "two-pole sings at " << 10.0 * row[0] << ", trimmer " << row[1] << ": " << o.peakToPeak << " V p-p at " << o.hz << " Hz, ngspice "
                  << row[2] << " at " << row[3] << "\n";
        CHECK (std::abs (o.peakToPeak / row[2] - 1.0) < 0.02);
        CHECK (std::abs (1200.0 * std::log2 (std::max (o.hz, 1.0) / row[3])) < 5.0);
    }
    const auto highRef = loadTable ("twopole_selfosc_high.txt");
    CHECK (highRef.size() == 3);
    for (const auto& row : highRef)
    {
        TwoPole f (true);
        f.trimOhms = row[1];
        f.prepare (internalRate);
        f.setCutoffHz (500.0);
        f.setResonance (row[0]);
        f.reset();
        const auto o = selfOscillation (f, 1.0);
        std::cout << "as a high-pass at " << 10.0 * row[0] << ": " << o.peakToPeak << " V p-p at " << o.hz << " Hz, ngspice " << row[2] << " at " << row[3] << "\n";
        CHECK (std::abs (o.peakToPeak / row[2] - 1.0) < 0.03);
        CHECK (std::abs (1200.0 * std::log2 (std::max (o.hz, 1.0) / row[3])) < 5.0);
    }
    const double from = 10.0 * TwoPole::singsFrom();
    std::cout << "two-pole sings from " << from << " on the knob\n";
    CHECK (from > 6.8 && from < 7.2);
    for (bool high : { false, true })
        for (double by : { -0.3, 0.3 })
        {
            TwoPole f (high);
            f.prepare (internalRate);
            f.setCutoffHz (440.0);
            f.setResonance (0.1 * (from + by));
            f.reset();
            const double swing = selfOscillation (f, 3.0).peakToPeak;
            CHECK (by < 0.0 ? swing < 0.01 : swing > 0.5);
        }

    // Nothing makes it blow up or stop: the corner thrown about at every sample, an input as far as the supplies go.
    for (bool high : { false, true })
    {
        TwoPole f (high);
        f.prepare (internalRate);
        f.setResonance (1.0);
        f.reset();
        WhiteNoise dice;
        double peak = 0.0;
        int iterations = 0;
        for (int i = 0; i < 400000; ++i)
        {
            f.moveCutoffHz (1000.0 * std::exp2 (4.0 * dice()));
            peak = std::max (peak, std::abs (f.process (std::clamp (6.0 * dice(), -13.5, 13.5))));
            iterations = std::max (iterations, f.lastIterations());
            if (! std::isfinite (peak))
                break;
        }
        std::cout << "two-pole thrown about: peak " << peak << " V, at most " << iterations << " iterations\n";
        CHECK (std::isfinite (peak) && peak <= 30.0 && iterations < 50);
        f.setResonance (0.0);
        f.moveCutoffHz (1000.0);
        double rest = 0.0;
        for (int i = 0; i < (int) (3.0 * internalRate); ++i)
            rest = f.process (0.0);
        CHECK (std::abs (rest) < 0.001);
    }
}

static void testLadderAmplifier()
{
    // The output amplifier's curve is worked out from the transistor equations when the plugin starts
    // (spice/ladder_amp.cir sweeps the same four transistors).
    const auto rows = loadTable ("ladder_amp.txt");   // sweep, volts between the inputs, amps out of the load, two base currents
    CHECK (rows.size() == 141);
    double worst = 0.0, worstBase = 0.0, rest = 0.0;
    for (const auto& r : rows)
    {
        worst = std::max (worst, std::abs (Ladder::amplifierAmps (r[1]) - r[2]));
        worstBase = std::max (worstBase, std::abs (Ladder::amplifierBaseAmps (r[1]) - (r[3] - r[4])));
        if (std::abs (r[1]) < 1.0e-9)
            rest = r[2];
    }
    std::cout << "ladder amplifier vs ngspice: worst " << 1.0e6 * worst << " uA of " << 1.0e3 * rest << " mA at rest; base current worst "
              << 1.0e6 * worstBase << " uA\n";
    CHECK (rest > 5.0e-3 && rest < 6.5e-3);
    CHECK (worst < 2.0e-6);
    CHECK (worstBase < 2.0e-6);
}

static void testLadderResponse()
{
    // Small signals: the closed form against ngspice's sweeps (spice/ladder_ac.cir), volts at the output node
    // per volt on the mixer side of the 33 k. Checked down to 60 dB below each sweep's highest point.
    const auto rows = loadTable ("ladder_ac.txt");   // hz, dial, EMPHASIS 0..10, real, imaginary
    CHECK (rows.size() > 500);
    // Two things the model leaves out show at the edges: under 20 Hz the bias string's own capacitor, and with
    // the dial at 16 kHz the transistors' capacitances, which turn the phase at a sharp resonance peak.
    double worstDb = 0.0, worstLowDb = 0.0, worstDegrees = 0.0, worstTopDegrees = 0.0, top = 0.0;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto sameSweep = [&] (size_t j) { return std::abs (rows[j][1] - rows[i][1]) + std::abs (rows[j][2] - rows[i][2]) < 0.01; };
        if (i == 0 || ! sameSweep (i - 1))
        {
            top = 0.0;
            for (size_t j = i; j < rows.size() && sameSweep (j); ++j)
                top = std::max (top, std::hypot (rows[j][3], rows[j][4]));
        }
        const std::complex<double> ref (rows[i][3], rows[i][4]);
        if (std::abs (ref) < 1.0e-3 * top)
            continue;
        const auto h = Ladder::response (rows[i][0], rows[i][1], rows[i][2] / 10.0);
        auto& db = rows[i][0] < 20.0 ? worstLowDb : worstDb;
        auto& deg = rows[i][1] > 10000.0 ? worstTopDegrees : worstDegrees;
        db = std::max (db, std::abs (dB (std::abs (h)) - dB (std::abs (ref))));
        deg = std::max (deg, std::abs (degrees (h / ref)));
    }
    std::cout << "ladder response formula vs ngspice: worst " << worstDb << " dB from 20 Hz up, " << worstLowDb << " dB below; "
              << worstDegrees << " degrees, " << worstTopDegrees << " with the dial at 16 kHz\n";
    CHECK (worstDb < 0.3);
    CHECK (worstLowDb < 0.4);
    CHECK (worstDegrees < 2.0);
    CHECK (worstTopDegrees < 7.0);

    // The running filter, fed a sine small enough to stay on the straight part of every curve, traces the formula.
    double worst = 0.0;
    for (double resonance : { 0.0, 0.5, 0.7 })
        for (double ratio : { 0.05, 0.1, 0.5, 0.9, 1.0, 1.2, 2.0, 4.0 })
        {
            Ladder ladder;
            ladder.prepare (internalRate);
            ladder.setCutoffHz (1000.0);
            ladder.setResonance (resonance);
            ladder.reset();
            const double hz = 1000.0 * ratio;
            const auto h = measure ([&] (double v) { return ladder.process (v); }, hz, internalRate, 0.02, 0.5, 0.2);
            worst = std::max (worst, std::abs (dB (std::abs (h)) - dB (std::abs (Ladder::response (hz, 1000.0, resonance)))));
        }
    std::cout << "ladder response formula vs the running filter: worst " << worst << " dB\n";
    CHECK (worst < 0.1);

    // The pass band falls as resonance rises, as the circuit's does: its feedback is taken off the whole signal.
    const double fall = dB (std::abs (Ladder::response (100.0, 3520.0, 0.7)) / std::abs (Ladder::response (100.0, 3520.0, 0.0)));
    std::cout << "ladder pass band at EMPHASIS 7 against 0: " << fall << " dB\n";
    CHECK (fall < -9.0 && fall > -14.0);
}

static void testLadderSings()
{
    // The gain once round the loop where its phase comes back to zero (spice/ladder_loop.cir): the formula's
    // threshold has to sit where ngspice's gain crosses one. The factory sets that to EMPHASIS 7.5 at 440 Hz.
    const auto rows = loadTable ("ladder_loop.txt");   // dial, EMPHASIS, hz, gain
    CHECK (rows.size() == 14);
    for (const auto& r : rows)
        if (std::abs (r[1] - 7.5) < 0.01)
        {
            const double edge = Ladder::singsFrom (r[0]);
            std::cout << "  dial " << r[0] << " Hz: ngspice loop gain " << r[3] << " at EMPHASIS 7.5; the formula sings from " << 10.0 * edge << "\n";
            CHECK ((edge < 0.75) == (r[3] > 1.0) || std::abs (edge - 0.75) < 0.003);
        }
    const double edge = Ladder::singsFrom (440.0);
    CHECK (std::abs (edge - 0.75) < 0.005);
    CHECK (Ladder::singsFrom (40.0) > 1.0);   // too low for the coupling capacitors in the loop: it never sings there
    double lo = 40.0, hi = 440.0;
    for (int i = 0; i < 30; ++i)
        (Ladder::singsFrom (std::sqrt (lo * hi)) > 1.0 ? lo : hi) = std::sqrt (lo * hi);
    std::cout << "  with resonance at maximum it sings down to a dial setting of " << hi << " Hz\n";
    CHECK (hi < 300.0);   // the factory's check: still oscillating below 300 Hz

    // And the running filter starts to sing there.
    for (double offset : { -0.02, 0.02 })
    {
        Ladder ladder;
        ladder.prepare (internalRate);
        ladder.setCutoffHz (440.0);
        ladder.setResonance (edge + offset);
        ladder.reset();
        double peak = 0.0;
        for (long i = 0; i < (long) (3.0 * internalRate); ++i)
        {
            const double y = ladder.process (0.0);
            peak = i > (long) (2.8 * internalRate) ? std::max (peak, std::abs (y)) : peak;
        }
        CHECK ((peak > 0.01) == (offset > 0.0));
    }
}

static void testLadderMatchesSpice()
{
    // Driven with two tones, the same samples one by one (spice/ladder_driven.cir): first at a level two of the
    // instrument's oscillators give, then with the filter open and as much as its rails allow.
    struct Case { const char* file; double dial, resonance, a1, f1, a2, limit; };
    for (const auto& c : { Case { "ladder_driven.txt", 1000.0, 0.5, 2.0, 220.0, 1.5, 0.01 }, Case { "ladder_overdriven.txt", 8000.0, 0.0, 8.0, 110.0, 1.5, 0.02 } })
    {
        const auto rows = loadTable (c.file);
        CHECK (rows.size() > 7000);
        Ladder ladder;
        ladder.prepare (internalRate);
        ladder.setCutoffHz (c.dial);
        ladder.setResonance (c.resonance);
        ladder.reset();
        double worst = 0.0, lo = 0.0, hi = 0.0;
        int iterations = 0, steps = 0;
        for (size_t n = 0; n < rows.size(); ++n)
        {
            const double t = (double) n / internalRate;
            const double y = ladder.process (c.a1 * std::sin (2.0 * pi * c.f1 * t) + c.a2 * std::sin (2.0 * pi * 3100.0 * t));
            iterations = std::max (iterations, ladder.lastIterations());
            steps += ladder.lastIterations();
            worst = std::max (worst, std::abs (y - rows[n][1]));
            lo = std::min (lo, rows[n][1]);
            hi = std::max (hi, rows[n][1]);
        }
        std::cout << "ladder vs ngspice, " << c.file << ": worst error " << 100.0 * worst / (hi - lo) << " % of a swing from " << lo << " to " << hi
                  << " V, at most " << iterations << " Newton iterations, " << (double) steps / (double) rows.size() << " on average\n";
        CHECK (worst < c.limit * (hi - lo));
    }

    // The solver stops once a step is small, trusting that what is left is far smaller. That holds only while its
    // derivatives are right: with one of them wrong it still arrives, slowly, and stops short on quiet signals.
    {
        Ladder ladder, patient;
        patient.closeEnough = 1.0e-13;
        double apart = 0.0, peak = 0.0;
        for (auto* l : { &ladder, &patient })
        {
            l->setCutoffHz (1200.0);
            l->setResonance (0.7);
            l->prepare (internalRate);
        }
        for (int n = 0; n < 40000; ++n)
        {
            const double x = 1.0e-2 * std::sin (2.0 * pi * 220.0 * n / internalRate), y = ladder.process (x);
            apart = std::max (apart, std::abs (patient.process (x) - y));
            peak = std::max (peak, std::abs (y));
        }
        std::cout << "ladder, a quiet tone, against a solve carried on to 1e-13 V: " << dB (apart / peak) << " dB apart\n";
        CHECK (apart < 1.0e-5 * peak);
    }

    // Singing by itself at full resonance (spice/ladder_selfosc.cir): pitch and swing across the dial. ngspice ran
    // the board twice: without the transistors' capacitances, which is the board this model describes, and with
    // them. They lower the pitch high up; their values are the datasheet's limits, so the model leaves them out.
    const auto ref = loadTable ("ladder_selfosc.txt");   // capacitances in or out, dial, hz, volts peak to peak
    CHECK (ref.size() == 12);
    for (size_t i = 0; i + 6 < ref.size(); ++i)
    {
        const auto& drawn = ref[i];
        const auto& bare = ref[i + 6];
        Ladder ladder;
        ladder.prepare (internalRate);
        ladder.setCutoffHz (drawn[1]);
        ladder.setResonance (1.0);
        ladder.reset();
        const auto o = selfOscillation (ladder, 3.0);
        const auto cents = [&] (double hz) { return 1200.0 * std::log2 (o.hz / hz); };
        std::cout << "  dial " << drawn[1] << " Hz: sings at " << o.hz << " Hz, " << o.peakToPeak << " V p-p; against ngspice without capacitances "
                  << cents (bare[2]) << " cents, " << dB (o.peakToPeak / bare[3]) << " dB; as drawn " << cents (drawn[2]) << " cents, "
                  << dB (o.peakToPeak / drawn[3]) << " dB\n";
        CHECK (drawn[0] > 0.5 && bare[0] < 0.5 && std::abs (drawn[1] - bare[1]) < 0.01);
        CHECK (std::abs (cents (bare[2])) < 3.0);
        CHECK (std::abs (dB (o.peakToPeak / bare[3])) < 0.1);
        CHECK (std::abs (cents (drawn[2])) < 20.0);
        CHECK (std::abs (dB (o.peakToPeak / drawn[3])) < 0.2);
        // The factory's two tuning trims: 440 Hz, and two octaves above it.
        if (std::abs (drawn[1] - 440.0) < 1.0 || std::abs (drawn[1] - 1760.0) < 1.0)
            CHECK (std::abs (1200.0 * std::log2 (o.hz / drawn[1])) < 3.0);
    }
    // The converter's ceiling (spice/ladder_range.cir).
    const auto ceiling = loadTable ("ladder_range.txt");
    CHECK (ceiling.size() == 1 && std::abs (ceiling[0][0] / circuit::ladderMaxAmps - 1.0) < 0.002);
}

// ---- The overload loop: the ladder's instrument with its LOW output patched into its EXTERNAL INPUT ----

// The loop's two amplifiers against ngspice, one at a time (spice/overload_stages.cir, spice/overload_trim.cir).
static void testOverloadStages()
{
    using namespace circuit;
    // The four currents the model takes from the netlist's operating point.
    const auto rest = loadTable ("overload_rest.txt");
    CHECK (rest.size() == 1 && rest[0].size() == 4);
    if (rest.size() == 1 && rest[0].size() == 4)
    {
        const double held[4] = { overloadTail1, overloadTail2, overloadTail3, overloadTailPre };
        for (size_t i = 0; i < 4; ++i)
            CHECK (std::abs (held[i] / rest[0][i] - 1.0) < 0.001);
    }

    // The factory's two balance trims: at the settings the netlist and the model carry, a step of the loudness
    // control leaves less at the output than the manual allows (-60 dB and -55 dB of its 0.775 V square), and
    // either side of them it shows, with opposite signs.
    const auto trim = loadTable ("overload_trim.txt");   // contour, first trimmer, second trimmer, output volts with the square high, low
    CHECK (trim.size() == 6);
    if (trim.size() == 6)
    {
        const auto shows = [&] (size_t row) { return trim[row][3] - trim[row][4]; };
        std::cout << "amplifier balance on the netlist: second trim leaves " << 1.0e3 * shows (1) << " mV (" << 1.0e3 * shows (0) << " and " << 1.0e3 * shows (2)
                  << " either side), first trim " << 1.0e3 * shows (4) << " mV (" << 1.0e3 * shows (3) << " and " << 1.0e3 * shows (5) << ")\n";
        CHECK (std::abs (shows (1)) < 0.775e-3 && shows (0) * shows (2) < 0.0);
        CHECK (std::abs (shows (4)) < 1.38e-3 && shows (3) * shows (5) < 0.0);
        CHECK (std::abs (trim[4][1] - overloadBalance1) < 1.0e-9 && std::abs (trim[1][2] - overloadBalance2) < 1.0e-9);
    }

    // The amplifier's curve: worked out from its equations when the plugin starts.
    const auto curve = loadTable ("overload_amp.txt");   // signal volts at the input, amps in the last transistor's collector
    CHECK (curve.size() == 241);
    double worst = 0.0, full = 0.0;
    for (const auto& r : curve)
    {
        worst = std::max (worst, std::abs (Overload::amplifierAmps (r[0]) - r[1]));
        full = std::max (full, r[1]);
    }
    const double restAmps = curve.size() == 241 ? curve[120][1] : 0.0;
    const double slope = curve.size() == 241 ? (curve[121][1] - curve[119][1]) / 0.001 : 1.0;
    const double ours = (Overload::amplifierAmps (0.0005) - Overload::amplifierAmps (-0.0005)) / 0.001;
    std::cout << "overload amplifier vs ngspice: worst " << 1.0e6 * worst << " uA of a curve from 0 to " << 1.0e3 * full << " mA, resting at "
              << 1.0e3 * Overload::amplifierAmps (0.0) << " mA (ngspice " << 1.0e3 * restAmps << "), slope there " << ours << " A/V (ngspice " << slope << ")\n";
    CHECK (full > 9.0e-3 && full < 11.0e-3);
    CHECK (worst < 0.01 * full);
    CHECK (std::abs (ours / slope - 1.0) < 0.02);

    // The pre-amplifier with its volume fully up, a 1 kHz sine at the jack: straight, flattening underneath, against both limits.
    // The loop itself brings it no more than about 80 mV (the amplifier in front is the limiter), so the 40 mV
    // case is the one that counts. At 300 mV the real one needs a few samples to cross from one limit to the
    // other; the model, which has none of the transistors' capacitances, jumps. The error there is those edges.
    struct Case { const char* file; double amp, limit; };
    for (const auto& c : { Case { "overload_preamp_5m.txt", 0.005, 0.01 }, Case { "overload_preamp_40m.txt", 0.04, 0.01 }, Case { "overload_preamp_300m.txt", 0.3, 0.04 } })
    {
        const auto rows = loadTable (c.file);   // seconds in steps of two internal samples, volts at the mixer side of the output capacitor
        CHECK (rows.size() == 3841);
        Overload o;
        o.prepare (internalRate);
        o.setAmount (1.0);
        o.reset();
        // The model's output is taken a sample late, as the loop takes it: the real one lags by 3.5 us (its
        // feedback capacitor, not modelled), a sample is 2.6 us.
        double off = 0.0, lo = 0.0, hi = 0.0, before = 0.0;
        for (size_t n = 0; n < 2 * rows.size() - 1; ++n)
        {
            const double y = o.preamp (c.amp * std::sin (2.0 * pi * 1000.0 * (double) n / internalRate));
            if (n % 2 == 0)
            {
                off = std::max (off, std::abs (before - rows[n / 2][1]));
                lo = std::min (lo, rows[n / 2][1]);
                hi = std::max (hi, rows[n / 2][1]);
            }
            before = y;
        }
        std::cout << "overload preamp vs ngspice, " << c.file << ": worst error " << 100.0 * off / (hi - lo) << " % of a swing from " << lo << " to " << hi << " V\n";
        CHECK (hi - lo > std::min (100.0 * c.amp, 15.0) && off < c.limit * (hi - lo));
    }
}

// Once round the loop, cut at the patch cable, with a signal small enough for every curve to be straight
// (spice/overload_loop.cir): the input volume's whole travel, below, in and near the top of the filter's band.
static void testOverloadLoop()
{
    const auto rows = loadTable ("overload_loop.txt");   // input volume; dB and degrees at 50, 200 and 800 Hz
    CHECK (rows.size() == 6);
    double worstDb = 0.0, worstDegrees = 0.0;
    for (const auto& r : rows)
    {
        std::cout << "  once round at input volume " << r[0] << ":";
        for (size_t k = 0; k < 3; ++k)
        {
            const double hz = k == 0 ? 50.0 : k == 1 ? 200.0 : 800.0;
            Ladder ladder;
            ladder.prepare (internalRate);
            ladder.setCutoffHz (2000.0);
            ladder.reset();
            Overload o;
            o.prepare (internalRate);
            o.setAmount (r[0]);
            o.reset();
            // The ladder by itself has one 33 k on its mixer. In the loop there are two, which takes 1.4 % off what
            // reaches the filter: put in by hand here; the closed loop below has it for real.
            const double two = (circuit::ladderRmix + circuit::ladderRin) / (circuit::ladderRmix + 2.0 * circuit::ladderRin);
            const auto h = two * measure ([&] (double x) { return o.lowJack (ladder.process (o.preamp (x))); }, hz, internalRate, 1.0e-4, 0.5, 0.2);
            const double offDb = dB (std::abs (h)) - r[1 + 2 * k], offDegrees = std::remainder (degrees (h) - r[2 + 2 * k], 360.0);
            std::cout << " " << hz << " Hz " << dB (std::abs (h)) << " dB " << degrees (h) << " deg (ngspice " << r[1 + 2 * k] << ", " << r[2 + 2 * k] << ")";
            worstDb = std::max (worstDb, std::abs (offDb));
            worstDegrees = std::max (worstDegrees, std::abs (offDegrees));
        }
        std::cout << "\n";
    }
    std::cout << "overload loop, once round vs ngspice: worst " << worstDb << " dB, " << worstDegrees << " degrees\n";
    CHECK (worstDb < 0.3);
    CHECK (worstDegrees < 2.0);
    // In phase below the cutoff, and from somewhere between 0.8 and 0.9 of the knob more than once round.
    if (rows.size() == 6)
        CHECK (std::abs (rows[3][4]) < 15.0 && rows[3][3] < 0.0 && rows[4][3] > 0.0);
}

// What one run of the closed loop gives at the filter's output node: from rest, `seconds` long, one value every `every` samples from `from` on.
template <typename Source>
static std::vector<double> overloadRun (double dial, double resonance, double knob, double from, double seconds, int every, Source&& source)
{
    Ladder ladder;
    ladder.prepare (internalRate);
    ladder.setCutoffHz (dial);
    ladder.setResonance (resonance);
    ladder.setOverload (knob);
    ladder.reset();
    std::vector<double> y;
    const long start = std::lround (from * internalRate), end = std::lround (seconds * internalRate);
    for (long n = 0; n <= end; ++n)
    {
        const double v = ladder.process (source ((double) n / internalRate));
        if (n >= start && (n - start) % every == 0)
            y.push_back (v);
    }
    return y;
}

// Pitch (from the rising crossings of the mean) and swing of a steady wave.
struct Wave { double hz, lo, hi; };
static Wave waveOf (const std::vector<double>& y, double rate)
{
    double mean = 0.0, first = -1.0, last = -1.0;
    Wave w { 0.0, 1.0e9, -1.0e9 };
    for (double v : y)
    {
        mean += v / (double) y.size();
        w.lo = std::min (w.lo, v);
        w.hi = std::max (w.hi, v);
    }
    int crossings = 0;
    for (size_t i = 1; i < y.size(); ++i)
        if (y[i - 1] < mean && y[i] >= mean)
        {
            last = (double) (i - 1) + (mean - y[i - 1]) / (y[i] - y[i - 1]);
            first = crossings++ == 0 ? last : first;
        }
    w.hz = crossings < 2 ? 0.0 : (crossings - 1) * rate / (last - first);
    return w;
}

static double componentOf (const std::vector<double>& y, double hz, double rate)
{
    std::complex<double> sum = 0.0;
    for (size_t i = 0; i < y.size(); ++i)
        sum += y[i] * std::polar (1.0, -2.0 * pi * hz * (double) i / rate);
    return 2.0 * std::abs (sum) / (double) y.size();
}

// The loop closed (spice/overload_closed.cir).
static void testOverloadMatchesSpice()
{
    const auto column = [] (const char* file, size_t expected)
    {
        const auto rows = loadTable (file);
        CHECK (rows.size() == expected);
        std::vector<double> y;
        for (const auto& r : rows)
            y.push_back (r[1]);
        return y;
    };

    // Driven by a tone that holds it: the same samples one by one, 0.3 s after the start.
    struct Case { const char* file; double dial, emphasis, hz, amp, knob, limit; };
    for (const auto& c : { Case { "overload_thick.txt", 1000.0, 0.0, 110.0, 1.75, 0.7, 0.02 }, Case { "overload_driven.txt", 1000.0, 0.0, 110.0, 1.75, 0.9, 0.03 },
                           Case { "overload_quiet.txt", 4000.0, 0.0, 440.0, 0.5, 0.8, 0.03 }, Case { "overload_emphasis.txt", 1000.0, 0.6, 110.0, 1.75, 0.8, 0.03 } })
    {
        const auto ref = column (c.file, 1921);
        const auto y = overloadRun (c.dial, c.emphasis, c.knob, 0.3, 0.34, 8, [&] (double t) { return c.amp * std::sin (2.0 * pi * c.hz * t); });
        const auto plain = overloadRun (c.dial, c.emphasis, 0.0, 0.3, 0.34, 8, [&] (double t) { return c.amp * std::sin (2.0 * pi * c.hz * t); });
        CHECK (y.size() == ref.size());
        double worst = 0.0, lo = 0.0, hi = 0.0;
        for (size_t n = 0; n < std::min (y.size(), ref.size()); ++n)
        {
            worst = std::max (worst, std::abs (y[n] - ref[n]));
            lo = std::min (lo, ref[n]);
            hi = std::max (hi, ref[n]);
        }
        std::cout << "overload loop vs ngspice, " << c.file << ": worst error " << 100.0 * worst / (hi - lo) << " % of a swing from " << lo << " to " << hi
                  << " V; the loop raises the " << c.hz << " Hz by " << dB (componentOf (ref, c.hz, 48000.0) / componentOf (plain, c.hz, 48000.0)) << " dB\n";
        CHECK (worst < c.limit * (hi - lo));
    }

    // Volume full: the loop's own low note takes over and the tone is no longer what is heard. The two are not
    // locked to each other, so the comparison is of the strongest note under the tone (pitch and strength, through
    // a Hann window) and of the swing.
    {
        const auto ref = column ("overload_taken.txt", 2401);
        const auto y = overloadRun (1000.0, 0.0, 1.0, 0.3, 0.5, 32, [] (double t) { return 1.75 * std::sin (2.0 * pi * 110.0 * t); });
        const auto strongest = [] (const std::vector<double>& w, double& volts)
        {
            double at = 0.0;
            volts = 0.0;
            for (double hz = 20.0; hz < 100.0; hz += 0.25)
            {
                std::complex<double> sum = 0.0;
                double weight = 0.0;
                for (size_t i = 0; i < w.size(); ++i)
                {
                    const double hann = 0.5 - 0.5 * std::cos (2.0 * pi * (double) i / (double) (w.size() - 1));
                    sum += hann * w[i] * std::polar (1.0, -2.0 * pi * hz * (double) i / 12000.0);
                    weight += hann;
                }
                if (2.0 * std::abs (sum) / weight > volts)
                {
                    volts = 2.0 * std::abs (sum) / weight;
                    at = hz;
                }
            }
            return at;
        };
        const auto a = waveOf (ref, 12000.0), b = waveOf (y, 12000.0);
        double volts[2] {};
        const double hz[2] = { strongest (ref, volts[0]), strongest (y, volts[1]) };
        std::cout << "overload loop, volume full over a 110 Hz tone: its own note at " << hz[1] << " Hz, " << volts[1] << " V, swing " << b.lo << " to " << b.hi
                  << " V; ngspice " << hz[0] << " Hz, " << volts[0] << " V, " << a.lo << " to " << a.hi << " V\n";
        CHECK (hz[0] > 30.0 && hz[0] < 80.0 && volts[0] > 3.0);
        CHECK (std::abs (1200.0 * std::log2 (hz[1] / hz[0])) < 50.0 && std::abs (dB (volts[1] / volts[0])) < 0.5);
        CHECK (std::abs ((b.hi - b.lo) / (a.hi - a.lo) - 1.0) < 0.03);
    }

    // No input but a knock: it sings by itself, low. Pitch and swing.
    const auto knock = [] (double t) { return t >= 0.001 && t < 0.002 ? 0.5 : 0.0; };
    for (const auto& c : { std::pair<const char*, double> { "overload_sings_0.9.txt", 0.9 }, { "overload_sings_1.txt", 1.0 } })
    {
        const auto ref = column (c.first, 2401);
        const auto a = waveOf (ref, 12000.0), b = waveOf (overloadRun (2000.0, 0.0, c.second, 0.8, 1.0, 32, knock), 12000.0);
        std::cout << "overload loop singing by itself, input volume " << c.second << ": " << b.hz << " Hz, " << b.lo << " to " << b.hi << " V; ngspice " << a.hz << " Hz, "
                  << a.lo << " to " << a.hi << " V\n";
        CHECK (a.hz > 30.0 && a.hz < 300.0);
        CHECK (std::abs (1200.0 * std::log2 (b.hz / a.hz)) < 35.0);
        CHECK (std::abs (dB ((b.hi - b.lo) / (a.hi - a.lo))) < 0.5);
    }
    // And where that begins. On the netlist once round reaches one between 0.85 and 0.86 of the knob, at 148 Hz.
    // Here: silent at 0.84, singing at 0.87, started by nothing but the input resistors' noise.
    const auto quiet = waveOf (overloadRun (2000.0, 0.0, 0.84, 2.5, 3.0, 32, [] (double) { return 0.0; }), 12000.0);
    const auto sings = waveOf (overloadRun (2000.0, 0.0, 0.87, 2.5, 3.0, 32, [] (double) { return 0.0; }), 12000.0);
    std::cout << "overload loop without input: at 0.84 the output stays within " << 1.0e3 * (quiet.hi - quiet.lo) << " mV, at 0.87 it swings " << sings.hi - sings.lo << " V at " << sings.hz << " Hz\n";
    CHECK (quiet.hi - quiet.lo < 0.01);
    CHECK (sings.hi - sings.lo > 0.5 && sings.hz > 100.0 && sings.hz < 180.0);
}

// The overdrive's linear parts are small networks of resistors and capacitors stepped as they stand. One of them
// against the algebra: 10 k from the driven node to a node that has 15 nF to ground and, beside it, 4.7 k and
// 100 nF in series to ground.
static void testOverdriveNetwork()
{
    Network net;
    const int feed = net.add (0, 1, 10.0e3, 0.0);
    net.add (1, -1, 0.0, 15.0e-9);
    const int leg = net.add (1, -1, 4.7e3, 100.0e-9);
    net.prepare (internalRate);
    for (double hz : { 100.0, 1000.0, 5000.0 })
    {
        const std::complex<double> s (0.0, 2.0 * pi * hz), legY = 1.0 / (4.7e3 + 1.0 / (s * 100.0e-9));
        const std::complex<double> node = 1.0 / (1.0 + 10.0e3 * (s * 15.0e-9 + legY));
        double worstNorton = 0.0;
        const auto at = [&] (int what)
        {
            return measure ([&] (double x)
            {
                const double pushed = net.history();
                net.step (x);
                // What the driven node gives, said before the step, is what then flows in the 10 k.
                worstNorton = std::max (worstNorton, std::abs (net.conductance() * x - pushed - net.amps (feed)));
                return what == 0 ? net.volts (1) : what == 1 ? net.amps (leg) : net.amps (feed);
            }, hz, internalRate, 1.0, 0.05, 0.05);
        };
        net.reset();
        const auto gotNode = at (0), gotLeg = at (1), gotFeed = at (2);
        std::cout << "overdrive network at " << hz << " Hz: node " << dB (std::abs (gotNode)) << " dB (algebra " << dB (std::abs (node)) << "), off by "
                  << std::abs (gotNode / node - 1.0) << ", the series leg's current by " << std::abs (gotLeg / (node * legY) - 1.0) << "\n";
        CHECK (std::abs (gotNode / node - 1.0) < 2.0e-3);
        CHECK (std::abs (gotLeg / (node * legY) - 1.0) < 2.0e-3);
        CHECK (std::abs (gotFeed / ((1.0 - node) / 10.0e3) - 1.0) < 2.0e-3);
        CHECK (worstNorton < 1.0e-12);
    }
    // A part changed in place (a pot turned): the new answer, without a jump from what the capacitors held.
    net.set (feed, 20.0e3);
    const std::complex<double> s (0.0, 2.0 * pi * 1000.0);
    const auto turned = measure ([&] (double x) { net.history(); net.step (x); return net.volts (1); }, 1000.0, internalRate, 1.0, 0.05, 0.05);
    CHECK (std::abs (turned / (1.0 / (1.0 + 20.0e3 * (s * 15.0e-9 + 1.0 / (4.7e3 + 1.0 / (s * 100.0e-9))))) - 1.0) < 2.0e-3);

    // A junction on a node (a gate that conducts): the node stops where what the junction takes is what the
    // resistors bring, and far under the junction's knee nothing is taken at all.
    Network clamp;
    clamp.add (0, 1, 10.0e3, 0.0);
    clamp.add (1, -1, 1.0e6, 0.0);
    clamp.prepare (internalRate);
    const double is = 1.0e-14, knee = 0.3, vt = 0.0257;
    for (double driven : { -2.0, 0.2, 0.7, 0.9, 3.0, 8.0 })
    {
        clamp.history();
        clamp.step (driven, 1, is, knee, vt);
        const double v = clamp.volts (1), taken = is * std::exp ((v - knee) / vt);
        CHECK (std::abs ((driven - v) / 10.0e3 - v / 1.0e6 - taken) < 1.0e-12);
        CHECK (driven > 0.0 || std::abs (v - driven / 1.01) < 1.0e-12);
        CHECK (driven < 2.0 || (v > 0.8 && v < 1.0));
    }
}

// One of the pedal's three amplifiers with its inputs and its output held: the PNP's current against the
// netlist's, over the few millivolts between the inputs in which it works and well past them either way.
static void testOverdriveAmplifier()
{
    const auto rows = loadTable ("od2_amp.txt");   // volts between the inputs, supply, signal input, output held at, amps
    CHECK (rows.size() == 3856);
    double worst = 0.0, at[2] {};
    for (const auto& r : rows)
    {
        const double got = Overdrive::amplifierAmps (r[1], r[2], r[2] + r[0], r[3]);
        const double off = std::abs (got - r[4]) / (std::abs (r[4]) + 5.0e-6);
        if (off > worst)
        {
            worst = off;
            at[0] = got;
            at[1] = r[4];
        }
    }
    std::cout << "overdrive amplifier vs ngspice: worst " << 100.0 * worst << " % of the current (plus 5 uA), " << 1.0e3 * at[0] << " mA against " << 1.0e3 * at[1] << "\n";
    CHECK (worst < 0.01);
}

// Where the pedal sits with nothing playing, and the three figures the model takes from the netlist's
// operating point: what a conducting switch is in ohms, and the output follower's two conductances.
static void testOverdriveRest()
{
    using namespace circuit;
    const auto rows = loadTable ("od2_rest.txt");   // a, bias, aout, bout, cout, q2e, four switches' siemens, gm, gpi
    CHECK (rows.size() == 1 && rows[0].size() == 12);
    if (rows.size() != 1 || rows[0].size() != 12)
        return;
    const auto& r = rows[0];
    Overdrive od;
    od.prepare (internalRate);
    const auto rest = od.rest();
    std::cout << "overdrive at rest: input follower " << rest.follower << " V, bias " << rest.bias << " V, stages " << rest.a << ", " << rest.b << ", " << rest.c
              << " V; ngspice " << r[0] << ", " << r[1] << ", " << r[2] << ", " << r[3] << ", " << r[4] << "\n";
    // The netlist's half-supply sits 5 mV under 4.1 V (the divider feeds the output follower's base); the model takes 4.1.
    CHECK (std::abs (rest.follower - r[0]) < 0.008 && std::abs (rest.c - r[4]) < 0.008);
    CHECK (std::abs (rest.bias - r[1]) < 1.0e-3 && std::abs (rest.a - r[2]) < 2.0e-3 && std::abs (rest.b - r[3]) < 2.0e-3);
    for (size_t i = 6; i < 10; ++i)
        CHECK (std::abs (odSwitchOhms * r[i] - 1.0) < 0.005);
    CHECK (std::abs (odFollowerGm / r[10] - 1.0) < 1.0e-4 && std::abs (odFollowerGpi / r[11] - 1.0) < 1.0e-4);
}

static Overdrive overdriveSet (bool hard, double gain, double tone, double volume)
{
    Overdrive od;
    od.setHard (hard);
    od.setGain (gain);
    od.setTone (tone);
    od.setVolume (volume);
    od.prepare (internalRate);
    return od;
}

// Small signals from the pedal's input to its output, both ways through it and with the three controls in
// several places: every resistor and capacitor on the way, and each amplifier's gain with its feedback closed.
static void testOverdriveSmallSignal()
{
    // hertz, TURBO, DRIVE, TONE, LEVEL, real, imaginary. Twice: the netlist as drawn, and with its transistors'
    // capacitances taken out and its two bias lines held still, which is the pedal as this model has it.
    const auto drawn = loadTable ("od2_small.txt"), bare = loadTable ("od2_small_bare.txt");
    CHECK (drawn.size() == 250 && bare.size() == 250);
    double bareDb = 0.0, bareDeg = 0.0, bareTopDb = 0.0, midDb = 0.0, midDeg = 0.0, topDb = 0.0, lowDb = 0.0;
    const auto keep = [] (double& worst, double off) { if (std::abs (off) > std::abs (worst)) worst = off; };
    for (size_t i = 0; i < drawn.size(); i += 2)
    {
        const auto& r = drawn[i];
        auto od = overdriveSet (r[1] > 0.5, r[2], r[3], r[4]);
        const auto got = measure ([&] (double x) { return od.process (x); }, r[0], internalRate, 2.0e-5, r[0] < 100.0 ? 0.5 : 0.1, 0.05);
        const auto off = got / std::complex<double> (bare[i][5], bare[i][6]), offDrawn = got / std::complex<double> (r[5], r[6]);
        CHECK (std::abs (bare[i][0] - r[0]) < 1.0e-9 && std::abs (bare[i][2] - r[2]) < 1.0e-9);
        if (r[0] < 9000.0)
        {
            keep (bareDb, dB (std::abs (off)));
            keep (bareDeg, degrees (off));
        }
        else
            keep (bareTopDb, dB (std::abs (off)));
        if (r[0] < 30.0)
            keep (lowDb, dB (std::abs (offDrawn)));
        else if (r[0] < 6000.0)
        {
            keep (midDb, dB (std::abs (offDrawn)));
            keep (midDeg, degrees (offDrawn));
        }
        else
            keep (topDb, dB (std::abs (offDrawn)));
    }
    std::cout << "overdrive small signals, ten settings, against ngspice without the transistors' capacitances and with the bias lines held: worst " << bareDb << " dB, "
              << bareDeg << " degrees to 9 kHz, " << bareTopDb << " dB above\n"
              << "  against it as drawn: " << midDb << " dB, " << midDeg << " degrees from 30 Hz to 6 kHz; " << topDb << " dB above; " << lowDb << " dB below\n";
    // Without what the model leaves out, the model is the netlist: only the trapezoidal rule's bending of the top
    // octave is left, where a response falls steeply.
    CHECK (std::abs (bareDb) < 0.05 && std::abs (bareDeg) < 0.5 && std::abs (bareTopDb) < 0.4);
    // What it leaves out. The capacitances let INPUT's signal past the open bypass switch, 39 dB down at 20 kHz:
    // heard only where the pedal's own output is as low, at the top with DRIVE at minimum. The bias lines' 47 uF
    // lets the stages talk to each other under 30 Hz, where TURBO passes less than a three-hundredth.
    CHECK (std::abs (midDb) < 0.15 && std::abs (midDeg) < 2.0 && std::abs (topDb) < 2.5 && std::abs (lowDb) < 30.0);
}

// The pedal driven, from rest: the netlist's output volts sample by sample over the first tenth of a second.
static void testOverdriveMatchesSpice()
{
    struct Case { const char* file; bool hard; double gain, tone, volume, a1, f1, a2, limit, steep = 0.0; };   // steep: a square, the tanh of so many times the sine
    for (const auto& c : { Case { "od2_soft.txt", false, 0.5, 0.5, 1.0, 0.1, 220.0, 0.0, 0.005 }, Case { "od2_soft_hot.txt", false, 1.0, 0.5, 1.0, 0.5, 220.0, 0.0, 0.006 },
                           Case { "od2_soft_clean.txt", false, 0.0, 0.5, 1.0, 1.0, 110.0, 0.0, 0.005 }, Case { "od2_soft_chord.txt", false, 0.8, 0.2, 0.6, 0.15, 220.0, 0.15, 0.005 },
                           Case { "od2_hard.txt", true, 0.5, 0.5, 1.0, 0.1, 220.0, 0.0, 0.005 }, Case { "od2_hard_hot.txt", true, 1.0, 0.5, 1.0, 0.5, 220.0, 0.0, 0.01 },
                           Case { "od2_hard_edge.txt", true, 1.0, 0.5, 1.0, 1.09602e-3, 1000.0, 0.0, 0.005 }, Case { "od2_hard_chord.txt", true, 0.8, 0.8, 0.6, 0.15, 220.0, 0.15, 0.015 },
                           // DRIVE at zero is a milliohm across a stage: a microvolt there is volts at its output.
                           Case { "od2_soft_square.txt", false, 0.0, 0.5, 1.0, 0.1, 110.0, 0.0, 0.02, 400.0 }, Case { "od2_hard_square.txt", true, 0.0, 0.5, 1.0, 0.1, 110.0, 0.0, 0.02, 400.0 } })
    {
        const auto ref = loadTable (c.file);
        CHECK (ref.size() == 4801);
        auto od = overdriveSet (c.hard, c.gain, c.tone, c.volume);
        double worst = 0.0, lo = 0.0, hi = 0.0, square = 0.0, refSquare = 0.0, worstAt = 0.0;
        for (size_t n = 0; n < 8 * ref.size(); ++n)
        {
            const double t = (double) n / internalRate;
            const double wave = std::sin (2.0 * pi * c.f1 * t);
            const double y = od.process (c.a1 * (c.steep > 0.0 ? std::tanh (c.steep * wave) : wave) + c.a2 * std::sin (2.0 * pi * 277.0 * t));
            if (n % 8 != 0)
                continue;
            const double want = ref[n / 8][1];
            if (std::abs (y - want) > worst)
            {
                worst = std::abs (y - want);
                worstAt = t;
            }
            lo = std::min (lo, want);
            hi = std::max (hi, want);
            square += (y - want) * (y - want);
            refSquare += want * want;
        }
        std::cout << "overdrive vs ngspice, " << c.file << ": worst error " << 100.0 * worst / (hi - lo) << " % of a swing from " << lo << " to " << hi << " V (at "
                  << 1.0e3 * worstAt << " ms), " << dB (std::sqrt (square / refSquare)) << " dB rms\n";
        CHECK (worst < c.limit * (hi - lo));
    }
}

// Volts at the pedal's output, true rms over the 20 ms that follow `from` seconds of a sine.
static double overdriveMeter (Overdrive& od, double hz, double amp, double from = 0.3)
{
    double square = 0.0;
    const long start = (long) (from * internalRate), count = (long) (0.02 * internalRate);
    for (long n = 0; n < start + count; ++n)
    {
        const double y = od.process (amp * std::sin (2.0 * pi * hz * (double) n / internalRate));
        if (n >= start)
            square += y * y;
    }
    return std::sqrt (square / (double) count);
}

// The service notes' ADJUSTMENT AND CHECKING table: the model through it, against the netlist through it, and
// both against what the notes print. Then the adjustment itself, RT-1, run on the model.
static void testOverdriveFactory()
{
    using namespace circuit;
    const auto rows = loadTable ("od2_factory.txt");   // TURBO, DRIVE, TONE, LEVEL, hertz, dBm
    CHECK (rows.size() == 6);
    if (rows.size() != 6)
        return;
    const double printed[6] = { -32.5, -75.0, -24.0, -56.0, -56.0, -65.0 }, dBm = 0.775;
    double got[6] {};
    for (size_t i = 0; i < 6; ++i)
    {
        const auto& r = rows[i];
        auto od = overdriveSet (r[0] > 0.5, r[1], r[2], r[3]);
        got[i] = dB (overdriveMeter (od, r[4], dBm * std::sqrt (2.0) * 1.0e-3) / dBm);
        std::cout << "overdrive, factory check " << i + 1 << " (" << (r[0] > 0.5 ? "hard" : "soft") << ", gain " << r[1] << ", tone " << r[2] << ", " << r[4] << " Hz, -60 dBm in): "
                  << got[i] << " dBm; ngspice " << r[5] << ", printed " << printed[i] << " +-3\n";
        CHECK (std::abs (r[5] - printed[i]) < 3.0);
        CHECK (std::abs (got[i] - printed[i]) < 3.0);
        CHECK (std::abs (got[i] - r[5]) < 0.2);
    }
    CHECK (std::abs (rows[4][5] - rows[5][5] - 9.0) < 1.0 && std::abs (got[4] - got[5] - 9.0) < 1.0);

    // RT-1: a 200 Hz square of 25 mV peak to peak, everything up, the harder way through; turned until the
    // output's highest and lowest points are equally far from zero.
    const auto trim = loadTable ("od2_trim.txt");   // wiper, bias volts, output highest, lowest, stage B's output highest, lowest
    CHECK (trim.size() == 3);
    if (trim.size() != 3)
        return;
    const auto lopsided = [] (double wiper, double* swing = nullptr)
    {
        Overdrive od;
        od.trim = wiper;
        od.setHard (true);
        od.setGain (1.0);
        od.setTone (0.5);
        od.setVolume (1.0);
        od.prepare (internalRate);
        double lo = 0.0, hi = 0.0;
        for (long n = 0; n < (long) (0.3 * internalRate); ++n)
        {
            const double y = od.process (std::fmod ((double) n / internalRate, 0.005) < 0.0025 ? 0.0125 : -0.0125);
            if (n >= (long) (0.25 * internalRate))
            {
                lo = std::min (lo, y);
                hi = std::max (hi, y);
            }
        }
        if (swing != nullptr)
            *swing = hi - lo;
        return hi + lo;
    };
    CHECK (std::abs (trim[1][0] - odTrim) < 1.0e-9);
    CHECK ((trim[0][2] + trim[0][3]) * (trim[2][2] + trim[2][3]) < 0.0 && std::abs (trim[1][2] + trim[1][3]) < 0.001 * (trim[1][2] - trim[1][3]));
    double lo = 0.2, hi = 0.8, swing = 0.0;
    for (int i = 0; i < 14; ++i)
    {
        const double mid = 0.5 * (lo + hi);
        (lopsided (mid) > 0.0 ? lo : hi) = mid;
    }
    const double found = 0.5 * (lo + hi), left = lopsided (odTrim, &swing);
    std::cout << "overdrive, RT-1 turned on the model: wiper at " << found << " of its track (the netlist's adjustment: " << odTrim << "); at the netlist's setting the model's output is "
              << 100.0 * left / swing << " % of its swing off centre, swing " << swing << " V against " << trim[1][2] - trim[1][3] << "\n";
    CHECK (std::abs (found - odTrim) < 0.01);
    CHECK (std::abs (swing / (trim[1][2] - trim[1][3]) - 1.0) < 0.01);
}

// Development aid, not a test: finds the resonance current the factory trim would arrive at.
static int trimResonance()
{
    double lo = 100.0e-6, hi = 500.0e-6;
    Oscillation o {};
    for (int i = 0; i < 24; ++i)
    {
        const double amps = 0.5 * (lo + hi);
        LowPass lp;
        lp.prepare (internalRate);
        lp.setCutoffHz (248.0);
        lp.setResonanceAmps (amps);
        lp.reset();
        o = selfOscillation (lp, 4.0);
        (o.peakToPeak < 4.8 ? lo : hi) = amps;
    }
    using namespace circuit;
    std::cout.precision (6);
    std::cout << "resonance current for 4.8 V p-p at 248 Hz: " << 1.0e6 * hi << " uA\n"
              << "small-signal loop gain: " << vcfRf * hi * vcfRdivBottom / (vcfRdivTop + vcfRdivBottom) / twoVt << "\n"
              << "measured: " << o.peakToPeak << " V p-p, " << o.hz << " Hz, third harmonic " << o.thirdDb << " dB\n";
    return 0;
}

static void testChorusOffIsDry()
{
    Chorus c;
    c.prepare (internalRate);
    c.setMode (0);
    c.reset();
    double worst = 1.0;
    for (int i = 0; i < 20000; ++i)
    {
        const double l = std::sin (0.01 * i), r = 0.5 * std::cos (0.017 * i);
        double outL = 0.0, outR = 0.0;
        c.process (l, r, outL, outR);
        worst = i == 0 ? 0.0 : worst;
        worst = std::max ({ worst, std::abs (outL - l), std::abs (outR - r) });
    }
    CHECK (worst == 0.0);
}

// Runs the chorus on silence and times the delay sweep of line 0; also tracks both lines' extremes.
static double chorusLfoHz (int mode, double seconds, double& lo, double& hi, double& worstSum, double rate = internalRate)
{
    using namespace circuit;
    Chorus c;
    c.prepare (rate);
    c.setMode (mode);
    c.setNoiseDb (-60.0);
    c.reset();
    const double mid = 0.5 * (chorusDelayMin + chorusDelayMax);
    double before = c.delaySeconds (0), first = -1.0, last = -1.0;
    int crossings = 0;
    for (long i = 0; i < (long) (seconds * rate); ++i)
    {
        double l, r;
        c.process (0.0, 0.0, l, r);
        const double d = c.delaySeconds (0);
        lo = std::min (lo, d);
        hi = std::max (hi, d);
        worstSum = std::max (worstSum, std::abs (d + c.delaySeconds (1) - 2.0 * mid));
        if (before >= mid && d < mid)   // falling through the middle
        {
            last = (double) i + (before - mid) / (before - d);
            first = crossings++ == 0 ? last : first;
        }
        before = d;
    }
    return crossings < 2 ? 0.0 : (crossings - 1) * rate / (last - first);
}

static void testChorusLfo()
{
    double lo = 1.0, hi = 0.0, worstSum = 0.0;
    const double slow = chorusLfoHz (1, 2.8, lo, hi, worstSum), fast = chorusLfoHz (2, 1.75, lo, hi, worstSum);
    std::cout << "chorus LFO: " << slow << " Hz (I), " << fast << " Hz (II); delay " << 1000.0 * lo << " to " << 1000.0 * hi << " ms\n";
    CHECK (std::abs (slow / 0.553 - 1.0) < 0.005);   // from the printed resistor and capacitor values
    CHECK (std::abs (fast / 0.898 - 1.0) < 0.005);
    CHECK (worstSum < 1.0e-6);                       // the two lines move in exact opposition

    // The delay against the LFO voltage, from the clock oscillator simulated in ngspice (spice/chorus_clock.cir):
    // five points from one end of the triangle to the other. The model draws a straight line between the ends.
    const auto clock = loadTable ("chorus_clock.txt");   // LFO volts, delay in ms
    CHECK (clock.size() == 5);
    if (clock.size() == 5)
    {
        CHECK (std::abs (lo / (1.0e-3 * clock[0][1]) - 1.0) < 0.005);
        CHECK (std::abs (hi / (1.0e-3 * clock[4][1]) - 1.0) < 0.005);
        for (int i = 0; i < 5; ++i)
            CHECK (std::abs (Chorus::delayAt (0.5 * i - 1.0) / (1.0e-3 * clock[(size_t) i][1]) - 1.0) < 0.01);
    }

    const auto ref = loadTable ("chorus_lfo.txt");   // slow Hz, fast Hz, triangle peak volts
    CHECK (ref.size() == 1);
    if (ref.size() == 1)
    {
        CHECK (std::abs (slow / ref[0][0] - 1.0) < 0.02);
        CHECK (std::abs (fast / ref[0][1] - 1.0) < 0.02);
    }
}

// I+II is not on the instrument the rest is taken from. Here it is Chorus I and Chorus II at once: a second pair
// of delay lines swept at Chorus II's rate adds its delayed copies to the first pair's, over one direct signal.
// No circuit stands behind that (the instrument has two lines); it is what the author asked for after listening.
static void testChorusBoth()
{
    const double rate = 48000.0;
    std::vector<float> in ((size_t) (1.2 * rate));
    for (size_t i = 0; i < in.size(); ++i)   // a few partials, so that the sweeps have something to comb
        in[i] = (float) (0.1 * (std::sin (2.0 * pi * 220.0 * (double) i / rate) + std::sin (2.0 * pi * 557.0 * (double) i / rate)
                                + std::sin (2.0 * pi * 1310.0 * (double) i / rate)));
    for (int apart = 0; apart < 2; ++apart)
    {
        Rendered out[4];
        for (int mode = 0; mode < 4; ++mode)
        {
            AntiphaseProcessor p;
            set (p, "chorus", mode);
            set (p, "noise", -60.0);
            set (p, "channels", apart);
            out[mode] = render (p, in, rate, 512);
        }
        double worst = 0.0, side = 0.0, added = 0.0;
        if (apart == 0)
            std::cout << "chorus I+II against Chorus I, three tones: " << dB (rms (out[3].left, in.size() / 6) / rms (out[1].left, in.size() / 6)) << " dB\n";
        for (size_t i = 0; i < in.size(); ++i)
        {
            worst = std::max ({ worst, (double) std::abs (out[3].left[i] - (out[1].left[i] + out[2].left[i] - out[0].left[i])),
                                (double) std::abs (out[3].right[i] - (out[1].right[i] + out[2].right[i] - out[0].right[i])) });
            side += std::pow ((double) out[3].left[i] - out[3].right[i], 2.0);
            added += std::pow ((double) out[3].left[i] - out[1].left[i], 2.0);
        }
        CHECK (worst < 2.0e-5);                                   // I+II is I and II at once, and nothing else
        CHECK (std::sqrt (side / (double) in.size()) > 0.01);     // the two sides differ: it is no longer one sweep on both
        CHECK (std::sqrt (added / (double) in.size()) > 0.01);    // and it is more than Chorus I
    }

    // Switched back in while the second pair still fades, it fades back up: no jump (a cleared pair would make one).
    {
        AntiphaseProcessor p;
        set (p, "noise", -60.0);
        set (p, "chorus", 3);
        const auto steady = render (p, sine (100.0, rate, 1.0, 0.25), rate, 512);
        set (p, "chorus", 1);
        render (p, sine (100.0, rate, 0.05, 0.25), rate, 512, {}, false);   // 2400 samples: the sine goes on where it stopped
        set (p, "chorus", 3);
        const auto back = render (p, sine (100.0, rate, 0.05, 0.25), rate, 512, {}, false);
        double usual = 0.0, now = 0.0;
        for (size_t i = steady.left.size() / 2 + 1; i < steady.left.size(); ++i)
            usual = std::max (usual, (double) std::abs (steady.left[i] - steady.left[i - 1]));
        for (size_t i = 1; i < back.left.size(); ++i)
            now = std::max (now, (double) std::abs (back.left[i] - back.left[i - 1]));
        std::cout << "chorus I+II switched back in mid-fade: largest step " << now << ", playing steadily " << usual << "\n";
        CHECK (now < 1.5 * usual);
    }

    // Four lines hiss where two did: independent and equally loud, so 3 dB more than Chorus II alone.
    double hiss[2] {};
    for (int i = 0; i < 2; ++i)
    {
        AntiphaseProcessor p;
        set (p, "chorus", 2 + i);
        set (p, "noise", 40.0);
        const auto out = render (p, std::vector<float> ((size_t) (2.4 * rate), 0.0f), rate, 512);
        hiss[i] = rms (out.left, out.left.size() / 4);
    }
    std::cout << "chorus I+II hiss against Chorus II: " << dB (hiss[1] / hiss[0]) << " dB\n";
    CHECK (std::abs (dB (hiss[1] / hiss[0]) - 3.0) < 0.5);

    // The second pair of lines starts empty when I+II is switched in again after its fade is over: nothing left from
    // the last time. (Switched in again sooner, the pair is still running and simply fades back up.)
    std::vector<float> saw ((size_t) (0.6 * rate));
    for (size_t i = 0; i < saw.size(); ++i)
        saw[i] = (float) (0.4 * std::remainder ((double) i * 180.0 / rate, 1.0));
    const std::vector<float> rest ((size_t) (1.5 * rate), 0.0f), quiet ((size_t) (0.5 * rate), 0.0f);   // the fade takes 1.1 s to be over
    AntiphaseProcessor again, never;
    Rendered last[2];
    int which = 0;
    for (auto* q : { &again, &never })
    {
        set (*q, "noise", -60.0);
        set (*q, "chorus", q == &again ? 3 : 1);
        render (*q, saw, rate, 512);
        set (*q, "chorus", 1);
        render (*q, rest, rate, 512, {}, false);
        set (*q, "chorus", 3);
        last[which++] = render (*q, quiet, rate, 512, {}, false);
    }
    double old = 0.0;
    for (size_t i = 0; i < quiet.size(); ++i)
        old = std::max (old, (double) std::abs (last[0].left[i] - last[1].left[i]));
    CHECK (old < 1.0e-6);
}

static void testChorusKeepsSides()
{
    // Each delay line is fed from its own side. In the instrument one mono signal feeds both, which is the same
    // thing whenever left and right are equal; with a signal on the left only, the left output must be what it
    // would be with that signal on both sides, and nothing may cross to the right.
    Chorus both, leftOnly;
    for (auto* c : { &both, &leftOnly })
    {
        c->prepare (internalRate);
        c->setMode (1);
        c->setNoiseDb (-100.0);
        c->reset();
    }
    double differs = 0.0, crossed = 0.0, heard = 0.0;
    const long count = std::lround (internalRate * 0.5);
    for (long i = 0; i < count; ++i)
    {
        const double x = 0.5 * std::sin (2.0 * pi * 700.0 * (double) i / internalRate);
        double l, r, l1, r1;
        both.process (x, x, l, r);
        leftOnly.process (x, 0.0, l1, r1);
        differs = std::max (differs, std::abs (l1 - l));
        crossed = std::max (crossed, std::abs (r1));
        heard = std::max (heard, std::abs (l));
    }
    std::cout << "chorus, signal on the left only: left differs by " << differs << " V from the same signal on both sides, "
              << crossed << " V reaches the right\n";
    CHECK (heard > 0.5);
    CHECK (differs < 1.0e-9);
    CHECK (crossed < 1.0e-9);
}

static void testChorusFiltersMatchSpice()
{
    const auto rows = loadTable ("chorus_filter.txt");   // frequency, then dB and degrees ahead of the line and after it
    CHECK (rows.size() > 66);
    double worstPre = 0.0, worstPost = 0.0, worstDegrees = 0.0;
    for (size_t i = 0; i < rows.size() && rows[i][0] < 20001.0; i += 6)
    {
        const double hz = rows[i][0];
        Chorus::Pre pre;
        Chorus::Post post;
        pre.prepare (internalRate);
        post.prepare (internalRate);
        const auto a = measure ([&] (double v) { return pre.process (v); }, hz, internalRate, 0.1, 0.3, 0.05);
        const auto b = measure ([&] (double v) { return post.process (v); }, hz, internalRate, 0.1, 0.3, 0.05);
        worstPre = std::max (worstPre, std::abs (dB (std::abs (a)) - rows[i][1]));
        worstPost = std::max (worstPost, std::abs (dB (std::abs (b)) - rows[i][3]));
        for (double d : { degrees (a) - rows[i][2], degrees (b) - rows[i][4] })
            worstDegrees = std::max (worstDegrees, std::abs (std::remainder (d, 360.0)));
    }
    std::cout << "chorus filters vs ngspice, 10 Hz to 20 kHz: worst " << worstPre << " dB ahead of the line, " << worstPost
              << " dB after it, " << worstDegrees << " deg\n";
    CHECK (worstPre < 0.35);    // the largest gap is near 10 kHz, where each follower's load is no longer a plain resistance
    CHECK (worstPost < 0.35);
    CHECK (worstDegrees < 3.0);
}

static void testChorusDelayAndLevel()
{
    // A soft click through the delayed path, against the same click through the two filter chains alone.
    // It should arrive later by the delay the line reports, plus half a clock period (the line's output is
    // held for one) and one sample (its steps are band-limited), and larger by the line's gain.
    using namespace circuit;
    Chorus c;
    Chorus::Pre pre;
    Chorus::Post post;
    c.prepare (internalRate);
    pre.prepare (internalRate);
    post.prepare (internalRate);
    c.setMode (1);
    c.setNoiseDb (-60.0);
    c.reset();
    const long warm = (long) (0.3 * internalRate), count = (long) (0.02 * internalRate), width = (long) (0.5e-3 * internalRate);
    std::vector<double> wet[2], ref, delay[2];
    for (long i = 0; i < warm + count; ++i)
    {
        const long n = i - warm;
        const double x = n >= 0 && n < width ? 0.05 * (1.0 - std::cos (2.0 * pi * (double) n / (double) width)) : 0.0;
        double out[2];
        c.process (x, x, out[0], out[1]);
        if (n < 0)
            continue;
        ref.push_back (post.process (pre.process (x)));
        for (int line = 0; line < 2; ++line)
        {
            wet[line].push_back (out[line] - x);
            delay[line].push_back (c.delaySeconds (line));
        }
    }
    for (int line = 0; line < 2; ++line)
    {
        // Lag of the best match, refined by a parabola through the correlation peak.
        auto correlate = [&] (long lag) { double sum = 0.0; for (long n = lag; n < count; ++n) sum += wet[line][(size_t) n] * ref[(size_t) (n - lag)]; return sum; };
        long best = 1;
        double peak = 0.0, energy = 0.0;
        for (long lag = 1; lag < (long) (8.0e-3 * internalRate); ++lag)
            if (const double v = correlate (lag); v > peak)
                peak = v, best = lag;
        const double left = correlate (best - 1), right = correlate (best + 1);
        const double lag = ((double) best + 0.5 * (left - right) / (left - 2.0 * peak + right)) / internalRate;
        for (double v : ref)
            energy += v * v;

        // The click's middle enters at width / 2 and is in transit for about `lag`: average the reported delay over that.
        double reported = 0.0;
        const long from = width / 2, to = std::min (count, from + best);
        for (long n = from; n < to; ++n)
            reported += delay[line][(size_t) n] / (double) (to - from);
        const double clockPeriod = reported / (0.5 * chorusStages), expected = reported + 0.5 * clockPeriod + 1.0 / internalRate;
        std::cout << "chorus line " << line << ": click delayed " << 1000.0 * lag << " ms, expected " << 1000.0 * expected
                  << " ms; level " << dB (peak / energy) << " dB re filters alone\n";
        CHECK (std::abs (lag - expected) < 3.0e-6);
        CHECK (std::abs (dB (peak / energy) - chorusLineGainDb) < 0.1);
    }
}

static void testChorusSaturation()
{
    // The delay chip is rated for 2.5 % distortion at 1.5 V rms in. Small signals pass with unit slope.
    const int n = 4096;
    std::complex<double> h[8] {};
    for (int i = 0; i < n; ++i)
    {
        const double phase = 2.0 * pi * (double) i / n, y = Chorus::saturate (1.5 * std::sqrt (2.0) * std::sin (phase));
        for (int k = 1; k < 8; ++k)
            h[k] += y * std::polar (1.0, -(double) k * phase);
    }
    double harmonics = 0.0;
    for (int k = 2; k < 8; ++k)
        harmonics += std::norm (h[k]);
    const double thd = 100.0 * std::sqrt (harmonics) / std::abs (h[1]);
    std::cout << "delay line distortion at 1.5 V rms: " << thd << " %\n";
    CHECK (std::abs (thd - 2.5) < 0.05);
    CHECK (std::abs (Chorus::saturate (1.0e-3) / 1.0e-3 - 1.0) < 1.0e-6);
}

// What the chorus hiss should measure at the output, in volts rms, averaged over an LFO cycle. Each line adds
// an independent 60 uV rms value per clock period, held for that period; what reaches the output is that
// staircase through the filter after the line. From ngspice's filter response and the clock's sweep.
static double predictedHissVolts()
{
    using namespace circuit;
    const auto rows = loadTable ("chorus_filter.txt");
    CHECK (rows.size() > 66);
    double predicted = 0.0;
    const int steps = 50;
    for (int s = 0; s < steps; ++s)
    {
        const double clock = 0.5 * chorusStages / (chorusDelayMin + (chorusDelayMax - chorusDelayMin) * (s + 0.5) / steps);
        auto density = [&] (size_t i)
        {
            const double x = pi * rows[i][0] / clock, sinc = std::sin (x) / x, gain = std::pow (10.0, rows[i][3] / 20.0);
            return 2.0 * chorusLineNoise * chorusLineNoise / clock * sinc * sinc * gain * gain;
        };
        for (size_t i = 1; i < rows.size(); ++i)
            predicted += 0.5 * (density (i) + density (i - 1)) * (rows[i][0] - rows[i - 1][0]) / steps;
    }
    return std::sqrt (predicted);
}

static void testChorusNoise()
{
    // Silent input, Chorus II, hiss at its datasheet level, measured over one LFO cycle.
    const double predicted = predictedHissVolts();

    Chorus c;
    c.prepare (internalRate);
    c.setMode (2);
    c.setNoiseDb (0.0);
    c.reset();
    const long settle = (long) (0.2 * internalRate), count = (long) std::round (internalRate / 0.8983);
    double sumL = 0.0, sumR = 0.0, cross = 0.0;
    for (long i = 0; i < settle + count; ++i)
    {
        double l = 0.0, r = 0.0;
        c.process (0.0, 0.0, l, r);
        if (i >= settle)
            sumL += l * l, sumR += r * r, cross += l * r;
    }
    const double rmsL = std::sqrt (sumL / (double) count), rmsR = std::sqrt (sumR / (double) count);
    std::cout << "chorus hiss: " << 1.0e6 * rmsL << " and " << 1.0e6 * rmsR << " uV rms, predicted " << 1.0e6 * predicted
              << " uV; left/right correlation " << cross / std::sqrt (sumL * sumR + 1.0e-300) << "\n";
    CHECK (std::abs (dB (rmsL / predicted)) < 1.0);
    CHECK (std::abs (dB (rmsR / predicted)) < 1.0);
    CHECK (std::abs (cross) < 0.05 * std::sqrt (sumL * sumR));   // the two lines hiss independently

    c.setNoiseDb (-60.0);   // the bottom of the control switches the hiss off altogether
    double off = 0.0;
    for (long i = 0; i < 5 * settle; ++i)   // long enough for the 11 Hz coupling after the lines to let go of the last of it
    {
        double l = 0.0, r = 0.0;
        c.process (0.0, 0.0, l, r);
        off = i > 4 * settle ? std::max (off, std::abs (l)) : off;
    }
    CHECK (off < 1.0e-9);
}

// ---- The plugin itself, rendered offline ----------------------------------------------------------------

static void testUnityWhenOpen()
{
    // Everything at its default: filter fully open, switch flat, chorus off. A tone passes at its own level,
    // and a click comes out later by the latency the plugin reports to the host.
    AntiphaseProcessor p;
    const auto out = render (p, sine (1000.0, 48000.0, 0.5, 0.25), 48000.0, 512);
    CHECK (out.left.size() == 24000);
    const double gain = toneDb (out.left, 1000.0, 48000.0, 0.25, 0.2);
    std::cout << "plugin, filter open, 1 kHz: " << gain << " dB; latency " << p.getLatencySamples() << " samples at 48 kHz\n";
    CHECK (std::abs (gain) < 0.1);
    CHECK (p.getLatencySamples() > 0);

    std::vector<float> click (4800, 0.0f);
    for (int i = 0; i <= 16; ++i)
        click[(size_t) (1000 + i)] = (float) (0.25 * (1.0 - std::cos (2.0 * pi * i / 16.0)));   // peak at sample 1008
    const auto late = render (p, click, 48000.0, 512);
    const auto peak = std::max_element (late.left.begin(), late.left.end()) - late.left.begin();
    CHECK (std::abs ((int) peak - 1008 - p.getLatencySamples()) <= 1);
}

static void testParametersWired()
{
    const double rate = 48000.0;
    auto tone = [&] (const char* id, double value, double hz, double amp)
    {
        AntiphaseProcessor p;
        set (p, id, value);
        return toneDb (render (p, sine (hz, rate, 0.6, amp), rate, 512).left, hz, rate, amp, 0.2);
    };

    // Cutoff 1 kHz: a 4 kHz tone is two octaves up a 24 dB/octave slope (stage corner 1132 Hz: -45 dB).
    const double cut = tone ("cutoff", 1000.0, 4000.0, 0.1);
    // Switch at 3: first-order high-pass at 719 Hz, so 100 Hz is down 17.2 dB. At 0: the bass boost ngspice gives.
    const double high = tone ("hpf", 3, 100.0, 0.1);
    const auto hpfTable = loadTable ("hpf.txt");
    CHECK (hpfTable.size() > 10);
    const double boostHz = hpfTable.size() > 10 ? hpfTable[10][0] : 31.6, boostDb = hpfTable.size() > 10 ? hpfTable[10][1] : 0.0;
    const double boost = tone ("hpf", 0, boostHz, 0.05);
    const double drive = tone ("drive", 12.0, 1000.0, 0.05), output = tone ("output", 6.0, 1000.0, 0.1);
    std::cout << "plugin controls: cutoff 1 kHz passes 4 kHz at " << cut << " dB; switch at 3 passes 100 Hz at " << high
              << " dB; switch at 0 passes " << boostHz << " Hz at " << boost << " dB (ngspice " << boostDb << "); drive +12 gives "
              << drive << " dB; output +6 gives " << output << " dB\n";
    CHECK (cut < -43.0 && cut > -47.0);
    CHECK (std::abs (high + 17.2) < 0.3);
    CHECK (std::abs (boost - boostDb) < 0.3);
    CHECK (std::abs (drive - 12.0) < 0.2);
    CHECK (std::abs (output - 6.0) < 0.1);

    // Chorus: off leaves both sides identical; on makes them differ.
    AntiphaseProcessor p;
    auto out = render (p, sine (440.0, rate, 0.5, 0.25), rate, 512);
    CHECK (out.left == out.right);
    set (p, "chorus", 1);
    out = render (p, sine (440.0, rate, 0.5, 0.25), rate, 512);
    std::vector<float> side (out.left.size());
    for (size_t i = 0; i < side.size(); ++i)
        side[i] = out.left[i] - out.right[i];
    CHECK (rms (side, side.size() / 2) > 0.02);

    // Chorus I+II: with the hiss off, a mono signal comes out changed, and no longer mono.
    AntiphaseProcessor both, plain;
    set (both, "chorus", 3);
    for (auto* q : { &both, &plain })
        set (*q, "noise", -60.0);
    out = render (both, sine (440.0, rate, 0.5, 0.25), rate, 512);
    const auto dry = render (plain, sine (440.0, rate, 0.5, 0.25), rate, 512);
    std::vector<float> wet (out.left.size());
    for (size_t i = 0; i < side.size(); ++i)
    {
        side[i] = out.left[i] - out.right[i];
        wet[i] = out.left[i] - dry.left[i];
    }
    CHECK (rms (side, side.size() / 2) > 0.02);
    CHECK (rms (wet, wet.size() / 2) > 0.02);

    // Hiss: silence in, Chorus II, control at +40 dB: a hundred times the datasheet level, over one LFO cycle.
    set (p, "chorus", 2);
    set (p, "noise", 40.0);
    out = render (p, std::vector<float> ((size_t) (1.4 * rate), 0.0f), rate, 512);
    const double expected = 100.0 * predictedHissVolts() / circuit::fullScaleVolts;
    const double hiss = rms (out.left, out.left.size() - (size_t) (rate / 0.8983));
    std::cout << "plugin hiss at +40 dB: " << dB (hiss) << " dB re full scale, predicted " << dB (expected) << "\n";
    CHECK (std::abs (dB (hiss / expected)) < 1.0);
    set (p, "noise", -60.0);
    out = render (p, std::vector<float> ((size_t) (0.5 * rate), 0.0f), rate, 512);
    CHECK (rms (out.left, out.left.size() / 2) < 1.0e-4);   // only the filter's own resistor noise is left
}

static void testBlockSizes()
{
    // The same audio whether the host hands it over in tidy blocks or in ones, sevens, nothing at all, and
    // far more than it said it would.
    const double rate = 48000.0;
    std::vector<float> in ((size_t) (0.4 * rate));
    for (size_t i = 0; i < in.size(); ++i)
        in[i] = (float) (0.2 * std::sin (0.031 * (double) i) + 0.2 * std::sin (0.37 * (double) i) + 0.1 * std::sin (1.9 * (double) i));
    auto run = [&] (const std::vector<int>& blocks)
    {
        AntiphaseProcessor p;
        set (p, "cutoff", 2000.0);
        set (p, "resonance", 0.7);
        set (p, "chorus", 1);
        return render (p, in, rate, 512, blocks);
    };
    const auto tidy = run ({}), ragged = run ({ 1, 0, 7, 8192, 64, 3, 0, 1000 });
    CHECK (ragged.left.size() == in.size() && allFinite (ragged));
    double worst = 0.0, differs = 0.0;
    for (size_t i = 0; i < std::min (tidy.left.size(), ragged.left.size()); ++i)
    {
        worst = std::max ({ worst, (double) std::abs (tidy.left[i] - ragged.left[i]), (double) std::abs (tidy.right[i] - ragged.right[i]) });
        differs = std::max (differs, (double) std::abs (tidy.left[i] - in[i]));
    }
    CHECK (worst < 1.0e-5);
    CHECK (differs > 0.05);   // and it is not simply the input coming back
}

static void testNonFiniteInput()
{
    // A host or an upstream plugin hands over NaN and infinities: they are treated as silence, and the
    // tone after them comes through as if nothing had happened.
    const double rate = 48000.0;
    auto in = sine (1000.0, rate, 0.6, 0.25);
    for (size_t i = 4000; i < 4100; ++i)
        in[i] = i % 3 == 0 ? std::numeric_limits<float>::quiet_NaN() : (i % 3 == 1 ? 1.0f : -1.0f) * std::numeric_limits<float>::infinity();
    AntiphaseProcessor p;
    set (p, "resonance", 0.5);
    set (p, "chorus", 2);
    const auto out = render (p, in, rate, 512);
    CHECK (allFinite (out));
    AntiphaseProcessor q;
    set (q, "resonance", 0.5);
    set (q, "chorus", 2);
    const auto clean = render (q, sine (1000.0, rate, 0.6, 0.25), rate, 512);
    CHECK (std::abs (toneDb (out.left, 1000.0, rate, 0.25, 0.1) - toneDb (clean.left, 1000.0, rate, 0.25, 0.1)) < 0.2);
    CHECK (toneDb (clean.left, 1000.0, rate, 0.25, 0.1) > -20.0);

    // The same with a burst a million times full scale: bounded while it lasts, and back to normal soon after.
    auto loud = sine (1000.0, rate, 0.6, 0.25);
    for (size_t i = 4000; i < 4100; ++i)
        loud[i] = i % 2 == 0 ? 1.0e6f : -0.5e6f;
    AntiphaseProcessor r;
    set (r, "resonance", 0.5);
    set (r, "chorus", 2);
    const auto survived = render (r, loud, rate, 512);
    CHECK (allFinite (survived));
    CHECK (*std::max_element (survived.left.begin(), survived.left.end()) < 40.0f);
    CHECK (std::abs (toneDb (survived.left, 1000.0, rate, 0.25, 0.1) - toneDb (clean.left, 1000.0, rate, 0.25, 0.1)) < 0.2);
}

static void testMonoLayouts()
{
    const double rate = 48000.0;
    for (int outs = 1; outs <= 2; ++outs)
    {
        AntiphaseProcessor p;
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (juce::AudioChannelSet::mono());
        layout.outputBuses.add (outs == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
        const bool accepted = p.setBusesLayout (layout);
        CHECK (accepted);
        if (! accepted)
            continue;
        auto out = render (p, sine (1000.0, rate, 0.5, 0.25), rate, 512);
        CHECK (out.left.size() == 24000 && allFinite (out));
        CHECK (std::abs (toneDb (out.left, 1000.0, rate, 0.25, 0.2)) < 0.1);
        CHECK (std::abs (toneDb (out.right, 1000.0, rate, 0.25, 0.2)) < 0.1);
        set (p, "chorus", 1);
        out = render (p, sine (1000.0, rate, 0.5, 0.25), rate, 512);
        CHECK (allFinite (out));
        CHECK (rms (out.left, 12000) > 0.1);
        CHECK (rms (out.right, 12000) > 0.1);   // a mono track goes to both sides, each with its own delay line
        CHECK ((out.left != out.right) == (outs == 2));
    }
    AntiphaseProcessor p;
    juce::AudioProcessor::BusesLayout downmix;
    downmix.inputBuses.add (juce::AudioChannelSet::stereo());
    downmix.outputBuses.add (juce::AudioChannelSet::mono());
    CHECK (! p.checkBusesLayoutSupported (downmix));
}

static void testParameterJumps()
{
    // Every control thrown somewhere else every 64 samples, Output left alone so that the bound means
    // something: the result stays finite and inside what the circuit can swing.
    const double rate = 48000.0;
    const int block = 64;
    AntiphaseProcessor p;
    for (const char* id : { "drive", "cutoff", "resonance", "hpf", "chorus", "noise", "channels", "filter", "overload", "overdrive", "overdriveGain", "overdriveTone", "overdriveVolume",
                            "overdriveMode", "overdrivePlace", "saturation", "saturationInput", "saturationAmount", "saturationCurve", "saturationClip", "saturationBands", "saturationPlace", "limiter", "ceiling",
                            "compressor", "compressorMode", "compressorKnee", "compressorThreshold", "compressorRatio", "compressorAttack", "compressorRelease", "compressorOutput", "compressorPlace" })
        if (p.apvts.getParameter (id) == nullptr)
        {
            CHECK (false);
            return;
        }
    p.setRateAndBufferSizeDetails (rate, block);
    p.prepareToPlay (rate, block);
    juce::MidiBuffer midi;
    uint32_t seed = 12345u;
    double peak = 0.0;
    bool finite = true;
    for (int n = 0; n < (int) (2.0 * rate) / block; ++n)
    {
        for (const char* id : { "drive", "cutoff", "resonance", "hpf", "chorus", "noise", "channels", "filter", "overload", "overdrive", "overdriveGain", "overdriveTone", "overdriveVolume",
                            "overdriveMode", "overdrivePlace", "saturation", "saturationInput", "saturationAmount", "saturationCurve", "saturationClip", "saturationBands", "saturationPlace", "limiter", "ceiling",
                            "compressor", "compressorMode", "compressorKnee", "compressorThreshold", "compressorRatio", "compressorAttack", "compressorRelease", "compressorOutput", "compressorPlace" })
        {
            seed = seed * 1664525u + 1013904223u;
            p.apvts.getParameter (id)->setValueNotifyingHost ((float) (seed >> 8) / 16777216.0f);
        }
        juce::AudioBuffer<float> buf (2, block);
        for (int i = 0; i < block; ++i)
            buf.setSample (0, i, (float) (0.5 * std::sin (2.0 * pi * 220.0 * (n * block + i) / rate))), buf.setSample (1, i, buf.getSample (0, i));
        p.processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
            {
                finite = finite && std::isfinite (buf.getSample (ch, i));
                peak = std::max (peak, (double) std::abs (buf.getSample (ch, i)));
            }
    }
    std::cout << "plugin with every control jumping: peak " << dB (peak) << " dB re full scale\n";
    CHECK (finite);
    CHECK (peak > 0.01 && peak < 40.0);   // 10 V buffers, the bass boost and both chorus lines on top
}

// With every block off the plugin is its input, as late as it says and otherwise the same: up to the circuit's rate and
// back without turning the phase at the top.
static void testPathIsClean()
{
    for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        AntiphaseProcessor p;
        set (p, "filterOn", 0);
        double worst = 0.0;
        for (double hz : { 100.0, 1000.0, 7000.0, 15000.0, 19000.0 })
        {
            const auto in = sine (hz, rate, 0.4, 0.25);
            const auto out = render (p, in, rate, 512).left;
            const auto late = (size_t) p.getLatencySamples();
            double off = 0.0;
            for (size_t i = (size_t) (0.1 * rate); i < (size_t) (0.3 * rate); ++i)
                off = std::max (off, (double) std::abs (out[i + late] - in[i]) / 0.25);
            worst = std::max (worst, off);
        }
        std::cout << "plugin with everything off at " << rate << " Hz, " << p.getLatencySamples() << " samples late: tones to 19 kHz within " << dB (worst) << " dB\n";
        CHECK (worst < 2.0e-3);
    }
}

static void testBypass()
{
    // A host that bypasses the plugin gets its input back as late as the plugin said its output would be, on
    // every output channel: straight after normal processing, for an empty block, and for one larger than announced.
    const double rate = 48000.0;
    for (int ins = 1; ins <= 2; ++ins)
    {
        AntiphaseProcessor p;
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (ins == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
        layout.outputBuses.add (juce::AudioChannelSet::stereo());
        const bool accepted = p.setBusesLayout (layout);
        CHECK (accepted);
        if (! accepted)
            continue;
        p.setRateAndBufferSizeDetails (rate, 256);
        p.prepareToPlay (rate, 256);
        const auto latency = (size_t) p.getLatencySamples();
        CHECK (latency > 0);
        const auto in = sine (1000.0, rate, 0.2, 0.25);
        juce::MidiBuffer midi;
        double worst = 0.0;
        size_t pos = 0, turn = 0;
        for (int n : { 256, 256, 256, 0, 1, 2000, 256, 0, 700 })
        {
            juce::AudioBuffer<float> buf (2, n);
            buf.clear();
            for (int ch = 0; ch < ins; ++ch)
                buf.copyFrom (ch, 0, in.data() + pos, n);
            if (turn++ < 2)
            {
                p.processBlock (buf, midi);
                pos += (size_t) n;
                continue;
            }
            p.processBlockBypassed (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                    worst = std::max (worst, (double) std::abs (buf.getSample (ch, i) - in[pos + (size_t) i - latency]));
            pos += (size_t) n;
        }
        std::cout << "plugin bypassed, " << ins << " in, 2 out: worst difference from the input " << latency << " samples earlier: " << worst << "\n";
        CHECK (worst < 1.0e-6);
    }
}

static void testParameterSweep()
{
    // A host hands over slider positions once per block. A sweep of the singing filter has to glide all the
    // same: no pitch step at the block edges, whether the blocks are 32 samples long or 2048.
    const double rate = 48000.0;
    double jumps[2] {};
    int which = 0;
    for (int block : { 32, 2048 })
    {
        AntiphaseProcessor p;
        set (p, "resonance", 1.0);
        set (p, "cutoff", 500.0);
        p.setRateAndBufferSizeDetails (rate, block);
        p.prepareToPlay (rate, block);
        juce::MidiBuffer midi;
        std::vector<float> y;
        const int settle = (int) (0.5 * rate), sweep = (int) rate;   // then two octaves in one second
        for (int pos = 0; pos < settle + sweep; pos += block)
        {
            set (p, "cutoff", 500.0 * std::pow (4.0, std::max (0, pos - settle) / (double) sweep));
            juce::AudioBuffer<float> buf (2, block);
            buf.clear();
            p.processBlock (buf, midi);
            y.insert (y.end(), buf.getReadPointer (0), buf.getReadPointer (0) + block);
        }
        // Largest change of pitch from one cycle to the next, in cents. A steady glide at this speed moves
        // 4.8 cents per cycle at 500 Hz and less higher up.
        double previous = -1.0, period = -1.0, worst = 0.0;
        for (size_t i = (size_t) settle; i < y.size(); ++i)
            if (y[i - 1] < 0.0f && y[i] >= 0.0f)
            {
                const double at = (double) (i - 1) + y[i - 1] / (y[i - 1] - y[i]);
                if (previous >= 0.0)
                {
                    if (period > 0.0)
                        worst = std::max (worst, std::abs (1200.0 * std::log2 (period / (at - previous))));
                    period = at - previous;
                }
                previous = at;
            }
        CHECK (period > 0.0 && std::abs (rate / period / 2000.0 - 1.0) < 0.1);   // it got to the top
        jumps[which++] = worst;
    }
    std::cout << "plugin, filter singing, cutoff swept two octaves a second: largest pitch step " << jumps[0]
              << " cents in blocks of 32, " << jumps[1] << " in blocks of 2048\n";
    CHECK (jumps[0] < 8.0);
    CHECK (jumps[1] < 8.0);
}

static juce::Component* findById (juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* hit = findById (*child, id))
            return hit;
    return nullptr;
}

static void testEditor()
{
    // The plugin's own panel: a control for every parameter, each moving the other, and something drawn.
    AntiphaseProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    CHECK (editor != nullptr);
    if (editor == nullptr)
        return;
    CHECK (dynamic_cast<juce::GenericAudioProcessorEditor*> (editor.get()) == nullptr);
    CHECK (editor->getWidth() >= 600 && editor->getHeight() >= 300);

    for (const char* id : { "drive", "cutoff", "resonance", "noise", "output", "delayTime", "delayNote", "delayRepeats", "delayLevel", "overload", "overdriveGain", "overdriveTone",
                            "overdriveVolume", "saturationInput", "saturationAmount", "saturationCurve", "saturationOutput", "ceiling",
                            "compressorThreshold", "compressorRatio", "compressorAttack", "compressorRelease", "compressorOutput" })
    {
        auto* slider = dynamic_cast<juce::Slider*> (findById (*editor, id));
        CHECK (slider != nullptr);
        if (slider == nullptr)
            continue;
        auto* parameter = p.apvts.getParameter (id);
        slider->setValue (parameter->convertFrom0to1 (0.3f), juce::sendNotificationSync);
        CHECK (std::abs (parameter->getValue() - 0.3f) < 0.01f);
        parameter->setValueNotifyingHost (0.7f);
        CHECK (std::abs (parameter->convertTo0to1 ((float) slider->getValue()) - 0.7f) < 0.01f);
    }
    for (const auto& [id, count] : { std::pair<const char*, int> { "hpf", 4 }, std::pair<const char*, int> { "chorus", 4 },
                                    std::pair<const char*, int> { "filter", 4 }, std::pair<const char*, int> { "channels", 2 },
                                    std::pair<const char*, int> { "delay", 2 }, std::pair<const char*, int> { "delaySync", 2 },
                                    std::pair<const char*, int> { "overdriveMode", 2 }, std::pair<const char*, int> { "overdrive", 2 },
                                    std::pair<const char*, int> { "autoGain", 2 }, std::pair<const char*, int> { "saturation", 2 },
                                    std::pair<const char*, int> { "saturationClip", 2 }, std::pair<const char*, int> { "saturationBands", 2 },
                                    std::pair<const char*, int> { "limiter", 3 }, std::pair<const char*, int> { "compressor", 2 },
                                    std::pair<const char*, int> { "compressorMode", 2 }, std::pair<const char*, int> { "compressorKnee", 2 } })
        for (int i = 0; i < count; ++i)
        {
            auto* button = dynamic_cast<juce::Button*> (findById (*editor, juce::String (id) + juce::String (i)));
            CHECK (button != nullptr);
            if (button == nullptr)
                continue;
            button->setToggleState (true, juce::sendNotificationSync);
            CHECK ((int) std::lround (p.apvts.getRawParameterValue (id)->load()) == i);
            set (p, id, (i + 1) % count);
            CHECK (! button->getToggleState());
        }

    // What the whole plugin puts out stands in the last row: its level, auto gain, the meter and the oscilloscope.
    {
        const auto bounds = [&] (const char* id)
        {
            auto* part = findById (*editor, id);
            CHECK (part != nullptr);
            return part != nullptr ? editor->getLocalArea (part, part->getLocalBounds()) : juce::Rectangle<int>();
        };
        const int above = std::max ({ bounds ("saturationAmount").getBottom(), bounds ("overdriveGain").getBottom(), bounds ("delayTime").getBottom(),
                                     bounds ("compressorThreshold").getBottom(), bounds ("reduction").getBottom() });
        for (const char* id : { "output", "autoGain0", "limiter0", "ceiling", "limiterTaken", "meter", "scope" })
        {
            CHECK (bounds (id).getY() > above);
            CHECK (editor->getLocalBounds().contains (bounds (id)));
        }
        CHECK (bounds ("scope").getWidth() > 500);
        CHECK (editor->getHeight() <= 900);   // a 14-inch laptop's screen has room for this under a host's title bar
    }

    // Every parameter's default survives being set and read back: Apple's validator warns when one does not.
    for (auto* parameter : p.getParameters())
    {
        const float normal = parameter->getDefaultValue();
        parameter->setValue (normal);
        if (! juce::exactlyEqual (parameter->getValue(), normal))
            std::cout << parameter->getName (40) << " reads back " << parameter->getValue() - normal << " off its default\n";
        CHECK (juce::exactlyEqual (parameter->getValue(), normal));
    }

    // The order strip: a box per block, dragged to another place, the others making room. The overdrive's box
    // moves among the other three's, whose own order is one parameter and its place another.
    set (p, "order", 0);
    auto* strip = findById (*editor, "order");
    CHECK (strip != nullptr && p.apvts.getParameter ("overdrivePlace") != nullptr);
    if (strip != nullptr && p.apvts.getParameter ("overdrivePlace") != nullptr)
    {
        set (p, "overdrivePlace", 0);
        const auto at = [strip] (int place) { return juce::Point<float> ((float) strip->getWidth() * (float) (2 * place + 1) / 12.0f, 0.5f * (float) strip->getHeight()); };
        const auto mouse = [&] (int place, int from, bool moved)
        {
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at (place), juce::ModifierKeys::leftButtonModifier,
                                     juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                     juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                                     strip, strip, juce::Time::getCurrentTime(), at (from), juce::Time::getCurrentTime(), 1, moved);
        };
        const auto drag = [&] (int from, int to)
        {
            strip->mouseDown (mouse (from, from, false));
            strip->mouseDrag (mouse (to, from, true));
            strip->mouseUp (mouse (to, from, true));
            return p.apvts.getParameter ("order")->getCurrentValueAsText() + ", overdrive " + p.apvts.getParameter ("overdrivePlace")->getCurrentValueAsText();
        };
        CHECK (drag (1, 3) == "Chorus > Delay > Filter, overdrive 1st");   // the filter from behind the overdrive to the back
        CHECK (drag (0, 2) == "Chorus > Delay > Filter, overdrive 3rd");   // the overdrive in between the delay and the filter
        CHECK (drag (3, 0) == "Filter > Chorus > Delay, overdrive 4th");   // the filter to the front: the overdrive is last now
        CHECK (drag (2, 2) == "Filter > Chorus > Delay, overdrive 4th");   // picked up and put back
        CHECK (drag (3, 1) == "Filter > Chorus > Delay, overdrive 2nd");
        CHECK (drag (1, 0) == "Filter > Chorus > Delay, overdrive 1st");
        const auto saturation = [&] { return p.apvts.getParameter ("saturationPlace") != nullptr ? p.apvts.getParameter ("saturationPlace")->getCurrentValueAsText() : juce::String(); };
        CHECK (saturation() == "5th");   // none of that has moved the fifth box
        CHECK (drag (4, 1) == "Filter > Chorus > Delay, overdrive 1st" && saturation() == "2nd");
        CHECK (drag (2, 4) == "Chorus > Delay > Filter, overdrive 1st" && saturation() == "2nd");
        CHECK (drag (0, 1) == "Chorus > Delay > Filter, overdrive 1st" && saturation() == "1st");   // the two change places
        CHECK (drag (4, 2) == "Filter > Chorus > Delay, overdrive 1st" && saturation() == "1st");
        CHECK (drag (0, 4) == "Filter > Chorus > Delay, overdrive 1st" && saturation() == "5th");

        const auto compressor = [&] { return p.apvts.getParameter ("compressorPlace") != nullptr ? p.apvts.getParameter ("compressorPlace")->getCurrentValueAsText() : juce::String(); };
        CHECK (compressor() == "6th");   // nor the sixth
        CHECK (drag (5, 0) == "Filter > Chorus > Delay, overdrive 1st" && saturation() == "5th" && compressor() == "1st");
        CHECK (drag (5, 1) == "Filter > Chorus > Delay, overdrive 1st" && saturation() == "1st" && compressor() == "1st");
        CHECK (drag (0, 5) == "Filter > Chorus > Delay, overdrive 1st" && saturation() == "1st" && compressor() == "6th");
        CHECK (drag (0, 4) == "Filter > Chorus > Delay, overdrive 1st" && saturation() == "5th" && compressor() == "6th");

        // A click on a box switches its block off and on. The chorus comes back in the mode it was in.
        const auto click = [&] (int place, const char* id)
        {
            strip->mouseDown (mouse (place, place, false));
            strip->mouseUp (mouse (place, place, false));
            return p.apvts.getParameter (id)->getCurrentValueAsText();
        };
        set (p, "chorus", 2);
        set (p, "delay", 0);
        CHECK (click (3, "delay") == "On");
        CHECK (click (3, "delay") == "Off");
        CHECK (click (2, "chorus") == "Off");
        CHECK (click (2, "chorus") == "II");
        CHECK (click (1, "filterOn") == "Off");
        CHECK (click (1, "filterOn") == "On");
        CHECK (click (0, "overdrive") == "On");
        CHECK (click (0, "overdrive") == "Off");
        CHECK (click (4, "saturation") == "On");
        CHECK (click (4, "saturation") == "Off");
        CHECK (click (5, "compressor") == "On");
        CHECK (click (5, "compressor") == "Off");
        CHECK (drag (0, 0) == "Filter > Chorus > Delay, overdrive 1st");   // a click moves nothing
        CHECK (drag (1, 3) == "Chorus > Delay > Filter, overdrive 1st");
        CHECK (p.apvts.getParameter ("filterOn")->getCurrentValueAsText() == "On");   // and carrying a box switches nothing
        CHECK (click (3, "filterOn") == "Off");   // the box goes with its block: the filter's is the last one now
        CHECK (click (3, "filterOn") == "On");
        CHECK (click (1, "chorus") == "Off");
        CHECK (click (1, "chorus") == "II");
        CHECK (p.apvts.getParameter ("delay")->getCurrentValueAsText() == "Off");
        set (p, "order", 0);
    }
    set (p, "delayTime", 300.0);
    CHECK (p.apvts.getParameter ("delayTime")->getCurrentValueAsText() == "300");

    // Values read the way a person would write them, in the host's list as on the panel.
    set (p, "cutoff", 1250.0);
    CHECK (p.apvts.getParameter ("cutoff")->getCurrentValueAsText() == "1.25 kHz");
    set (p, "cutoff", 440.0);
    CHECK (p.apvts.getParameter ("cutoff")->getCurrentValueAsText() == "440 Hz");
    set (p, "output", 6.0);
    CHECK (p.apvts.getParameter ("output")->getCurrentValueAsText() == "+6.0");
    CHECK (std::abs (p.apvts.getParameter ("cutoff")->getValueForText ("2.5 kHz") - p.apvts.getParameter ("cutoff")->convertTo0to1 (2500.0f)) < 1.0e-4f);

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
    std::set<juce::uint32> colours;
    for (int y = 0; y < image.getHeight(); y += 7)
        for (int x = 0; x < image.getWidth(); x += 7)
            colours.insert (image.getPixelAt (x, y).getARGB());
    CHECK (colours.size() > 50);
}

// The filter block switched off is a wire: no cut and no singing, whatever its knobs say.
static void testFilterOff()
{
    const double rate = 48000.0;
    AntiphaseProcessor p;
    auto* on = p.apvts.getParameter ("filterOn");
    CHECK (on != nullptr);
    if (on == nullptr)
        return;
    CHECK (on->getCurrentValueAsText() == "On");
    set (p, "cutoff", 200.0);
    set (p, "resonance", 1.0);
    set (p, "drive", 12.0);
    const std::vector<float> silence ((size_t) (0.5 * rate), 0.0f);
    auto out = render (p, silence, rate, 512);
    CHECK (rms (out.left, out.left.size() / 2) > 0.01);   // on, it sings
    set (p, "filterOn", 0);
    out = render (p, silence, rate, 512);
    CHECK (rms (out.left, 0) < 1.0e-6);
    out = render (p, sine (5000.0, rate, 0.5, 0.1), rate, 512);
    CHECK (std::abs (toneDb (out.left, 5000.0, rate, 0.1, 0.2)) < 0.1);
    // On again while it plays: the filter starts from rest, as a twin does that was never off.
    AntiphaseProcessor twin;
    for (auto* q : { &p, &twin })
    {
        set (*q, "cutoff", 2000.0);
        set (*q, "resonance", 0.3);
        set (*q, "drive", 0.0);
        set (*q, "filterOn", 0);
        render (*q, silence, rate, 512);
    }
    set (p, "filterOn", 1);
    set (p, "filterOn", 0);
    set (p, "filterOn", 1);
    set (twin, "filterOn", 1);
    const auto tone = sine (300.0, rate, 0.3, 0.2);
    out = render (p, tone, rate, 512, {}, false);
    const auto same = render (twin, tone, rate, 512, {}, false);
    CHECK (rms (out.left, 0) > 0.05);
    for (size_t i = 0; i < out.left.size(); i += 97)
        CHECK (std::abs (out.left[i] - same.left[i]) < 1.0e-4f);
}

// The second filter behind the same controls: the FILTER switch swaps the low-pass and nothing else.
// The overdrive inside the plugin: the factory's gain checks through the plugin's own controls, a wire while
// off, where it stands among the other blocks, channels apart, and input that is not audio.
static void testOverdriveInPlugin()
{
    const double rate = 48000.0;
    {
        AntiphaseProcessor p;
        for (const char* id : { "overdrive", "overdriveGain", "overdriveTone", "overdriveVolume", "overdriveMode", "overdrivePlace" })
            if (p.apvts.getParameter (id) == nullptr)
            {
                CHECK (false);
                return;
            }
        CHECK (p.apvts.getParameter ("overdrive")->getCurrentValueAsText() == "Off");
    }
    const auto with = [] (AntiphaseProcessor& p, double mode, double gain, double tone, double volume)
    {
        set (p, "overdrive", 1);
        set (p, "overdriveMode", mode);
        set (p, "overdriveGain", gain);
        set (p, "overdriveTone", tone);
        set (p, "overdriveVolume", volume);
    };

    // A full-scale sample is a volt at the pedal's INPUT. The factory's checks, 1 and 2 kHz at -60 dBm, come out
    // of the plugin as they come out of the netlist, at both of the circuit's rates.
    const auto factory = loadTable ("od2_factory.txt");   // TURBO, DRIVE, TONE, LEVEL, hertz, dBm at OUTPUT
    CHECK (factory.size() == 6);
    const double amp = 0.775e-3 * std::sqrt (2.0) / circuit::odFullScaleVolts;
    for (double hostRate : { 48000.0, 44100.0 })
    {
        double furthest = 0.0;
        for (const auto& r : factory)
        {
            AntiphaseProcessor p;
            with (p, r[0], r[1], r[2], r[3]);
            set (p, "filterOn", 0);
            const double got = toneDb (render (p, sine (r[4], hostRate, 0.6, amp), hostRate, 512).left, r[4], hostRate, amp, 0.2) - circuit::odMakeupDb;
            if (hostRate < 48000.0)
                std::cout << "plugin overdrive, " << (r[0] > 0.5 ? "hard" : "soft") << ", gain " << r[1] << ", tone " << r[2] << ", " << r[4] << " Hz at -60 dBm: "
                          << got << " dB; ngspice " << r[5] + 60.0 << "\n";
            CHECK (std::abs (got - (r[5] + 60.0)) < 0.2);
            furthest = std::max (furthest, std::abs (got - (r[5] + 60.0)));
        }
        std::cout << "plugin overdrive, the six factory checks at " << hostRate << " Hz: within " << furthest << " dB of ngspice\n";
    }
    {   // LEVEL at its minimum: nothing, as the factory checks
        AntiphaseProcessor p;
        with (p, 1, 1.0, 0.5, 0.0);
        CHECK (rms (render (p, sine (1000.0, rate, 0.3, 0.25), rate, 512).left, 0) < 1.0e-4);
    }
    {   // Off, it is a wire, whatever its knobs say and wherever it stands.
        AntiphaseProcessor plain, off;
        with (off, 1, 1.0, 0.2, 1.0);
        set (off, "overdrivePlace", 2);
        set (off, "overdrive", 0);
        const auto in = sine (220.0, rate, 0.3, 0.4);
        CHECK (render (plain, in, rate, 512).left == render (off, in, rate, 512).left);
    }

    {   // Switched off while it is driven hard, it keeps nothing of that for when it is switched on again.
        AntiphaseProcessor p;
        with (p, 1, 1.0, 0.5, 1.0);
        set (p, "filterOn", 0);
        render (p, sine (220.0, rate, 0.3, 0.5), rate, 512);
        set (p, "overdrive", 0);
        const std::vector<float> silence (4800, 0.0f);
        render (p, silence, rate, 512, {}, false);
        set (p, "overdrive", 1);
        const auto after = render (p, silence, rate, 512, {}, false).left;
        float peak = 0.0f;
        for (float x : after)
            peak = std::max (peak, std::abs (x));
        std::cout << "plugin overdrive, switched on again in silence: peak " << peak << " of full scale\n";
        CHECK (peak < 1.0e-4f);
    }
    {   // A full-scale sample is the same volt at its INPUT on either side of the filter block, where the plugin
        // counts in volts of its own: with the filter switched off, first and last are the same thing.
        std::vector<float> out[2];
        for (int place : { 0, 3 })
        {
            AntiphaseProcessor p;
            with (p, 0, 0.8, 0.5, 1.0);
            set (p, "filterOn", 0);
            set (p, "overdrivePlace", place);
            out[place / 3] = render (p, sine (220.0, rate, 0.3, 0.3), rate, 512).left;
        }
        std::vector<float> apart (out[0].size());
        for (size_t i = 0; i < apart.size(); ++i)
            apart[i] = out[0][i] - out[1][i];
        std::cout << "plugin overdrive, first against last with the filter off: " << dB (rms (apart, 0) / rms (out[0], 0)) << " dB of the signal apart\n";
        CHECK (rms (apart, 0) < 1.0e-5 * rms (out[0], 0));
    }

    // Where it stands: a 110 Hz tone, hard, and the filter shut down to 300 Hz. In front of the filter its
    // harmonics are filtered away; behind the filter they are not. The ninth is at 990 Hz.
    const auto ninth = [&] (int order, int place)
    {
        AntiphaseProcessor p;
        with (p, 1, 1.0, 0.5, 1.0);
        set (p, "cutoff", 300.0);
        set (p, "order", order);
        set (p, "overdrivePlace", place);
        return toneDb (render (p, sine (110.0, rate, 0.6, 0.1), rate, 512).left, 990.0, rate, 1.0, 0.2);
    };
    const double front = ninth (0, 0), behind = ninth (0, 1), last = ninth (0, 3), beforeFilter = ninth (2, 1), afterFilter = ninth (2, 2);
    std::cout << "plugin overdrive, hard, 110 Hz, filter at 300 Hz, ninth harmonic: " << front << " dB re full scale in front of the filter, " << behind << " behind it, "
              << last << " at the end; with the chorus first, " << beforeFilter << " second and " << afterFilter << " third\n";
    CHECK (behind > front + 20.0 && std::abs (last - behind) < 1.0);
    CHECK (afterFilter > beforeFilter + 20.0);

    {   // Channels: one unit twice, or two inside their tolerances
        AntiphaseProcessor p;
        with (p, 0, 0.5, 0.5, 1.0);
        set (p, "filterOn", 0);
        auto out = render (p, sine (1000.0, rate, 0.4, 0.05), rate, 512);
        CHECK (out.left == out.right && rms (out.left, out.left.size() / 2) > 0.01);
        set (p, "channels", 1);
        out = render (p, sine (1000.0, rate, 0.4, 0.05), rate, 512);
        std::vector<float> side (out.left.size());
        for (size_t i = 0; i < side.size(); ++i)
            side[i] = out.left[i] - out.right[i];
        std::cout << "plugin overdrive, channels apart: left and right differ by " << dB (rms (side, side.size() / 2) / rms (out.left, out.left.size() / 2)) << " dB of the signal\n";
        CHECK (rms (side, side.size() / 2) > 1.0e-3 * rms (out.left, out.left.size() / 2));
    }

    // Input that is not audio, wherever the pedal stands: afterwards it plays as if nothing had happened.
    const auto clean = sine (220.0, rate, 0.6, 0.2);
    auto bad = clean, worst = clean;
    bad[40] = std::numeric_limits<float>::quiet_NaN();
    bad[41] = std::numeric_limits<float>::infinity();
    bad[42] = -std::numeric_limits<float>::infinity();
    bad[100] = 1.0e30f;
    bad[101] = -1.0e30f;
    for (size_t i = 300; i < 340; ++i)
        bad[i] = 1.0e30f;
    worst[200] = std::numeric_limits<float>::max();   // overflows on the way in: the plugin may start over, it may not get stuck
    worst[201] = -std::numeric_limits<float>::max();
    for (int order = 0; order < 6; ++order)
        for (int place = 0; place < 4; ++place)
        {
            double level[3] {};
            int which = 0;
            for (const std::vector<float>* in : { &clean, (const std::vector<float>*) &bad, (const std::vector<float>*) &worst })
            {
                AntiphaseProcessor p;
                with (p, 1, 1.0, 0.5, 1.0);
                set (p, "order", order);
                set (p, "overdrivePlace", place);
                const auto out = render (p, *in, rate, 128);
                CHECK (allFinite (out));
                level[which++] = dB (rms (out.left, out.left.size() - (size_t) (0.15 * rate)) + 1.0e-12);
            }
            if (std::abs (level[1] - level[0]) >= 0.5 || std::abs (level[2] - level[0]) >= 0.5)
                std::cout << "overdrive, bad input, order " << order << ", place " << place << ": " << level[0] << ", " << level[1] << ", " << level[2] << " dB re full scale\n";
            CHECK (std::abs (level[1] - level[0]) < 0.5 && std::abs (level[2] - level[0]) < 0.5);
        }
}

static void testFilterSwitch()
{
    using namespace circuit;
    const double rate = 48000.0;
    AntiphaseProcessor p;
    auto* filter = p.apvts.getParameter ("filter");
    CHECK (filter != nullptr);
    if (filter == nullptr)
        return;
    CHECK (filter->getCurrentValueAsText() == "OTA");
    set (p, "filter", 1);
    CHECK (filter->getCurrentValueAsText() == "Ladder");
    set (p, "filter", 2);
    CHECK (filter->getCurrentValueAsText() == "Current");
    set (p, "filter", 1);

    // Open, the ladder passes a quiet tone at its own level, as the first filter does.
    const double unity = std::abs (Ladder::response (1000.0, 40000.0, 0.0));
    auto out = render (p, sine (1000.0, rate, 0.6, 0.05), rate, 512);
    const double open = toneDb (out.left, 1000.0, rate, 0.05, 0.2);
    CHECK (std::abs (open) < 0.1);

    // Closed down to 1 kHz with some resonance it follows the ladder's formula, the switch stage after it.
    set (p, "cutoff", 1000.0);
    set (p, "resonance", 0.5);
    double worst = 0.0;
    for (double hz : { 200.0, 1000.0, 1100.0, 4000.0 })
    {
        out = render (p, sine (hz, rate, 0.6, 0.05), rate, 512);
        const double expected = dB (std::abs (Ladder::response (hz, 1000.0, 0.5) * Hpf::response (1, hz)) / unity);
        worst = std::max (worst, std::abs (toneDb (out.left, hz, rate, 0.05, 0.2) - expected));
    }
    CHECK (worst < 0.3);

    // Resonance at maximum, no input: it sings at the dial's pitch where the factory tunes it, at the swing
    // ngspice gives the board, whatever rate the host runs at.
    const auto ref = loadTable ("ladder_selfosc.txt");
    CHECK (ref.size() == 12);
    const double expected = ref.size() == 12 ? ref[2][3] / (ladderSourceVolts * unity) : 1.0;   // peak to peak, digital full scale = 1
    double cents = 0.0, level = 0.0;
    for (double hostRate : { 44100.0, 48000.0, 96000.0 })
    {
        AntiphaseProcessor q;
        set (q, "filter", 1);
        set (q, "cutoff", 440.0);
        set (q, "resonance", 1.0);
        out = render (q, std::vector<float> ((size_t) (1.2 * hostRate), 0.0f), hostRate, 512);
        const auto from = (size_t) (0.8 * hostRate);
        const auto [lo, hi] = std::minmax_element (out.left.begin() + (long) from, out.left.end());
        cents = std::max (cents, std::abs (1200.0 * std::log2 (std::max (pitchHz (out.left, from, hostRate), 1.0) / 440.0)));
        level = std::max (level, std::abs (dB ((*hi - *lo) / expected)));
        CHECK (cents < 3.0);
        CHECK (level < 0.3);
    }
    // Cutoff left fully open, Resonance up: the ladder sings near 40 kHz. What the plugin's own down-sampling
    // leaves of that at the output is printed for the scorecard; the check is only that it stays in bounds.
    std::cout << "ladder singing with Cutoff fully open, peak at the output:";
    for (double hostRate : { 44100.0, 48000.0, 96000.0 })
    {
        AntiphaseProcessor q;
        set (q, "filter", 1);
        set (q, "resonance", 1.0);
        out = render (q, std::vector<float> ((size_t) (2.0 * hostRate), 0.0f), hostRate, 512);
        float peak = 0.0f;
        for (auto i = (size_t) hostRate; i < out.left.size(); ++i)
            peak = std::max (peak, std::abs (out.left[i]));
        std::cout << " " << dB (peak) << " dB re full scale at " << hostRate << " Hz;";
        CHECK (allFinite (out) && peak < 1.0f);
    }
    std::cout << "\n";
    std::cout << "plugin with the ladder: open, 1 kHz passes at " << open << " dB; at 1 kHz with resonance, worst " << worst
              << " dB from the formula; sings at 440 Hz within " << cents << " cents, peaks " << dB (0.5 * expected) << " dB re full scale ("
              << level << " dB from ngspice), the worst of three host rates\n";

    // Channels apart leans the ladder's pitch the same 10 cents either way.
    AntiphaseProcessor r;
    set (r, "filter", 1);
    set (r, "cutoff", 880.0);
    set (r, "resonance", 1.0);
    set (r, "channels", 1);
    out = render (r, std::vector<float> ((size_t) (1.2 * rate), 0.0f), rate, 512);
    const auto from = (size_t) (0.8 * rate);
    const double apart = 1200.0 * std::log2 (std::max (pitchHz (out.left, from, rate), 1.0) / std::max (pitchHz (out.right, from, rate), 1.0));
    CHECK (std::abs (apart - 20.0) < 0.6);

    // The third: open it passes a quiet tone at its own level, half closed it follows its formula, and right up it sings.
    {
        using namespace current;
        AntiphaseProcessor q;
        set (q, "filter", 2);
        const double whole = std::abs (Current::response (1000.0, 40000.0, 0.0));
        const double flat = toneDb (render (q, sine (1000.0, rate, 0.6, 0.05), rate, 512).left, 1000.0, rate, 0.05, 0.2);
        set (q, "cutoff", 1000.0);
        set (q, "resonance", 0.6);
        double off = 0.0;
        for (double hz : { 200.0, 1000.0, 1100.0, 4000.0 })
        {
            const double wanted = dB (std::abs (Current::response (hz, 1000.0, Current::siemens (0.6)) * Hpf::response (1, hz)) / whole);
            off = std::max (off, std::abs (toneDb (render (q, sine (hz, rate, 0.6, 0.02), rate, 512).left, hz, rate, 0.02, 0.2) - wanted));
        }
        set (q, "cutoff", 440.0);
        set (q, "resonance", 1.0);
        const auto alone = render (q, std::vector<float> ((size_t) (1.2 * rate), 0.0f), rate, 512);
        const auto start = (size_t) (0.8 * rate);
        const auto [lo, hi] = std::minmax_element (alone.left.begin() + (long) start, alone.left.end());
        const double sharp = 1200.0 * std::log2 (std::max (pitchHz (alone.left, start, rate), 1.0) / 440.0);
        // Drive runs into the mixer's amplifier: at 24 dB a full-scale tone comes out as no more than that can give.
        set (q, "resonance", 0.0);
        set (q, "cutoff", 40000.0);
        set (q, "drive", 24.0);
        const auto hot = render (q, sine (100.0, rate, 0.5, 1.0), rate, 512);
        const double driven = dB (rms (hot.left, hot.left.size() / 2)), most = dB (current::twoVt / (0.5 * sawVolts));
        std::cout << "plugin with the current filter: open " << flat << " dB; half closed, worst " << off << " dB; sings " << sharp << " cents off at "
                  << dB (0.5 * (*hi - *lo)) << " dB re full scale; driven " << driven << " dB rms of " << most << " at most\n";
        CHECK (std::abs (flat) < 0.1);
        CHECK (off < 0.3);
        CHECK (std::abs (sharp) < 6.0 && *hi - *lo > 0.1);
        CHECK (driven > most - 3.0 && driven < most + 0.5);
    }

    // The fourth, the same: and what it was made for, a loud tone that takes the resonance away again.
    {
        AntiphaseProcessor q;
        set (q, "filter", 3);
        CHECK (q.apvts.getParameter ("filter")->getCurrentValueAsText() == "Two-pole");
        const double whole = std::abs (TwoPole::response (false, 1000.0, 40000.0, 0.0));
        const double flat = toneDb (render (q, sine (1000.0, rate, 0.6, 0.05), rate, 512).left, 1000.0, rate, 0.05, 0.2);
        set (q, "cutoff", 1000.0);
        set (q, "resonance", 0.5);
        double off = 0.0;
        for (double hz : { 200.0, 1000.0, 1100.0, 4000.0 })
        {
            const double wanted = dB (std::abs (TwoPole::response (false, hz, 1000.0 * twopole::tuning, 0.5) * Hpf::response (1, hz)) / whole);
            off = std::max (off, std::abs (toneDb (render (q, sine (hz, rate, 0.6, 0.02), rate, 512).left, hz, rate, 0.02, 0.2) - wanted));
        }
        set (q, "resonance", 0.65);
        double peaks[2];
        for (int loud = 0; loud < 2; ++loud)
        {
            const double amplitude = loud ? 1.0 : 0.01;
            peaks[loud] = toneDb (render (q, sine (1111.0, rate, 0.6, amplitude), rate, 512).left, 1111.0, rate, amplitude, 0.2);
        }
        set (q, "cutoff", 440.0);
        set (q, "resonance", 1.0);
        const auto alone = render (q, std::vector<float> ((size_t) (1.2 * rate), 0.0f), rate, 512);
        const auto start = (size_t) (0.8 * rate);
        const auto [lo, hi] = std::minmax_element (alone.left.begin() + (long) start, alone.left.end());
        const double sharp = 1200.0 * std::log2 (std::max (pitchHz (alone.left, start, rate), 1.0) / 440.0);
        std::cout << "plugin with the two-pole filter: open " << flat << " dB; half closed, worst " << off << " dB; at 6.5 its peak is " << peaks[0]
                  << " dB for a quiet tone, " << peaks[1] << " for a loud one; sings " << sharp << " cents off at " << dB (0.5 * (*hi - *lo)) << " dB re full scale\n";
        CHECK (std::abs (flat) < 0.1);
        CHECK (off < 0.3);
        CHECK (peaks[0] > 15.0 && peaks[1] < peaks[0] - 8.0);
        CHECK (std::abs (sharp) < 5.0 && *hi - *lo > 1.0);
    }

    // Switched over while it runs, the other filter starts from rest and carries on with the signal.
    AntiphaseProcessor t;
    set (t, "cutoff", 2000.0);
    set (t, "resonance", 0.6);
    t.setRateAndBufferSizeDetails (rate, 256);
    t.prepareToPlay (rate, 256);
    juce::MidiBuffer midi;
    double peak = 0.0, after = 0.0;
    bool finite = true;
    for (int n = 0; n < 150; ++n)
    {
        if (n == 50 || n == 75 || n == 100 || n == 125)
            set (t, "filter", n == 50 ? 1 : n == 75 ? 2 : n == 100 ? 3 : 0);
        juce::AudioBuffer<float> buf (2, 256);
        for (int i = 0; i < 256; ++i)
            buf.setSample (0, i, (float) (0.25 * std::sin (2.0 * pi * 220.0 * (n * 256 + i) / rate))), buf.setSample (1, i, buf.getSample (0, i));
        t.processBlock (buf, midi);
        for (int i = 0; i < 256; ++i)
        {
            finite = finite && std::isfinite (buf.getSample (0, i));
            peak = std::max (peak, (double) std::abs (buf.getSample (0, i)));
            after = n >= 75 && n < 100 ? std::max (after, (double) std::abs (buf.getSample (0, i))) : after;
        }
    }
    CHECK (finite);
    CHECK (peak < 2.0);
    CHECK (after > 0.05 && after < 1.0);
}

// Channels apart: left and right as two units instead of one twice, each inside what a technician accepts.
// Left has the small capacitors (everything a little higher and shorter), right the large ones.
// The loop inside the plugin: one knob, there for the ladder only.
static void testOverloadInPlugin()
{
    using namespace circuit;
    const double rate = 48000.0;
    {
        AntiphaseProcessor p;
        auto* knob = p.apvts.getParameter ("overload");
        CHECK (knob != nullptr);
        if (knob == nullptr)
            return;
        CHECK (knob->getCurrentValueAsText() == "0");   // a new instance, and a session from before the knob, have it off
    }
    // A full-scale 110 Hz tone is one of the instrument's oscillators at full level (1.75 V).
    const auto note = sine (110.0, rate, 0.8, 1.0);
    const auto played = [&] (int filter, double amount)
    {
        AntiphaseProcessor p;
        set (p, "filter", filter);
        set (p, "cutoff", 1000.0);
        set (p, "overload", amount);
        return render (p, note, rate, 512).left;
    };
    // On the first filter the knob is not connected to anything.
    CHECK (played (0, 0.7) == played (0, 0.0));
    // On the ladder at 0.7 the note comes out bigger and thicker: by 3.8 dB at its fundamental on the ngspice board.
    const auto dry = played (1, 0.0), thick = played (1, 0.7);
    const double raised = toneDb (thick, 110.0, rate, 1.0, 0.3) - toneDb (dry, 110.0, rate, 1.0, 0.3);
    const double third[2] = { toneDb (dry, 330.0, rate, 1.0, 0.3), toneDb (thick, 330.0, rate, 1.0, 0.3) };
    std::cout << "plugin, ladder at 1 kHz, a full-level 110 Hz note: overload at 70 % raises it by " << raised << " dB, its third harmonic from " << third[0] << " to " << third[1] << " dB\n";
    CHECK (raised > 3.3 && raised < 4.3);
    CHECK (third[1] > third[0] + 3.0);

    // All the way up and nothing played: the loop sings its own low note (58.5 Hz and -3.35 to 6.02 V with the
    // dial at 2 kHz on the ngspice board), and goes on doing so. Back at zero there is silence again.
    {
        AntiphaseProcessor p;
        set (p, "filter", 1);
        set (p, "cutoff", 2000.0);
        set (p, "overload", 1.0);
        const std::vector<float> silence ((size_t) (10.0 * rate), 0.0f);
        const auto out = render (p, silence, rate, 512);
        const auto from = (size_t) (9.0 * rate);
        const auto [lo, hi] = std::minmax_element (out.left.begin() + (long) from, out.left.end());
        const double hz = pitchHz (out.left, from, rate);
        const double expected = (6.02191 + 3.34848) / (ladderSourceVolts * std::abs (Ladder::response (1000.0, 40000.0, 0.0))) * std::abs (Hpf::response (1, 58.5));
        std::cout << "plugin, ladder at 2 kHz, overload full, no input: after ten seconds it sings at " << hz << " Hz, " << *lo << " to " << *hi
                  << " of full scale (ngspice's swing comes to " << expected << ")\n";
        CHECK (allFinite (out));
        CHECK (std::abs (1200.0 * std::log2 (std::max (hz, 1.0) / 58.5889)) < 35.0);
        CHECK (std::abs (dB ((*hi - *lo) / expected)) < 0.5);
        // Unplugged, the note is gone at once. Its lopsided swing had shifted the filter's output by a volt, and
        // the coupling capacitor behind it takes its 0.2 s over and over to forget that: a slow slide with no tone
        // in it, and after two seconds silence.
        set (p, "overload", 0.0);
        const auto after = render (p, std::vector<float> ((size_t) (2.5 * rate), 0.0f), rate, 512, {}, false);
        const std::vector<float> soon (after.left.begin() + (long) (0.1 * rate), after.left.begin() + (long) (0.6 * rate));
        const auto [low, high] = std::minmax_element (soon.begin(), soon.end());
        const double left = rms (after.left, (size_t) (2.0 * rate));
        std::cout << "  back at zero: over the next half second it slides from " << *low << " to " << *high << " of full scale without crossing zero, and after two seconds "
                  << dB (left) << " dB re full scale is left\n";
        CHECK (pitchHz (soon, 0, rate) == 0.0 && *high - *low < 0.6 && left < 1.0e-4);
    }

    // Numbers that are not sound, in every order of the chain, the loop near where it starts to sing: a second
    // later it plays what it plays without them.
    std::vector<float> clean ((size_t) (1.5 * rate), 0.0f);
    for (size_t i = 0; i < clean.size(); ++i)
        clean[i] = (float) (0.5 * std::sin (2.0 * pi * 110.0 * (double) i / rate));
    auto bad = clean;
    bad[40] = std::numeric_limits<float>::quiet_NaN();
    bad[41] = std::numeric_limits<float>::infinity();
    bad[42] = -std::numeric_limits<float>::infinity();
    for (size_t i = 300; i < 340; ++i)
        bad[i] = 1.0e30f;
    auto worst = clean;
    worst[200] = std::numeric_limits<float>::max();   // overflows on the way in: the plugin may start over, it may not get stuck
    worst[201] = -std::numeric_limits<float>::max();
    for (int order = 0; order < 6; ++order)
    {
        std::vector<float> ran[3];
        int which = 0;
        for (const auto* in : { &clean, &bad, &worst })
        {
            AntiphaseProcessor p;
            set (p, "filter", 1);
            set (p, "cutoff", 1000.0);
            set (p, "overload", 0.8);
            set (p, "chorus", 1);
            set (p, "delay", 1);
            set (p, "noise", -60.0);
            set (p, "order", order);
            const auto out = render (p, *in, rate, 128);
            CHECK (allFinite (out));
            ran[which++] = out.left;
        }
        const auto from = (size_t) (1.2 * rate);
        double off = 0.0;
        for (size_t i = from; i < ran[0].size(); ++i)
            off += std::pow ((double) ran[1][i] - (double) ran[0][i], 2.0);
        off = dB (std::sqrt (off / (double) (ran[0].size() - from)) + 1.0e-12) - dB (rms (ran[0], from));
        const double stuck = dB (rms (ran[2], from) / rms (ran[0], from));
        std::cout << "bad input with the loop in, order " << order << ": 1.2 s later the run differs from a clean one by " << off
                  << " dB of what is played; after an overflow it plays at " << stuck << " dB of it\n";
        CHECK (off < -30.0);
        CHECK (std::abs (stuck) < 1.0);
    }
}

static void testChannelsApart()
{
    using namespace circuit;
    const double rate = 48000.0;
    const auto from = (size_t) (0.4 * rate);

    // The filter's pitch: the service manual accepts 10 cents either side of the target after trimming.
    AntiphaseProcessor p;
    set (p, "cutoff", 1000.0);
    set (p, "resonance", 1.0);
    set (p, "channels", 1);
    auto out = render (p, std::vector<float> ((size_t) (1.0 * rate), 0.0f), rate, 512);
    const double up = 1200.0 * std::log2 (std::max (pitchHz (out.left, from, rate), 1.0) / 1000.0);
    const double down = 1200.0 * std::log2 (std::max (pitchHz (out.right, from, rate), 1.0) / 1000.0);
    CHECK (std::abs (up - 10.0) < 0.3 && std::abs (down + 10.0) < 0.3);

    // The switch after the filter: every capacitor 5 % small on the left, 5 % large on the right. Well below
    // the 720 Hz corner the level follows the capacitor.
    AntiphaseProcessor q;
    set (q, "hpf", 3);
    set (q, "channels", 1);
    out = render (q, sine (100.0, rate, 0.6, 0.1), rate, 512);
    const double tilt = toneDb (out.left, 100.0, rate, 0.1, 0.2) - toneDb (out.right, 100.0, rate, 0.1, 0.2);
    CHECK (std::abs (tilt - dB (0.95 / 1.05)) < 0.05);

    // The chorus: each delay line has its own clock, and the clock's timing capacitor sets the delay.
    AntiphaseProcessor r;
    set (r, "chorus", 1);
    set (r, "channels", 1);
    render (r, std::vector<float> ((size_t) (0.3 * rate), 0.0f), rate, 512);
    const double left = r.chorusDelayMs[0].load(), right = r.chorusDelayMs[1].load(), middle = 2000.0 * Chorus::delayAt (0.0);
    CHECK (std::abs (left / 0.95 + right / 1.05 - middle) < 1.0e-3);
    CHECK (std::abs (left + right - middle) > 0.01);
    std::cout << "channels apart: filter pitch " << up << " and " << down << " cents; 100 Hz through switch position 3 differs by "
              << tilt << " dB; delay lines at " << left << " and " << right << " ms\n";
}

// ---- The delay ---------------------------------------------------------------------------------------------

static void testEchoLimiterMatchesSpice()
{
    const auto rows = loadTable ("dc30_limiter.txt");   // input volts at R19, output volts, both from +7 V
    CHECK (rows.size() > 700);
    double worst = 0.0;
    for (const auto& row : rows)
        worst = std::max (worst, std::abs (Delay::limit (row[0] / circuit::echoR19) - row[1]));
    const double small = -Delay::limit (0.01 / circuit::echoR19) / 0.01;
    std::cout << "echo limiter vs ngspice, +-8 V in: worst " << 1000.0 * worst << " mV; small-signal gain " << small
              << "; a full-scale sample (" << circuit::echoFullScaleVolts << " V) comes out at "
              << Delay::limit (circuit::echoFullScaleVolts / circuit::echoR19) << " V, twice that at "
              << Delay::limit (2.0 * circuit::echoFullScaleVolts / circuit::echoR19) << " V\n";
    CHECK (worst < 0.003);
    CHECK (std::abs (small - circuit::echoR25 / circuit::echoR19) < 0.001);
}

// The two rows of followers against ngspice running them with their gates really opening and closing.
static void testEchoFiltersMatchSpice()
{
    for (const char* name : { "10u", "38.461538u", "148.148148u" })
    {
        const auto rows = loadTable (std::string ("dc30_filters_") + name + ".txt");   // Hz, then dB and degrees of each row
        CHECK (rows.size() == 40);
        const double period = 1.0e-6 * std::atof (name);
        double pass = 0.0, skirt = 0.0, skirtHz = 0.0, passDegrees = 0.0;
        for (const auto& row : rows)
        {
            if (std::set<int> { 500, 1000, 1500, 2000, 3000, 4000, 6000, 8000, 10000, 12000, 16000, 20000 }.count ((int) std::lround (row[0])) == 0)
                continue;   // ngspice was given these twelve tones; the other rows hold nothing
            for (int which = 0; which < 2; ++which)
            {
                const double spiceDb = row[(size_t) (1 + 2 * which)];
                if (spiceDb < -40.0)
                    continue;   // down there ngspice has the clock's leakage, which the averaged sections do not
                Delay::Chain chain;
                chain.period = period;
                chain.prepare (internalRate, which);
                const auto h = measure ([&] (double v) { return chain.process (v); }, row[0], internalRate, 0.02, 0.03, 0.02);
                const double off = std::abs (dB (std::abs (h)) - spiceDb);
                if (spiceDb > -12.0)
                {
                    pass = std::max (pass, off);
                    passDegrees = std::max (passDegrees, std::abs (std::remainder (degrees (h) + row[(size_t) (2 + 2 * which)], 360.0)));   // ngspice's spectrum counts a lag as positive
                }
                else if (off > skirt)
                {
                    skirt = off;
                    skirtHz = row[0];
                }
            }
        }
        std::cout << "echo filters vs ngspice at a " << name << "s clock, both rows: worst " << pass << " dB and " << passDegrees
                  << " deg where the response is above -12 dB, " << skirt << " dB below that down to -40 dB (at " << skirtHz << " Hz)\n";
        CHECK (pass < 0.8);   // largest at mid clock on the knee (12 kHz), where tracked and fixed sections' corners meet
        CHECK (passDegrees < 6.0);
        CHECK (skirt < 2.0);   // on the steep part: half the gap is the bilinear transform's 0.6 % at 16 kHz
    }
}

// The compander is the NE570 datasheet's two equations; there is no netlist of the chip to hold it to.
static void testEchoCompander()
{
    using namespace circuit;
    auto levelOut = [] (double rmsIn, bool both)
    {
        Delay::Side side;
        side.prepare (internalRate);
        const auto h = measure ([&] (double v) { const double y = side.compress (v); return both ? side.expand (y) : y; },
                                1000.0, internalRate, rmsIn * std::sqrt (2.0), 0.3, 0.05);
        return std::abs (h) * rmsIn;
    };
    const double unity = echoCompVolts * pi / (2.0 * std::sqrt (2.0));   // the sine whose mean rectified level is 0.7 V: 0.7775 V rms
    const double at0 = levelOut (unity, false), at20 = levelOut (0.1 * unity, false), at40 = levelOut (0.01 * unity, false);
    std::cout << "echo compressor: " << unity << " V rms comes out at " << dB (at0 / unity) << " dB, 20 dB less at " << dB (at20 / unity)
              << " dB, 40 dB less at " << dB (at40 / unity) << " dB; through the expander as well: " << dB (levelOut (unity, true) / unity)
              << " and " << dB (levelOut (0.01 * unity, true) / (0.01 * unity)) << " dB\n";
    CHECK (std::abs (dB (at0 / unity)) < 0.05);
    CHECK (std::abs (dB (at20 / unity) + 10.0) < 0.05);
    CHECK (std::abs (dB (at40 / unity) + 20.0) < 0.1);
    CHECK (std::abs (dB (levelOut (unity, true) / unity)) < 0.05);
    CHECK (std::abs (dB (levelOut (0.01 * unity, true) / (0.01 * unity))) < 0.05);

    // Silence: the compressor's gain rises to its ceiling and there is nothing for it to raise.
    Delay::Side side;
    side.prepare (internalRate);
    double peak = 0.0;
    for (int i = 0; i < 100000; ++i)
        peak = std::max (peak, std::abs (side.process (0.0, 0.0)));
    CHECK (peak < 1.0e-300);
    // A tone arriving out of silence meets that ceiling: the compressor's output starts at its swing limit
    // and comes down within a few rectifier time constants (2.2 ms).
    double first = 0.0, later = 0.0;
    for (int i = 0; i < (int) (0.05 * internalRate); ++i)
    {
        const double y = std::abs (side.compress (0.5 * std::sin (2.0 * pi * 1000.0 * i / internalRate)));
        auto& slot = i < (int) (0.002 * internalRate) ? first : i > (int) (0.03 * internalRate) ? later : peak;
        slot = std::max (slot, y);
    }
    std::cout << "echo compressor, a 0.5 V tone out of silence: peaks at " << first << " V in the first 2 ms, " << later << " V once settled\n";
    CHECK (first > 2.0 * later && later > 0.3 && later < 1.0);
}

// The echo alone (output minus input) of a steady tone at `hz`, in dB against the tone, with the repeats off.
static double echoDb (double seconds, double hz, double levelDb, double amp = 0.24)
{
    Delay delay;
    delay.prepare (internalRate);
    delay.setTime (seconds, false);
    delay.setLevelDb (levelDb);
    return dB (std::abs (measure ([&] (double v) { double l = v, r = 0.0; delay.process (l, r); return l - v; },
                                  hz, internalRate, amp, seconds + 0.25, 0.05)));
}

// Distortion in % of a sine through one delay chip's curve, from one cycle.
static double chipDistortion (double rmsVolts, double swing)
{
    const int n = 4096;
    std::complex<double> bins[8];
    for (int i = 0; i < n; ++i)
        for (int h = 1; h < 8; ++h)
            bins[h] += Delay::chip (rmsVolts * std::sqrt (2.0) * std::sin (2.0 * pi * i / n), swing) * std::polar (1.0, -2.0 * pi * h * i / n);
    double sum = 0.0;
    for (int h = 2; h < 8; ++h)
        sum += std::norm (bins[h]);
    return 100.0 * std::sqrt (sum / std::norm (bins[1]));
}

// Adjustments 6 and 7: the compressor's output (J9) to the expander's input (J28) at 1 kHz, REPEAT RATE at its centre.
static double echoLineDb (Delay::Side& side)
{
    side.reset();
    side.setPeriod (std::sqrt (circuit::echoPeriodMin * circuit::echoPeriodMax));
    return dB (std::abs (measure ([&] (double v) { return side.between (v); }, 1000.0, internalRate, 0.1, 0.4, 0.05)));
}

// Adjustment 8: once round the loop at the longest delay, from R20 to the expander's output, at the frequency
// that comes round strongest.
static double echoLoopDb (Delay::Side& side, double& atHz, double period = circuit::echoPeriodMax, double toHz = 2500.0)
{
    double most = -100.0;
    for (double hz = 300.0; hz < toHz; hz *= 1.07)
    {
        side.reset();
        side.setPeriod (period);
        const double g = dB (std::abs (measure ([&] (double v) { return side.process (0.0, v); }, hz, internalRate, 0.05, 4096.0 * period + 0.3, 0.05)));
        if (g > most)
        {
            most = g;
            atHz = hz;
        }
    }
    return most;
}

// ./build/Tests --trim-delay: the delay's adjustments run on the model, for the DERIVED lines of Circuit.h.
static int trimEcho()
{
    double lo = 1.5, hi = 3.0;
    for (int i = 0; i < 40; ++i)
    {
        const double mid = 0.5 * (lo + hi);
        (chipDistortion (0.7746 * std::pow (10.0, 6.0 / 20.0), mid) > 2.5 ? lo : hi) = mid;
    }
    Delay::Side side;
    side.prepare (internalRate);
    side.lineGain = 1.0;
    side.lineGain = std::pow (10.0, -echoLineDb (side) / 20.0);
    double hz = 0.0;
    const double loop = echoLoopDb (side, hz);
    std::cout.precision (6);
    std::cout << "echoLineSwing = " << 0.5 * (lo + hi) << " (with the value now compiled in for the two below: " << circuit::echoLineSwing << ")\n"
              << "echoLineGain = " << side.lineGain << "\nechoRepeatsMax = " << std::pow (10.0, -loop / 20.0) << " (strongest at " << hz << " Hz)\n";
    // Not a trim, but what the last one means away from the longest delay: how far round Repeats the echo starts to sing.
    for (double ms : { 41.0, 70.0, 120.0, 200.0, 300.0, 450.0, 606.0 })
    {
        const double period = 1.0e-3 * ms / 4096.0;
        const double most = echoLoopDb (side, hz, period, 20000.0) - loop;
        side.reset();
        side.setPeriod (period);
        const double middle = dB (std::abs (measure ([&] (double v) { return side.process (0.0, v); }, 500.0, internalRate, 0.05, 4096.0 * period + 0.3, 0.05))) - loop;
        std::cout << "Time " << ms << " ms, Repeats at 100 %: loop gain " << most << " dB at " << hz << " Hz, so it sings from Repeats "
                  << 100.0 * std::pow (10.0, -most / 20.0) << " %; " << middle << " dB at 500 Hz\n";
    }
    return 0;
}

// What the adjustments arrived at (Circuit.h) still holds on the model as it is now.
static void testEchoTrims()
{
    using namespace circuit;
    auto thd = [] (double rmsVolts) { return chipDistortion (rmsVolts, echoLineSwing); };
    const double rated = thd (0.7746 * std::pow (10.0, 6.0 / 20.0));
    std::cout << "echo delay chip: distortion " << thd (0.45) << " % at 0.45 V rms, " << thd (0.75) << " % at 0.75 V, " << thd (1.15) << " % at 1.15 V, "
              << thd (1.4) << " % at 1.4 V (datasheet graph: 0.2, 0.3, 0.5, 0.65), " << rated << " % at +6 dBm (2.5)\n";
    CHECK (std::abs (rated - 2.5) < 0.05);
    CHECK (std::abs (thd (0.75) - 0.3) < 0.05);

    Delay::Side side;
    side.prepare (internalRate);
    const double line = echoLineDb (side);
    double loopHz = 0.0;
    const double loop = echoLoopDb (side, loopHz) + dB (echoRepeatsMax);
    std::cout << "echo adjustments: compressor output to expander input " << line << " dB at 1 kHz, mid clock; loop gain at the longest delay, "
              << "repeats at maximum: " << loop << " dB at " << loopHz << " Hz\n";
    CHECK (std::abs (line) < 0.02);
    CHECK (std::abs (loop) < 0.05);
}

// The specification: delay 40 to 600 ms, the echo's response reaching 10 kHz at the short end and 1.5 kHz at
// the long end, signal to noise over 60 dB.
static void testEchoSpecification()
{
    using namespace circuit;
    for (double period : { echoPeriodMin, echoPeriodMax })
    {
        // Delay: a 3 ms burst of 1 kHz, and where its echo's envelope peaks.
        Delay delay;
        delay.prepare (internalRate);
        delay.setTime (4096.0 * period, false);
        delay.setLevelDb (0.0);
        const int burst = (int) (0.003 * internalRate), total = (int) ((4096.0 * period + 0.02) * internalRate);
        double best = 0.0, energy = 0.0;
        int at = 0;
        std::vector<double> echo ((size_t) total);
        for (int i = 0; i < total; ++i)
        {
            const double x = i < burst ? 0.24 * std::sin (2.0 * pi * 1000.0 * i / internalRate) * std::sin (pi * i / burst) : 0.0;
            double l = x, r = 0.0;
            delay.process (l, r);
            echo[(size_t) i] = l - x;
        }
        for (int i = 0; i < total; ++i)   // energy in a sliding window as long as the burst
        {
            energy += echo[(size_t) i] * echo[(size_t) i] - (i >= burst ? echo[(size_t) (i - burst)] * echo[(size_t) (i - burst)] : 0.0);
            if (energy > best)
            {
                best = energy;
                at = i - burst;
            }
        }
        const double ms = 1000.0 * at / internalRate;
        // Response: against 500 Hz, and the frequency where it has fallen 3 dB.
        const double reference = echoDb (4096.0 * period, 500.0, 0.0);
        double edge = 500.0, top = -100.0, topHz = 0.0;
        for (double hz = 600.0; hz < 21000.0; hz *= 1.06)
        {
            const double level = echoDb (4096.0 * period, hz, 0.0) - reference;
            if (level > top)
            {
                top = level;
                topHz = hz;
            }
            if (level < -3.0)
                break;
            edge = hz;
        }
        std::cout << "echo at a " << 1.0e6 * period << " us clock: delay " << ms << " ms; 500 Hz echo " << reference << " dB against the dry signal with the level at 0 dB; "
                  << "response peaks " << top << " dB at " << topHz << " Hz and is within 3 dB up to " << edge << " Hz\n";
        if (period < 0.5 * echoPeriodMax)
        {
            CHECK (ms > 40.0 && ms < 42.5);
            CHECK (edge > 10000.0);
        }
        else
        {
            CHECK (ms > 600.0 && ms < 612.0);
            CHECK (edge > 1300.0 && edge < 1900.0);
        }
        CHECK (reference > -4.0 && reference < 1.0);   // the tracked sections lose more as the clock slows, and the compander doubles it
    }
    // Noise: no input, both chips hissing at datasheet level, against the echo of a full-scale tone.
    Delay delay;
    delay.prepare (internalRate);
    delay.setTime (0.3, false);
    delay.setLevelDb (0.0);
    delay.setNoiseDb (0.0);
    double sum = 0.0;
    const int settle = (int) (0.5 * internalRate), count = (int) (0.5 * internalRate);
    for (int i = 0; i < settle + count; ++i)
    {
        double l = 0.0, r = 0.0;
        delay.process (l, r);
        sum += i >= settle ? l * l : 0.0;
    }
    const double noise = dB (std::sqrt (sum / count) / (fullScaleVolts / std::sqrt (2.0)));
    std::cout << "echo noise with no signal: " << noise << " dB against the echo of a full-scale tone (specification: S/N over 60 dB)\n";
    CHECK (noise < -60.0);
}

// What no instrument would send, with the delay's feedback loop and the chorus running, in every order of the
// chain: numbers that are not numbers, and samples a million million million times full scale. A second later
// a sound's first echo comes when and as loud as in a run that never saw any of it. (The comparison is of the
// echo and not of every sample: a rail-to-rail pulse leaves the filter block's coupling capacitors a slow tail,
// as it would on the bench.)
static void testDelayBadInput()
{
    const double rate = 48000.0;
    const size_t head = 512, burstAt = head + (size_t) rate, burst = (size_t) (0.005 * rate);
    std::vector<float> clean (burstAt + (size_t) (0.5 * rate), 0.0f);
    for (size_t i = 0; i < head; ++i)
        clean[i] = (float) (0.5 * std::sin (2.0 * pi * 440.0 * (double) i / rate));
    for (size_t i = 0; i < burst; ++i)
        clean[burstAt + i] = (float) (0.25 * std::sin (2.0 * pi * 1000.0 * (double) i / rate) * std::sin (pi * (double) i / (double) burst));
    auto bad = clean;
    bad[40] = std::numeric_limits<float>::quiet_NaN();
    bad[41] = std::numeric_limits<float>::infinity();
    bad[42] = -std::numeric_limits<float>::infinity();
    bad[100] = 1.0e30f;
    bad[101] = -1.0e30f;
    for (size_t i = 300; i < 340; ++i)
        bad[i] = 1.0e30f;
    // The 5 ms with the most energy between 80 and 160 ms after the burst began: when they start, and their level.
    const auto echo = [&] (const std::vector<float>& y, double& level)
    {
        double best = -1.0;
        size_t at = 0;
        for (size_t from = burstAt + (size_t) (0.08 * rate); from < burstAt + (size_t) (0.16 * rate); ++from)
        {
            double energy = 0.0;
            for (size_t i = from; i < from + burst; ++i)
                energy += (double) y[i] * y[i];
            if (energy > best)
            {
                best = energy;
                at = from;
            }
        }
        level = dB (std::sqrt (best / (double) burst) + 1.0e-12);
        return 1000.0 * (double) (at - burstAt) / rate;
    };
    for (int order = 0; order < 6; ++order)
    {
        double ms[2] {}, level[2] {};
        std::vector<float> ran[2];
        for (int which = 0; which < 2; ++which)
        {
            AntiphaseProcessor p;
            set (p, "delay", 1);
            set (p, "delayTime", 120.0);
            set (p, "delayRepeats", 0.3);
            set (p, "chorus", 1);
            set (p, "noise", -60.0);
            set (p, "order", order);
            const auto out = render (p, which == 0 ? clean : bad, rate, 128);
            CHECK (allFinite (out));
            ms[which] = echo (out.left, level[which]);
            ran[which] = out.left;
        }
        // And in between nothing comes out that the pulse's own slow tail does not explain (40 dB down by then).
        double between = 0.0;
        for (size_t i = (size_t) (0.5 * rate); i < (size_t) (0.9 * rate); ++i)
            between += std::pow ((double) ran[1][i] - (double) ran[0][i], 2.0);
        between = dB (std::sqrt (between / (0.4 * rate)) + 1.0e-12);
        std::cout << "bad input, order " << order << ": a second later the first echo comes after " << ms[1] << " ms at " << level[1]
                  << " dB re full scale; in a run without it, after " << ms[0] << " ms at " << level[0] << " dB; half a second after the pulse the two differ by "
                  << between << " dB re full scale\n";
        CHECK (std::abs (ms[1] - ms[0]) < 0.5 && std::abs (level[1] - level[0]) < 1.0);
        CHECK (between < -30.0);

        // The largest number a sample can hold overflows on the way in. The plugin may start over; it may not get stuck.
        AntiphaseProcessor q;
        set (q, "delay", 1);
        set (q, "chorus", 1);
        set (q, "order", order);
        auto worst = clean;
        worst[200] = std::numeric_limits<float>::max();
        worst[201] = -std::numeric_limits<float>::max();
        const auto out = render (q, worst, rate, 128);
        CHECK (allFinite (out) && rms (out.left, burstAt) > 1.0e-3);
    }
}

// The delay inside the plugin: where the echoes fall and how they fade, the six chain orders, channels apart,
// a mono track, and that nothing of it is there while the switch is off.
static void testDelayInPlugin()
{
    const double rate = 48000.0;
    const int burst = (int) (0.005 * rate);
    std::vector<float> in ((size_t) (1.1 * rate), 0.0f);
    for (int i = 0; i < burst; ++i)
        in[(size_t) i] = (float) (0.25 * std::sin (2.0 * pi * 1000.0 * i / rate) * std::sin (pi * i / burst));
    // Energy of the 5 ms that end at each sample; where it peaks between two times, and how much.
    auto peak = [&] (const std::vector<float>& y, double fromSeconds, double toSeconds, double& level)
    {
        double energy = 0.0, best = 0.0;
        int at = 0;
        for (int i = (int) (fromSeconds * rate); i < (int) (toSeconds * rate) && i < (int) y.size(); ++i)
        {
            energy += (double) y[(size_t) i] * y[(size_t) i] - (i - burst >= (int) (fromSeconds * rate) ? (double) y[(size_t) (i - burst)] * y[(size_t) (i - burst)] : 0.0);
            if (energy > best)
            {
                best = energy;
                at = i;
            }
        }
        level = 10.0 * std::log10 (std::max (best, 1.0e-30));
        return at / rate;
    };

    AntiphaseProcessor p;
    set (p, "delay", 1);
    set (p, "delayTime", 300.0);
    set (p, "delayRepeats", 0.5);
    set (p, "delayLevel", -6.0);
    set (p, "noise", -60.0);
    auto out = render (p, in, rate, 512);
    double dry = 0.0, first = 0.0, second = 0.0, third = 0.0;
    const double t0 = peak (out.left, 0.0, 0.1, dry), t1 = peak (out.left, 0.2, 0.4, first), t2 = peak (out.left, 0.5, 0.7, second);
    peak (out.left, 0.8, 1.0, third);
    std::cout << "plugin delay at 300 ms, repeats 50 %, level -6 dB: echoes " << 1000.0 * (t1 - t0) << " and " << 1000.0 * (t2 - t0) << " ms after the sound, at "
              << first - dry << ", " << second - dry << " and " << third - dry << " dB against it\n";
    CHECK (allFinite (out) && out.left == out.right);
    CHECK (std::abs (t1 - t0 - 0.3) < 0.004 && std::abs (t2 - t0 - 0.6) < 0.008);
    CHECK (std::abs (first - dry + 6.0) < 2.5);
    CHECK (second < first - 3.0 && second > first - 14.0 && third < second - 3.0);

    // Channels apart: two units whose clocks differ by 2 % either way.
    set (p, "channels", 1);
    out = render (p, in, rate, 512);
    double level = 0.0;
    const double left = peak (out.left, 0.2, 0.4, level) - peak (out.left, 0.0, 0.1, level);
    const double right = peak (out.right, 0.2, 0.4, level) - peak (out.right, 0.0, 0.1, level);
    std::cout << "plugin delay, channels apart: first echo after " << 1000.0 * left << " ms on the left, " << 1000.0 * right << " ms on the right\n";
    CHECK (std::abs (right - left - 0.3 * 2.0 * circuit::apartEchoClock) < 0.002);

    // Time from the host's tempo: a note value at so many beats a minute, halved or doubled into what the unit
    // can do (41 to 606 ms). The notes run from 1/32 (0) by length to 1/2 (10); 5 is an eighth, 8 a quarter.
    CHECK (std::abs (AntiphaseProcessor::syncedMs (120.0, 5) - 250.0) < 1.0e-9);
    CHECK (std::abs (AntiphaseProcessor::syncedMs (120.0, 9) - 375.0) < 1.0e-9);          // a dotted quarter is 750 ms: halved
    CHECK (std::abs (AntiphaseProcessor::syncedMs (90.0, 8) - 1000.0 / 3.0) < 1.0e-9);    // a quarter is 667 ms: halved
    CHECK (std::abs (AntiphaseProcessor::syncedMs (300.0, 0) - 50.0) < 1.0e-9);           // a thirty-second is 25 ms: doubled
    CHECK (std::abs (AntiphaseProcessor::syncedMs (0.0, 5) - 250.0) < 1.0e-9);            // no tempo to go by: 120
    CHECK (std::abs (AntiphaseProcessor::syncedMs (std::numeric_limits<double>::quiet_NaN(), 5) - 250.0) < 1.0e-9);
    struct Host final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (bpm);
            return juce::Optional<PositionInfo> (info);
        }
        double bpm = 100.0;
    } host;
    {
        AntiphaseProcessor synced;
        synced.setPlayHead (&host);
        set (synced, "delay", 1);
        set (synced, "delaySync", 1);
        set (synced, "delayNote", 5);
        set (synced, "delayTime", 500.0);   // not what counts now
        set (synced, "noise", -60.0);
        out = render (synced, in, rate, 512);
        const double eighth = peak (out.left, 0.2, 0.4, level) - peak (out.left, 0.0, 0.1, level);
        std::cout << "plugin delay, an eighth at 100 beats a minute: first echo after " << 1000.0 * eighth << " ms\n";
        CHECK (std::abs (eighth - 0.3) < 0.004);
        CHECK (std::abs (synced.tempoBpm.load() - 100.0f) < 0.01f);
        host.bpm = 137.0;   // the tempo moves while it plays: the clock follows
        out = render (synced, in, rate, 512, {}, false);
        CHECK (allFinite (out) && std::abs (synced.tempoBpm.load() - 137.0f) < 0.01f);
        synced.setPlayHead (nullptr);
        set (synced, "delaySync", 0);       // and without sync the knob counts again
        out = render (synced, in, rate, 512);
        CHECK (std::abs (peak (out.left, 0.4, 0.6, level) - peak (out.left, 0.0, 0.1, level) - 0.5) < 0.006);
    }

    // The six orders: each runs, and where the delay sits is audible (the filter after it also filters the echoes).
    std::vector<float> saw ((size_t) (0.6 * rate));
    for (size_t i = 0; i < saw.size(); ++i)
        saw[i] = (float) (0.3 * (2.0 * std::fmod (110.0 * (double) i / rate, 1.0) - 1.0));
    std::vector<Rendered> orders;
    for (int order = 0; order < 6; ++order)
    {
        AntiphaseProcessor q;
        set (q, "cutoff", 1500.0);
        set (q, "resonance", 0.5);
        set (q, "chorus", 1);
        set (q, "delay", 1);
        set (q, "delayTime", 120.0);
        set (q, "delayLevel", 0.0);
        set (q, "order", order);
        orders.push_back (render (q, saw, rate, 512, { 512, 64, 333 }));
        CHECK (allFinite (orders.back()) && rms (orders.back().left, orders.back().left.size() / 2) > 0.02);
        for (int earlier = 0; earlier < order; ++earlier)
            CHECK (orders[(size_t) earlier].left != orders.back().left);
    }
    // Switching the order while it plays: no silence, nothing beyond what the stages can put out.
    AntiphaseProcessor r;
    set (r, "delay", 1);
    set (r, "chorus", 2);
    set (r, "resonance", 0.8);
    set (r, "cutoff", 900.0);
    render (r, saw, rate, 256);   // prepared here; what follows plays on from it
    for (int order : { 3, 5, 1, 0, 4, 2 })
    {
        set (r, "order", order);
        out = render (r, saw, rate, 256, {}, false);
        CHECK (allFinite (out) && rms (out.left, 0) > 0.02 && rms (out.left, 0) < 4.0);
    }

    // The time knob moved while it plays, then repeats at maximum at the shortest delay, where the loop gain is
    // above one: it sings, and the limiter and the delay chips hold it.
    for (double ms : { 41.0, 606.0, 100.0, 450.0, 41.0 })
    {
        set (r, "delayTime", ms);
        out = render (r, saw, rate, 256, {}, false);
        CHECK (allFinite (out) && rms (out.left, 0) > 0.02 && rms (out.left, 0) < 4.0);
    }
    AntiphaseProcessor sing;
    set (sing, "delay", 1);
    set (sing, "delayTime", 41.0);
    set (sing, "delayRepeats", 1.0);
    set (sing, "delayLevel", -6.0);
    auto longer = in;
    longer.resize ((size_t) (6.0 * rate), 0.0f);
    out = render (sing, longer, rate, 512);
    const size_t lastSecond = out.left.size() - (size_t) rate;
    const double sung = dB (rms (out.left, lastSecond) * std::sqrt (2.0));
    std::cout << "plugin delay at 41 ms, repeats 100 %, level -6 dB, in the sixth second after a 5 ms sound: " << sung << " dB re full scale at "
              << pitchHz (out.left, lastSecond, rate) << " Hz; in the third second " << dB (rms (std::vector<float> (out.left.begin() + (long) (2.0 * rate), out.left.begin() + (long) (3.0 * rate)), 0) * std::sqrt (2.0)) << " dB\n";
    CHECK (allFinite (out) && sung > -30.0 && sung < 6.0);

    // A mono track, to one output and to two.
    for (int outs = 1; outs <= 2; ++outs)
    {
        AntiphaseProcessor q;
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (juce::AudioChannelSet::mono());
        layout.outputBuses.add (outs == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
        CHECK (q.setBusesLayout (layout));
        set (q, "delay", 1);
        set (q, "delayTime", 300.0);
        set (q, "delayLevel", 0.0);
        out = render (q, in, rate, 512);
        peak (out.left, 0.2, 0.4, first);
        peak (out.left, 0.0, 0.1, dry);
        CHECK (allFinite (out) && std::abs (first - dry) < 2.5);
    }

    // Off: its other controls do nothing, and switching it on later starts from rest, without an old echo.
    AntiphaseProcessor off, plain;
    set (off, "delayTime", 80.0);
    set (off, "delayRepeats", 0.9);
    set (off, "delayLevel", 6.0);
    CHECK (render (off, saw, rate, 512).left == render (plain, saw, rate, 512).left);
    // Echoes in the line, the switch off for a moment and on again: the line starts empty. Held against a twin
    // whose delay was off all along until then (what else still sounds, the filter block's tail, is in both).
    AntiphaseProcessor again, never;
    for (auto* q : { &again, &never })
    {
        set (*q, "delay", q == &again ? 1 : 0);
        set (*q, "delayTime", 400.0);
        set (*q, "delayRepeats", 0.9);
        set (*q, "noise", -60.0);
        render (*q, saw, rate, 512);
        set (*q, "delay", 0);
        render (*q, std::vector<float> ((size_t) (0.1 * rate), 0.0f), rate, 512, {}, false);
        set (*q, "delay", 1);
    }
    const std::vector<float> quiet ((size_t) (1.0 * rate), 0.0f);
    out = render (again, quiet, rate, 512, {}, false);
    const auto twin = render (never, quiet, rate, 512, {}, false);
    double oldEcho = 0.0;
    for (size_t i = 0; i < out.left.size(); ++i)
        oldEcho = std::max (oldEcho, (double) std::abs (out.left[i] - twin.left[i]));
    CHECK (oldEcho < 1.0e-6);
}

// The chain as it was before the delay and the order switch existed, bit for bit: three settings rendered and
// hashed on the commit before them. With the delay off and the order at its default nothing may have changed.
// Taken again when the solvers were made to stop sooner and the compiler was allowed to reorder sums: the three
// were then 143 dB or more under their peaks away from what they had been. Another compiler may round otherwise.
// And again when the way up to the circuit's rate and back stopped turning the phase; no block was touched then.
static void testChainUnchanged()
{
    const double rate = 48000.0;
    std::vector<float> in ((size_t) (0.5 * rate));
    uint32_t seed = 12345u;
    for (size_t i = 0; i < in.size(); ++i)
    {
        seed = seed * 1664525u + 1013904223u;
        in[i] = (float) (0.4 * (2.0 * std::fmod (110.0 * (double) i / rate, 1.0) - 1.0) + 0.2 * ((double) seed / 4294967296.0 - 0.5));
    }
    const uint64_t expected[3] = { 9192131215540391635ull, 4887790709078547784ull, 4853499629047949472ull };
    for (int which = 0; which < 3; ++which)
    {
        AntiphaseProcessor p;
        if (which >= 1)
        {
            set (p, "drive", 6.0);
            set (p, "cutoff", 1200.0);
            set (p, "resonance", 0.7);
            set (p, "hpf", 2);
            set (p, "chorus", 1);
        }
        if (which == 2)
        {
            set (p, "filter", 1);
            set (p, "chorus", 3);
            set (p, "channels", 1);
            set (p, "hpf", 3);
        }
        const auto out = render (p, in, rate, 512, { 512, 64, 333 });
        uint64_t hash = 1469598103934665603ull;
        for (const auto* side : { &out.left, &out.right })
            for (float v : *side)
            {
                uint32_t bits;
                std::memcpy (&bits, &v, sizeof bits);
                hash = (hash ^ bits) * 1099511628211ull;
            }
        if (hash != expected[which])
            std::cout << "chain " << which << " hashes to " << hash << "ull\n";
#if defined(__aarch64__)
        CHECK (hash == expected[which]);
#else
        std::cout << "chain " << which << ": the saved bits are Apple silicon's, not compared here\n";
#endif
    }
}

// A session saved before Chorus I+II existed (this is one, from that build) stores the switch by position.
// The level a player hears. The overdrive's fixed make-up: a tone or a saw peaking at -6 dB comes out about as loud
// as it went in once it is driven. Auto Gain: the output as loud as the input whatever the blocks do to it, without
// lifting an echo's tail, a shut filter or a singing one, and without marking the sound.
static void testSaturation()
{
    // The block by itself at 48 kHz, against output recorded from the plugin it was measured on: three tones at once,
    // every control moved. Curve, amount in %, input in dB, clip, bands, then samples 101, 312, 523 and so on.
    struct Case { int curve, amount; double inputDb; int clip, bands; double want[9]; };
    double worst = 0.0;
    for (const auto& c : {
        Case { 0, 100, 0.0, 1, 0, { 0.4431753, 0.4736205, -0.6910535, -0.7764195, -0.0140820, -0.1061901, -0.4440585, 0.2423224, 0.6346586 } },
        Case { -50, 100, 0.0, 1, 0, { 0.3609715, 0.3903945, -0.6176823, -0.7154645, -0.0094577, -0.0746997, -0.3618169, 0.1815391, 0.5557969 } },
        Case { 50, 100, 0.0, 1, 0, { 0.5197216, 0.5507408, -0.7566149, -0.8300356, -0.0186956, -0.1371353, -0.5206293, 0.3007607, 0.7058197 } },
        Case { 25, 60, 7.5, 0, 0, { 0.8383331, 0.8783805, -1.0562351, -1.0644774, -0.0321391, -0.2350292, -0.8395379, 0.5086271, 1.0297182 } },
        Case { -25, 100, 12.0, 0, 0, { 0.9506689, 0.9022261, -0.0, -0.0, -0.0472150, -0.3710506, -0.9495034, 0.8125122, 0.3246390 } },
        Case { 0, 100, 0.0, 1, 1, { 0.4394902, 0.4610862, -0.7379643, -0.8630145, -0.0240438, -0.0937297, -0.3956147, 0.2355421, 0.6475842 } },
        Case { 50, 100, 7.5, 0, 1, { 0.8541461, 0.7706773, -1.6601369, -2.0856466, -0.2563590, -0.0025045, -0.2714862, 0.4602394, 1.1582031 } },
        Case { -50, 40, 12.0, 1, 1, { 1.0739293, 1.0538003, -1.0794176, -1.0821539, -0.0441892, -0.2736891, -1.0348822, 0.6827561, 1.0505208 } } })
    {
        Saturation block;
        block.prepare (48000.0);
        block.set (c.inputDb, c.amount / 100.0, c.curve, 0.0, c.clip == 1, c.bands == 1);
        block.reset();
        for (int i = 0; i < 2000; ++i)
        {
            const double t = 2.0 * pi * i / 48000.0;
            const double y = block.process ((float) (0.45 * std::sin (61.7 * t) + 0.3 * std::sin (701.3 * t) + 0.2 * std::sin (7103.1 * t)));
            if (i >= 101 && (i - 101) % 211 == 0)
                worst = std::max (worst, std::abs (y - c.want[(i - 101) / 211]));
        }
    }
    std::cout << "saturation, eight settings against the recorded points: at most " << worst << " apart\n";
    CHECK (worst < 3.0e-6);
}

// The chain: every block once, wherever the last two are put, and the older two parameters mean what they did.
static void testChainPlaces()
{
    for (int order = 0; order < 6; ++order)
        for (int place = 0; place < 4; ++place)
            for (int last = 0; last < 5; ++last)
                for (int sixth = 0; sixth < 6; ++sixth)
            {
                const auto all = Engine::chain (order, place, last, sixth);
                CHECK (std::set<int> (all.begin(), all.end()) == (std::set<int> { 0, 1, 2, 3, 4, 5 }) && all[(size_t) sixth] == 5);
                std::vector<int> others;
                for (int block : all)
                    if (block != 5)
                        others.push_back (block);
                CHECK (others[(size_t) last] == 4);
                others.erase (others.begin() + last);
                CHECK (others[(size_t) place] == 3);
                others.erase (others.begin() + place);
                CHECK (std::equal (others.begin(), others.end(), Engine::orders[order]));
            }
}

static void testSaturationInPlugin()
{
    const double rate = 48000.0;
    for (const char* id : { "saturation", "saturationInput", "saturationAmount", "saturationCurve", "saturationClip", "saturationBands", "saturationOutput", "saturationPlace" })
        if (AntiphaseProcessor p; p.apvts.getParameter (id) == nullptr)
        {
            CHECK (false);
            return;
        }
    const auto on = [] (AntiphaseProcessor& p, int clip, int bands)
    {
        set (p, "saturation", 1);
        set (p, "saturationAmount", 1.0);
        set (p, "saturationClip", clip);
        set (p, "saturationBands", bands);
    };
    {   // Off, a wire, whatever its knobs say and wherever it stands.
        AntiphaseProcessor plain, off;
        on (off, 0, 1);
        set (off, "saturation", 0);
        set (off, "saturationInput", 12.0);
        set (off, "saturationPlace", 1);
        const auto in = sine (220.0, rate, 0.3, 0.4);
        CHECK (render (plain, in, rate, 512).left == render (off, in, rate, 512).left);
    }
    // Full scale is full scale on either side of the filter block, where the plugin counts in volts: a constant half
    // of full scale has no overtones to lose, but the blocks pass no constant, so a slow tone and its third harmonic.
    for (int place : { 0, 4 })
    {
        AntiphaseProcessor p;
        on (p, 1, 0);
        set (p, "filterOn", 0);
        set (p, "saturationPlace", place);
        const auto out = render (p, sine (220.0, rate, 0.4, 0.5), rate, 512).left;
        std::complex<double> first, third;
        for (int i = 0; i < 4096; ++i)
        {
            const double a = 2.0 * pi * i / 4096.0, x = 0.5 * std::sin (a), y = x * (1.5 - 0.0625 * std::abs (x) - 0.375 * x * x - 0.0625 * std::abs (x * x * x));
            first += y * std::polar (2.0 / 4096.0, -a);
            third += y * std::polar (2.0 / 4096.0, -3.0 * a);
        }
        const double off1 = toneDb (out, 220.0, rate, std::abs (first), 0.2), off3 = toneDb (out, 660.0, rate, std::abs (third), 0.2);
        std::cout << "plugin saturation, place " << place + 1 << ": tone and third harmonic " << off1 << " and " << off3 << " dB from the curve's own\n";
        CHECK (std::abs (off1) < 0.05 && std::abs (off3) < 0.1);
    }
    {   // Its Output takes level off behind the curve, and only while it is on.
        double level[2];
        for (int down = 0; down < 2; ++down)
        {
            AntiphaseProcessor p;
            on (p, 1, 0);
            set (p, "saturationOutput", down == 1 ? -9.0 : 0.0);
            level[down] = toneDb (render (p, sine (220.0, rate, 0.4, 0.5), rate, 512).left, 220.0, rate, 1.0, 0.2);
        }
        CHECK (std::abs (level[1] - level[0] + 9.0) < 0.01);
    }
    {   // Where it stands: behind a filter shut to 300 Hz the third harmonic of a 220 Hz tone stays, in front it goes.
        double level[2];
        for (int place : { 0, 4 })
        {
            AntiphaseProcessor p;
            on (p, 1, 0);
            set (p, "saturationInput", 12.0);
            set (p, "cutoff", 300.0);
            set (p, "saturationPlace", place);
            const auto out = render (p, sine (220.0, rate, 0.4, 0.5), rate, 512).left;
            level[place / 4] = toneDb (out, 660.0, rate, 1.0, 0.2) - toneDb (out, 220.0, rate, 1.0, 0.2);
        }
        CHECK (level[1] > level[0] + 6.0);
    }
    // Bad input wherever it stands, bands on: afterwards it plays as if nothing had happened.
    const auto clean = sine (220.0, rate, 0.6, 0.2);
    auto bad = clean;
    bad[40] = std::numeric_limits<float>::quiet_NaN();
    bad[41] = std::numeric_limits<float>::infinity();
    bad[100] = 1.0e30f;
    bad[200] = std::numeric_limits<float>::max();
    for (int order : { 0, 3 })
        for (int place = 0; place < 5; ++place)
        {
            double level[2];
            for (int which = 0; which < 2; ++which)
            {
                AntiphaseProcessor p;
                on (p, 0, 1);
                set (p, "order", order);
                set (p, "saturationPlace", place);
                const auto out = render (p, which == 0 ? clean : bad, rate, 128);
                CHECK (allFinite (out));
                level[which] = dB (rms (out.left, out.left.size() - (size_t) (0.15 * rate)) + 1.0e-12);
            }
            CHECK (level[0] > -30.0 && std::abs (level[1] - level[0]) < 0.5);
        }
}

static void testAutoGain()
{
    const double rate = 48000.0;
    const auto saw = [&] (double hz, double seconds, double amp)
    {
        std::vector<float> out ((size_t) (seconds * rate));
        for (size_t i = 0; i < out.size(); ++i)
            out[i] = (float) (amp * (2.0 * std::fmod (hz * (double) i / rate, 1.0) - 1.0));
        return out;
    };
    const auto part = [&] (const std::vector<float>& x, double from, double to)
    {
        double sum = 0.0;
        for (size_t i = (size_t) (from * rate); i < (size_t) (to * rate); ++i)
            sum += (double) x[i] * (double) x[i];
        return std::sqrt (sum / ((to - from) * rate));
    };
    {
        double sum = 0.0;
        for (double mode : { 0.0, 1.0 })
            for (double gain : { 0.5, 1.0 })
                for (const auto& in : { sine (110.0, rate, 0.6, 0.5), saw (110.0, 0.6, 0.5) })
                {
                    AntiphaseProcessor p;
                    set (p, "filterOn", 0);
                    set (p, "overdrive", 1);
                    set (p, "overdriveMode", mode);
                    set (p, "overdriveGain", gain);
                    const double off = dB (part (render (p, in, rate, 512).left, 0.3, 0.6) / part (in, 0.3, 0.6));
                    CHECK (std::abs (off) < 3.0);
                    sum += off / 8.0;
                }
        std::cout << "overdrive, tones and saws peaking at -6 dB: " << sum << " dB louder than they went in, on average\n";
        CHECK (std::abs (sum) < 1.0);
    }
    if (AntiphaseProcessor p; p.apvts.getParameter ("autoGain") == nullptr)
    {
        CHECK (false);
        return;
    }
    const auto in = saw (110.0, 4.0, 0.5);
    struct Case { const char* name; std::vector<std::pair<const char*, double>> set; };
    const std::vector<Case> cases { { "drive up 12", { { "drive", 12.0 } } }, { "drive down 10", { { "drive", -10.0 } } }, { "filter at 400 Hz", { { "cutoff", 400.0 } } },
                                   { "ladder, resonance", { { "filter", 1 }, { "resonance", 0.8 }, { "cutoff", 1500.0 } } },
                                   { "overdrive into the rest", { { "overdrive", 1 }, { "overdriveMode", 1 }, { "chorus", 3 }, { "delay", 1 } } } };
    for (const auto& c : cases)
    {
        double off[2];
        for (int on = 0; on < 2; ++on)
        {
            AntiphaseProcessor p;
            for (const auto& [id, value] : c.set)
                set (p, id, value);
            set (p, "autoGain", on);
            off[on] = dB (part (render (p, in, rate, 512).left, 3.0, 4.0) / part (in, 3.0, 4.0));
        }
        std::cout << "auto gain, " << c.name << ": " << off[0] << " dB without, " << off[1] << " with\n";
        CHECK (std::abs (off[1]) < 0.5);
        CHECK (std::abs (off[0]) > 1.0);
    }
    {   // OUTPUT stays a level control on top of it.
        AntiphaseProcessor p;
        set (p, "drive", 12.0);
        set (p, "output", -6.0);
        set (p, "autoGain", 1);
        CHECK (std::abs (dB (part (render (p, in, rate, 512).left, 3.0, 4.0) / part (in, 3.0, 4.0)) + 6.0) < 0.5);
    }
    {   // The playing stops: the echoes that are left keep the gain they had.
        auto burst = saw (110.0, 5.0, 0.5);
        std::fill (burst.begin() + (long) (2.0 * rate), burst.end(), 0.0f);
        double tail[2][2];
        for (int on = 0; on < 2; ++on)
        {
            AntiphaseProcessor p;
            set (p, "delay", 1);
            set (p, "delayRepeats", 0.8);
            set (p, "delayLevel", 0.0);
            set (p, "drive", 12.0);
            set (p, "autoGain", on);
            const auto out = render (p, burst, rate, 512).left;
            for (int late = 0; late < 2; ++late)
                tail[on][late] = dB (part (out, late ? 4.0 : 2.4, late ? 4.6 : 3.0) / part (out, 1.5, 2.0));
        }
        std::cout << "auto gain, an echo's tail against the note, half a second and two after it: moved by " << tail[1][0] - tail[0][0] << " and " << tail[1][1] - tail[0][1] << " dB\n";
        CHECK (std::abs (tail[1][0] - tail[0][0]) < 1.5 && std::abs (tail[1][1] - tail[0][1]) < 1.5);
    }
    {   // A shut filter opens: no louder than 12 dB over the note for an instant, and settled within half a second.
        AntiphaseProcessor p;
        set (p, "autoGain", 1);
        set (p, "cutoff", 10.0);
        const auto note = sine (1000.0, rate, 3.0, 0.25);
        render (p, note, rate, 512);
        set (p, "cutoff", 20000.0);
        const auto out = render (p, note, rate, 512, {}, false).left;
        double peak = 0.0;
        for (float x : out)
            peak = std::max (peak, (double) std::abs (x));
        std::cout << "auto gain, a shut filter opened: at most " << dB (peak / 0.25) << " dB over the note, " << dB (part (out, 0.4, 0.6) / part (note, 0.4, 0.6)) << " dB after half a second\n";
        CHECK (dB (peak / 0.25) < 12.5);
        CHECK (std::abs (dB (part (out, 0.4, 0.6) / part (note, 0.4, 0.6))) < 2.0);
    }
    {   // Nothing played and the filter singing: as loud as without.
        const std::vector<float> silence ((size_t) (2.0 * rate), 0.0f);
        double level[2];
        for (int on = 0; on < 2; ++on)
        {
            AntiphaseProcessor p;
            set (p, "cutoff", 1000.0);
            set (p, "resonance", 1.0);
            set (p, "autoGain", on);
            level[on] = part (render (p, silence, rate, 512).left, 1.5, 2.0);
        }
        CHECK (level[0] > 1.0e-3 && std::abs (dB (level[1] / level[0])) < 0.1);
    }
    {   // Glitches a million million times full scale and samples that are no numbers are not remembered.
        AntiphaseProcessor p;
        set (p, "autoGain", 1);
        set (p, "drive", 6.0);
        auto bad = saw (110.0, 0.5, 0.5);
        for (size_t i = 12000; i < 13000; ++i)
            bad[i] = i % 3 == 0 ? std::numeric_limits<float>::quiet_NaN() : i % 3 == 1 ? 1.0e18f : -std::numeric_limits<float>::infinity();
        render (p, bad, rate, 512);
        const auto after = render (p, in, rate, 512, {}, false);
        CHECK (allFinite (after));
        std::cout << "auto gain, two seconds after a glitch: " << dB (part (after.left, 2.0, 3.0) / part (in, 2.0, 3.0)) << " dB\n";
        CHECK (std::abs (dB (part (after.left, 2.0, 3.0) / part (in, 2.0, 3.0))) < 0.5);
    }
    {   // The gain does not follow the wave of a low note. The filter near the note's pitch: in step with each other,
        // what the two averages leave of the wave would cancel. The gain between its limits, where it can move.
        AntiphaseProcessor p;
        set (p, "autoGain", 1);
        set (p, "drive", -6.0);
        set (p, "cutoff", 60.0);
        AntiphaseProcessor q;
        set (q, "drive", -6.0);
        set (q, "cutoff", 60.0);
        const auto low = sine (40.0, rate, 4.0, 0.25);
        const auto with = render (p, low, rate, 512).left, without = render (q, low, rate, 512).left;
        const auto third = [&] (const std::vector<float>& y) { return toneDb (y, 120.0, rate, 0.25, 1.0) - toneDb (y, 40.0, rate, 0.25, 1.0); };
        std::cout << "auto gain, 40 Hz: third harmonic " << third (with) << " dB, " << third (without) << " without\n";
        CHECK (third (with) < -70.0);
    }
}

// The last stage of all: nothing leaves the plugin over the ceiling, turned down (Limit) or cut off (Clip).
// The compressor's control path against ngspice, which has every resistor, capacitor and diode of it.
static void testCompressorMatchesSpice()
{
    for (const auto& [name, ratio, soft] : { std::tuple<const char*, double, bool> { "comp_curve_hard.txt", 1.0, false }, { "comp_curve_soft.txt", 1.0, true }, { "comp_curve_half.txt", 0.5, true } })
    {
        const auto rows = loadTable (name);
        CHECK (rows.size() == 81);
        Compressor c;
        c.set ({ 0.0, ratio, 1.0, 200.0, 0.0, false, soft });
        double off = 0.0;
        for (const auto& row : rows)
            off = std::max (off, std::abs (c.knee (0.2 - comp::summing * row[0]) - row[1]));
        std::cout << "compressor's knee vs ngspice, " << name << ": within " << 1000.0 * off << " mV of 4 V\n";
        CHECK (off < 0.02);
    }

    // A tone that jumps up by 24 dB for a tenth of a second. The decibels at the gain cell, all the way.
    struct Case { const char* name; double attackOhms, releaseOhms; bool rms; };
    for (const auto& c : { Case { "comp_burst_fast.txt", 0.0, 0.0, false }, Case { "comp_burst_slow.txt", 100.0e3, 200.0e3, false }, Case { "comp_burst_rms.txt", 0.0, 0.0, true } })
    {
        const auto rows = loadTable (c.name);
        CHECK (rows.size() == 8001);
        const double rate = 400000.0;   // twenty steps between two rows
        // The knobs' places that give these resistors.
        const double attack = 0.1 * std::pow (2000.0, std::log ((470.0 + c.attackOhms) / 470.0) / std::log (1000470.0 / 470.0));
        const double release = 50.0 * std::pow (60.0, std::log ((30.0e3 + c.releaseOhms) / 30.0e3) / std::log (2030.0 / 30.0));
        Compressor unit;
        unit.set ({ 0.0, 1.0, attack, release, 0.0, c.rms, false });
        unit.prepare (rate);
        unit.offset = 0.2;
        double worst = 0.0, deepest = 0.0;
        for (size_t n = 0; n < rows.size(); ++n)
        {
            for (int i = 0; i < 20; ++i)
            {
                const double t = ((double) n + (i + 1) / 20.0) * 5.0e-5 - 5.0e-5;
                double l = (t < 0.05 ? 0.25 : t < 0.15 ? 4.0 : 0.25) * std::sin (2.0 * pi * 100.0 * t), r = l;
                if (t >= 0.0)
                    unit.process (l, r);
            }
            const double wanted = rows[n][1] / comp::perDb;
            deepest = std::min (deepest, wanted);
            if (std::abs (rows[n][0] - 0.05) > 0.001)   // the first millisecond of the jump is a question of tenths of a sample
                worst = std::max (worst, std::abs (unit.cellVolts() / comp::perDb - wanted));
        }
        std::cout << "compressor vs ngspice, " << c.name << ": within " << worst << " dB of up to " << -deepest << "\n";
        CHECK (deepest < -10.0);
        CHECK (worst < 0.25);
    }
}

// What its maker prints about it, and what it was used for.
static void testCompressorFactory()
{
    const auto reduction = [] (Compressor::Settings s, double volts, double hz = 1000.0)   // decibels, settled
    {
        Compressor c;
        c.set (s);
        c.prepare (96000.0);
        for (int i = 0; i < 96000; ++i)
        {
            double l = volts * std::sqrt (2.0) * std::sin (2.0 * pi * hz * i / 96000.0), r = l;
            c.process (l, r);
            if (i == 86400)
                c.takeReductionDb();
        }
        return -c.takeReductionDb();
    };
    const auto volts = [] (double dbu) { return std::sqrt (0.6) * std::pow (10.0, dbu / 20.0); };

    // The factory's test of the knee: 0.3 V, the ratio right up, the threshold turned until the first lamp of the reduction
    // meter lights (1.1 dB by its resistors). Switched to SOFT, five or six lamps have to light: 5.4 to 9.8 dB.
    double low = -40.0, high = 20.0;
    for (int i = 0; i < 20; ++i)
    {
        const double t = 0.5 * (low + high);
        (reduction ({ t, 1.0, 0.1, 200.0, 0.0, false, false }, 0.3) > 1.1 ? low : high) = t;
    }
    const double lamps = reduction ({ low, 1.0, 0.1, 200.0, 0.0, false, true }, 0.3);
    std::cout << "compressor, the factory's knee test: 1.1 dB in HARD is " << lamps << " dB in SOFT\n";
    CHECK (lamps > 5.4 && lamps < 9.8);

    // The ratio knob: 1:1 at one end, no more output for more input at the other.
    const auto slope = [&] (double knob)
    {
        const Compressor::Settings s { -30.0, knob, 0.1, 200.0, 0.0, true, false };
        return 10.0 / (10.0 - reduction (s, volts (10.0)) + reduction (s, volts (0.0)));
    };
    std::cout << "compressor ratio, measured and formula: ";
    for (double knob : { 0.0, 0.25, 0.5, 0.75 })
    {
        std::cout << slope (knob) << " " << Compressor::ratioFor (knob) << "; ";
        const double part = slope (knob) / Compressor::ratioFor (knob);   // the diode bends on: 35 dB over the threshold it is not all there yet
        CHECK (part > 0.78 && part < 1.001);
    }
    std::cout << "right up " << 1.0 / slope (1.0) << " dB more per dB\n";
    CHECK (std::abs (1.0 / slope (1.0)) < 0.08);

    // The threshold is where it starts: half a decibel, wherever the knob stands.
    for (double t : { -40.0, -20.0, 0.0, 15.0 })
        CHECK (std::abs (reduction ({ t, 1.0, 0.1, 200.0, 0.0, true, false }, volts (t)) - 0.5) < 0.1);

    // Distortion at 100 Hz in PEAK with seven lamps lit: 0.6 % at the most. Both knobs right down is the hardest case.
    {
        Compressor c;
        c.set ({ -6.0, 1.0, 0.1, 50.0, 0.0, false, false });
        c.prepare (96000.0);
        std::complex<double> first, third;
        for (int i = 0; i < 96000; ++i)
        {
            const double a = 2.0 * pi * 100.0 * i / 96000.0;
            double l = volts (4.0) * std::sqrt (2.0) * std::sin (a), r = l;
            c.process (l, r);
            if (i >= 48000)
                first += l * std::polar (1.0, -a), third += l * std::polar (1.0, -3.0 * a);
        }
        std::cout << "compressor at 100 Hz, " << -c.takeReductionDb() << " dB down: third harmonic " << 100.0 * std::abs (third) / std::abs (first) << " %\n";
        CHECK (std::abs (third) / std::abs (first) < 0.006);
    }

    // What it is known for. A kick every 480 ms over a steady tone: the tone ducks behind the kick and is back before the
    // next one. And both sides duck alike, though the kick is on one of them.
    Compressor c;
    c.set ({ -4.0, 1.0, 1.0, 200.0, 0.0, false, false });
    c.prepare (96000.0);
    double after[2] {}, apart = 0.0;
    for (int i = 0; i < 96000 * 48 / 10; ++i)
    {
        const double t = std::fmod (i / 96000.0, 0.48), tone = 0.5 * std::sin (2.0 * pi * 1000.0 * i / 96000.0);
        double l = tone + 5.0 * std::exp (-t / 0.09) * std::sin (2.0 * pi * 50.0 * t), r = tone;
        const double was = l;
        c.process (l, r);
        if (std::abs (was) > 0.1 && std::abs (tone) > 0.1)
            apart = std::max (apart, std::abs (l - was * r / tone));
        if (i > 96000)
        {
            if (std::abs (t - 0.04) < 1.0e-5)
                after[0] = -c.cellVolts() / comp::perDb;
            if (std::abs (t - 0.46) < 1.0e-5)
                after[1] = -c.cellVolts() / comp::perDb;
        }
    }
    std::cout << "compressor with a kick: " << after[0] << " dB down 40 ms after it, " << after[1] << " just before the next\n";
    CHECK (after[0] > 8.0 && after[1] < 2.0);
    CHECK (apart < 0.15);   // volts, of five; but for what the coupling capacitors do to 50 Hz
}

static void testCompressorInPlugin()
{
    const double rate = 48000.0;
    for (const char* id : { "compressor", "compressorMode", "compressorKnee", "compressorThreshold", "compressorRatio", "compressorAttack", "compressorRelease",
                            "compressorOutput", "compressorPlace" })
        if (AntiphaseProcessor p; p.apvts.getParameter (id) == nullptr)
        {
            CHECK (false);
            return;
        }
    const auto on = [] (AntiphaseProcessor& p)
    {
        set (p, "compressor", 1);
        set (p, "compressorThreshold", -20.0);
        set (p, "compressorRatio", 1.0);
        set (p, "compressorAttack", 0.1);
        set (p, "compressorRelease", 100.0);
    };
    {   // Off, a wire, whatever its knobs say and wherever it stands; and nobody has to wait for it.
        AntiphaseProcessor plain, off, in;
        on (off);
        set (off, "compressor", 0);
        set (off, "compressorOutput", 12.0);
        set (off, "compressorPlace", 1);
        on (in);
        const auto tone = sine (220.0, rate, 0.3, 0.4);
        CHECK (render (plain, tone, rate, 512).left == render (off, tone, rate, 512).left);
        render (in, tone, rate, 512);
        CHECK (in.getLatencySamples() == plain.getLatencySamples());
    }
    // Loud tones come out alike, from either side of the filter block, where the plugin counts in volts of its own; a tone under
    // the threshold is left alone; and the panel is told how far down it went.
    double level[2][3];
    for (int place : { 0, 5 })
        for (int i = 0; i < 3; ++i)
        {
            AntiphaseProcessor p;
            on (p);
            set (p, "compressorPlace", place);
            const double amp = i == 0 ? 0.02 : i == 1 ? 0.25 : 1.0;
            level[place / 5][i] = toneDb (render (p, sine (1000.0, rate, 1.0, amp), rate, 512).left, 1000.0, rate, 1.0, 0.6);
            const float told = p.compressorGain.load();
            CHECK (i == 0 ? told > -0.1f : told < -5.0f);
        }
    std::cout << "plugin compressor, first and last: " << level[0][0] << ", " << level[0][1] << ", " << level[0][2] << " and " << level[1][0] << ", " << level[1][1]
              << ", " << level[1][2] << " dB for tones of -34, -12 and 0\n";
    for (int i = 0; i < 3; ++i)
        CHECK (std::abs (level[0][i] - level[1][i]) < 0.2);
    CHECK (std::abs (level[1][0] + 33.98) < 0.1);
    CHECK (std::abs (level[1][2] - level[1][1]) < 1.5 && level[1][2] < -14.0);
    {   // A burst of nonsense from the host leaves nothing behind.
        AntiphaseProcessor p;
        on (p);
        auto bad = sine (440.0, rate, 0.2, 0.3);
        for (size_t i = 2000; i < 2100; ++i)
            bad[i] = i % 3 == 0 ? std::numeric_limits<float>::quiet_NaN() : i % 3 == 1 ? 1.0e30f : -1.0e30f;
        render (p, bad, rate, 512);
        const auto after = render (p, sine (1000.0, rate, 3.0, 0.02), rate, 512, {}, false);
        CHECK (allFinite (after) && std::abs (toneDb (after.left, 1000.0, rate, 0.02, 2.5)) < 0.2);
    }
}

static void testLimiter()
{
    if (AntiphaseProcessor p; p.apvts.getParameter ("limiter") == nullptr || p.apvts.getParameter ("ceiling") == nullptr)
    {
        CHECK (false);
        return;
    }
    enum { off, limit, clip };
    const auto over = [] (const std::vector<float>& y, double ceilingDb) { double most = 0.0; for (float v : y) most = std::max (most, (double) std::abs (v)); return dB (most) - ceilingDb; };
    const auto part = [] (const std::vector<float>& y, double from, double to, double rate) { return std::vector<float> (y.begin() + (long) (from * rate), y.begin() + (long) (to * rate)); };

    // What it is for: a square wave driven 6 dB into the saturation's own clipping comes out over full scale, since the way
    // down to the host's rate rounds its corners upward, and a high tone driven 12 dB into it by more: of the square it
    // becomes only the first harmonic is left, 2.1 dB taller. With every block loud as well, at three rates and in odd blocks.
    double before = -100.0, after = -100.0;
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (int mode : { off, limit, clip })
            for (double ceiling : { 0.0, -6.0 })
                for (const auto& [all, hz] : { std::pair { false, 331.0 }, { true, 331.0 }, { false, 0.2 * rate } })
                {
                    AntiphaseProcessor p;
                    set (p, "limiter", mode);
                    set (p, "ceiling", ceiling);
                    set (p, "saturation", 1);
                    set (p, "saturationInput", hz > 1000.0 ? 12.0 : 6.0);
                    set (p, "filterOn", all);
                    if (all)
                    {
                        set (p, "drive", 12.0);
                        set (p, "resonance", 1.0);
                        set (p, "cutoff", 3000.0);
                        set (p, "chorus", 3);
                        set (p, "delay", 1);
                        set (p, "output", 12.0);
                    }
                    std::vector<float> in ((size_t) (0.4 * rate));
                    for (size_t i = 0; i < in.size(); ++i)
                    {
                        const double tone = std::sin (2.0 * pi * hz * (double) i / rate);
                        in[i] = (float) (hz > 1000.0 ? tone : tone >= 0.0 ? 1.0 : -1.0);
                    }
                    const auto out = render (p, in, rate, 512, { 512, 1, 37, 300 });
                    const double most = std::max (over (out.left, ceiling), over (out.right, ceiling));
                    (mode == off ? before : after) = std::max (mode == off ? before : after, most);
                    CHECK (allFinite (out));
                    if (mode == off && ! all && ceiling == 0.0)
                    {
                        std::cout << hz << " Hz into the saturation, at " << rate << " Hz: " << most << " dB over full scale\n";
                        CHECK (most > (hz > 1000.0 ? 1.8 : 0.5));
                    }
                    if (mode != off)
                        CHECK (most < 1.0e-5 && most > -3.0);
                }
    std::cout << "limiter: at most " << before << " dB over the ceiling without it, " << after << " with it\n";

    const double rate = 48000.0;
    {   // Off, and on with nothing over the ceiling, it is not there: the same bits, as late as ever.
        const auto in = sine (220.0, rate, 0.4, 0.4);
        AntiphaseProcessor plain;
        const auto expected = render (plain, in, rate, 512).left;
        for (int mode : { off, limit, clip })
        {
            AntiphaseProcessor p;
            set (p, "limiter", mode);
            set (p, "ceiling", mode == off ? -20.0 : -6.0);
            CHECK (render (p, in, rate, 512).left == expected);
            CHECK (p.getLatencySamples() == plain.getLatencySamples());
        }
    }
    // Limit turns a steady sound down and does nothing else to it: the output is the plain one times one number.
    for (double hz : { 30.0, 110.0, 3100.0 })
    {
        std::vector<float> in ((size_t) (0.8 * rate));
        for (size_t i = 0; i < in.size(); ++i)
            in[i] = (float) (0.9 * (2.0 * std::fmod (hz * (double) i / rate, 1.0) - 1.0));
        AntiphaseProcessor plain, p;
        set (p, "limiter", limit);
        set (p, "ceiling", -8.0);
        const auto x = part (render (plain, in, rate, 512).left, 0.4, 0.8, rate), y = part (render (p, in, rate, 512).left, 0.4, 0.8, rate);
        double xy = 0.0, xx = 0.0, rest = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
            xy += (double) x[i] * y[i], xx += (double) x[i] * x[i];
        for (size_t i = 0; i < x.size(); ++i)
            rest += std::pow (y[i] - xy / xx * x[i], 2.0);
        const double left = 0.5 * dB (rest / (xy / xx * xy)) , shown = dB ((double) p.limiterGain.load());
        std::cout << "limiter, saw at " << hz << " Hz: turned down " << dB (xy / xx) << " dB, the panel is told " << shown << "; what else it did: " << left << " dB\n";
        CHECK (left < -50.0);
        CHECK (std::abs (over (y, -8.0)) < 0.2);
        CHECK (shown <= dB (xy / xx) + 0.01 && shown > dB (xy / xx) - 1.0);
    }
    {   // It lets go again: held for 40 ms, two thirds back a tenth of a second on, and in the end the plain sound bit for bit.
        std::vector<float> in = sine (440.0, rate, 3.0, 0.25);
        for (size_t i = 0; i < (size_t) (0.5 * rate); ++i)
            in[i] *= 4.0f;
        AntiphaseProcessor plain, p;
        set (p, "limiter", limit);
        set (p, "ceiling", -12.0);
        const auto x = render (plain, in, rate, 512).left, y = render (p, in, rate, 512).left;
        const auto down = [&] (double at) { return dB (rms (part (y, at, at + 0.005, rate), 0) / rms (part (x, at, at + 0.005, rate), 0)); };
        std::cout << "limiter lets go: " << down (0.4) << " dB while it is loud, " << down (0.51) << ", " << down (0.6) << ", " << down (0.8) << " dB 10, 100 and 300 ms after\n";
        CHECK (std::abs (down (0.4) + 12.0) < 0.1 && std::abs (down (0.51) + 12.0) < 0.1 && down (0.6) > -8.0 && down (0.6) < -2.0 && down (0.8) > -1.0);
        CHECK (part (x, 2.8, 3.0, rate) == part (y, 2.8, 3.0, rate));
    }
    {   // One gain for both sides: a loud left turns a quiet right down with it, and the picture stays where it is. A mono output too.
        for (bool mono : { false, true })
        {
            AntiphaseProcessor p;
            if (mono)
            {
                juce::AudioProcessor::BusesLayout one;
                one.inputBuses.add (juce::AudioChannelSet::mono());
                one.outputBuses.add (juce::AudioChannelSet::mono());
                CHECK (p.setBusesLayout (one));
            }
            set (p, "limiter", limit);
            set (p, "ceiling", -6.0);
            p.setRateAndBufferSizeDetails (rate, 4800);
            p.prepareToPlay (rate, 4800);
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> buf (mono ? 1 : 2, 4800);
            for (int n = 0; n < 4; ++n)
            {
                for (int i = 0; i < 4800; ++i)
                    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                        buf.setSample (ch, i, (float) ((ch == 0 ? 1.0 : 0.1) * std::sin (2.0 * pi * 1000.0 * i / rate)));
                p.processBlock (buf, midi);
            }
            CHECK (std::abs (dB ((double) buf.getMagnitude (0, 0, 4800)) + 6.0) < 0.05);
            if (! mono)
                CHECK (std::abs (dB ((double) buf.getMagnitude (1, 0, 4800)) + 26.0) < 0.1);
        }
    }
    {   // Clip cuts where the circuits run, so that little folds back into the sound: all that is no harmonic of a 4.1 kHz tone cut 12 dB deep.
        AntiphaseProcessor p;
        set (p, "limiter", clip);
        set (p, "ceiling", -12.0);
        const auto in = sine (4100.0, rate, 0.6, 1.0);
        auto naive = part (in, 0.4, 0.6, rate);
        for (float& v : naive)
            v = std::clamp (v, -0.2512f, 0.2512f);
        const auto foreign = [&] (const std::vector<float>& y)   // dB from the tone
        {
            double rest = std::pow (rms (y, 0), 2.0);
            for (int k = 1; k <= 5; ++k)
                rest -= 0.5 * std::pow (10.0, toneDb (y, 4100.0 * k, rate, 1.0, 0.2) / 10.0);
            return 10.0 * std::log10 (std::max (2.0 * rest, 1.0e-20)) - toneDb (y, 4100.0, rate, 1.0, 0.2);
        };
        const double ours = foreign (part (render (p, in, rate, 512).left, 0.4, 0.6, rate));
        std::cout << "clip, 4.1 kHz cut 12 dB deep: what does not belong to it " << ours << " dB from the tone; cut at the host's rate alone " << foreign (naive) << "\n";
        CHECK (ours < -55.0);
    }
}

static void testOldSession()
{
    const char* saved = R"(<state><PARAM id="chorus" value="2.0"/><PARAM id="cutoff" value="1250.001098632812"/>
        <PARAM id="drive" value="0.0"/><PARAM id="hpf" value="1.0"/><PARAM id="noise" value="2.384185791015625e-6"/>
        <PARAM id="output" value="0.0"/><PARAM id="resonance" value="0.0"/></state>)";
    AntiphaseProcessor p;
    juce::MemoryBlock block;
    juce::AudioProcessor::copyXmlToBinary (*juce::parseXML (saved), block);
    p.setStateInformation (block.getData(), (int) block.getSize());
    CHECK (p.apvts.getParameter ("chorus")->getCurrentValueAsText() == "II");
    CHECK (p.apvts.getParameter ("cutoff")->getCurrentValueAsText() == "1.25 kHz");
    set (p, "chorus", 3);
    CHECK (p.apvts.getParameter ("chorus")->getCurrentValueAsText() == "I+II");
    // It knows nothing of the controls added since, which stay where a new instance has them.
    CHECK (p.apvts.getParameter ("channels") != nullptr && p.apvts.getParameter ("channels")->getCurrentValueAsText() == "Matched");
    CHECK (p.apvts.getParameter ("filter") != nullptr && p.apvts.getParameter ("filter")->getCurrentValueAsText() == "OTA");
    CHECK (p.apvts.getParameter ("delay") != nullptr && p.apvts.getParameter ("delay")->getCurrentValueAsText() == "Off");
    CHECK (p.apvts.getParameter ("order") != nullptr && p.apvts.getParameter ("order")->getCurrentValueAsText() == "Filter > Chorus > Delay");
    CHECK (p.apvts.getParameter ("filterOn") != nullptr && p.apvts.getParameter ("filterOn")->getCurrentValueAsText() == "On");
    CHECK (p.apvts.getParameter ("delaySync") != nullptr && p.apvts.getParameter ("delaySync")->getCurrentValueAsText() == "Off");
    CHECK (p.apvts.getParameter ("overload") != nullptr && p.apvts.getParameter ("overload")->getCurrentValueAsText() == "0");
    CHECK (p.apvts.getParameter ("overdrive") != nullptr && p.apvts.getParameter ("overdrive")->getCurrentValueAsText() == "Off");
    CHECK (p.apvts.getParameter ("overdrivePlace") != nullptr && p.apvts.getParameter ("overdrivePlace")->getCurrentValueAsText() == "1st");
    CHECK (p.apvts.getParameter ("autoGain") != nullptr && p.apvts.getParameter ("autoGain")->getCurrentValueAsText() == "Off");
    CHECK (p.apvts.getParameter ("saturation") != nullptr && p.apvts.getParameter ("saturation")->getCurrentValueAsText() == "Off");
    CHECK (p.apvts.getParameter ("limiter") != nullptr && p.apvts.getParameter ("limiter")->getCurrentValueAsText() == "Off");
    CHECK (p.apvts.getParameter ("saturationPlace") != nullptr && p.apvts.getParameter ("saturationPlace")->getCurrentValueAsText() == "5th");
    CHECK (p.apvts.getParameter ("compressor") != nullptr && p.apvts.getParameter ("compressor")->getCurrentValueAsText() == "Off");
    CHECK (p.apvts.getParameter ("compressorPlace") != nullptr && p.apvts.getParameter ("compressorPlace")->getCurrentValueAsText() == "6th");
    // The filter switch is stored by position: the second of two is the second of four.
    juce::AudioProcessor::copyXmlToBinary (*juce::parseXML (R"(<state><PARAM id="filter" value="1.0"/></state>)"), block);
    p.setStateInformation (block.getData(), (int) block.getSize());
    CHECK (p.apvts.getParameter ("filter")->getCurrentValueAsText() == "Ladder");
}

static void testOutputWave()
{
    // What the panel's oscilloscope is given: the very samples that left the plugin, at any rate, in mono as in stereo.
    for (double rate : { 44100.0, 96000.0 })
        for (int outs : { 2, 1 })
        {
            AntiphaseProcessor p;
            juce::AudioProcessor::BusesLayout layout;
            layout.inputBuses.add (outs == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
            layout.outputBuses.add (outs == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
            CHECK (p.setBusesLayout (layout));
            set (p, "chorus", 1);   // so that the two sides differ
            p.prepareToPlay (rate, 512);
            juce::AudioBuffer<float> buffer (outs, 512);
            juce::MidiBuffer midi;
            const int count = (int) (0.03 * rate);
            std::vector<float> sent[2], left ((size_t) count), right ((size_t) count);
            juce::Random random (1);
            for (int block = 0; block < 100; ++block)
            {
                for (int ch = 0; ch < outs; ++ch)
                    for (int i = 0; i < 512; ++i)
                        buffer.setSample (ch, i, 0.5f * random.nextFloat() - 0.25f);
                p.processBlock (buffer, midi);
                for (int side = 0; side < 2; ++side)
                    sent[side].insert (sent[side].end(), buffer.getReadPointer (juce::jmin (side, outs - 1)), buffer.getReadPointer (juce::jmin (side, outs - 1)) + 512);
            }
            CHECK (p.outputWave.written.load() == 51200u);
            CHECK (juce::exactlyEqual (p.outputWave.rate.load(), rate));
            p.outputWave.latest (left.data(), right.data(), count);
            const auto at = std::search (sent[0].begin(), sent[0].end(), left.begin(), left.end());
            CHECK (at != sent[0].end());
            if (at != sent[0].end())
            {
                const auto from = at - sent[0].begin();
                CHECK (std::equal (right.begin(), right.end(), sent[1].begin() + from));
                CHECK (from >= (long) sent[0].size() - 2 * count);   // and no older than one more window
            }
        }

    // The picture stands still: whenever it is looked at, a steady tone begins at the same place of its cycle, one with
    // three rises through zero in every cycle too.
    OutputWave wave;
    std::vector<float> first (1440), now (1440), other (1440), tone (400);
    double phase = 0.0, worst = 0.0;
    for (int look = 0; look < 40; ++look)
    {
        for (auto& x : tone)
        {
            x = (float) (0.1 * std::sin (phase) + 0.1 * std::sin (3.0 * phase + 0.4));
            phase += 2.0 * juce::MathConstants<double>::pi * 110.3 / 48000.0;
        }
        wave.push (tone.data(), tone.data(), 397);   // not in step with the tone
        phase -= 3.0 * 2.0 * juce::MathConstants<double>::pi * 110.3 / 48000.0;
        wave.latest (now.data(), other.data(), 1440);
        if (look == 10)
            first = now;
        if (look > 10)
            for (size_t i = 0; i < now.size(); ++i)
                worst = std::max (worst, (double) std::abs (now[i] - first[i]));
    }
    std::cout << "oscilloscope: a steady tone moves by " << worst << " of 0.2 between looks\n";
    CHECK (worst < 0.015);   // the beginning is on a whole sample

    // A side on its own is followed too, and silence is silence.
    std::vector<float> silent (4800, 0.0f), sine (4800);
    for (size_t i = 0; i < sine.size(); ++i)
        sine[i] = (float) std::sin (0.05 * (double) i);
    wave.push (silent.data(), sine.data(), 4800);
    wave.latest (now.data(), other.data(), 1440);
    CHECK (now[700] == 0.0f && other[0] >= 0.0f && other[0] < 0.051f && other[5] > other[0]);
}

// Development aid, not a test: writes a picture of the panel in a lively state. `state` may be "sing" (the
// filter singing above hearing), "both" (Chorus I+II) or "ladder" (the second filter, channels apart).
static int screenshot (const char* path, const std::string& state)
{
    const bool singing = state == "sing";
    const double rate = 48000.0;
    AntiphaseProcessor p;
    set (p, "drive", singing ? 0.0 : 6.0);
    set (p, "cutoff", singing ? 40000.0 : 1800.0);
    set (p, "resonance", singing ? 1.0 : 0.72);
    set (p, "hpf", singing ? 1 : 2);
    set (p, "chorus", singing ? 0 : state == "both" ? 3 : 1);
    set (p, "output", singing ? 0.0 : -3.0);
    set (p, "filter", state == "ladder" ? 1 : state == "twopole" ? 3 : 0);
    set (p, "channels", state == "ladder" ? 1 : 0);
    set (p, "overload", state == "ladder" ? 0.7 : 0.0);
    if (state == "delay" || state == "ladder")
    {
        set (p, "delay", 1);
        set (p, "delayTime", 380.0);
        set (p, "delayRepeats", 0.6);
        set (p, "delayLevel", -3.0);
        set (p, "order", state == "delay" ? 1 : 0);
    }
    if (state == "overdrive" || state == "soft")   // the overdrive in front, the delay behind
    {
        set (p, "overdrive", 1);
        set (p, "overdriveMode", state == "soft" ? 0 : 1);
        set (p, "overdriveGain", 0.7);
        set (p, "overdriveTone", 0.6);
        set (p, "overdriveVolume", 0.8);
        set (p, "saturation", 1);
        set (p, "saturationAmount", 0.9);
        set (p, "saturationCurve", 20.0);
        set (p, "delay", 1);
        set (p, "delayTime", 380.0);
        set (p, "delayRepeats", 0.5);
        set (p, "limiter", 1);
        set (p, "ceiling", -6.0);
        set (p, "compressor", 1);
        set (p, "compressorThreshold", -24.0);
    }
    if (state == "sync")   // the delay by note, one too long for the unit at the 120 a host-less run assumes; filter off
    {
        set (p, "delay", 1);
        set (p, "delaySync", 1);
        set (p, "delayNote", 9);
        set (p, "filterOn", 0);
    }
    auto in = sine (110.0, rate, 0.75, 0.5);
    for (size_t i = 0; i < in.size(); ++i)   // something with harmonics in it
        in[i] = (float) (0.5 * (2.0 * std::fmod (110.0 * (double) i / rate, 1.0) - 1.0));
    render (p, in, rate, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    if (auto* timer = dynamic_cast<juce::Timer*> (editor.get()))
        timer->timerCallback();
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (path));
    file.deleteFile();
    juce::FileOutputStream out (file);
    return out.openedOk() && juce::PNGImageFormat().writeImageToStream (image, out) ? 0 : 1;
}

static void testSampleRates()
{
    // Resonance at maximum, no input, Cutoff at 1 kHz: the filter sings at 1 kHz, at full scale, whatever
    // rate the host runs at. (The dial is tuned the way the factory tunes the instrument: by this pitch.)
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        AntiphaseProcessor p;
        set (p, "cutoff", 1000.0);
        set (p, "resonance", 1.0);
        const auto out = render (p, std::vector<float> ((size_t) (0.6 * rate), 0.0f), rate, 512);
        const auto from = (size_t) (0.4 * rate);
        const double hz = pitchHz (out.left, from, rate);
        const double cents = 1200.0 * std::log2 (std::max (hz, 1.0) / 1000.0), level = dB (rms (out.left, from) * std::sqrt (2.0));
        std::cout << "plugin at " << rate << " Hz: self-oscillation " << hz << " Hz (" << cents << " cents), " << level
                  << " dB re full scale; latency " << p.getLatencySamples() << " samples\n";
        CHECK (std::abs (cents) < 10.0);
        CHECK (std::abs (level) < 0.2);
    }
    // The chorus at the other internal rate the plugin uses (352.8 kHz, for 44.1 kHz and its multiples).
    double lo = 1.0, hi = 0.0, worstSum = 0.0;
    CHECK (std::abs (chorusLfoHz (1, 2.8, lo, hi, worstSum, 352800.0) / 0.553 - 1.0) < 0.01);
    CHECK (std::abs (lo / circuit::chorusDelayMin - 1.0) < 0.01 && std::abs (hi / circuit::chorusDelayMax - 1.0) < 0.01);
}

static void testRealTimeFactor()
{
    // The expensive case: stereo at 48 kHz (circuit at 384 kHz), filter singing, Chorus I+II (four lines), delay on. Once per filter,
    // and once more with the ladder's overload loop in and driven against its limits.
    const double rate = 48000.0, seconds = 2.0;
    for (int filter : { 0, 1, 2, 3, 4, 5 })   // the last two are the third and the fourth filter by themselves
    {
        AntiphaseProcessor p;
        if (p.apvts.getParameter ("filter") != nullptr)
            set (p, "filter", filter >= 4 ? filter - 2 : std::min (filter, 1));
        if (filter == 2 || filter == 3)
            set (p, "overload", 1.0);
        if (filter == 3)   // the overdrive in front of it all, its two stages against their supply, saturation behind it all, and Auto Gain
        {
            set (p, "overdrive", 1);
            set (p, "overdriveMode", 1);
            set (p, "overdriveGain", 1.0);
            set (p, "saturation", 1);
            set (p, "saturationBands", 1);
            set (p, "autoGain", 1);
            set (p, "limiter", 1);
            set (p, "compressor", 1);
        }
        set (p, "cutoff", 1000.0);
        set (p, "resonance", 1.0);
        set (p, "chorus", 3);
        set (p, "delay", 1);
        const auto in = sine (220.0, rate, seconds, 0.3);
        const auto start = std::chrono::steady_clock::now();
        const auto out = render (p, in, rate, 512);
        const double took = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
        std::cout << "plugin CPU with everything on, " << (filter == 0 ? "first filter" : filter == 1 ? "ladder" : filter == 2 ? "ladder with its overload loop" : filter == 4 ? "current filter" : filter == 5 ? "two-pole filter" : "that, overdrive, saturation, compressor, auto gain and limiter") << ": " << took / seconds << " seconds per second of audio (one core)\n";
        CHECK (allFinite (out));
        CHECK (took / seconds < 0.4);
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juce;
    std::cout << std::unitbuf;   // so a crash does not swallow what was printed before it
    if (argc >= 2 && std::string (argv[1]) == "--trim")
        return trimResonance();
    if (argc >= 2 && std::string (argv[1]) == "--trim-delay")
        return trimEcho();
    if (argc >= 3 && std::string (argv[1]) == "--screenshot")
        return screenshot (argv[2], argc >= 4 ? argv[3] : "");

    // All of them in turn, or with "--part 2/6" every sixth from the second on, so that six runs side by side are
    // the whole suite sooner. The last one times the plugin: "--part cpu" is that one alone, on a quiet machine.
    void (*const tests[]) () = {
        testHpfCorners, testHpfBoost, testHpfMatchesSpice, testHpfDiscrete, testLowPassSmallSignal,
        testLowPassMatchesSpice, testLowPassSelfOscillation, testLowPassResponse, testLadderAmplifier, testCurrentMatchesSpice, testCurrentSings, testTwoPoleMatchesSpice, testTwoPoleSings,
        testLadderResponse, testLadderSings, testLadderMatchesSpice, testOverloadStages, testOverloadLoop,
        testOverloadMatchesSpice, testOverdriveNetwork, testOverdriveAmplifier, testOverdriveRest,
        testAutoGain, testSaturation, testChainPlaces, testSaturationInPlugin, testCompressorMatchesSpice, testCompressorFactory, testCompressorInPlugin, testLimiter, testOverdriveSmallSignal, testOverdriveMatchesSpice, testOverdriveFactory, testChorusOffIsDry,
        testChorusLfo, testChorusBoth, testChorusKeepsSides, testChorusFiltersMatchSpice, testChorusDelayAndLevel,
        testChorusSaturation, testChorusNoise, testUnityWhenOpen, testParametersWired, testBlockSizes,
        testNonFiniteInput, testMonoLayouts, testParameterJumps, testPathIsClean, testBypass, testParameterSweep, testEditor, testOutputWave,
        testEchoLimiterMatchesSpice, testEchoFiltersMatchSpice, testEchoCompander, testEchoTrims,
        testEchoSpecification, testOldSession, testChainUnchanged, testDelayInPlugin, testDelayBadInput,
        testChannelsApart, testOverloadInPlugin, testOverdriveInPlugin, testFilterSwitch, testFilterOff,
        testSampleRates,
    };
    const std::string part = argc >= 3 && std::string (argv[1]) == "--part" ? argv[2] : "";
    int first = 1, parts = 1;
    if (part != "cpu" && ! part.empty() && (std::sscanf (part.c_str(), "%d/%d", &first, &parts) != 2 || first < 1 || first > parts))
        return 2;
    if (part != "cpu")
        for (size_t i = (size_t) first - 1; i < std::size (tests); i += (size_t) parts)
            tests[i]();
    if (part.empty() || part == "cpu")
        testRealTimeFactor();

    std::cout << (failures == 0 ? "ALL TESTS PASSED\n" : "TESTS FAILED\n");
    return failures == 0 ? 0 : 1;
}
