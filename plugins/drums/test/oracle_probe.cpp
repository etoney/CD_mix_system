// Prints the Oracle's raw measurements for simulated drum recordings (for tuning the thresholds in Oracle.h).
#include "drum_sim.h"
#include "../Source/Oracle.h"
#include <cstdio>
#include <functional>

int main()
{
    const float sr = 48000;
    struct Case { const char* name; sim::Kit k; };
    std::vector<Case> cases;
    for (int s = 0; s < makara::kNumSources; ++s)
    {
        auto add = [&] (const char* n, std::function<void (sim::Kit&)> f) { sim::Kit k; k.source = s; f (k); cases.push_back ({ n, k }); };
        add ("clean", [] (auto&) {});
        add ("room", [] (auto& k) { k.room = 0.6f; });
        add ("bleed", [] (auto& k) { k.bleedDb = -18; });
        add ("ring", [] (auto& k) { k.ringDb = 10; });
        add ("boxy", [] (auto& k) { k.boxDb = 9; });
        add ("bright", [] (auto& k) { k.brightDb = 10; });
        add ("flabby", [] (auto& k) { k.kickDecay = 0.35f; });
        add ("squash", [] (auto& k) { k.squash = true; });
        add ("flip", [] (auto& k) { k.flipR = true; });
        add ("clip", [] (auto& k) { k.clip = true; });
    }
    int lastSrc = -1;
    for (auto& c : cases)
    {
        if (c.k.source != lastSrc) { lastSrc = c.k.source; std::printf ("\n==== %s\n", makara::sourceName (lastSrc)); }
        std::vector<float> R;
        auto L = sim::render (c.k, sr, 12.0f, &R);
        makara::Engine e; e.prepare (sr, 512);
        makara::Params p; p.source = c.k.source; e.setParams (p);
        for (size_t i = 0; i + 512 <= L.size(); i += 512) { float* ch[2] = { L.data() + i, R.data() + i }; e.process (ch, 2, 512); }
        auto& o = e.oracle;
        auto r = makara::readOracle (o, &p);
        std::printf ("%-7s act %4.1f lvl %6.1f hits %3d room %5.1f(%d) low %5.1f(%d) bleedDb %6.1f(%d) hit %6.1f bleed %6.1f punch %5.1f corr %5.2f res %.2f hz %.0f clips %d\n",
                     c.name, o.activeSeconds.load(), o.levelDb.load(), o.hits.load(), o.roomDrop.load(), o.roomHits.load(), o.lowDrop.load(), o.lowHits.load(),
                     o.bleedDb.load(), o.bleedHits.load(), o.hitDb.load(), r.bleed, o.punchDb.load(), o.corrLow.load(), o.resonance.load(), o.harshPeakHz.load(), o.clips.load());
        std::printf ("        box %5.1f harsh %5.1f lowbal %5.1f |", r.box, r.harsh, r.lowBal);
        for (auto& ck : r.checks) std::printf (" %s:%c", ck.name, "?o!X"[(int) ck.lamp]);
        auto lp = makara::learnFrom (r, o, p);
        std::printf ("\n        auto: lc %.0f gate %d %.0f/%.0f ring %.2f att %.2f sus %.2f harsh %.2f@%.0f box %.1f glue %.2f smash %.2f clip %.2f\n",
                     lp.lowCut, (int) lp.gateOn, lp.gateThr, lp.gateRange, lp.ringDepth, lp.attack, lp.sustain, lp.harshAmount, lp.harshFreq, lp.box, lp.glue, lp.smash, lp.clip);
    }
}
