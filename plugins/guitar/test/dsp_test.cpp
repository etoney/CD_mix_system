// Offline checks (no JUCE): the chain is transparent with every stage off, safe and level-sane with them on,
// RESONANCE cuts a ringing peak, DELTA plays only what's removed, and the Oracle flags each simulated amp problem.
#include "guitar_sim.h"
#include "../Source/Oracle.h"
#include <cstdio>
#include <string>

static int failures = 0;
static void check (bool ok, const std::string& what) { std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str()); if (! ok) ++failures; }

static double rms (const std::vector<float>& v, size_t from = 0)
{
    double s = 0; for (size_t i = from; i < v.size(); ++i) s += (double) v[i] * v[i];
    return std::sqrt (s / (double) std::max<size_t> (1, v.size() - from));
}

struct Run { std::vector<float> L, R; kraken::Engine* e; };

static void runEngine (kraken::Engine& e, std::vector<float>& L, std::vector<float>& R, int block = 512, int numCh = 2)
{
    for (size_t i = 0; i < L.size(); i += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, L.size() - i);
        float* ch[2] = { L.data() + i, R.data() + i };
        e.process (ch, numCh, n);
    }
}

static double bandEnergy (const std::vector<float>& x, float sr, float f, size_t from)
{
    kraken::Biquad bp; bp.bandpass (sr, f, 8.0);
    double s = 0; for (size_t i = 0; i < x.size(); ++i) { const float y = bp.process (x[i]); if (i >= from) s += (double) y * y; }
    return s;
}

