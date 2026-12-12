// A crude "DI guitar -> amp sim" generator for the offline tests: Karplus-Strong strings strummed in
// power chords, palm-muted chugs and stops, through a gain stage and a speaker-cab filter, with optional
// reverb, echo, extra bass, fizz, stereo width, noise and clipping. Not a real amp: it only has to land on the
// right side of each Oracle check.
#pragma once
#include "../Source/KrakenEngine.h"
#include <random>
#include <vector>

namespace sim
{
struct Amp
{
    float gain = 12;          // drive into the clipper (1 = clean)
    float bassDb = 0;         // extra low end (shelf at 120 Hz)
    float mudDb = 0;          // extra 250 Hz
    float presenceDb = 0;     // extra 3-4 kHz
    float cabCut = 4000;      // cab low-pass corner (higher = fizzier)
    float reverb = 0;         // wet level of a ~1.6 s reverb
    float echo = 0;           // wet level of a 380 ms echo
    bool stereoFx = false;    // reverb / echo decorrelated L/R
    float noiseDb = -120;     // hiss + hum floor (dBFS)
    float outDb = -12;        // output level (peak-ish)
    bool clip = false;        // hard clip the output at 0 dBFS (after +12 dB)
    float resonanceDb = 0;    // a narrow ringing peak at 1.7 kHz (a bad mic spot)
};

struct String
{
    std::vector<float> buf; int pos = 0; float last = 0, damp = 0.996f, bright = 0.5f;
    void pluck (float freq, float sr, float amp, std::mt19937& rng, float damping)
    {
        const int len = std::max (2, (int) (sr / freq));
        buf.assign ((size_t) len, 0.0f); pos = 0; damp = damping;
        std::uniform_real_distribution<float> u (-1, 1);
        float lp = 0;
        for (auto& v : buf) { lp = 0.6f * lp + 0.4f * u (rng); v = lp * amp; }
    }
    void mute (float damping) { damp = damping; }
    float tick()
    {
        if (buf.empty()) return 0;
        const int n = (int) buf.size(), nx = (pos + 1) % n;
        const float v = buf[(size_t) pos];
        buf[(size_t) pos] = damp * (bright * v + (1 - bright) * buf[(size_t) nx]);
        pos = nx;
        return v;
    }
};

// Renders `seconds` of a riff: 8th-note power chords with palm mutes and full stops every two bars.
inline std::vector<float> render (const Amp& a, float sr, float seconds, std::vector<float>* right = nullptr, unsigned seed = 7)
{
    std::mt19937 rng (seed);
    const int n = (int) (sr * seconds);
    std::vector<float> di ((size_t) n, 0.0f);
    String s[3];
    const float bpm = 120, eighth = 60.0f / bpm / 2.0f;
    const float roots[] = { 82.4f, 82.4f, 98.0f, 110.0f, 82.4f, 73.4f, 87.3f, 82.4f };
    int nextEvent = 0, step = 0;
    for (int i = 0; i < n; ++i)
    {
        if (i >= nextEvent)
        {
            const int bar = step / 8, pos = step % 8;
            const bool stop = (bar % 2 == 1) && pos >= 6;               // two-beat silence every other bar
            const bool palm = pos % 2 == 1;
            if (stop) { for (auto& st : s) st.mute (0.6f); }
            else
            {
                const float root = roots[(step / 4) % 8];
                const float d = palm ? 0.93f : 0.9985f;
                s[0].pluck (root, sr, 0.7f, rng, d); s[1].pluck (root * 1.4983f, sr, 0.55f, rng, d); s[2].pluck (root * 2, sr, 0.45f, rng, d);
            }
            ++step; nextEvent = (int) ((float) step * eighth * sr);
        }
        di[(size_t) i] = s[0].tick() + s[1].tick() + s[2].tick();
    }

    // amp: pre-emphasis, clipper, tone, cab
    kraken::Biquad pre, bass, mud, pres, cabHp, cabLp1, cabLp2, cabPk, cabBody, cabTilt, reso;
    pre.highpass (sr, 70, 0.7);
    bass.lowShelf (sr, 120, a.bassDb); mud.peak (sr, 250, 1.0, a.mudDb); pres.peak (sr, 3500, 1.2, a.presenceDb);
    cabHp.highpass (sr, 65, 0.9); cabLp1.lowpass (sr, a.cabCut, 0.6); cabLp2.lowpass (sr, a.cabCut, 1.2); cabPk.peak (sr, 2400, 1.5, 2);
    // a real cab + mic: a broad low-mid hump and a top that falls from 1 kHz (matches real amp-sim renders)
    cabBody.peak (sr, 200, 0.5, 12); cabTilt.highShelf (sr, 1500, -9);
    reso.peak (sr, 1700, 18, a.resonanceDb);
    std::vector<float> out ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        float x = di[(size_t) i];
        if (a.gain > 1.5f) x = std::tanh (pre.process (x) * a.gain + 0.15f) - std::tanh (0.15f);
        else x = x * 0.5f;
        x = bass.process (mud.process (pres.process (x)));
        x = cabTilt.process (cabBody.process (cabPk.process (cabLp2.process (cabLp1.process (cabHp.process (x))))));
        out[(size_t) i] = reso.process (x);
    }
    // normalise to the requested peak-ish level
    float pk = 1e-9f; for (auto v : out) pk = std::max (pk, std::abs (v));
    const float g = kraken::dbToGain (a.outDb) / pk;
    for (auto& v : out) v *= g;

