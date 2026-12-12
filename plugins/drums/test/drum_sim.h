// Simulated drum recordings for the offline tests: a synthesised kit (kick, snare, three toms, hi-hat, crash)
// playing a two-bar rock groove at 120 bpm with a fill and a stop, rendered as one of Makara's sources
// (kit bus, close kick / snare / tom mics, or a stereo overhead pair), with switchable faults: room reverb,
// bleed, ringing, boxiness, harsh cymbals, a flabby kick, squashed samples, a polarity-flipped mic and clipping.
#pragma once
#include "../Source/MakaraEngine.h"
#include <algorithm>
#include <random>

namespace sim
{
using makara::Biquad;

struct Kit
{
    int source = makara::kKitBus;
    float room = 0.0f;          // reverb on the drums (0..1)
    float roomDecay = 1.2f;     // reverb time (s)
    float bleedDb = -60.0f;     // other drums leaking into a close mic
    float ringDb = 0.0f;        // extra ringing overtone on snare / toms
    float boxDb = 0.0f;         // 450 Hz boost
    float brightDb = 0.0f;      // 6 kHz shelf boost (harsh cymbals and clatter)
    float kickDecay = 0.09f;    // low-end decay of the kick (s): 0.09 tight, 0.35 flabby
    bool squash = false;        // brick-wall limited samples
    bool flipR = false;         // right channel polarity flipped (stereo only)
    bool clip = false;
    float peakDb = -6.0f;
    unsigned seed = 7;
};

struct Voice { int type; float t0; float vel; float pan; };   // type: 0 kick 1 snare 2-4 toms 5 hat 6 crash

inline std::vector<Voice> pattern (float seconds)
{
    std::vector<Voice> v;
    const float beat = 0.5f;   // 120 bpm
    for (float bar0 = 0.0f; bar0 < seconds; bar0 += 8 * beat)
    {
        // bar A
        v.push_back ({ 6, bar0, 0.8f, 0.6f });
        for (float b : { 0.0f, 2.0f, 2.5f }) v.push_back ({ 0, bar0 + b * beat, 1.0f, 0.0f });
        for (float b : { 1.0f, 3.0f }) v.push_back ({ 1, bar0 + b * beat, 1.0f, 0.05f });
        for (int e = 0; e < 8; ++e) v.push_back ({ 5, bar0 + (float) e * 0.5f * beat, e % 2 ? 0.55f : 0.8f, -0.5f });
        // bar B: groove for two beats, a tom fill on beat 3, floor tom + kick on 4, then a stop
        const float b1 = bar0 + 4 * beat;
        v.push_back ({ 0, b1, 1.0f, 0.0f });
        v.push_back ({ 1, b1 + beat, 1.0f, 0.05f });
        for (int e = 0; e < 4; ++e) v.push_back ({ 5, b1 + (float) e * 0.5f * beat, e % 2 ? 0.55f : 0.8f, -0.5f });
        v.push_back ({ 2, b1 + 2.0f * beat, 0.9f, -0.3f });
        v.push_back ({ 2, b1 + 2.25f * beat, 0.8f, -0.3f });
        v.push_back ({ 3, b1 + 2.5f * beat, 0.9f, 0.1f });
        v.push_back ({ 3, b1 + 2.75f * beat, 0.8f, 0.1f });
        v.push_back ({ 4, b1 + 3.0f * beat, 1.0f, 0.4f });
        v.push_back ({ 0, b1 + 3.0f * beat, 1.0f, 0.0f });
    }
    v.erase (std::remove_if (v.begin(), v.end(), [seconds] (const Voice& x) { return x.t0 > seconds - 0.6f; }), v.end());
    return v;
}

// Renders `seconds` of drums. Left in the return value, right in *right (equal to left for mono sources).
inline std::vector<float> render (const Kit& k, float sr, float seconds, std::vector<float>* right = nullptr)
{
    const size_t n = (size_t) (seconds * sr);
    std::mt19937 rng (k.seed);
    std::uniform_real_distribution<float> uni (-1.0f, 1.0f);
    const bool stereo = k.source == makara::kKitBus || k.source == makara::kOverheads;
    std::vector<float> L (n, 0.0f), R (n, 0.0f);

    // how loud each drum is in this source's mic(s) (dB), and how much of its low end the mic hears
    auto gainFor = [&] (int type) -> float
    {
        const float bleed = k.bleedDb;
        switch (k.source)
        {
            case makara::kKick:  return type == 0 ? 0.0f : bleed;
            case makara::kSnare: return type == 1 ? 0.0f : (type == 5 ? bleed + 4.0f : bleed);
            case makara::kToms:  return (type >= 2 && type <= 4) ? 0.0f : bleed;
            case makara::kOverheads: return type == 6 ? -2.0f : type == 5 ? -3.0f : type == 0 ? -12.0f : type == 1 ? -5.0f : -6.0f;
            default: return type == 6 ? -6.0f : type == 5 ? -10.0f : (type >= 2 && type <= 4) ? -2.0f : 0.0f;
        }
    };
    const bool overheads = k.source == makara::kOverheads;

    for (const auto& v : pattern (seconds))
    {
        const float gdb = gainFor (v.type);
        if (gdb < -80.0f) continue;
        const float amp = v.vel * makara::dbToGain (gdb);
        const size_t s0 = (size_t) (v.t0 * sr);
        const float len = v.type == 6 ? 2.5f : v.type >= 2 && v.type <= 4 ? 1.5f : 0.9f;
        const size_t s1 = std::min (n, s0 + (size_t) (len * sr));
        Biquad bp1, bp2, hpN; float phase = 0, phase2 = 0, phase3 = 0;
        if (v.type == 1) { bp1.bandpass (sr, 3500, 0.6); }
        if (v.type == 5) { hpN.highpass (sr, 7000, 0.7); }
        if (v.type == 6) { hpN.highpass (sr, 3000, 0.7); bp1.bandpass (sr, 5200, 2.0); }
        if (v.type == 0) { hpN.highpass (sr, 2500, 0.7); }
        const float tomF = v.type == 2 ? 150.0f : v.type == 3 ? 115.0f : 82.0f;
        // a stereo pair hears each drum at its pan position, with a small time offset between the mics
        const float pl = std::sqrt (0.5f * (1.0f - v.pan)), pr = std::sqrt (0.5f * (1.0f + v.pan));
        const size_t offR = stereo ? (size_t) std::max (0.0f, v.pan * 0.0006f * sr) : 0, offL = stereo ? (size_t) std::max (0.0f, -v.pan * 0.0006f * sr) : 0;
        for (size_t i = s0; i < s1; ++i)
        {
            const float t = (float) (i - s0) / sr;
            float y = 0;
            switch (v.type)
            {
                case 0:
                {   // kick: pitch-dropping sine + beater click
                    const float f = 52.0f + 110.0f * std::exp (-t / 0.025f);
                    phase += 2 * makara::kPi * f / sr;
                    const float lowAmp = overheads ? 0.4f : 1.0f;
                    y = std::sin (phase) * std::exp (-t / k.kickDecay) * lowAmp
                      + std::sin (phase * 0.5f) * 0.0f
                      + hpN.process (uni (rng)) * std::exp (-t / 0.004f) * 0.5f;
                    break;
                }
                case 1:
                {   // snare: shell tone + wires + a small natural ring (more with ringDb)
                    phase += 2 * makara::kPi * 190.0f / sr; phase2 += 2 * makara::kPi * 330.0f / sr; phase3 += 2 * makara::kPi * 920.0f / sr;
                    const float ring = makara::dbToGain (-26.0f + k.ringDb);
                    y = (std::sin (phase) * 0.6f + std::sin (phase2) * 0.3f) * std::exp (-t / 0.07f)
                      + bp1.process (uni (rng)) * std::exp (-t / 0.11f) * 1.3f
                      + std::sin (phase3) * ring * std::exp (-t / (0.15f + 0.4f * std::min (1.0f, k.ringDb / 12.0f)));
                    break;
                }
                case 2: case 3: case 4:
                {   // toms: dropping fundamental + overtone, attack noise
                    const float f = tomF * (1.0f + 0.08f * std::exp (-t / 0.05f));
                    phase += 2 * makara::kPi * f / sr; phase2 += 2 * makara::kPi * f * 2.3f / sr;
                    const float ring = makara::dbToGain (-20.0f + k.ringDb);
                    y = std::sin (phase) * std::exp (-t / 0.28f)
                      + std::sin (phase2) * ring * std::exp (-t / (0.2f + 0.5f * std::min (1.0f, k.ringDb / 12.0f)))
                      + uni (rng) * std::exp (-t / 0.006f) * 0.3f;
                    break;
                }
                case 5: y = hpN.process (uni (rng)) * std::exp (-t / 0.035f) * 0.5f; break;
                case 6:
                {
                    const float nz = uni (rng);
                    y = (hpN.process (nz) * 0.5f + bp1.process (nz) * 0.6f) * std::exp (-t / 0.8f) * 0.7f;
                    break;
                }
                default: break;
            }
            y *= amp;
            if (i + offL < n) L[i + offL] += y * (stereo ? pl * 1.41f : 1.0f);
            if (i + offR < n) R[i + offR] += y * (stereo ? pr * 1.41f : 1.0f);
        }
    }

    // room: a little Schroeder reverb (4 combs + 2 all-passes per side)
    if (k.room > 0)
    {
        auto verb = [&] (std::vector<float>& x, int side)
        {
            const int cl[4] = { 1557, 1617, 1491, 1422 }, al[2] = { 225, 556 };
            std::vector<std::vector<float>> comb (4), ap (2);
            std::vector<size_t> ci (4, 0), ai (2, 0);
            float fb[4];
            for (int c = 0; c < 4; ++c)
            {
                const size_t len = (size_t) ((float) (cl[c] + side * 23) * sr / 44100.0f);
                comb[(size_t) c].assign (len, 0.0f);
                fb[c] = std::pow (10.0f, -3.0f * (float) len / sr / k.roomDecay);
            }
            for (int a = 0; a < 2; ++a) ap[(size_t) a].assign ((size_t) ((float) (al[a] + side * 7) * sr / 44100.0f), 0.0f);
            Biquad damp; damp.lowpass (sr, 6000, 0.7);
            Biquad hpv; hpv.highpass (sr, 120, 0.7);
            for (size_t i = 0; i < n; ++i)
            {
                const float in = hpv.process (x[i]) * 0.25f;
                float s = 0;
                for (int c = 0; c < 4; ++c)
                {
                    auto& buf = comb[(size_t) c]; const float o = buf[ci[(size_t) c]];
                    buf[ci[(size_t) c]] = in + o * fb[c]; ci[(size_t) c] = (ci[(size_t) c] + 1) % buf.size(); s += o;
                }
                for (int a = 0; a < 2; ++a)
                {
                    auto& buf = ap[(size_t) a]; const float o = buf[ai[(size_t) a]];
                    const float w = s + o * 0.5f; buf[ai[(size_t) a]] = w; s = o - w * 0.5f; ai[(size_t) a] = (ai[(size_t) a] + 1) % buf.size();
                }
                x[i] += damp.process (s) * k.room * 2.0f;
            }
        };
        verb (L, 0); verb (R, stereo ? 1 : 0);
    }

    // tone faults
    for (auto* x : { &L, &R })
    {
        Biquad box, bright;
        box.peak (sr, 450, 1.2, k.boxDb); bright.highShelf (sr, 6000, k.brightDb);
        for (auto& s : *x) s = bright.process (box.process (s));
    }
    if (! stereo) R = L;

    // squashed samples: a fast brick-wall limiter driven 20 dB
    if (k.squash)
    {
        float pk = 1e-9f; for (size_t i = 0; i < n; ++i) pk = std::max ({ pk, std::abs (L[i]), std::abs (R[i]) });
        const float drive = makara::dbToGain (20.0f) / pk, aR = std::exp (-1.0f / (0.12f * sr));
        float env = 0;
        for (size_t i = 0; i < n; ++i)
        {
            const float a = std::max (std::abs (L[i]), std::abs (R[i])) * drive;
            env = a > env ? a : aR * env + (1 - aR) * a;
            const float g = drive / std::max (1.0f, env);
            L[i] *= g; R[i] *= g;
        }
    }

    // level: peaks at peakDb (or 6 dB over full scale when clipping), plus a faint noise floor
    float pk = 1e-9f; for (size_t i = 0; i < n; ++i) pk = std::max ({ pk, std::abs (L[i]), std::abs (R[i]) });
    const float g = makara::dbToGain (k.clip ? 6.0f : k.peakDb) / pk;
    for (size_t i = 0; i < n; ++i)
    {
        L[i] = L[i] * g + uni (rng) * 3e-5f;
        R[i] = (stereo ? R[i] * g + uni (rng) * 3e-5f : L[i]) * (stereo && k.flipR ? -1.0f : 1.0f);
        if (k.clip) { L[i] = std::clamp (L[i], -1.0f, 1.0f); R[i] = std::clamp (R[i], -1.0f, 1.0f); }
    }
    if (right) *right = R;
    return L;
}
} // namespace sim
