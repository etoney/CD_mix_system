// Offline checks (no JUCE): the chain is transparent with every stage off, safe and level-sane with them on,
// each stage does its job on simulated drums (gate, ring, transient, harshness, glue / smash, clipper),
// HEAR REMOVED plays only what's removed, and the Oracle flags each simulated recording problem per source.
#include "drum_sim.h"
#include "../Source/Oracle.h"
#include <cstdio>
#include <algorithm>
#include <functional>
#include <string>

static int failures = 0;
static void check (bool ok, const std::string& what) { std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str()); if (! ok) ++failures; }

static double rms (const std::vector<float>& v, size_t from = 0, size_t to = 0)
{
    if (to == 0 || to > v.size()) to = v.size();
    double s = 0; for (size_t i = from; i < to; ++i) s += (double) v[i] * v[i];
    return std::sqrt (s / (double) std::max<size_t> (1, to - from));
}

static void runEngine (makara::Engine& e, std::vector<float>& L, std::vector<float>& R, int block = 512, int numCh = 2)
{
    for (size_t i = 0; i < L.size(); i += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, L.size() - i);
        float* ch[2] = { L.data() + i, R.data() + i };
        e.process (ch, numCh, n);
    }
}

static double bandEnergy (const std::vector<float>& x, float sr, float f, size_t from, float q = 8.0f)
{
    makara::Biquad bp; bp.bandpass (sr, f, q);
    double s = 0; for (size_t i = 0; i < x.size(); ++i) { const float y = bp.process (x[i]); if (i >= from) s += (double) y * y; }
    return s;
}

static makara::Params allOff()
{
    makara::Params p;
    p.lowCutOn = p.gateOn = p.ringOn = p.transOn = p.harshOn = p.sculptOn = p.glueOn = p.clipOn = false;
    return p;
}

// energy (dB) of the output over the windows [t + a, t + b) after each hit of the given drum types, vs the input
static double windowChange (const std::vector<float>& in, const std::vector<float>& out, int lat, float sr, std::initializer_list<int> types, float a, float b, float seconds)
{
    double ei = 0, eo = 0;
    for (auto& v : sim::pattern (seconds))
    {
        bool want = false; for (int t : types) want = want || v.type == t;
        if (! want || v.t0 < 1.0f) continue;
        const size_t s0 = (size_t) ((v.t0 + a) * sr), s1 = std::min (in.size(), (size_t) ((v.t0 + b) * sr));
        for (size_t i = s0; i < s1 && i + (size_t) lat < out.size(); ++i) { ei += (double) in[i] * in[i]; eo += (double) out[i + (size_t) lat] * out[i + (size_t) lat]; }
    }
    return 10 * std::log10 ((eo + 1e-20) / (ei + 1e-20));
}