int main()
{
    for (float sr : { 44100.0f, 48000.0f, 96000.0f })
    {
        sim::Amp a; std::vector<float> R;
        auto L = sim::render (a, sr, 6.0f, &R);
        const auto inL = L;
        // 1) every stage off: a pure delay of exactly latency() samples
        {
            kraken::Engine e; e.prepare (sr, 512);
            kraken::Params p; p.lowCutOn = p.highCutOn = p.tameOn = p.harshOn = p.sculptOn = p.glueOn = false;
            e.setParams (p);
            auto l = L, r = R; runEngine (e, l, r, 333);
            const int lat = e.latency();
            double err = 0, sig = 0;
            for (size_t i = (size_t) sr; i < l.size(); ++i) { const double d = l[i] - inL[i - (size_t) lat]; err += d * d; sig += (double) inL[i - (size_t) lat] * inL[i - (size_t) lat]; }
            const double nullDb = 10 * std::log10 (err / sig + 1e-30);
            check (nullDb < -60, "sr " + std::to_string ((int) sr) + ": all stages off nulls against the input delayed by " + std::to_string (lat) + " samples (" + std::to_string ((int) nullDb) + " dB)");
        }
        // 2) defaults: finite, level within a few dB
        {
            kraken::Engine e; e.prepare (sr, 512); e.setParams ({});
            auto l = L, r = R; runEngine (e, l, r);
            bool finite = true; for (auto v : l) finite = finite && std::isfinite (v);
            const double dB = 20 * std::log10 (rms (l, (size_t) sr) / rms (inL, (size_t) sr));
            check (finite, "sr " + std::to_string ((int) sr) + ": defaults produce finite audio");
            check (std::abs (dB) < 6.0, "sr " + std::to_string ((int) sr) + ": defaults keep the level (" + std::to_string (dB) + " dB)");
        }
    }

    const float sr = 48000;
    // 3) RESONANCE cuts a ringing 1.7 kHz peak more than its neighbours
    {
        sim::Amp a; a.resonanceDb = 14; std::vector<float> R;
        auto L = sim::render (a, sr, 8.0f, &R);
        auto run = [&] (float depth)
        {
            kraken::Engine e; e.prepare (sr, 512);
            kraken::Params p; p.lowCutOn = p.highCutOn = p.harshOn = p.sculptOn = p.glueOn = false; p.tameOn = depth > 0; p.tameDepth = depth; p.tameSharp = 0.8f;
            e.setParams (p);
            auto l = L, r = R; runEngine (e, l, r);
            return l;
        };
        const auto off = run (0), on = run (0.8f);
        const size_t from = (size_t) sr * 2;
        const double cutPeak = 10 * std::log10 (bandEnergy (on, sr, 1700, from) / bandEnergy (off, sr, 1700, from));
        const double cutNear = 10 * std::log10 (bandEnergy (on, sr, 900, from) / bandEnergy (off, sr, 900, from));
        std::printf ("   resonance: 1.7 kHz %.1f dB, 900 Hz %.1f dB\n", cutPeak, cutNear);
        check (cutPeak < -3.0 && cutPeak < cutNear - 2.0, "RESONANCE ducks the ringing peak, not its neighbours");
    }
    // 4) DELTA is much quieter than the full signal; HARSHNESS works harder on a harsh amp
    {
        auto runDelta = [&] (sim::Amp a, float& gr)
        {
            std::vector<float> R; auto L = sim::render (a, sr, 6.0f, &R);
            kraken::Engine e; e.prepare (sr, 512);
            kraken::Params p; p.delta = true; p.harshAmount = 0.6f; e.setParams (p);
            auto l = L, r = R;
            double sum = 0; int cnt = 0;
            for (size_t i = 0; i + 512 <= l.size(); i += 512) { float* ch[2] = { l.data() + i, r.data() + i }; e.process (ch, 2, 512); if (i > (size_t) sr) { sum += e.grHarsh.load(); ++cnt; } }
            gr = (float) (sum / std::max (1, cnt));
            return 20 * std::log10 (rms (l, (size_t) sr) / rms (L, (size_t) sr));
        };
        sim::Amp normal, harsh; harsh.presenceDb = 10;
        float grN = 0, grH = 0;
        const double relN = runDelta (normal, grN), relH = runDelta (harsh, grH);
        std::printf ("   delta level %.1f dB (harsh amp %.1f dB), average harshness cut %.1f dB vs %.1f dB on the harsh amp\n", relN, relH, grN, grH);
        check (relN < -8.0 && relN > -60.0, "DELTA plays only what is removed (quieter, not silent)");
        check (grH > grN + 1.5f && grN < 1.5f, "HARSHNESS leaves a balanced amp nearly alone and cuts a harsh one");
    }
    // 5) mono buses work
    {
        sim::Amp a; std::vector<float> R;
        auto L = sim::render (a, sr, 3.0f, &R);
        kraken::Engine e; e.prepare (sr, 256); e.setParams ({});
        auto l = L; runEngine (e, l, l, 256, 1);
        bool finite = true; for (auto v : l) finite = finite && std::isfinite (v);
        check (finite && rms (l) > 1e-4, "mono in / mono out");
    }

    // 6) the Oracle on simulated amps
    struct Case { const char* name; sim::Amp a; std::vector<const char*> warn; std::vector<const char*> calm; std::vector<const char*> flag; };
    std::vector<Case> cases;
    auto add = [&] (const char* n, auto f, std::vector<const char*> w, std::vector<const char*> calm, std::vector<const char*> flag = {}) { sim::Amp a; f (a); cases.push_back ({ n, a, w, calm, flag }); };
    add ("a mix-ready high-gain amp", [] (auto&) {}, {}, { "GAIN", "SPACE", "LOWS", "MUD", "HARSH", "FIZZ", "LEVEL", "NOISE" });
    add ("a clean amp", [] (auto& a) { a.gain = 1; }, {}, { "GAIN", "SPACE", "LOWS", "MUD", "HARSH", "FIZZ", "LEVEL" });
    add ("a lot of gain", [] (auto& a) { a.gain = 300; }, {}, { "LOWS", "MUD", "FIZZ" });
    add ("reverb on the amp", [] (auto& a) { a.reverb = 0.2f; }, { "SPACE" }, { "LOWS", "MUD", "HARSH", "FIZZ" });
    add ("stereo reverb on the amp", [] (auto& a) { a.reverb = 0.2f; a.stereoFx = true; }, { "SPACE" }, { "LOWS", "MUD" });
    add ("delay on the amp", [] (auto& a) { a.echo = 0.3f; }, { "SPACE" }, { "LOWS", "MUD" });
    // low end and mud are what Kraken's EQ fixes best, so these get an amber lamp, not a red one
    add ("boomy amp", [] (auto& a) { a.bassDb = 12; }, {}, { "HARSH", "FIZZ", "SPACE" }, { "LOWS" });
    add ("muddy amp", [] (auto& a) { a.mudDb = 9; }, {}, { "FIZZ", "SPACE" }, { "MUD" });
    add ("harsh amp", [] (auto& a) { a.presenceDb = 10; }, { "HARSH" }, { "LOWS", "MUD", "SPACE" });
    add ("fizzy amp (no cab)", [] (auto& a) { a.cabCut = 14000; }, { "FIZZ" }, { "LOWS", "MUD", "SPACE" });
    add ("noisy amp", [] (auto& a) { a.noiseDb = -50; }, { "NOISE" }, { "SPACE", "LOWS" });
    add ("clipping amp", [] (auto& a) { a.clip = true; }, { "LEVEL" }, { "LOWS", "MUD" });
    for (auto& c : cases)
    {
        std::vector<float> R;
        auto L = sim::render (c.a, sr, 12.0f, &R);
        kraken::Engine e; e.prepare (sr, 512); e.setParams ({});
        runEngine (e, L, R);
        const auto r = kraken::readOracle (e.oracle);
        std::string lamps;
        for (auto& ck : r.checks) lamps += std::string (" ") + ck.name + ":" + "?o!X"[(int) ck.lamp];
        auto lampOf = [&] (const char* n) { for (auto& ck : r.checks) if (std::string (ck.name) == n) return ck.lamp; return kraken::Lamp::Unknown; };
        bool ok = r.enough;
        for (auto* w : c.warn) ok = ok && lampOf (w) == kraken::Lamp::Warn;
        for (auto* q : c.calm) ok = ok && lampOf (q) != kraken::Lamp::Warn && lampOf (q) != kraken::Lamp::Caution;
        for (auto* f : c.flag) ok = ok && (lampOf (f) == kraken::Lamp::Warn || lampOf (f) == kraken::Lamp::Caution);
        check (ok, std::string ("Oracle on ") + c.name + ":" + lamps);
    }
    // 6b) the SATURATION gauge rises with gain, and the GAIN lamp goes red past a real high-gain tone
    //     (the simulated clipper can't get as saturated as a real high-gain amp, so the red case is set directly)
    {
        auto satFor = [&] (float g) { sim::Amp a; a.gain = g; std::vector<float> R; auto L = sim::render (a, sr, 8.0f, &R); kraken::Engine e; e.prepare (sr, 512); e.setParams ({}); runEngine (e, L, R); return kraken::readOracle (e.oracle).sat; };
        const float s1 = satFor (1), s8 = satFor (8), s300 = satFor (300);
        std::printf ("   saturation: clean %.1f, crunch %.1f, a lot of gain %.1f\n", s1, s8, s300);
        check (s8 > s1 + 0.5f && s300 > s8 + 0.5f, "SATURATION rises with the amp's gain");
        auto lampAt = [] (float flat, float crest)
        {
            kraken::OracleFeatures o; o.activeSeconds = 6.0f; o.flatness = flat; o.crestDb = crest; o.levelDb = -20.0f;
            for (int b = 0; b < kraken::OracleFeatures::kBands; ++b) o.bandDb[(size_t) b] = -30.0f;
            for (auto& ck : kraken::readOracle (o).checks) if (std::string (ck.name) == "GAIN") return ck.lamp;
            return kraken::Lamp::Unknown;
        };
        check (lampAt (0.52f, 8.0f) == kraken::Lamp::Ok && lampAt (0.70f, 6.0f) == kraken::Lamp::Warn,
               "GAIN: a real high-gain rhythm tone is fine, a squashed wall of fuzz is red");
    }
    // 7) LEARN moves the chain the right way
    {
        auto learnFor = [&] (sim::Amp a) { std::vector<float> R; auto L = sim::render (a, sr, 10.0f, &R); kraken::Engine e; e.prepare (sr, 512); e.setParams ({}); runEngine (e, L, R); return kraken::learnSettings (e.oracle, {}); };
        sim::Amp base, boomy, fizzy, muddy; boomy.bassDb = 12; fizzy.cabCut = 14000; muddy.mudDb = 9;
        const auto b = learnFor (base), bo = learnFor (boomy), fz = learnFor (fizzy), md = learnFor (muddy);
        check (bo.lowCut > b.lowCut + 20, "LEARN raises LOW CUT on a boomy amp");
        check (fz.highCut < b.highCut - 2000, "LEARN lowers HIGH CUT on a fizzy amp");
        check (md.mud > b.mud + 2, "LEARN cuts more MUD on a muddy amp");
    }
    // 8) once Kraken's chain is set for it (LEARN), the low-end lamp stops asking for amp changes
    {
        sim::Amp a; a.bassDb = 12;
        std::vector<float> R; auto L = sim::render (a, sr, 10.0f, &R);
        kraken::Engine e; e.prepare (sr, 512); e.setParams ({}); runEngine (e, L, R);
        auto lampOf = [] (const kraken::Reading& r, const char* n) { for (auto& ck : r.checks) if (std::string (ck.name) == n) return ck.lamp; return kraken::Lamp::Unknown; };
        const auto learned = kraken::learnSettings (e.oracle, {});
        kraken::Params off = learned; off.lowCutOn = false;
        const auto withChain = kraken::readOracle (e.oracle, &learned), without = kraken::readOracle (e.oracle, &off);
        check (lampOf (withChain, "LOWS") == kraken::Lamp::Ok && lampOf (without, "LOWS") != kraken::Lamp::Ok,
               "LOWS goes green once Guitar's LOW CUT is set for it, and not while LOW CUT is off");
    }
    std::printf ("%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
