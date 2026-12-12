#include <cstdio>
// Prints the Oracle's raw measurements for a set of simulated amp settings (for tuning the thresholds).
#include "guitar_sim.h"
#include "../Source/Oracle.h"
#include <cstdio>

int main()
{
    const float sr = 48000;
    struct Case { const char* name; sim::Amp a; };
    std::vector<Case> cases;
    auto add = [&] (const char* n, auto f) { sim::Amp a; f (a); cases.push_back ({ n, a }); };
    add ("clean", [] (auto& a) { a.gain = 1; });
    add ("crunch", [] (auto& a) { a.gain = 6; });
    add ("high gain", [] (auto& a) { a.gain = 25; });
    add ("too much gain", [] (auto& a) { a.gain = 300; });
    add ("reverb", [] (auto& a) { a.reverb = 0.2f; });
    add ("big reverb", [] (auto& a) { a.reverb = 0.5f; });
    add ("stereo reverb", [] (auto& a) { a.reverb = 0.2f; a.stereoFx = true; });
    add ("echo", [] (auto& a) { a.echo = 0.3f; });
    add ("boomy", [] (auto& a) { a.bassDb = 12; });
    add ("muddy", [] (auto& a) { a.mudDb = 9; });
    add ("harsh", [] (auto& a) { a.presenceDb = 10; });
    add ("fizzy", [] (auto& a) { a.cabCut = 14000; });
    add ("noisy", [] (auto& a) { a.noiseDb = -50; });
    add ("clipping", [] (auto& a) { a.clip = true; });
    add ("ringing", [] (auto& a) { a.resonanceDb = 14; });
    for (auto& c : cases)
    {
        std::vector<float> R;
        auto L = sim::render (c.a, sr, 12.0f, &R);
        kraken::Engine e; e.prepare (sr, 512);
        kraken::Params p; e.setParams (p);
        for (size_t i = 0; i + 512 <= L.size(); i += 512)
        {
            float* ch[2] = { L.data() + i, R.data() + i };
            e.process (ch, 2, 512);
        }
        auto& o = e.oracle;
        std::printf ("%-14s act %4.1fs lvl %6.1f crest %5.1f flat %.3f side %6.1f stops %d wet %d echo %d clips %d gaps %d gapDb %6.1f res %.2f harshHz %.0f grT %.1f\n   bands:",
                     c.name, o.activeSeconds.load(), o.levelDb.load(), o.crestDb.load(), o.flatness.load(), o.sideDb.load(), o.stops.load(), o.wetStops.load(),
                     o.echoStops.load(), o.clips.load(), o.gapFrames.load(), o.gapDb.load(), o.resonance.load(), o.harshPeakHz.load(), e.grTame.load());
        const float ref = o.bandDb[4].load();
        for (int b = 0; b < kraken::OracleFeatures::kBands; ++b) std::printf (" %s:%+5.1f", kraken::bandName (b), o.bandDb[(size_t) b].load() - ref);
        std::printf ("\n");
        auto r = kraken::readOracle (o);
        std::printf ("   sat %.1f low %.1f mud %.1f harsh %.1f fizz %.1f |", r.sat, r.low, r.mud, r.harsh, r.fizz);
        for (auto& ck : r.checks) std::printf (" %s:%c", ck.name, "?o!X"[(int) ck.lamp]);
        auto lp = kraken::learnSettings (o, {});
        std::printf ("\n   learn: lc %.0f hc %.0f mud %.1f harsh %.2f@%.0f tame %.2f body %.1f bite %.1f air %.1f\n", lp.lowCut, lp.highCut, lp.mud, lp.harshAmount, lp.harshFreq, lp.tameDepth, lp.body, lp.bite, lp.air);
    }
}