int main()
{
    for (float sr : { 44100.0f, 48000.0f, 96000.0f })
    {
        sim::Kit k; std::vector<float> R;
        auto L = sim::render (k, sr, 6.0f, &R);
        const auto inL = L;
        // 1) every stage off: a pure delay of exactly latency() samples
        {
            makara::Engine e; e.prepare (sr, 512);
            e.setParams (allOff());
            auto l = L, r = R; runEngine (e, l, r, 333);
            const int lat = e.latency();
            double err = 0, sig = 0;
            for (size_t i = (size_t) sr; i < l.size(); ++i) { const double d = l[i] - inL[i - (size_t) lat]; err += d * d; sig += (double) inL[i - (size_t) lat] * inL[i - (size_t) lat]; }
            const double nullDb = 10 * std::log10 (err / sig + 1e-30);
            check (nullDb < -60, "sr " + std::to_string ((int) sr) + ": all stages off nulls against the input delayed by " + std::to_string (lat) + " samples (" + std::to_string ((int) nullDb) + " dB)");
        }
        // 2) defaults, and everything turned up: finite, level within a few dB
        for (int hot = 0; hot < 2; ++hot)
        {
            makara::Engine e; e.prepare (sr, 512);
            makara::Params p;
            if (hot) { p.gateOn = true; p.gateThr = -30; p.ringDepth = 1; p.attack = 1; p.sustain = -1; p.harshAmount = 1; p.thump = 6; p.box = 10; p.crack = 6; p.air = 6; p.glue = 1; p.smash = 1; p.clip = 1; }
            e.setParams (p);
            auto l = L, r = R; runEngine (e, l, r);
            bool finite = true; for (auto v : l) finite = finite && std::isfinite (v);
            float pk = 0; for (size_t i = (size_t) sr; i < l.size(); ++i) pk = std::max (pk, std::abs (l[i]));
            const double dB = 20 * std::log10 (rms (l, (size_t) sr) / rms (inL, (size_t) sr));
            const std::string what = hot ? "every control turned up" : "defaults";
            check (finite && pk < 1.5f, "sr " + std::to_string ((int) sr) + ": " + what + " produce finite, sane audio (peak " + std::to_string (pk) + ")");
            check (std::abs (dB) < (hot ? 9.0 : 4.0), "sr " + std::to_string ((int) sr) + ": " + what + " keep the level (" + std::to_string (dB) + " dB)");
        }
    }

    const float sr = 48000;
    const float secs = 10.0f;
    // 3) RING ducks a ringing snare overtone (920 Hz) more than the snare's body, and leaves the hit alone
    {
        sim::Kit k; k.source = makara::kSnare; k.ringDb = 10; std::vector<float> R;
        auto L = sim::render (k, sr, secs, &R);
        auto run = [&] (float depth)
        {
            makara::Engine e; e.prepare (sr, 512);
            auto p = allOff(); p.ringOn = depth > 0; p.ringDepth = depth; p.ringFocus = 0.7f;
            e.setParams (p);
            auto l = L, r = R; runEngine (e, l, r);
            return l;
        };
        const auto off = run (0), on = run (0.8f);
        const size_t from = (size_t) sr * 2;
        const double cutRing = 10 * std::log10 (bandEnergy (on, sr, 920, from) / bandEnergy (off, sr, 920, from));
        const double cutBody = 10 * std::log10 (bandEnergy (on, sr, 190, from) / bandEnergy (off, sr, 190, from));
        std::printf ("   ring: 920 Hz overtone %.1f dB, 190 Hz body %.1f dB\n", cutRing, cutBody);
        check (cutRing < -3.0 && cutRing < cutBody - 2.0, "RING ducks the ringing overtone, not the drum's body");
    }
    // 4) GATE: on a kick mic with snare and hat bleed, the bleed drops a lot and the kick hits stay whole,
    //    both at a hand-set threshold and at the one AUTO-SET picks
    {
        sim::Kit k; k.source = makara::kKick; k.bleedDb = -18; std::vector<float> R;
        auto L = sim::render (k, sr, secs, &R);
        auto measureGate = [&] (const makara::Params& p, double& hit, double& bleed)
        {
            makara::Engine e; e.prepare (sr, 512); e.setParams (p);
            auto l = L, r = R; runEngine (e, l, r);
            hit = windowChange (L, l, e.latency(), sr, { 0 }, -0.002f, 0.06f, secs);
            // snare hits well clear of any kick
            double bi = 0, bo = 0;
            const auto pat = sim::pattern (secs);
            for (auto& v : pat)
            {
                if (v.type != 1 || v.t0 < 1.0f) continue;
                bool clear = true; for (auto& w : pat) if (w.type == 0 && std::abs (w.t0 - v.t0) < 0.3f) clear = false;
                if (! clear) continue;
                for (size_t i = (size_t) (v.t0 * sr); i < (size_t) ((v.t0 + 0.1f) * sr); ++i) { bi += (double) L[i] * L[i]; bo += (double) l[i + (size_t) e.latency()] * l[i + (size_t) e.latency()]; }
            }
            bleed = 10 * std::log10 ((bo + 1e-20) / (bi + 1e-20));
        };
        auto p = allOff(); p.gateOn = true; p.gateThr = -12; p.gateRange = 30;
        double hit, bleed; measureGate (p, hit, bleed);
        std::printf ("   gate: kick hits %.1f dB, snare bleed %.1f dB\n", hit, bleed);
        check (hit > -1.5 && bleed < -15.0, "GATE keeps the kick whole (look-ahead) and shuts out the bleed");

        makara::Engine e; e.prepare (sr, 512); makara::Params p0; p0.source = makara::kKick; e.setParams (p0);
        { auto l = L, r = R; runEngine (e, l, r); }
        auto a = makara::learnSettings (e.oracle, p0);
        auto q = allOff(); q.gateOn = a.gateOn; q.gateThr = a.gateThr; q.gateRange = a.gateRange;
        measureGate (q, hit, bleed);
        std::printf ("   auto-set gate (%.1f dB, range %.1f dB): kick hits %.1f dB, snare bleed %.1f dB\n", a.gateThr, a.gateRange, hit, bleed);
        check (a.gateOn && hit > -1.5 && bleed < -6.0, "AUTO-SET's GATE keeps the kick whole and tames the bleed");
    }
    // 5) TRANSIENT: ATTACK lifts the hit over its body, SUSTAIN down shortens the tails
    {
        sim::Kit k; k.source = makara::kSnare; k.room = 0.3f; std::vector<float> R;
        auto L = sim::render (k, sr, secs, &R);
        auto run = [&] (float att, float sus, double& head, double& tail)
        {
            makara::Engine e; e.prepare (sr, 512);
            auto p = allOff(); p.transOn = true; p.attack = att; p.sustain = sus; e.setParams (p);
            auto l = L, r = R; runEngine (e, l, r);
            head = windowChange (L, l, e.latency(), sr, { 1 }, 0.0f, 0.012f, secs);
            tail = windowChange (L, l, e.latency(), sr, { 1 }, 0.15f, 0.45f, secs);
        };
        double h0, t0, hA, tA, hS, tS;
        run (0, 0, h0, t0); run (1, 0, hA, tA); run (0, -1, hS, tS);
        std::printf ("   transient: attack +1 -> head %+.1f dB, tail %+.1f dB; sustain -1 -> head %+.1f dB, tail %+.1f dB\n", hA, tA, hS, tS);
        check (std::abs (h0) < 0.1 && std::abs (t0) < 0.1, "TRANSIENT at zero does nothing");
        check (hA > tA + 3.0, "ATTACK lifts the hit over its tail");
        check (tS < -5.0 && hS > tS + 4.0, "SUSTAIN down shortens the tails and keeps the hit");
    }
    // 6) HEAR REMOVED is much quieter than the drums; HARSHNESS works harder on harsh cymbals
    {
        auto runDelta = [&] (sim::Kit k, float& gr)
        {
            std::vector<float> R; auto L = sim::render (k, sr, 8.0f, &R);
            makara::Engine e; e.prepare (sr, 512);
            makara::Params p; p.delta = true; p.harshAmount = 0.6f; e.setParams (p);
            auto l = L, r = R;
            double sum = 0; int cnt = 0;
            for (size_t i = 0; i + 512 <= l.size(); i += 512) { float* ch[2] = { l.data() + i, r.data() + i }; e.process (ch, 2, 512); if (i > (size_t) sr) { sum += e.grHarsh.load(); ++cnt; } }
            gr = (float) (sum / std::max (1, cnt));
            return 20 * std::log10 (rms (l, (size_t) sr) / rms (L, (size_t) sr));
        };
        sim::Kit normal, harsh; harsh.brightDb = 10;
        float grN = 0, grH = 0;
        const double relN = runDelta (normal, grN), relH = runDelta (harsh, grH);
        std::printf ("   delta level %.1f dB (harsh kit %.1f dB), average harshness cut %.1f dB vs %.1f dB on the harsh kit\n", relN, relH, grN, grH);
        check (relN < -8.0 && relN > -70.0, "HEAR REMOVED plays only what is removed (quieter, not silent)");
        check (grH > grN + 1.0f && grN < 2.0f, "HARSHNESS leaves a balanced kit nearly alone and cuts harsh cymbals");
    }
    // 7) GLUE evens the hits out, SMASH thickens without blowing the level, CLIP keeps peaks under the ceiling
    {
        sim::Kit k; std::vector<float> R;
        auto L = sim::render (k, sr, secs, &R);
        auto run = [&] (std::function<void (makara::Params&)> f)
        {
            makara::Engine e; e.prepare (sr, 512);
            auto p = allOff(); f (p); e.setParams (p);
            auto l = L, r = R; runEngine (e, l, r);
            // spread of the level: 90th minus 30th percentile of 50 ms rms windows
            std::vector<float> w;
            for (size_t i = (size_t) sr; i + 2400 <= l.size(); i += 2400) w.push_back (20 * std::log10 ((float) rms (l, i, i + 2400) + 1e-9f));
            std::sort (w.begin(), w.end());
            const double spread = w[w.size() * 9 / 10] - w[w.size() * 3 / 10];
            return std::make_pair (spread, 20 * std::log10 (rms (l, (size_t) sr) / rms (L, (size_t) sr)));
        };
        const auto dry = run ([] (auto&) {});
        const auto glue = run ([] (auto& p) { p.glueOn = true; p.glue = 1.0f; });
        const auto smash = run ([] (auto& p) { p.glueOn = true; p.glue = 0; p.smash = 1.0f; });
        std::printf ("   level spread: dry %.1f dB, glue %.1f dB, smash %.1f dB (level %+.1f dB)\n", dry.first, glue.first, smash.first, smash.second);
        check (glue.first < dry.first - 1.0, "GLUE evens out the level");
        check (smash.first < dry.first - 2.0 && std::abs (smash.second) < 6.0, "SMASH thickens (fills in between hits) and keeps the level sane");

        sim::Kit hot; hot.peakDb = 0; std::vector<float> R2; auto L2 = sim::render (hot, sr, 4.0f, &R2);
        makara::Engine e; e.prepare (sr, 512);
        auto p = allOff(); p.clipOn = true; p.clip = 1.0f; e.setParams (p);
        auto l = L2, r = R2; runEngine (e, l, r);
        float pk = 0; for (auto v : l) pk = std::max (pk, std::abs (v));
        check (pk < 0.9f * makara::dbToGain (-6.0f) + 1e-3f, "CLIP keeps peaks under its ceiling (" + std::to_string (makara::gainToDb (pk)) + " dBFS)");
    }
    // 8) mono tracks work
    {
        sim::Kit k; k.source = makara::kSnare; std::vector<float> R;
        auto L = sim::render (k, sr, 3.0f, &R);
        makara::Engine e; e.prepare (sr, 256); e.setParams ({});
        auto l = L; runEngine (e, l, l, 256, 1);
        bool finite = true; for (auto v : l) finite = finite && std::isfinite (v);
        check (finite && rms (l) > 1e-4, "mono in / mono out");
    }

    // 9) the Oracle on simulated recordings, per source
    struct Case { const char* name; sim::Kit k; std::vector<const char*> warn; std::vector<const char*> calm; std::vector<const char*> flag; };
    std::vector<Case> cases;
    auto add = [&] (const char* n, int src, std::function<void (sim::Kit&)> f, std::vector<const char*> w, std::vector<const char*> calm, std::vector<const char*> flag = {})
    { sim::Kit k; k.source = src; f (k); cases.push_back ({ n, k, w, calm, flag }); };
    const std::vector<const char*> all { "ROOM", "BLEED", "RING", "BOX", "HARSH", "LOWS", "PHASE", "SQUASH", "LEVEL" };
    using namespace makara;
    for (int s = 0; s < kNumSources; ++s) add ("a clean, mix-ready recording", s, [] (auto&) {}, {}, all);
    add ("a roomy kit", kKitBus, [] (auto& k) { k.room = 0.6f; }, {}, { "BOX", "HARSH", "PHASE", "LEVEL" }, { "ROOM" });
    add ("a roomy snare", kSnare, [] (auto& k) { k.room = 0.6f; }, { "ROOM" }, { "BOX", "HARSH", "LEVEL" });
    add ("a roomy kick", kKick, [] (auto& k) { k.room = 0.6f; }, { "ROOM" }, { "HARSH", "LEVEL" });
    add ("snare bleed into the kick mic", kKick, [] (auto& k) { k.bleedDb = -18; }, { "BLEED" }, { "HARSH", "LEVEL" });
    add ("hats spilling into the snare mic", kSnare, [] (auto& k) { k.bleedDb = -18; }, { "BLEED" }, { "BOX", "HARSH", "LEVEL" });
    add ("bleed into the tom mics", kToms, [] (auto& k) { k.bleedDb = -18; }, { "BLEED" }, { "BOX", "LEVEL" });
    add ("a ringing snare", kSnare, [] (auto& k) { k.ringDb = 10; }, { "RING" }, { "BOX", "LEVEL" });
    add ("ringing toms", kToms, [] (auto& k) { k.ringDb = 10; }, { "RING" }, { "LEVEL" });
    add ("a ringing kit", kKitBus, [] (auto& k) { k.ringDb = 10; }, { "RING" }, { "PHASE", "LEVEL" });
    add ("a boxy kit", kKitBus, [] (auto& k) { k.boxDb = 9; }, { "BOX" }, { "ROOM", "HARSH", "PHASE" });
    add ("a boxy kick", kKick, [] (auto& k) { k.boxDb = 9; }, { "BOX" }, { "ROOM", "HARSH" });
    add ("a boxy snare", kSnare, [] (auto& k) { k.boxDb = 9; }, { "BOX" }, { "ROOM", "HARSH" });
    add ("harsh cymbals on the kit", kKitBus, [] (auto& k) { k.brightDb = 10; }, { "HARSH" }, { "ROOM", "BOX", "PHASE" });
    add ("harsh overheads", kOverheads, [] (auto& k) { k.brightDb = 10; }, { "HARSH" }, { "BOX", "PHASE" });
    add ("a clicky snare", kSnare, [] (auto& k) { k.brightDb = 10; }, { "HARSH" }, { "ROOM", "BOX" });
    add ("a flabby kick", kKick, [] (auto& k) { k.kickDecay = 0.35f; }, { "LOWS" }, { "HARSH", "BOX" });
    add ("a flabby kick on the kit", kKitBus, [] (auto& k) { k.kickDecay = 0.35f; }, { "LOWS" }, { "HARSH", "BOX", "PHASE" });
    add ("squashed kit samples", kKitBus, [] (auto& k) { k.squash = true; }, {}, { "BOX", "PHASE" }, { "SQUASH" });
    add ("a squashed snare sample", kSnare, [] (auto& k) { k.squash = true; }, {}, { "BOX" }, { "SQUASH" });
    add ("overheads out of phase", kOverheads, [] (auto& k) { k.flipR = true; }, { "PHASE" }, {});
    add ("a kit bus out of phase", kKitBus, [] (auto& k) { k.flipR = true; }, { "PHASE" }, {});
    for (int s = 0; s < kNumSources; ++s) add ("a clipping recording", s, [] (auto& k) { k.clip = true; }, { "LEVEL" }, { "BLEED", "PHASE" });
    for (auto& c : cases)
    {
        std::vector<float> R;
        auto L = sim::render (c.k, sr, 12.0f, &R);
        makara::Engine e; e.prepare (sr, 512);
        makara::Params p; p.source = c.k.source; e.setParams (p);
        runEngine (e, L, R);
        const auto r = makara::readOracle (e.oracle, &p);
        std::string lamps;
        for (auto& ck : r.checks) lamps += std::string (" ") + ck.name + ":" + "?o!X"[(int) ck.lamp];
        auto lampOf = [&] (const char* n) { for (auto& ck : r.checks) if (std::string (ck.name) == n) return ck.lamp; return makara::Lamp::Unknown; };
        bool ok = r.enough;
        for (auto* w : c.warn) ok = ok && lampOf (w) == makara::Lamp::Warn;
        for (auto* q : c.calm) ok = ok && lampOf (q) != makara::Lamp::Warn && lampOf (q) != makara::Lamp::Caution;
        for (auto* f : c.flag) ok = ok && (lampOf (f) == makara::Lamp::Warn || lampOf (f) == makara::Lamp::Caution);
        check (ok, std::string ("Oracle on ") + c.name + " (" + makara::sourceName (c.k.source) + "):" + lamps);
    }
    // 10) AUTO-SET moves the chain the right way, and the lamps it takes care of drop a level
    {
        auto analyse = [&] (sim::Kit k, makara::Engine& e)
        {
            std::vector<float> R; auto L = sim::render (k, sr, 12.0f, &R);
            e.prepare (sr, 512); makara::Params p; p.source = k.source; e.setParams (p); runEngine (e, L, R);
            return p;
        };
        auto lampOf = [] (const makara::Reading& r, const char* n) { for (auto& ck : r.checks) if (std::string (ck.name) == n) return ck.lamp; return makara::Lamp::Unknown; };
        {
            sim::Kit k; k.source = kKick; k.bleedDb = -18;
            makara::Engine e; auto p = analyse (k, e);
            const auto a = makara::learnSettings (e.oracle, p);
            std::printf ("   auto-set on a bleedy kick: gate %s, threshold %.1f dB, range %.1f dB (hits %.1f, bleed %.1f)\n", a.gateOn ? "on" : "off", a.gateThr, a.gateRange, e.oracle.hitDb.load(), e.oracle.bleedDb.load());
            check (a.gateOn && a.gateThr > e.oracle.bleedDb.load() + 6.0f && a.gateThr < e.oracle.hitDb.load() + 6.0f, "AUTO-SET turns the GATE on between the bleed and the kick");
            check (lampOf (makara::readOracle (e.oracle, &a), "BLEED") != makara::Lamp::Warn, "BLEED drops a level once the GATE is set for it");
        }
        {
            sim::Kit k; k.source = kKick; k.kickDecay = 0.35f;
            makara::Engine e; auto p = analyse (k, e);
            const auto a = makara::learnSettings (e.oracle, p);
            check (a.sustain < -0.2f, "AUTO-SET turns SUSTAIN down on a flabby kick");
            check (lampOf (makara::readOracle (e.oracle, &a), "LOWS") != makara::Lamp::Warn, "LOWS drops a level once SUSTAIN is set for it");
        }
        {
            sim::Kit k; k.source = kSnare; k.boxDb = 9;
            makara::Engine e; auto p = analyse (k, e);
            const auto a = makara::learnSettings (e.oracle, p);
            check (a.box > 2.0f, "AUTO-SET cuts BOX on a boxy snare");
            check (lampOf (makara::readOracle (e.oracle, &a), "BOX") != makara::Lamp::Warn, "BOX drops a level once Drums's BOX is set for it");
        }
        {
            sim::Kit k; k.source = kSnare; k.ringDb = 10;
            makara::Engine e; auto p = analyse (k, e);
            const auto a = makara::learnSettings (e.oracle, p);
            check (a.ringDepth > 0.5f, "AUTO-SET turns RING up on a ringing snare");
        }
        {
            sim::Kit k; k.source = kOverheads;
            makara::Engine e; auto p = analyse (k, e);
            const auto a = makara::learnSettings (e.oracle, p);
            check (a.lowCut >= 100.0f && ! a.gateOn, "AUTO-SET on overheads: low cut up, no gate");
        }
    }
    std::printf ("%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
