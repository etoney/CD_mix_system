// THE ORACLE: turns the engine's measurements of the raw input into advice about the amp sim's settings,
// and LEARN turns them into Kraken settings. No JUCE, so the offline tests can check it.
//
// It only hears the sound, so it can't know which amp knob caused it: each finding says what it heard and the
// usual fix to try in the amp sim. Tone thresholds were set on simulated amps (test/guitar_sim.h, whose cab
// matches real amp-sim renders) and checked on a real render (Dec 2026); GAIN still wants more real renders.
#pragma once
#include "KrakenEngine.h"
#include <string>
#include <vector>

namespace kraken
{
enum class Lamp { Unknown, Ok, Caution, Warn };

struct Check
{
    const char* name = "";  // lamp label
    Lamp lamp = Lamp::Unknown;
    std::string heard;     // what it heard (shown when not Ok)
    std::string fix;       // what to try in the amp sim
    std::string atAmp;     // the amp-sim part of the fix alone (shown with `handled`)
    std::string handled;   // set when Kraken's own chain is already taking care of it (the lamp then drops a level)
};

struct Reading
{
    float sat = 0, low = 0, mud = 0, harsh = 0, fizz = 0;   // the metrics (dB, sat 0..10)
    bool enough = false;                                    // heard enough playing for the tone checks
    float seconds = 0;
    std::vector<Check> checks;                              // GAIN SPACE LOWS MUD HARSH FIZZ LEVEL NOISE
};

inline double dbPow (float db) { return std::pow (10.0, db / 10.0); }
inline float powDb (double p) { return (float) (10.0 * std::log10 (std::max (p, 1e-30))); }

// The tone metrics, each against its neighbouring octaves. Real amp-sim renders (cab + mic) carry far more
// 100-500 Hz than 1 kHz and fall fast above 2 kHz, so every reference is a neighbour, never a flat line.
inline void measureTone (const OracleFeatures& o, Reading& r)
{
    float b[OracleFeatures::kBands];
    for (int i = 0; i < OracleFeatures::kBands; ++i) b[i] = o.bandDb[(size_t) i].load (std::memory_order_relaxed);
    auto avg = [&] (std::initializer_list<int> idx) { double s = 0; for (int i : idx) s += dbPow (b[i]); return powDb (s / (double) idx.size()); };
    auto sum = [&] (std::initializer_list<int> idx) { double s = 0; for (int i : idx) s += dbPow (b[i]); return powDb (s); };
    r.low   = sum ({ 0, 1 }) - avg ({ 2, 3 });      // 63 + 125 Hz vs the body (250-500 Hz)
    r.mud   = avg ({ 2, 3 }) - avg ({ 4, 5 });      // 250-500 vs 1-2 kHz
    r.harsh = avg ({ 5, 6 }) - avg ({ 3, 4 });      // 2-4 kHz vs 500 Hz-1 kHz
    r.fizz  = sum ({ 7, 8 }) - avg ({ 5, 6 });      // 8-16 kHz vs 2-4 kHz
    // saturation: distortion fills the gaps between harmonics (flatness, tilt-free) and squashes the peaks (crest)
    const float crest = o.crestDb.load(), flat = o.flatness.load();
    // Scale from real renders (Dec 2026): a cleanish crunch reads about 1.5, a normal high-gain rhythm tone about 7.5.
    r.sat = std::clamp ((flat - 0.05f) * 16.0f + (8.0f - crest) * 0.8f, 0.0f, 10.0f);
    r.seconds = o.activeSeconds.load();
    r.enough = r.seconds >= 3.0f;
}

// What LEARN would set for what the Oracle heard. Levels and switches are left alone.
inline Params learnFrom (const Reading& r, const OracleFeatures& o, Params p)
{
    p.lowCut    = std::clamp (90.0f + (r.low + 5.0f) * 7.0f, 70.0f, 150.0f);
    p.highCut   = std::clamp (13000.0f - (r.fizz + 26.0f) * 330.0f, 7500.0f, 16000.0f);
    p.mud       = std::clamp ((r.mud - 5.0f) * 0.6f + 1.5f, 0.0f, 8.0f);
    p.harshAmount = std::clamp (0.3f + (r.harsh + 6.0f) * 0.08f, 0.15f, 0.8f);
    p.harshFreq = std::clamp (o.harshPeakHz.load(), 2000.0f, 6000.0f);
    p.tameDepth = std::clamp (0.35f + r.sat * 0.03f, 0.35f, 0.7f);
    p.body = r.low < -12.0f ? 1.5f : 0.0f;
    p.bite = r.harsh < -14.0f ? 2.5f : r.harsh < -10.0f ? 1.5f : (r.harsh > -3.0f ? -1.0f : 0.5f);
    p.air  = r.fizz < -30.0f ? 1.5f : (r.fizz > -14.0f ? -1.0f : 0.0f);
    p.glue = r.sat < 3.0f ? 0.4f : 0.3f;
    p.lowCutOn = p.highCutOn = p.tameOn = p.harshOn = p.sculptOn = p.glueOn = true;
    p.delta = false;
    return p;
}

// `chain` (optional) is Kraken's current settings: when a stage is already set to take care of what the Oracle
// heard, that lamp drops a level and says so, because there is nothing more to change in the amp sim for it.
inline Reading readOracle (const OracleFeatures& o, const Params* chain = nullptr)
{
    Reading r;
    measureTone (o, r);
    const float level = o.levelDb.load();
    const Params want = learnFrom (r, o, {});

    auto check = [&] (const char* name) -> Check& { Check c; c.name = name; r.checks.push_back (c); return r.checks.back(); };
    auto grade = [&] (Check& c, float v, float caution, float warn, const char* heard, const char* fix)
    {
        if (! r.enough) return;
        c.lamp = v >= warn ? Lamp::Warn : v >= caution ? Lamp::Caution : Lamp::Ok;
        if (c.lamp != Lamp::Ok) { c.heard = heard; c.fix = fix; }
    };
    auto handle = [&] (Check& c, bool isHandled, std::string what)
    {
        if (c.lamp != Lamp::Warn && c.lamp != Lamp::Caution) return;
        if (! isHandled) return;
        c.handled = std::move (what);
        c.lamp = c.lamp == Lamp::Warn ? Lamp::Caution : Lamp::Ok;
    };
    auto hz = [] (float f) { return f >= 1000.0f ? std::to_string ((int) std::lround (f / 100.0f) / 10) + "." + std::to_string ((int) std::lround (f / 100.0f) % 10) + " kHz"
                                                 : std::to_string ((int) std::lround (f)) + " Hz"; };

    auto& gain = check ("GAIN");
    grade (gain, r.sat, 8.6f, 9.3f, "Heavy saturation: it can turn to mush in a dense mix.",
           "Back the amp's Gain off a notch or two. A double-tracked part sounds heavier with less gain than you think.");

    auto& space = check ("SPACE");
    {
        const int stops = o.stops.load(), wet = o.wetStops.load();
        const bool wide = o.stereo.load() && r.enough && o.sideDb.load() > -20.0f;
        const bool tails = stops >= 2 && wet * 2 >= stops;
        if (tails)
        {
            space.lamp = Lamp::Warn;
            space.heard = "Reverb or delay tails after you stop playing.";
            space.fix = "Turn the amp sim's reverb and delay off and add space on a send instead, so the guitar stays tight and up front.";
        }
        else if (wide)
        {
            // could be a stereo effect, or a double-tracked pair on a bus (which is fine), so only amber
            space.lamp = Lamp::Caution;
            space.heard = "Wide stereo: a doubler or stereo effect, or a double-tracked pair.";
            space.fix = "Fine for a double-tracked pair. For one take, turn stereo doublers / chorus / reverb off and double-track it for width instead.";
        }
        else if (stops >= 2 || (r.enough && o.stereo.load())) space.lamp = Lamp::Ok;
        else if (r.enough && stops < 2) { space.heard = "Play a few stops (mute the strings) so the Oracle can hear the tails."; }
    }

    // Low end and mud are what Kraken's EQ fixes best, so these only go red when it's a lot.
    auto& lows = check ("LOWS");
    grade (lows, r.low, -1.0f, 4.0f, "More low end than a mix needs: it will fight the bass and kick.",
           "Guitar's LOW CUT takes care of this (AUTO-SET sets it). For a tighter sound at the source, lower the amp's Resonance / Depth or pull the cab mic back.");
    lows.atAmp = "lower the amp's Resonance / Depth or pull the cab mic back.";
    if (chain) handle (lows, chain->lowCutOn && chain->lowCut >= want.lowCut - 10.0f, "Guitar's LOW CUT at " + hz (chain->lowCut) + " is taking care of it.");
    auto& mud = check ("MUD");
    grade (mud, r.mud, 9.0f, 15.0f, "Heavy low mids around 200-500 Hz: it can sound boxy and cloud the mix.",
           "Guitar's MUD knob takes care of some of this (AUTO-SET sets it). At the source: lower the amp's Mid or Bass, or try a tighter cab / speaker or another mic.");
    mud.atAmp = "lower the amp's Mid or Bass, or try a tighter cab / speaker or another mic.";
    if (chain) handle (mud, chain->sculptOn && chain->mud >= want.mud - 1.0f, "Guitar's MUD is cutting it.");
    auto& harsh = check ("HARSH");
    grade (harsh, r.harsh, -4.0f, -2.5f, "Harsh upper mids (2-5 kHz): ear fatigue at volume.",
           "Lower Presence or Treble, or move the cab mic off-axis toward the speaker's edge. Guitar's HARSHNESS takes the rest.");
    if (r.enough && harsh.lamp == Lamp::Ok && r.harsh < -16.0f)
    {
        harsh.lamp = Lamp::Caution;
        harsh.heard = "Dark: it may vanish behind the cymbals and vocals.";
        harsh.fix = "Raise Presence or Treble, or move the cab mic toward the centre of the cone. Guitar's BITE helps too.";
        if (chain) handle (harsh, chain->sculptOn && chain->bite >= want.bite - 0.5f, "Guitar's BITE is lifting it.");
    }
    else if (chain) handle (harsh, chain->harshOn && chain->harshAmount >= want.harshAmount - 0.1f && harsh.lamp == Lamp::Caution, "Guitar's HARSHNESS is taming it.");
    auto& fizz = check ("FIZZ");
    grade (fizz, r.fizz, -16.0f, -12.0f, "Fizzy top end (8 kHz and up).",
           "Check the cab is on, then lower Gain or Presence, or try a darker cab or mic. Guitar's HIGH CUT takes the rest.");
    if (chain) handle (fizz, chain->highCutOn && chain->highCut <= want.highCut + 1000.0f && fizz.lamp == Lamp::Caution, "Guitar's HIGH CUT at " + hz (chain->highCut) + " is taking care of it.");

    auto& lvl = check ("LEVEL");
    if (o.clips.load() > 0)
    {
        lvl.lamp = Lamp::Warn;
        lvl.heard = "Clipping going in (" + std::to_string (o.clips.load()) + "x).";
        lvl.fix = "Turn the amp sim's output down until its meter stays out of the red.";
    }
    else if (r.enough)
    {
        lvl.lamp = level < -40.0f ? Lamp::Caution : Lamp::Ok;
        if (lvl.lamp != Lamp::Ok) { lvl.heard = "Very quiet going in."; lvl.fix = "Raise the amp sim's output level: aim for peaks around -12 to -6 dBFS."; }
    }

    auto& noise = check ("NOISE");
    if (o.gapFrames.load() > 0)
    {
        const float gap = o.gapDb.load(), rel = gap - level;
        noise.lamp = (gap > -70.0f && rel > -40.0f) ? Lamp::Warn : (gap > -75.0f && rel > -50.0f) ? Lamp::Caution : Lamp::Ok;
        if (noise.lamp != Lamp::Ok && space.lamp == Lamp::Warn) noise.lamp = Lamp::Unknown;   // that "floor" may be the reverb
        if (noise.lamp != Lamp::Ok && noise.lamp != Lamp::Unknown) { noise.heard = "Hiss or hum between notes."; noise.fix = "Put a noise gate before the amp's gain (most amp sims have one built in)."; }
    }
    return r;
}

// LEARN: Kraken settings from what the Oracle heard. Levels and switches are left alone.
inline Params learnSettings (const OracleFeatures& o, Params p)
{
    Reading r;
    measureTone (o, r);
    return learnFrom (r, o, p);
}
} // namespace kraken
