// THE ORACLE: turns the engine's measurements of the raw drums into advice about the recording (or the drum
// sampler's settings), and AUTO-SET turns them into Makara settings. No JUCE, so the offline tests can check it.
//
// It only hears the sound, so it can't know what caused it: each finding says what it heard and the usual fix
// at the source (mics, tuning, damping, the sampler's mixer), and says when Makara's own chain already takes
// care of it (the lamp then drops a level). What counts as "too much" depends on the SOURCE switch: overheads
// are meant to be bright, toms are meant to sing. Thresholds were set on simulated drums (test/drum_sim.h)
// and should be checked on real recordings.
#pragma once
#include "MakaraEngine.h"
#include <string>
#include <vector>

namespace makara
{
enum class Lamp { Unknown, Ok, Caution, Warn };

struct Check
{
    const char* name = "";  // lamp label
    Lamp lamp = Lamp::Unknown;
    std::string heard;     // what it heard (shown when not Ok)
    std::string fix;       // what to try at the source
    std::string atSource;  // the source part of the fix alone (shown with `handled`)
    std::string handled;   // set when Makara's own chain is already taking care of it (the lamp then drops a level)
};

struct Reading
{
    int source = kKitBus;
    float box = 0, harsh = 0, lowBal = 0, bleed = -60, room = 40, lowDrop = 40, punch = 20, ring = 0;   // the metrics (dB)
    bool enough = false;                                    // heard enough playing for the checks
    float seconds = 0;
    int hits = 0;
    std::vector<Check> checks;                              // ROOM BLEED RING BOX HARSH / LOWS PHASE SQUASH LEVEL
};

inline double dbPow (float db) { return std::pow (10.0, db / 10.0); }
inline float powDb (double p) { return (float) (10.0 * std::log10 (std::max (p, 1e-30))); }

// Where each lamp turns amber / red, per source. "lo" checks fire when the value is BELOW the limit.
struct Limits
{
    float roomC, roomW;        // lo: dB the body of the hits falls in 300 ms
    float bleedC, bleedW;      // dB of the quieter hits under the main ones (close mics only)
    float ringC, ringW;        // ringing score
    float boxC, boxW;          // 350-700 Hz over 1-2 kHz
    float harshC, harshW;      // 4-8 kHz over 1-2 kHz
    float dull;                // lo: harsh metric under this = dull
    float lowBalC, lowBalW;    // 63-125 Hz over 250-500 Hz (snare, toms, overheads)
    float lowDropC, lowDropW;  // lo: dB the low end falls in 250 ms (kit bus, kick)
    float punchC, punchW;      // lo: dB of crest on the hits
};

inline const Limits& limitsFor (int source)
{
    static const Limits t[kNumSources] = {
        //  room      bleed       ring          box          harsh        dull   lowBal     lowDrop   punch
        { 22, 15,   99, 99,     1.9f, 2.3f,   2.5f, 5,     8, 10,       -6,    99, 99,    12, 7,    8.5f, 7.0f },   // kit bus
        { 35, 25,  -30, -22,    1.6f, 2.2f,   11, 14,      14, 16.5f,  -10,    99, 99,    12, 7,    7.5f, 5.5f },   // kick
        { 20, 15,  -30, -20,    1.3f, 1.5f,   1, 3,        8.5f, 10.5f, -6,    -6, -1,    99, 99,   10.3f, 8.5f },  // snare
        { 10,  6,  -30, -22,    2.9f, 3.4f,   18, 20.5f,   8, 10.5f,    -8,    13, 18,    99, 99,   4.5f, 3.5f },   // toms
        { 11,  7,   99, 99,     1.9f, 2.3f,   2.5f, 5,     9, 11.5f,    -3,    10, 14,    99, 99,   11.5f, 10.0f }, // overheads
    };
    return t[std::clamp (source, 0, kNumSources - 1)];
}

inline void measure (const OracleFeatures& o, Reading& r, int source)
{
    float b[OracleFeatures::kBands];
    for (int i = 0; i < OracleFeatures::kBands; ++i) b[i] = o.bandDb[(size_t) i].load (std::memory_order_relaxed);
    auto avg = [&] (std::initializer_list<int> idx) { double s = 0; for (int i : idx) s += dbPow (b[i]); return powDb (s / (double) idx.size()); };
    auto sum = [&] (std::initializer_list<int> idx) { double s = 0; for (int i : idx) s += dbPow (b[i]); return powDb (s); };
    r.source  = source;
    r.box     = b[3] - avg ({ 4, 5 });                // 350-700 Hz vs 1-2 kHz
    r.harsh   = avg ({ 6, 7 }) - avg ({ 4, 5 });      // 4-8 kHz vs 1-2 kHz
    r.lowBal  = sum ({ 0, 1 }) - avg ({ 2, 3 });      // 63 + 125 Hz vs 250-500 Hz
    r.bleed   = o.bleedHits.load() >= 2 ? o.bleedDb.load() - o.hitDb.load() : -99.0f;
    r.room    = o.roomDrop.load();
    r.lowDrop = o.lowDrop.load();
    r.punch   = o.punchDb.load();
    r.ring    = o.resonance.load();
    r.seconds = o.activeSeconds.load();
    r.hits    = o.hits.load();
    r.enough  = r.seconds >= 3.0f && r.hits >= 6;
}

// What AUTO-SET would set for what the Oracle heard. Levels and the SOURCE switch are left alone.
inline Params learnFrom (const Reading& r, const OracleFeatures& o, Params p)
{
    const int s = std::clamp (p.source, 0, kNumSources - 1);
    const auto& L = limitsFor (s);
    static const float lowCut[] = { 30, 30, 70, 55, 120 };
    static const float ringBase[] = { 0.3f, 0.3f, 0.4f, 0.4f, 0.3f };
    p.lowCut = lowCut[s];
    if (s != kKick && r.lowBal > L.lowBalC) p.lowCut = std::min (200.0f, p.lowCut + (r.lowBal - L.lowBalC) * 10.0f);

    // gate: close mics with bleed get a bleed tamer, threshold between the floor and the hits
    p.gateOn = isCloseMic (s) && r.bleed > L.bleedC - 6.0f;
    if (p.gateOn)
    {
        // halfway between the bleed and the main hits (the gate follows peaks, which sit ~6 dB over 10 ms frames)
        const float hit = o.hitDb.load(), bl = o.bleedDb.load();
        p.gateThr = std::clamp (0.5f * (hit + bl) + 6.0f, -70.0f, -6.0f);
        p.gateRange = std::clamp (-r.bleed * 0.6f, 10.0f, 24.0f);
    }

    p.ringDepth = std::clamp (ringBase[s] + std::max (0.0f, r.ring - L.ringC * 0.7f) * 0.35f, 0.2f, 0.75f);
    p.attack = r.punch < L.punchC ? 0.4f : (s == kKick || s == kSnare) ? 0.2f : s == kKitBus ? 0.1f : 0.0f;
    float sus = 0;
    if (r.room < L.roomC) sus -= std::min (0.5f, (L.roomC - r.room) * 0.04f);
    if ((s == kKick || s == kKitBus) && r.lowDrop < L.lowDropC && o.lowHits.load() > 2) sus -= std::min (0.4f, (L.lowDropC - r.lowDrop) * 0.04f);
    if (s == kToms && r.ring > L.ringC) sus -= 0.1f;
    p.sustain = std::clamp (sus, -0.7f, 0.0f);
    p.harshAmount = std::clamp (0.2f + (r.harsh - (L.harshC - 4.0f)) * 0.06f, 0.1f, 0.8f);
    p.harshFreq = std::clamp (o.harshPeakHz.load(), 3000.0f, 8000.0f);
    p.box = std::clamp ((r.box - (L.boxC - 3.0f)) * 0.7f, 0.0f, 8.0f);
    p.thump = (s == kKick || s == kKitBus) && r.lowBal < L.lowBalC - 10.0f ? 2.0f : 0.0f;
    p.crack = r.harsh < L.dull ? 2.0f : 0.0f;
    p.air = r.harsh < L.dull ? 1.5f : (r.harsh > L.harshW ? -1.0f : 0.0f);
    static const float glue[] = { 0.4f, 0.2f, 0.25f, 0.2f, 0.3f };
    static const float smash[] = { 0.25f, 0.0f, 0.1f, 0.0f, 0.0f };
    static const float clip[] = { 0.2f, 0.15f, 0.15f, 0.0f, 0.0f };
    p.glue = glue[s]; p.smash = r.punch < L.punchC ? 0.0f : smash[s]; p.clip = clip[s];
    p.lowCutOn = p.ringOn = p.transOn = p.harshOn = p.sculptOn = p.glueOn = p.clipOn = true;
    p.delta = false;
    return p;
}

// `chain` (optional) is Makara's current settings: its SOURCE picks the limits, and when a stage is already set
// to take care of what the Oracle heard, that lamp drops a level and says so.
inline Reading readOracle (const OracleFeatures& o, const Params* chain = nullptr)
{
    Reading r;
    const int src = chain ? std::clamp (chain->source, 0, kNumSources - 1) : kKitBus;
    measure (o, r, src);
    const auto& L = limitsFor (src);
    Params base; base.source = src;
    const Params want = learnFrom (r, o, base);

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

    // ROOM: how far the hits have fallen 300 ms after they land
    auto& room = check ("ROOM");
    const bool bleedy = isCloseMic (src) && r.bleed > L.bleedW;   // a loud floor hides the decay
    if (r.enough && o.roomHits.load() >= 3 && ! bleedy)
    {
        grade (room, -r.room, -L.roomC, -L.roomW, "Lots of room or reverb on the drums: each hit hangs on long after it lands.",
               "Pull the room mics (or the sampler's room / ambience faders) down, or use a drier room preset. Add space later on a send. Drums's SUSTAIN (turned down) tightens what's left.");
        room.atSource = "pull the room mics (or the sampler's ambience) down and add space on a send.";
        if (chain) handle (room, chain->transOn && chain->sustain <= std::min (-0.15f, want.sustain + 0.1f), "Drums's SUSTAIN is tightening the tails.");
    }
    else if (r.enough && bleedy) room.heard = "ROOM waits until the bleed is sorted (it hides the decay).";
    else if (r.enough) room.heard = "Play a few hits with space after them so the Oracle can hear how they die away.";

    // BLEED: close mics only
    auto& bleed = check ("BLEED");
    if (! isCloseMic (src)) { if (r.enough) bleed.lamp = Lamp::Ok; }
    else if (r.enough)
    {
        grade (bleed, r.bleed, L.bleedC, L.bleedW, "Quieter hits between the main ones: other drums spilling into this mic (or ghost notes).",
               "Move the mic closer to its drum or angle it away from the hi-hat and cymbals. Drums's GATE takes care of the rest (AUTO-SET sets it).");
        bleed.atSource = "move the mic closer, or angle it away from the hi-hat and cymbals.";
        if (chain) handle (bleed, chain->gateOn && chain->gateRange >= 10.0f && chain->gateThr > o.bleedDb.load() + 2.0f && chain->gateThr < o.hitDb.load() + 2.0f,
                           "Drums's GATE is tamping it down between hits.");
    }

    auto& ring = check ("RING");
    grade (ring, r.ring, L.ringC, L.ringW, "Ringing overtones hang on after each hit.",
           "Tune the drum (even the tension round the head) or add a little damping: gel pads, a strip of tape, an O-ring. Drums's RING ducks it.");
    ring.atSource = "tune the drum or add a little damping (gel, tape, an O-ring).";
    if (chain) handle (ring, chain->ringOn && chain->ringDepth >= want.ringDepth - 0.1f, "Drums's RING is ducking the overtones.");

    auto& box = check ("BOX");
    grade (box, r.box, L.boxC, L.boxW, "Boxy, cardboard low mids (300-600 Hz).",
           "Move the mic off the centre of the head or a little further from the shell, or try a different drum or kit piece. Drums's BOX cuts it.");
    box.atSource = "move the mic off the centre of the head or a little further from the shell.";
    if (chain) handle (box, chain->sculptOn && chain->box >= want.box - 1.0f, "Drums's BOX is cutting it.");

    auto& harsh = check ("HARSH");
    grade (harsh, r.harsh, L.harshC, L.harshW, "Harsh cymbal wash and stick clatter (3-8 kHz): tiring at volume.",
           "Raise the overhead mics or turn them away from the cymbals, try darker cymbals, or lower the cymbals in the sampler's mixer. Drums's HARSHNESS takes the edge off.");
    harsh.atSource = "raise the overheads or turn them away from the cymbals, or lower the cymbals in the sampler.";
    if (r.enough && harsh.lamp == Lamp::Ok && r.harsh < L.dull)
    {
        harsh.lamp = Lamp::Caution;
        harsh.heard = "Dull: the drums may vanish behind the guitars.";
        harsh.fix = "Fresh heads, mics nearer the rim, or a brighter kit piece. Drums's CRACK and AIR lift it.";
        harsh.atSource = "fresh heads or mics nearer the rim.";
        if (chain) handle (harsh, chain->sculptOn && (chain->crack >= 1.0f || chain->air >= 1.0f), "Drums's CRACK / AIR are lifting it.");
    }
    else if (chain) handle (harsh, chain->harshOn && chain->harshAmount >= want.harshAmount - 0.1f && harsh.lamp == Lamp::Caution, "Drums's HARSHNESS is taming it.");

    // LOWS: a flabby kick (sources that carry the kick), or too much low end for snare / overheads
    auto& lows = check ("LOWS");
    if (r.enough && (src == kKitBus || src == kKick) && o.lowHits.load() >= 3)
    {
        grade (lows, -r.lowDrop, -L.lowDropC, -L.lowDropW, "The kick's low end hangs on too long: flabby and boomy.",
               "Damp the kick (a pillow or blanket inside, touching the head), tune the batter head up a little, or shorten the kick's decay in the sampler. Drums's SUSTAIN (down) tightens it.");
        lows.atSource = "damp the kick (a pillow inside) or shorten its decay in the sampler.";
        if (chain) handle (lows, chain->transOn && chain->sustain <= want.sustain + 0.1f && chain->sustain < -0.1f, "Drums's SUSTAIN is tightening the kick.");
    }
    else if (r.enough && src != kKick && src != kKitBus)
    {
        grade (lows, r.lowBal, L.lowBalC, L.lowBalW, "More low end than this source needs: kick boom spilling in.",
               "Move the mic away from the kick or angle it up. Drums's LOW CUT takes care of it (AUTO-SET sets it).");
        lows.atSource = "move the mic away from the kick.";
        if (chain) handle (lows, chain->lowCutOn && chain->lowCut >= want.lowCut - 10.0f, "Drums's LOW CUT is taking care of it.");
    }
    else if (r.enough) lows.lamp = Lamp::Ok;

    auto& phase = check ("PHASE");
    if (! o.stereo.load()) { if (r.enough) phase.heard = "Mono track: no second mic to compare."; }
    else if (r.enough)
    {
        const float c = o.corrLow.load();
        phase.lamp = c < 0.0f ? Lamp::Warn : c < 0.4f ? Lamp::Caution : Lamp::Ok;
        if (phase.lamp != Lamp::Ok)
        {
            phase.heard = c < 0.0f ? "The two sides cancel in the low end: one mic is out of phase (it goes thin in mono)."
                                   : "The two sides partly cancel in the low end: the mics aren't lined up.";
            phase.fix = c < 0.0f ? "Flip the polarity (the phase button) on one of the two mics or channels."
                                 : "Put both overheads the same distance from the snare (measure with a string), or nudge one track in time.";
        }
    }

    auto& squash = check ("SQUASH");
    grade (squash, -r.punch, -L.punchC, -L.punchW, "Already squashed: the hits have little punch left.",
           "Back off the compression or limiter before Drums (or the sampler's built-in bus compression), or use a less processed kit preset. Drums's ATTACK brings some snap back.");
    squash.atSource = "back off the compression before Drums (or in the sampler).";
    if (chain) handle (squash, chain->transOn && chain->attack >= 0.3f, "Drums's ATTACK is bringing the snap back.");

    auto& lvl = check ("LEVEL");
    if (o.clips.load() > 0)
    {
        lvl.lamp = Lamp::Warn;
        lvl.heard = "Clipping going in (" + std::to_string (o.clips.load()) + "x).";
        lvl.fix = "Turn the drums (or the sampler's output) down until they stay out of the red.";
    }
    else if (r.enough)
    {
        lvl.lamp = o.levelDb.load() < -45.0f ? Lamp::Caution : Lamp::Ok;
        if (lvl.lamp != Lamp::Ok) { lvl.heard = "Very quiet going in."; lvl.fix = "Raise the level going in: aim for hits peaking around -10 to -6 dBFS."; }
    }
    return r;
}

// AUTO-SET: Makara settings from what the Oracle heard. Levels and the SOURCE switch are left alone.
inline Params learnSettings (const OracleFeatures& o, Params p)
{
    Reading r;
    measure (o, r, p.source);
    return learnFrom (r, o, p);
}
} // namespace makara
