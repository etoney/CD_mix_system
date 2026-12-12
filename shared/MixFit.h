#pragma once
// MIX FIT: what every Castle Danger Mix System track plugin (Guitar, Vocals, Drums, Bass, Keys) shares so
// Mix Bus can plan it.
//
//   the meters   what the track sends to the mix (10 bands, sibilance, how hard its hits stick out) and
//                the raw recording before INPUT (level for gain staging, noise floor and hum). The same
//                measurements The Servant reports, so Mix Bus plans these tracks exactly as it plans Servants.
//   FitStage     Mix Bus's part of the track: up to six broad tone-EQ bands that fit it into this mix, then
//                TRIM for its level. Same controls (and ids) as The Servant's TONE and TRIM.
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace mixfit
{
constexpr int kTone = 6;
static constexpr float kDefaultToneHz[kTone] = { 100.0f, 250.0f, 630.0f, 1600.0f, 4000.0f, 10000.0f };

//==============================================================================
// What the track sends to the mix, in The Master's 10 bands (20-60, 60-120, 120-250, 250-500,
// 500-1k, 1-2k, 2-4k, 4-8k, 8-12k, 12-20k Hz): mean power per band since the last reset.
// Reported over Castle Danger Link so The Master can tell which tracks make each part of the mix.
class BandMeter
{
public:
    static constexpr int kBands = 10;
    void prepare (double sampleRate)
    {
        static const float edges[kBands + 1] = { 20, 60, 120, 250, 500, 1000, 2000, 4000, 8000, 12000, 20000 };
        for (int b = 0; b < kBands; ++b)
        {
            hp[b].design (true, sampleRate, edges[b]);
            lp[b].design (false, sampleRate, std::min ((double) edges[b + 1], sampleRate * 0.45));
        }
        if (sampleRate != preparedRate) resetRequested.store (true);   // hosts re-prepare often: keep what was measured
        preparedRate = sampleRate;
    }
    void requestReset() { resetRequested.store (true); }
    // the clean-up filters just changed: rescale what was measured so far as if they'd always been
    // like this (message thread; dB per band)
    void requestScale (const std::array<float, kBands>& db)
    {
        for (int b = 0; b < kBands; ++b)
        {
            const double s = std::pow (10.0, db[(size_t) b] / 10.0);
            pendingScale[(size_t) b].store (s);
            out[(size_t) b].store (out[(size_t) b].load() * s);
        }
        scaleRequested.store (true);
    }

    // audio thread (the processed, trimmed output)
    void process (const float* L, const float* R, int n) noexcept
    {
        if (resetRequested.exchange (false))
        {
            for (auto& v : acc) v = 0;
            total = 0; count = 0; peak = 0; active = 0;
            for (int b = 0; b < kBands; ++b) { hp[b].reset(); lp[b].reset(); }
            scaleRequested.store (false);
        }
        if (scaleRequested.exchange (false))
        {
            double before = 0, after = 0;
            for (int b = 0; b < kBands; ++b) { before += acc[(size_t) b]; acc[(size_t) b] *= pendingScale[(size_t) b].load(); after += acc[(size_t) b]; }
            if (before > 0) total *= after / before;
        }
        double blockPow = 0;
        for (int i = 0; i < n; ++i)
        {
            const float x = 0.5f * (L[i] + (R != nullptr ? R[i] : L[i]));
            for (int b = 0; b < kBands; ++b) { const double y = lp[b].process (hp[b].process (x)); acc[(size_t) b] += y * y; }
            total += (double) x * x;
            blockPow += (double) x * x;
            peak = std::max (peak, std::abs (x));
        }
        count += n;
        if (blockPow / std::max (1, n) > 1e-8) active += n;   // -80 dBFS: the part is playing
        for (int b = 0; b < kBands; ++b) out[(size_t) b].store (count > 0 ? acc[(size_t) b] / (double) count : 0.0);
        outTotal.store (count > 0 ? total / (double) count : 0.0);
        outPeak.store (peak);
        outSeconds.store ((double) active / std::max (1.0, sr));
    }
    void setRate (double r) { sr = r; }

    // message thread
    std::array<std::atomic<double>, kBands> out {};
    std::atomic<double> outTotal { 0 }, outSeconds { 0 };
    std::atomic<float> outPeak { 0 };

private:
    struct Bq
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void design (bool high, double rate, double f)
        {
            const double w = juce::MathConstants<double>::twoPi * f / rate, c = std::cos (w), al = std::sin (w) / (2.0 * 0.7071), a0 = 1 + al;
            if (high) { b0 = (1 + c) / 2 / a0; b1 = -(1 + c) / a0; b2 = (1 + c) / 2 / a0; }
            else      { b0 = (1 - c) / 2 / a0; b1 = (1 - c) / a0;  b2 = (1 - c) / 2 / a0; }
            a1 = -2 * c / a0; a2 = (1 - al) / a0;
        }
        void reset() { z1 = z2 = 0; }
        inline double process (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    };
    std::array<Bq, kBands> hp, lp;
    std::array<double, kBands> acc {};
    double total = 0, sr = 48000.0, preparedRate = 0;
    juce::int64 count = 0, active = 0;
    float peak = 0;
    std::atomic<bool> resetRequested { true }, scaleRequested { false };
    std::array<std::atomic<double>, kBands> pendingScale {};
};

// How hard the track's hits stick out of its own body, for The Master: every 10 ms, the most the fast
// envelope rose over the slow one (dB). Steady pads sit near 0; a snare or a picked note jumps 10-20 dB.
struct TransStats
{
    static constexpr int kBins = 80;   // 0 .. 40 dB in 0.5 dB steps
    std::array<std::atomic<int>, kBins> hist {};
    std::atomic<bool> resetRequested { false };
    void add (float d) { ++hist[(size_t) juce::jlimit (0, kBins - 1, (int) (d * 2.0f))]; }
    // message thread: { p95, seconds }
    void read (float& p95, float& seconds) const
    {
        int total = 0;
        for (auto& h : hist) total += h.load();
        seconds = total * 0.01f;
        p95 = 0.0f;
        if (total == 0) return;
        const int need = (int) std::ceil (0.95 * total);
        int acc = 0;
        for (int b = 0; b < kBins; ++b) { acc += hist[(size_t) b].load(); if (acc >= std::max (1, need)) { p95 = (b + 0.5f) * 0.5f; return; } }
        p95 = 40.0f;
    }
};

// How sibilant the track is, for The Master: every 10 ms, how far the energy above the de-esser's
// split stands out from the whole signal (dB). Vowels sit far below 0; an "s" comes up near 0.
struct SibStats
{
    static constexpr int kBins = 100;   // -45 .. +5 dB in 0.5 dB steps
    std::array<std::atomic<int>, kBins> hist {};
    std::atomic<bool> resetRequested { false };
    void add (float rDb) { ++hist[(size_t) juce::jlimit (0, kBins - 1, (int) ((rDb + 45.0f) * 2.0f))]; }
    // message thread: { p50, p95, events per minute, seconds }
    void read (float& p50, float& p95, float& perMin, float& seconds) const
    {
        int total = 0, events = 0;
        for (int b = 0; b < kBins; ++b) { total += hist[(size_t) b].load(); if (b >= (int) ((-6.0f + 45.0f) * 2.0f)) events += hist[(size_t) b].load(); }
        seconds = total * 0.01f;
        p50 = p95 = -45.0f; perMin = 0.0f;
        if (total == 0) return;
        auto pct = [&] (double q) { int need = (int) std::ceil (q * total), acc = 0; for (int b = 0; b < kBins; ++b) { acc += hist[(size_t) b].load(); if (acc >= std::max (1, need)) return -45.0f + (b + 0.5f) * 0.5f; } return 5.0f; };
        p50 = pct (0.5); p95 = pct (0.95);
        // an "s" lasts ~100 ms = ~10 windows
        perMin = seconds > 0 ? (events / 10.0f) / (seconds / 60.0f) : 0.0f;
    }
};

// NOISE: what this track does when nobody is playing it. Every second of the raw input (before the
// plugin touches it) is checked: the quietest real (not digital-silence) seconds give the noise floor,
// and a quiet second where 50 or 60 Hz and its harmonics stand out is hum. The Master reads this to put
// Dead Air on exactly the tracks that need it.
class NoiseMeter
{
public:
    void prepare (double rate) { sr = rate; len = std::max (1, (int) std::lround (sr)); buf.assign ((size_t) len, 0.0f); fill = 0; }
    std::atomic<bool> resetRequested { false };

    // message thread: judged against how loud the track got over the whole pass, so a count-in
    // before anything was played still counts as quiet
    struct Result { float floorDb = -120, loudDb = -120, humDb = 0; int humHz = 0, humSec = 0, quietSec = 0, seconds = 0; };
    Result read() const
    {
        Result r;
        const int n = std::min (count.load(), kMax);
        r.seconds = n;
        for (int i = 0; i < n; ++i) r.loudDb = std::max (r.loudDb, sec[(size_t) i].db);
        for (int i = 0; i < n; ++i)
        {
            const auto& s = sec[(size_t) i];
            r.floorDb = i == 0 ? s.db : std::min (r.floorDb, s.db);
            if (s.db < -42.0f && s.db < r.loudDb - 20.0f)
            {
                ++r.quietSec;
                if (s.humHz != 0) { ++r.humSec; if (s.humR > r.humDb) { r.humDb = s.humR; r.humHz = s.humHz; } }
            }
        }
        return r;
    }

    void push (const float* l, const float* r, int n) noexcept
    {
        if (resetRequested.exchange (false)) { count = 0; fill = 0; }
        if (buf.empty()) return;
        for (int i = 0; i < n; ++i)
        {
            buf[(size_t) fill] = r != nullptr ? 0.5f * (l[i] + r[i]) : l[i];
            if (++fill >= len) { second(); fill = 0; }
        }
    }

private:
    static double goertzel (const float* x, int n, double f, double rate)
    {
        const double c = 2.0 * std::cos (juce::MathConstants<double>::twoPi * f / rate);
        double s1 = 0, s2 = 0;
        for (int i = 0; i < n; ++i) { const double s0 = x[i] + c * s1 - s2; s2 = s1; s1 = s0; }
        return std::max (1e-30, s1 * s1 + s2 * s2 - c * s1 * s2);
    }
    double ratio (double f) const
    {
        const float* x = buf.data();
        const double p = goertzel (x, len, f, sr);
        const double nb = 0.25 * (goertzel (x, len, f - 9.0, sr) + goertzel (x, len, f - 5.0, sr) + goertzel (x, len, f + 5.0, sr) + goertzel (x, len, f + 9.0, sr));
        return 10.0 * std::log10 (p / nb);
    }
    void second() noexcept
    {
        double p = 0;
        for (int i = 0; i < len; ++i) p += (double) buf[(size_t) i] * buf[(size_t) i];
        const float db = (float) (10.0 * std::log10 (std::max (1e-20, p / len)));
        if (db < -110.0f) return;                    // digital silence (a gate, an empty part): not noise
        const int i = count.load();
        if (i >= kMax) return;
        Sec s; s.db = db;
        if (db < -42.0f)                             // could be a quiet second: is there hum in it?
        {
            const double r50 = ratio (50.0), r60 = ratio (60.0);
            const bool is60 = r60 >= r50;
            const double f0 = is60 ? 60.0 : 50.0, rr = is60 ? r60 : r50;
            const double h = std::max (ratio (2.0 * f0), ratio (3.0 * f0));
            if (rr > 12.0 && h > 6.0) { s.humR = (float) rr; s.humHz = is60 ? 60 : 50; }
        }
        sec[(size_t) i] = s;
        count = i + 1;
    }
    struct Sec { float db = -120, humR = 0; int humHz = 0; };
    static constexpr int kMax = 1800;                // 30 minutes
    std::array<Sec, kMax> sec {};
    std::atomic<int> count { 0 };
    double sr = 48000.0;
    std::vector<float> buf;
    int len = 48000, fill = 0;
};

// INPUT: how loud the raw recording is, BEFORE the plugin's INPUT gain, so the reading stays the same
// whatever INPUT is set to. Every 50 ms window that isn't silence goes into two histograms (its RMS and
// its peak). Overlord's GAIN STAGE reads them to set INPUT so every track reaches the plugins at an even
// level: sustained parts by their average level, drums by how loud their hits are.
class InputMeter
{
public:
    static constexpr int kBins = 200;   // -94 .. +6 dB in 0.5 dB steps
    void prepare (double rate) { win = std::max (1, (int) std::lround (rate * 0.05)); acc = 0; pk = 0; fill = 0; }
    std::atomic<bool> resetRequested { false };

    void push (const float* l, const float* r, int n) noexcept
    {
        if (resetRequested.exchange (false)) { for (auto& h : rmsH) h = 0; for (auto& h : pkH) h = 0; acc = 0; pk = 0; fill = 0; }
        for (int i = 0; i < n; ++i)
        {
            const float a = l[i], b = r != nullptr ? r[i] : a;
            acc += 0.5 * ((double) a * a + (double) b * b);
            pk = std::max (pk, std::max (std::abs (a), std::abs (b)));
            if (++fill >= win) window();
        }
    }

    // message thread. levelDb: the average level while it plays (quiet stretches 30 dB under its
    // loudest part don't count); hitDb: the level its peaks reach most of the time (95th percentile of
    // the windows' peaks), which is how drums are judged; peakDb: the highest peak.
    struct Result { float levelDb = -120, hitDb = -120, peakDb = -120, seconds = 0; };
    Result read() const
    {
        Result r;
        int total = 0;
        std::array<int, kBins> rh {}, ph {};
        for (int b = 0; b < kBins; ++b) { rh[(size_t) b] = rmsH[(size_t) b].load(); ph[(size_t) b] = pkH[(size_t) b].load(); total += rh[(size_t) b]; }
        r.seconds = total * 0.05f;
        if (total == 0) return r;
        // the loudest part, ignoring the odd stray window (top 0.5%)
        int acc2 = 0, loudBin = kBins - 1;
        for (int b = kBins - 1; b >= 0; --b) { acc2 += rh[(size_t) b]; if (acc2 > total / 200) { loudBin = b; break; } }
        const float loud = centre (loudBin);
        double pw = 0; int n = 0;
        for (int b = 0; b < kBins; ++b)
            if (rh[(size_t) b] > 0 && centre (b) >= loud - 30.0f) { pw += rh[(size_t) b] * std::pow (10.0, centre (b) / 10.0); n += rh[(size_t) b]; }
        r.levelDb = n > 0 ? (float) (10.0 * std::log10 (pw / n)) : -120.0f;
        int need = (int) std::ceil (0.95 * total), acc3 = 0;
        for (int b = 0; b < kBins; ++b) { acc3 += ph[(size_t) b]; if (acc3 >= std::max (1, need)) { r.hitDb = centre (b); break; } }
        for (int b = kBins - 1; b >= 0; --b) if (ph[(size_t) b] > 0) { r.peakDb = centre (b); break; }
        return r;
    }

private:
    static int bin (float db) { return juce::jlimit (0, kBins - 1, (int) ((db + 94.0f) * 2.0f)); }
    static float centre (int b) { return -94.0f + (b + 0.5f) * 0.5f; }
    void window() noexcept
    {
        const float rms = (float) (10.0 * std::log10 (std::max (1e-20, acc / fill)));
        const float p = 20.0f * std::log10 (std::max (1e-10f, pk));
        acc = 0; pk = 0; fill = 0;
        if (rms < -70.0f) return;      // silence between parts: not part of how loud it plays
        ++rmsH[(size_t) bin (rms)]; ++pkH[(size_t) bin (p)];
    }
    std::array<std::atomic<int>, kBins> rmsH {}, pkH {};
    double acc = 0; float pk = 0; int fill = 0, win = 2400;
};


//==============================================================================
// The sibilance and transient detectors on what leaves the track (every 10 ms), feeding SibStats and
// TransStats exactly as The Servant's de-esser and transient-shaper detectors do.
class OutListener
{
public:
    void prepare (double rate)
    {
        sr = rate; win = std::max (1, (int) (0.01 * sr));
        setSibHz (sibHz, true);
        deEnvS = deEnvF = 1e-9f; deWinMax = -100; deWinN = 0; deWinAct = false;
        tsF = tsS = 1e-9f; tsWinMax = 0; tsWinN = 0; tsWinAct = false;
        bands.prepare (sr); bands.setRate (sr);
    }
    void setSibHz (float hz, bool force = false)
    {
        if (! force && std::abs (hz - sibHz) < 1.0f) return;
        sibHz = hz;
        const double f = juce::jlimit (1000.0, sr * 0.45, (double) hz);
        const double w = juce::MathConstants<double>::twoPi * f / sr, al = std::sin (w) / (2.0 * 0.7071), c = std::cos (w), a0 = 1 + al;
        hb0 = (1 + c) / 2 / a0; hb1 = -(1 + c) / a0; hb2 = (1 + c) / 2 / a0; ha1 = -2 * c / a0; ha2 = (1 - al) / a0;
        hz1 = hz2 = 0;
    }

    void process (const float* L, const float* R, int n) noexcept
    {
        bands.process (L, R, n);
        if (sib.resetRequested.exchange (false)) { for (auto& h : sib.hist) h = 0; deWinMax = -100; deWinN = 0; deWinAct = false; }
        if (trans.resetRequested.exchange (false)) { for (auto& h : trans.hist) h = 0; tsWinMax = 0; tsWinN = 0; tsWinAct = false; }
        auto coef = [this] (float ms) { return 1.0f - std::exp (-1.0f / (0.001f * ms * (float) sr)); };
        const float deAtkS = coef (0.5f), deRelS = coef (40.0f), deAtkF = coef (5.0f), deRelF = coef (60.0f);
        const float tFa = coef (0.2f), tSa = coef (15.0f), tR1 = coef (60.0f);
        for (int s = 0; s < n; ++s)
        {
            const float l = L[s], r = R != nullptr ? R[s] : l;
            const float det = 0.5f * (l + r);
            {   // sibilance: the energy above the split vs the whole signal
                const double y = hb0 * det + hz1; hz1 = hb1 * det - ha1 * y + hz2; hz2 = hb2 * det - ha2 * y;
                const float sp = (float) (y * y), fp = det * det;
                deEnvS += (sp > deEnvS ? deAtkS : deRelS) * (sp - deEnvS);
                deEnvF += (fp > deEnvF ? deAtkF : deRelF) * (fp - deEnvF);
                const bool active = deEnvF > 1e-7f;
                if (active) { deWinMax = std::max (deWinMax, 10.0f * std::log10 ((deEnvS + 1e-12f) / (deEnvF + 1e-12f))); deWinAct = true; }
                if (++deWinN >= win) { if (deWinAct) sib.add (deWinMax); deWinMax = -100; deWinN = 0; deWinAct = false; }
            }
            {   // transients: a fast envelope over a slow-attack one
                const float m = 0.5f * (std::abs (l) + std::abs (r));
                tsF += (m > tsF ? tFa : tR1) * (m - tsF);
                tsS += (m > tsS ? tSa : tR1) * (m - tsS);
                const bool active = tsS > 3e-4f;
                if (active) { tsWinMax = std::max (tsWinMax, juce::jlimit (0.0f, 30.0f, 20.0f * std::log10 ((tsF + 1e-9f) / (tsS + 1e-9f)))); tsWinAct = true; }
                if (++tsWinN >= win) { if (tsWinAct) trans.add (tsWinMax); tsWinMax = 0; tsWinN = 0; tsWinAct = false; }
            }
        }
    }
    void requestReset() { bands.requestReset(); sib.resetRequested = true; trans.resetRequested = true; }

    BandMeter bands;
    SibStats sib;
    TransStats trans;
    std::atomic<float> sibHzShown { 6500.0f };

private:
    double sr = 48000.0, hb0 = 1, hb1 = 0, hb2 = 0, ha1 = 0, ha2 = 0, hz1 = 0, hz2 = 0;
    float sibHz = 6500.0f;
    int win = 480, deWinN = 0, tsWinN = 0;
    float deEnvS = 1e-9f, deEnvF = 1e-9f, deWinMax = -100, tsF = 1e-9f, tsS = 1e-9f, tsWinMax = 0;
    bool deWinAct = false, tsWinAct = false;
};

//==============================================================================
// Mix Bus's part of the track: tone EQ (up to six broad peaking bands) and TRIM, at the end of the chain.
// Neutral (every gain 0, TRIM 0) it passes the audio through untouched.
struct FitParams
{
    bool toneOn = false;
    float f[kTone] { 100, 250, 630, 1600, 4000, 10000 }, g[kTone] {}, q[kTone] { 1, 1, 1, 1, 1, 1 };
    float trimDb = 0.0f;
};

class FitStage
{
public:
    void prepare (double rate) { sr = rate; for (auto& b : bq) b.reset(); trimGain = juce::Decibels::decibelsToGain (cur.trimDb); valid = false; }

    void process (float* const* ch, int numCh, int n, const FitParams& p) noexcept
    {
        bool same = valid && p.toneOn == cur.toneOn;
        for (int i = 0; i < kTone && same; ++i) same = p.f[i] == cur.f[i] && p.g[i] == cur.g[i] && p.q[i] == cur.q[i];
        if (! same)
        {
            for (int i = 0; i < kTone; ++i)
            {
                active[i] = p.toneOn && std::abs (p.g[i]) > 0.01f;
                if (active[i]) bq[i].peak (sr, p.f[i], std::max (0.2f, p.q[i]), p.g[i]);
            }
            valid = true;
        }
        cur = p;
        const float target = juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 12.0f, p.trimDb));
        const float a = 1.0f - std::exp (-1.0f / (0.02f * (float) sr));
        for (int c = 0; c < std::min (2, numCh); ++c)
        {
            float* x = ch[c];
            for (int i = 0; i < kTone; ++i)
                if (active[i]) for (int s = 0; s < n; ++s) x[s] = bq[i].process (x[s], c);
        }
        if (std::abs (target - trimGain) < 1e-6f && std::abs (trimGain - 1.0f) < 1e-6f) return;
        for (int s = 0; s < n; ++s)
        {
            trimGain += a * (target - trimGain);
            for (int c = 0; c < std::min (2, numCh); ++c) ch[c][s] *= trimGain;
        }
        if (std::abs (target - trimGain) < 1e-5f) trimGain = target;
    }

private:
    struct Bq
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
        inline float process (float x, int c) noexcept { const float y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; }
        void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
        void peak (double rate, double f, double q, double db)
        {
            f = juce::jlimit (10.0, rate * 0.45, f);
            const double A = std::pow (10.0, db / 40.0), w = juce::MathConstants<double>::twoPi * f / rate, al = std::sin (w) / (2.0 * q), c = std::cos (w);
            const double a0 = 1 + al / A;
            b0 = (float) ((1 + al * A) / a0); b1 = (float) (-2 * c / a0); b2 = (float) ((1 - al * A) / a0); a1 = (float) (-2 * c / a0); a2 = (float) ((1 - al / A) / a0);
        }
    };
    double sr = 48000.0;
    Bq bq[kTone];
    bool active[kTone] {}, valid = false;
    FitParams cur;
    float trimGain = 1.0f;
};
} // namespace mixfit