    std::vector<float> L = out, R = out;
    // echo + reverb (comb/allpass), decorrelated if stereo
    auto space = [&] (std::vector<float>& ch, int salt)
    {
        if (a.echo > 0)
        {
            const int d = (int) (0.38f * sr) + (a.stereoFx ? salt * 211 : 0);
            std::vector<float> e ((size_t) n, 0.0f);
            for (int i = 0; i < n; ++i) e[(size_t) i] = (i >= d ? out[(size_t) (i - d)] + 0.45f * e[(size_t) (i - d)] : 0.0f);
            for (int i = 0; i < n; ++i) ch[(size_t) i] += a.echo * e[(size_t) i];
        }
        if (a.reverb > 0)
        {
            const int combs[] = { 1557, 1617, 1491, 1422, 1277, 1356, 1188, 1116 };
            std::vector<float> w ((size_t) n, 0.0f);
            for (int c = 0; c < 8; ++c)
            {
                const int d = (int) (combs[c] * sr / 44100.0f) + (a.stereoFx ? salt * 23 : 0);
                std::vector<float> buf ((size_t) d, 0.0f); int p = 0; float lp = 0;
                for (int i = 0; i < n; ++i)
                {
                    const float y = buf[(size_t) p];
                    lp = 0.75f * y + 0.25f * lp;
                    buf[(size_t) p] = out[(size_t) i] + 0.93f * lp;
                    p = (p + 1) % d;
                    w[(size_t) i] += y * 0.125f;
                }
            }
            for (int i = 0; i < n; ++i) ch[(size_t) i] += a.reverb * w[(size_t) i];
        }
    };
    space (L, 0); space (R, 1);
    std::normal_distribution<float> nd (0, 1);
    const float ng = kraken::dbToGain (a.noiseDb);
    for (int i = 0; i < n; ++i)
    {
        const float hum = 0.5f * std::sin (2 * kraken::kPi * 60 * (float) i / sr);
        const float nz = ng * (nd (rng) * 0.7f + hum);
        L[(size_t) i] += nz; R[(size_t) i] += nz;
        if (a.clip) { L[(size_t) i] = std::clamp (L[(size_t) i] * 8.0f, -1.0f, 1.0f); R[(size_t) i] = std::clamp (R[(size_t) i] * 8.0f, -1.0f, 1.0f); }
    }
    if (right) *right = R;
    return L;
}
} // namespace sim
