// Makara DSP engine (no JUCE, so the offline tests can build it on their own).
//
// Signal chain, in order:
//   input trim -> CLEANUP (low cut 24 dB/oct, then a look-ahead GATE / bleed tamer)
//   -> RING (STFT ring suppressor: ducks the narrow overtones that hang on after a hit, linked across L/R;
//      it eases off right on the hit so the attack stays whole)
//   -> TRANSIENT (Attack / Sustain shaper) -> HARSHNESS (dynamic bell, 3-8 kHz, cymbal wash and stick clatter)
//   -> SCULPT (Thump, Box cut, Crack, Air) -> GLUE (drum-bus compressor + parallel SMASH) -> POLISH (soft clipper)
//   -> mix / output trim.
// HEAR REMOVED plays only what GATE + RING + HARSHNESS take out.
//
// The ORACLE analyser listens to the raw input (the drums as recorded, or the drum sampler's output) and keeps
// running measurements: octave-band balance, how fast hits die away (room / reverb printed on the drums), how
// long the low end hangs on (flabby kick), bleed between hits, punch (peak vs level), low-end phase between L/R,
// ringing overtones and clipping. Oracle.h turns them into advice.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstring>
#include <vector>

namespace makara
{
constexpr float kPi = 3.14159265358979f;

inline float dbToGain (float db) { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g, float floorDb = -120.0f) { return g > 0.0f ? std::max (floorDb, 20.0f * std::log10 (g)) : floorDb; }
inline float powToDb (double p, float floorDb = -140.0f) { return p > 1e-30 ? std::max (floorDb, (float) (10.0 * std::log10 (p))) : floorDb; }

//==============================================================================
// RBJ biquad, transposed direct form II
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    inline float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void set (double B0, double B1, double B2, double A0, double A1, double A2)
    {
        b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0); a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
    }
    void lowpass (double sr, double f, double q)
    {
        f = std::min (f, sr * 0.49);
        const double w = 2 * 3.14159265358979 * f / sr, c = std::cos (w), al = std::sin (w) / (2 * q);
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highpass (double sr, double f, double q)
    {
        f = std::min (f, sr * 0.49);
        const double w = 2 * 3.14159265358979 * f / sr, c = std::cos (w), al = std::sin (w) / (2 * q);
        set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void bandpass (double sr, double f, double q)   // 0 dB peak gain
    {
        f = std::min (f, sr * 0.49);
        const double w = 2 * 3.14159265358979 * f / sr, c = std::cos (w), al = std::sin (w) / (2 * q);
        set (al, 0, -al, 1 + al, -2 * c, 1 - al);
    }
    void peak (double sr, double f, double q, double db)
    {
        f = std::min (f, sr * 0.49);
        const double A = std::pow (10.0, db / 40.0), w = 2 * 3.14159265358979 * f / sr, c = std::cos (w), al = std::sin (w) / (2 * q);
        set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void lowShelf (double sr, double f, double db)
    {
        f = std::min (f, sr * 0.49);
        const double A = std::pow (10.0, db / 40.0), w = 2 * 3.14159265358979 * f / sr, c = std::cos (w), s = std::sin (w);
        const double al = s / 2 * std::sqrt (2.0), sa = 2 * std::sqrt (A) * al;
        set (A * ((A + 1) - (A - 1) * c + sa), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sa),
             (A + 1) + (A - 1) * c + sa, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sa);
    }
    void highShelf (double sr, double f, double db)
    {
        f = std::min (f, sr * 0.49);
        const double A = std::pow (10.0, db / 40.0), w = 2 * 3.14159265358979 * f / sr, c = std::cos (w), s = std::sin (w);
        const double al = s / 2 * std::sqrt (2.0), sa = 2 * std::sqrt (A) * al;
        set (A * ((A + 1) + (A - 1) * c + sa), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sa),
             (A + 1) - (A - 1) * c + sa, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sa);
    }
};

//==============================================================================
// Iterative radix-2 complex FFT with precomputed twiddles
class FFT
{
public:
    void prepare (int n)
    {
        N = n; logN = 0; while ((1 << logN) < N) ++logN;
        tw.resize ((size_t) N / 2);
        for (int i = 0; i < N / 2; ++i) tw[(size_t) i] = std::polar (1.0f, -2.0f * kPi * (float) i / (float) N);
        rev.resize ((size_t) N);
        for (int i = 0; i < N; ++i)
        {
            int r = 0; for (int b = 0; b < logN; ++b) if (i & (1 << b)) r |= 1 << (logN - 1 - b);
            rev[(size_t) i] = r;
        }
    }
    void forward (std::complex<float>* d) const { run (d, false); }
    void inverse (std::complex<float>* d) const { run (d, true); }   // unscaled
    int size() const { return N; }
private:
    void run (std::complex<float>* d, bool inv) const
    {
        for (int i = 0; i < N; ++i) if (i < rev[(size_t) i]) std::swap (d[i], d[rev[(size_t) i]]);
        for (int len = 2; len <= N; len <<= 1)
        {
            const int half = len >> 1, step = N / len;
            for (int i = 0; i < N; i += len)
                for (int j = 0; j < half; ++j)
                {
                    auto w = tw[(size_t) (j * step)]; if (inv) w = std::conj (w);
                    const auto u = d[i + j], v = d[i + j + half] * w;
                    d[i + j] = u + v; d[i + j + half] = u - v;
                }
        }
    }
    int N = 0, logN = 0;
    std::vector<std::complex<float>> tw;
    std::vector<int> rev;
};

//==============================================================================
// What is being polished. It changes what the Oracle expects and what AUTO-SET does, not the sound by itself.
enum Source { kKitBus = 0, kKick, kSnare, kToms, kOverheads, kNumSources };
inline const char* sourceName (int s) { static const char* n[] = { "Kit Bus", "Kick", "Snare", "Toms", "Overheads" }; return n[std::clamp (s, 0, 4)]; }
inline bool isCloseMic (int s) { return s == kKick || s == kSnare || s == kToms; }

struct Params
{
    int source = kKitBus;
    float inputDb = 0;
    bool lowCutOn = true;  float lowCut = 30;                       // Hz
    bool gateOn = false;   float gateThr = -40, gateRange = 15;     // dBFS, dB of reduction when closed
    bool ringOn = true;    float ringDepth = 0.4f, ringFocus = 0.5f, ringSpeed = 0.5f;
    bool transOn = true;   float attack = 0, sustain = 0;           // -1..1
    bool harshOn = true;   float harshAmount = 0.3f, harshFreq = 5000;
    bool sculptOn = true;  float thump = 0, box = 0, crack = 0, air = 0;   // dB; box is a cut amount (0..10)
    bool glueOn = true;    float glue = 0.3f, smash = 0;
    bool clipOn = true;    float clip = 0;
    float mix = 1.0f, outputDb = 0;
    bool delta = false;
};

//==============================================================================
// Everything the Oracle has measured on the raw input. Written by the audio thread, read by the UI.
struct OracleFeatures
{
    static constexpr int kBands = 9;   // octave bands centred 63 Hz .. 16 kHz
    std::atomic<float> activeSeconds { 0 };
    std::array<std::atomic<float>, kBands> bandDb {};
    std::atomic<int> hits { 0 }, roomHits { 0 }, lowHits { 0 }, bleedHits { 0 }, clips { 0 };
    std::atomic<float> roomDrop { 0 };     // dB the body of the hits (200 Hz-2 kHz) has fallen 300 ms after they land
    std::atomic<float> lowDrop { 0 };      // dB the low end (below 120 Hz) has fallen 250 ms after a hit
    std::atomic<float> hitDb { -140 };     // average level of the main hits (10 ms frames)
    std::atomic<float> bleedDb { -140 };   // average level of the quieter hits in between (bleed, ghost notes)
    std::atomic<float> punchDb { 0 };      // a hit's sample peak over its loudest 10 ms and its body 40-80 ms later (averaged)
    std::atomic<float> levelDb { -100 };
    std::atomic<float> corrLow { 1 };      // L/R correlation below 400 Hz
    std::atomic<float> resonance { 0 }, harshPeakHz { 5000 };
    std::atomic<bool> stereo { false };
    std::atomic<int> generation { 0 };     // bumped on reset
};

// Band edges for OracleFeatures::bandDb (Hz)
inline float bandLo (int b) { static const float e[] = { 44, 88, 177, 354, 707, 1414, 2828, 5657, 11314 }; return e[b]; }
inline float bandHi (int b) { static const float e[] = { 88, 177, 354, 707, 1414, 2828, 5657, 11314, 20000 }; return e[b]; }
inline const char* bandName (int b) { static const char* n[] = { "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k" }; return n[b]; }

//==============================================================================
class Engine
{
public:
    static constexpr int kDisplayPoints = 160;   // log-spaced 20 Hz .. 20 kHz

    // display data for THE DEEP screen (dB), written by the audio thread
    std::array<std::atomic<float>, kDisplayPoints> dispIn {}, dispOut {}, dispCut {};
    std::atomic<float> grGate { 0 }, grRing { 0 }, grHarsh { 0 }, grGlue { 0 }, grClip { 0 }, transDb { 0 };
    std::atomic<float> inLevel { 0 }, outLevel { 0 };
    OracleFeatures oracle;

    void prepare (double sampleRate, int /*maxBlock*/)
    {
        sr = sampleRate;
        N = sr > 140000 ? 8192 : (sr > 70000 ? 4096 : 2048);
        hop = N / 4;
        fft.prepare (N);
        win.assign ((size_t) N, 0.0f); hann.assign ((size_t) N, 0.0f);
        for (int i = 0; i < N; ++i)
        {
            const float h = 0.5f - 0.5f * std::cos (2.0f * kPi * (float) i / (float) N);
            hann[(size_t) i] = h; win[(size_t) i] = std::sqrt (h);
        }
        const int nb = N / 2 + 1;
        for (int c = 0; c < 2; ++c)
        {
            inFifo[c].assign ((size_t) N, 0.0f); outAcc[c].assign ((size_t) N, 0.0f);
            preDelay[c].assign ((size_t) N, 0.0f); dryDelay[c].assign ((size_t) N, 0.0f);
            spec[c].assign ((size_t) N, {});
        }
        gateHist.assign ((size_t) N, 1.0f);
        anaFifo.assign ((size_t) N, 0.0f); anaSpec.assign ((size_t) N, {});
        pw.assign ((size_t) nb, 0.0f); fineDb.assign ((size_t) nb, 0.0f); broadDb.assign ((size_t) nb, 0.0f);
        prefix.assign ((size_t) nb + 1, 0.0); gainDb.assign ((size_t) nb, 0.0f); focus.assign ((size_t) nb, 0.0f);
        smIn.assign ((size_t) nb, -120.0f); smOut.assign ((size_t) nb, -120.0f);
        fineHw.assign ((size_t) nb, 1); broadHw.assign ((size_t) nb, 1);
        for (int k = 0; k < nb; ++k)
        {
            const float f = binHz (k);
            // the ring suppressor works from 60 Hz to 12 kHz, fading in and out at the edges
            const float lo = std::clamp ((std::log2 (std::max (f, 1.0f)) - std::log2 (60.0f)) / 1.0f, 0.0f, 1.0f);
            const float hi = std::clamp ((std::log2 (12000.0f) - std::log2 (std::max (f, 1.0f))) / 0.5f, 0.0f, 1.0f);
            focus[(size_t) k] = lo * hi;
            broadHw[(size_t) k] = std::max (3, (int) std::lround ((double) k * (std::pow (2.0, 0.75) - 1.0)));
        }
        lastFocus = -1;
        for (int p = 0; p < kDisplayPoints; ++p)
        {
            dispIn[(size_t) p] = -120; dispOut[(size_t) p] = -120; dispCut[(size_t) p] = 0;
            const float f = 20.0f * std::pow (1000.0f, (float) p / (float) (kDisplayPoints - 1));
            dispBin[(size_t) p] = std::min (nb - 1, std::max (1, (int) std::lround (f / (float) sr * (float) N)));
        }
        pos = 0; hopCount = 0;
        lookahead = std::max (1, (int) std::lround (sr * 0.0015));
        frameLen = std::max (1, (int) std::lround (sr * 0.01));
        resetFilters();
        resetOracle();
        smoothed = target; first = true;
    }

    int latency() const { return N; }
    void setParams (const Params& p) { target = p; }

    void resetOracle()
    {
        auto& o = oracle;
        o.activeSeconds = 0; for (auto& b : o.bandDb) b = -100.0f;
        o.hits = 0; o.roomHits = 0; o.lowHits = 0; o.bleedHits = 0; o.clips = 0;
        o.roomDrop = 0; o.lowDrop = 0; o.hitDb = -140; o.bleedDb = -140; o.punchDb = 0; o.levelDb = -100;
        o.corrLow = 1; o.resonance = 0; o.harshPeakHz = 5000; o.stereo = false;
        ++o.generation;
        bandPow.fill (0); harshPow.fill (0); activeFrames = 0; activeSpecFrames = 0;
        levelPowAcc = 0; resAcc = 0; resN = 0; roomAcc = 0; lowAcc = 0; bleedAcc = 0; hitAcc = 0; punchAcc = 0;
        sLL = sRR = sLR = 0;
        runPeakDb = -120; prevDb = -140; sinceHit = -1; cand = -1; sinceOnset = 1000; refractory = 0; hitN = 0; bleedN = 0; punchN = 0;
        clipRun = 0; stereoSeen = false; fAcc = {}; fN = 0;
        lpL.reset(); lpR.reset(); lpM[0].reset(); lpM[1].reset(); midHp[0].reset(); midHp[1].reset(); midLp.reset();
    }

    // L and R may be the same pointer (mono). numCh 1 or 2.
    void process (float* const* ch, int numCh, int n)
    {
        numCh = std::clamp (numCh, 1, 2);
        int done = 0;
        while (done < n)
        {
            const int len = std::min (32, n - done);
            updateParams();
            float* d[2] = { ch[0] + done, ch[numCh > 1 ? 1 : 0] + done };
            processChunk (d, numCh, len);
            done += len;
        }
    }

private:
    //==========================================================================
    float binHz (int k) const { return (float) k * (float) sr / (float) N; }

    void resetFilters()
    {
        for (int c = 0; c < 2; ++c)
        {
            for (auto& b : hp[c]) b.reset();
            harshBell[c].reset(); thumpF[c].reset(); boxF[c].reset(); crackF[c].reset(); airF[c].reset();
        }
        harshSc.reset(); midSc.reset(); harshEnv = 0; fullEnv = 0; harshGr = 0; harshLong = -12.0f; harshEnvSlow = 0; midEnv = 0;
        gateEnv = 0; gateGain = 1; gateHold = 0; gateOpen = false;
        tFastA = tSlowA = tFastR = tSlowR = 0; transGainDb = 0;
        glueEnv = 0; glueLong = 1e-4f; smashEnv = 0;
        std::fill (gainDb.begin(), gainDb.end(), 0.0f);
        std::fill (gateHist.begin(), gateHist.end(), 1.0f);
        ringPeakDb = -140;
    }

    static float approach (float cur, float tgt, float k) { return cur + (tgt - cur) * k; }

    static constexpr int kStages = 8;   // lowCut gate ring trans harsh sculpt glue clip
    void updateParams()
    {
        const float k = first ? 1.0f : 0.25f;   // ~4 ms per 32-sample chunk at 48 kHz
        auto& s = smoothed; const auto& t = target;
        s.source = t.source;
        s.inputDb = approach (s.inputDb, t.inputDb, k);
        s.lowCut = approach (s.lowCut, t.lowCut, k);
        s.gateThr = approach (s.gateThr, t.gateThr, k); s.gateRange = approach (s.gateRange, t.gateRange, k);
        s.ringDepth = approach (s.ringDepth, t.ringDepth, k); s.ringFocus = t.ringFocus; s.ringSpeed = t.ringSpeed;
        s.attack = approach (s.attack, t.attack, k); s.sustain = approach (s.sustain, t.sustain, k);
        s.harshFreq = approach (s.harshFreq, t.harshFreq, k); s.harshAmount = approach (s.harshAmount, t.harshAmount, k);
        s.thump = approach (s.thump, t.thump, k); s.box = approach (s.box, t.box, k);
        s.crack = approach (s.crack, t.crack, k); s.air = approach (s.air, t.air, k);
        s.glue = approach (s.glue, t.glue, k); s.smash = approach (s.smash, t.smash, k); s.clip = approach (s.clip, t.clip, k);
        s.mix = approach (s.mix, t.mix, k);
        s.outputDb = approach (s.outputDb, t.outputDb, k);
        // switches fade rather than click
        const bool ons[kStages] = { t.lowCutOn, t.gateOn, t.ringOn, t.transOn, t.harshOn, t.sculptOn, t.glueOn, t.clipOn };
        for (int i = 0; i < kStages; ++i)
        {
            fade[i] = first ? (ons[i] ? 1.0f : 0.0f) : approach (fade[i], ons[i] ? 1.0f : 0.0f, 0.2f);
            if (std::abs (fade[i] - (ons[i] ? 1.0f : 0.0f)) < 1e-3f) fade[i] = ons[i] ? 1.0f : 0.0f;
        }
        s.delta = t.delta;
        deltaFade = first ? (t.delta ? 1.0f : 0.0f) : approach (deltaFade, t.delta ? 1.0f : 0.0f, 0.2f);
        first = false;

        const float lc = s.lowCut;
        for (int c = 0; c < 2; ++c)
        {
            hp[c][0].highpass (sr, lc, 0.5412); hp[c][1].highpass (sr, lc, 1.3066);   // 4th-order Butterworth
            const float sc = fade[5];
            thumpF[c].peak (sr, 65, 0.9, s.thump * sc);
            boxF[c].peak (sr, 450, 1.2, -s.box * sc);
            crackF[c].peak (sr, 2500, 0.9, s.crack * sc);
            airF[c].highShelf (sr, 10000, s.air * sc);
        }
        harshSc.bandpass (sr, s.harshFreq, 1.4);
        midSc.bandpass (sr, 1000.0, 1.4);
    }

    void processChunk (float* d[2], int numCh, int n)
    {
        const float inG = dbToGain (smoothed.inputDb), outG = dbToGain (smoothed.outputDb);
        auto coef = [this] (float sec) { return std::exp (-1.0f / (sec * (float) sr)); };
        const float aHarshA = coef (0.001f), aHarshR = coef (0.06f), aFullA = coef (0.005f), aFullR = coef (0.12f);
        const float aGlueA = coef (0.012f), aGlueR = coef (0.12f), aLong = coef (1.5f), aSlow = coef (0.3f);
        const float aSmA = coef (0.0004f), aSmR = coef (0.07f);
        const float aGateR = coef (0.05f), aGateOpen = coef (0.0003f), aGateClose = coef (0.06f);
        const float aT1 = coef (0.0005f), aT20 = coef (0.025f), aR40 = coef (0.04f), aR80 = coef (0.08f), aR400 = coef (0.4f), aTg = coef (0.0008f);
        float peakIn = 0, peakOut = 0, maxHarsh = 0, maxGlue = 0, maxClip = 0, minGate = 1, maxTrans = 0;

        // harshness bell gain for this chunk, from the detector state at its start
        {
            const float amt = smoothed.harshAmount * fade[4];
            // spikes: the band jumps above its own recent level relative to the whole kit (stick clatter, hat
            // chick). steady: the band sits hotter than the 1 kHz mids allow (a wash of cymbals all the time).
            // Drums are brighter than most sources: the yardstick falls only 3 dB per octave above 1 kHz.
            const float ratioDb = powToDb (harshEnv + 1e-12) - powToDb (fullEnv + 1e-12);
            const float vsMidsDb = powToDb (harshEnvSlow + 1e-12) - powToDb (midEnv + 1e-12);
            if (fullEnv > 1e-7f) harshLong += (ratioDb - harshLong) * (float) n / (float) (0.8 * sr);
            const float spike = std::max (0.0f, ratioDb - harshLong - 6.0f) * 0.45f;
            const float tilt = -3.0f * std::log2 (std::max (1.0f, smoothed.harshFreq / 1000.0f));
            const float steady = std::max (0.0f, vsMidsDb - tilt - (14.0f - 7.0f * amt)) * 0.8f;
            const float gr = std::min (12.0f * amt, (spike + steady) * amt * 1.3f);
            harshGr = fullEnv > 1e-7f ? gr : 0.0f;
            for (int c = 0; c < 2; ++c) harshBell[c].peak (sr, smoothed.harshFreq, 1.2, -harshGr);
            maxHarsh = harshGr;
        }
        const float gateThrLin = dbToGain (smoothed.gateThr), gateHyst = dbToGain (smoothed.gateThr - 4.0f);
        const float gateFloor = dbToGain (-smoothed.gateRange);
        const int holdSamples = (int) (sr * 0.035);

        for (int i = 0; i < n; ++i)
        {
            float x[2], raw[2];
            for (int c = 0; c < 2; ++c) raw[c] = c < numCh ? d[c][i] : d[0][i];
            analyseSample (raw[0], raw[1], numCh > 1);
            for (int c = 0; c < 2; ++c) { x[c] = raw[c] * inG; peakIn = std::max (peakIn, std::abs (x[c])); }

            // CLEANUP: low cut
            for (int c = 0; c < 2; ++c)
            {
                if (fade[0] > 0) { const float v = hp[c][1].process (hp[c][0].process (x[c])); x[c] += (v - x[c]) * fade[0]; }
                else { hp[c][0].reset(); hp[c][1].reset(); }
            }

            // GATE detector: runs on the input, which is N samples ahead of what comes out of RING, so it can
            // open 1.5 ms before the hit lands (no clipped attacks).
            {
                const float a = std::max (std::abs (x[0]), std::abs (x[1]));
                gateEnv = a > gateEnv ? a : aGateR * gateEnv + (1 - aGateR) * a;
                if (gateEnv > gateThrLin) { gateOpen = true; gateHold = holdSamples; }
                else if (gateEnv < gateHyst) { if (gateHold > 0) --gateHold; else gateOpen = false; }
                const float tgt = gateOpen ? 1.0f : gateFloor;
                gateGain = tgt > gateGain ? aGateOpen * gateGain + (1 - aGateOpen) * tgt : aGateClose * gateGain + (1 - aGateClose) * tgt;
            }
            const float gNow = gateHist[(size_t) ((pos + lookahead) % N)];   // written N - lookahead samples ago
            const float gateG = 1.0f + (gNow - 1.0f) * fade[1];
            minGate = std::min (minGate, gateG);

            // STFT (RING): read the delayed output, write the input
            float tamed[2], pre[2], dry[2];
            for (int c = 0; c < 2; ++c)
            {
                tamed[c] = outAcc[c][(size_t) pos]; outAcc[c][(size_t) pos] = 0.0f;
                pre[c] = preDelay[c][(size_t) pos]; preDelay[c][(size_t) pos] = x[c];
                dry[c] = dryDelay[c][(size_t) pos]; dryDelay[c][(size_t) pos] = raw[c] * inG;
                inFifo[c][(size_t) pos] = x[c];
            }
            gateHist[(size_t) pos] = gateGain;
            anaFifo[(size_t) pos] = 0.5f * (raw[0] + raw[1]);
            pos = (pos + 1) % N;
            if (++hopCount >= hop) { hopCount = 0; processFrame(); }

            float y[2] = { tamed[0] * gateG, tamed[1] * gateG };
            float removed[2] = { pre[0] - y[0], pre[1] - y[1] };

            // TRANSIENT: attack = fast vs slow attack envelopes, sustain = slow vs fast release envelopes
            {
                const float a = std::max (std::abs (y[0]), std::abs (y[1]));
                tFastA = a > tFastA ? aT1 * tFastA + (1 - aT1) * a : aR80 * tFastA + (1 - aR80) * a;
                tSlowA = a > tSlowA ? aT20 * tSlowA + (1 - aT20) * a : aR80 * tSlowA + (1 - aR80) * a;
                tFastR = a > tFastR ? aT1 * tFastR + (1 - aT1) * a : aR40 * tFastR + (1 - aR40) * a;
                tSlowR = a > tSlowR ? aT1 * tSlowR + (1 - aT1) * a : aR400 * tSlowR + (1 - aR400) * a;
                const float attDiff = std::clamp (gainToDb (tFastA + 1e-9f) - gainToDb (tSlowA + 1e-9f), 0.0f, 24.0f);
                const float susDiff = std::clamp (gainToDb (tSlowR + 1e-9f) - gainToDb (tFastR + 1e-9f), 0.0f, 24.0f);
                const float awake = std::clamp ((gainToDb (tSlowR + 1e-9f) + 70.0f) / 20.0f, 0.0f, 1.0f);   // don't pump up silence
                float tg = (smoothed.attack * attDiff * 0.8f + smoothed.sustain * susDiff * 0.6f) * awake * fade[3];
                tg = std::clamp (tg, -18.0f, 12.0f);
                transGainDb = aTg * transGainDb + (1 - aTg) * tg;
                maxTrans = std::abs (transGainDb) > std::abs (maxTrans) ? transGainDb : maxTrans;
                if (fade[3] > 0 || std::abs (transGainDb) > 1e-3f)
                {
                    const float g = dbToGain (transGainDb);
                    y[0] *= g; y[1] *= g;
                }
            }

            // HARSHNESS detector (on the shaped signal) + bell
            {
                const float m = 0.5f * (y[0] + y[1]);
                const float b = harshSc.process (m);
                const float mb = midSc.process (m);
                const float pb = b * b, pf = m * m;
                harshEnvSlow = aSlow * harshEnvSlow + (1 - aSlow) * pb;
                midEnv = aSlow * midEnv + (1 - aSlow) * mb * mb;
                harshEnv = pb > harshEnv ? aHarshA * harshEnv + (1 - aHarshA) * pb : aHarshR * harshEnv + (1 - aHarshR) * pb;
                fullEnv = pf > fullEnv ? aFullA * fullEnv + (1 - aFullA) * pf : aFullR * fullEnv + (1 - aFullR) * pf;
            }
            for (int c = 0; c < 2; ++c)
            {
                const float h = harshBell[c].process (y[c]);
                removed[c] += y[c] - h;
                y[c] = h;
            }

            // SCULPT
            for (int c = 0; c < 2; ++c) y[c] = airF[c].process (crackF[c].process (boxF[c].process (thumpF[c].process (y[c]))));

            // GLUE: drum-bus compressor. Slow-ish attack lets the hits through; the threshold rides ~6 dB over the
            // long-term level, so it glues at any input level. SMASH: a crushed copy blended underneath.
            {
                const float g = smoothed.glue * fade[6];
                const float lvl = 0.5f * (y[0] * y[0] + y[1] * y[1]);
                glueEnv = lvl > glueEnv ? aGlueA * glueEnv + (1 - aGlueA) * lvl : aGlueR * glueEnv + (1 - aGlueR) * lvl;
                glueLong = aLong * glueLong + (1 - aLong) * std::max (lvl, 1e-9f);
                const float longDb = powToDb (glueLong);
                float grDb = 0;
                if (g > 0)
                {
                    const float envDb = powToDb (glueEnv), thrDb = longDb + 7.0f - 9.0f * g;
                    const float ratio = 1.0f + 3.0f * g, knee = 6.0f;
                    const float over = envDb - thrDb;
                    if (over > knee * 0.5f) grDb = over * (1 - 1 / ratio);
                    else if (over > -knee * 0.5f) { const float t = over + knee * 0.5f; grDb = (1 - 1 / ratio) * t * t / (2 * knee); }
                    if (glueEnv < 1e-8f) grDb = 0;
                }
                maxGlue = std::max (maxGlue, grDb);
                const float gain = dbToGain (-grDb + 1.5f * g);
                const float smashAmt = smoothed.smash * fade[6];
                float sm[2] = { 0, 0 };
                // the smash detector always runs, so turning SMASH up doesn't start with a burst
                const float a = std::max (std::abs (y[0]), std::abs (y[1]));
                smashEnv = a > smashEnv ? aSmA * smashEnv + (1 - aSmA) * a : aSmR * smashEnv + (1 - aSmR) * a;
                if (smashAmt > 1e-4f)
                {
                    const float envDb = gainToDb (smashEnv + 1e-9f), thrDb = longDb - 3.0f;   // 3 dB under the long-term rms
                    const float over = std::max (0.0f, envDb - thrDb);
                    const float smGain = dbToGain (-over * 0.9f + 8.0f);
                    for (int c = 0; c < 2; ++c) sm[c] = std::tanh (y[c] * smGain * 1.2f) / 1.2f;
                }
                for (int c = 0; c < 2; ++c) y[c] = y[c] * gain * (1.0f - 0.4f * smashAmt) + sm[c] * smashAmt * 0.6f;
            }

            // POLISH: soft clipper with a -1 dBFS ceiling. CLIP pushes into it (half made up for in level).
            {
                const float c = smoothed.clip * fade[7];
                if (c > 1e-4f)
                {
                    const float drive = dbToGain (12.0f * c), comp = dbToGain (-6.0f * c), ceil = 0.891f;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float u = y[ch] * drive / ceil, au = std::abs (u);
                        const float s = au < 0.7f ? au : 0.7f + 0.3f * std::tanh ((au - 0.7f) / 0.3f);
                        const float out = std::copysign (s, u) * ceil * comp;
                        maxClip = std::max (maxClip, gainToDb (au + 1e-9f) - gainToDb (s + 1e-9f));
                        y[ch] = out;
                    }
                }
            }

            for (int c = 0; c < 2; ++c)
            {
                float wet = y[c] * (1 - deltaFade) + removed[c] * deltaFade;
                const float mixAmt = deltaFade > 0 ? std::max (smoothed.mix, deltaFade) : smoothed.mix;
                float out = (wet * mixAmt + dry[c] * (1 - mixAmt)) * outG;
                if (! std::isfinite (out)) out = 0;
                peakOut = std::max (peakOut, std::abs (out));
                if (c < numCh) d[c][i] = out;
            }
        }
        grGate.store (-gainToDb (minGate), std::memory_order_relaxed);
        grHarsh.store (maxHarsh, std::memory_order_relaxed);
        grGlue.store (maxGlue, std::memory_order_relaxed);
        grClip.store (maxClip, std::memory_order_relaxed);
        transDb.store (maxTrans, std::memory_order_relaxed);
        inLevel.store (std::max (inLevel.load (std::memory_order_relaxed), peakIn), std::memory_order_relaxed);
        outLevel.store (std::max (outLevel.load (std::memory_order_relaxed), peakOut), std::memory_order_relaxed);
    }

    //==========================================================================
    void processFrame()
    {
        const int nb = N / 2 + 1;
        for (int c = 0; c < 2; ++c)
        {
            auto* s = spec[c].data();
            for (int j = 0; j < N; ++j) s[j] = { inFifo[c][(size_t) ((pos + j) % N)] * win[(size_t) j], 0.0f };
            fft.forward (s);
        }
        double frameP = 0;
        for (int k = 0; k < nb; ++k) { pw[(size_t) k] = std::norm (spec[0][(size_t) k]) + std::norm (spec[1][(size_t) k]); frameP += pw[(size_t) k]; }

        // fine envelope: mean power over +-focus/2 octaves (keeps a drum's ringing partials as bumps)
        if (std::abs (smoothed.ringFocus - lastFocus) > 1e-4f)
        {
            lastFocus = smoothed.ringFocus;
            const double oct = 1.0 / 3.0 * std::pow (0.25, (double) lastFocus);   // 1/3 oct (broad) .. 1/12 oct (surgical)
            for (int k = 0; k < nb; ++k) fineHw[(size_t) k] = std::max (1, (int) std::lround ((double) k * (std::pow (2.0, oct * 0.5) - 1.0)));
        }
        prefix[0] = 0; for (int k = 0; k < nb; ++k) prefix[(size_t) k + 1] = prefix[(size_t) k] + pw[(size_t) k];
        float frameMax = -200;
        for (int k = 0; k < nb; ++k)
        {
            const int a = std::max (0, k - fineHw[(size_t) k]), b = std::min (nb - 1, k + fineHw[(size_t) k]);
            fineDb[(size_t) k] = powToDb ((prefix[(size_t) b + 1] - prefix[(size_t) a]) / (double) (b - a + 1) + 1e-20);
            frameMax = std::max (frameMax, fineDb[(size_t) k]);
        }
        prefix[0] = 0; for (int k = 0; k < nb; ++k) prefix[(size_t) k + 1] = prefix[(size_t) k] + fineDb[(size_t) k];
        for (int k = 0; k < nb; ++k)
        {
            const int a = std::max (0, k - broadHw[(size_t) k]), b = std::min (nb - 1, k + broadHw[(size_t) k]);
            broadDb[(size_t) k] = (float) ((prefix[(size_t) b + 1] - prefix[(size_t) a]) / (double) (b - a + 1));
        }

        // On the hit itself the cut eases off (so the attack and the drum's note stay whole); as the hit decays
        // the cut comes in fully, which is where ringing lives.
        const float fDb = powToDb (frameP + 1e-20);
        const float frameRate = (float) sr / (float) hop;
        ringPeakDb = std::max (fDb, ringPeakDb - 30.0f / frameRate);   // peak hold, falls 30 dB per second
        const float decayW = std::clamp ((ringPeakDb - fDb) / 6.0f, 0.25f, 1.0f);

        const float depth = smoothed.ringDepth * fade[2];
        const float thr = 2.0f;
        const float maxCut = 3.0f + 15.0f * depth;
        const float relSec = 0.03f + 0.25f * (1.0f - smoothed.ringSpeed);
        const float aAtt = std::exp (-1.0f / (0.004f * frameRate)), aRel = std::exp (-1.0f / (relSec * frameRate));
        double resSum = 0, resW = 0, grSum = 0, grW = 0;
        for (int k = 1; k < nb; ++k)
        {
            const float excess = fineDb[(size_t) k] - broadDb[(size_t) k];
            const float audible = std::clamp ((fineDb[(size_t) k] - (frameMax - 60.0f)) / 12.0f, 0.0f, 1.0f);
            const float w = focus[(size_t) k] * audible;
            const float over = std::max (0.0f, excess - thr);
            resSum += over * w * decayW; resW += w * decayW;
            const float tgt = -std::min (maxCut, over * (0.35f + 0.75f * depth)) * w * std::min (1.0f, depth * 2.5f) * decayW;
            float& g = gainDb[(size_t) k];
            g = tgt < g ? aAtt * g + (1 - aAtt) * tgt : aRel * g + (1 - aRel) * tgt;
            const float pp = pw[(size_t) k];
            grSum += (double) -g * pp; grW += pp;
        }
        gainDb[0] = 0;
        if (oracleActive && resW > 0) resAcc += (resSum / resW - resAcc) * std::max (0.004, 1.0 / (double) ++resN);   // running mean, then ~5 s memory

        for (int c = 0; c < 2; ++c)
        {
            auto* s = spec[c].data();
            for (int k = 0; k < nb; ++k)
            {
                const float g = dbToGain (gainDb[(size_t) k]);
                s[k] *= g;
                if (k > 0 && k < N / 2) s[N - k] = std::conj (s[k]);
            }
            fft.inverse (s);
            const float scale = 1.0f / ((float) N * 2.0f);   // sqrt-hann x sqrt-hann = hann, which sums to 2 at 75% overlap
            for (int j = 0; j < N; ++j) outAcc[c][(size_t) ((pos + j) % N)] += s[j].real() * win[(size_t) j] * scale;
        }
        grRing.store (grW > 0 ? (float) (grSum / grW) : 0.0f, std::memory_order_relaxed);

        // THE DEEP display: smoothed input / output spectra and the ring cut curve
        const float aDisp = 0.7f;
        const float norm = 10.0f * std::log10 ((float) N * (float) N * 0.375f / 4.0f) - 18.0f;   // roughly dBFS per 1/6 octave
        for (int p = 0; p < kDisplayPoints; ++p)
        {
            const int k = dispBin[(size_t) p];
            const int a = std::max (1, k - fineHw[(size_t) k]), b = std::min (nb - 1, k + fineHw[(size_t) k]);
            double s = 0, so = 0;
            for (int j = a; j <= b; ++j) { s += pw[(size_t) j]; so += pw[(size_t) j] * dbToGain (2.0f * gainDb[(size_t) j]); }
            const float inDb = powToDb (s / (b - a + 1) + 1e-20) - norm, outDb = powToDb (so / (b - a + 1) + 1e-20) - norm;
            smIn[(size_t) k] = aDisp * smIn[(size_t) k] + (1 - aDisp) * inDb;
            smOut[(size_t) k] = aDisp * smOut[(size_t) k] + (1 - aDisp) * outDb;
            dispIn[(size_t) p].store (smIn[(size_t) k], std::memory_order_relaxed);
            dispOut[(size_t) p].store (smOut[(size_t) k], std::memory_order_relaxed);
            dispCut[(size_t) p].store (gainDb[(size_t) k], std::memory_order_relaxed);
        }

        analyseSpectrum();
    }

    //==========================================================================
    // ORACLE: spectral side (raw mono input)
    void analyseSpectrum()
    {
        if (! oracleActive) return;
        const int nb = N / 2 + 1;
        auto* s = anaSpec.data();
        for (int j = 0; j < N; ++j) s[j] = { anaFifo[(size_t) ((pos + j) % N)] * hann[(size_t) j], 0.0f };
        fft.forward (s);
        ++activeSpecFrames;
        const double k = std::max (0.003, 1.0 / (double) activeSpecFrames);   // running mean, then ~8 s memory
        for (int b = 0; b < OracleFeatures::kBands; ++b)
        {
            const int a = std::max (1, (int) (bandLo (b) / sr * N)), e = std::min (nb - 1, (int) (bandHi (b) / sr * N));
            double sum = 0; for (int j = a; j < e; ++j) sum += std::norm (s[j]);
            bandPow[(size_t) b] += (sum - bandPow[(size_t) b]) * k;
            oracle.bandDb[(size_t) b].store (powToDb (bandPow[(size_t) b] + 1e-20) - 10.0f * std::log10 ((float) N * (float) N), std::memory_order_relaxed);
        }
        // where the harshness lives: the loudest 1/6-octave band from 3 to 8 kHz
        {
            int best = 0; double bestP = -1;
            for (int i = 0; i < (int) harshPow.size(); ++i)
            {
                const double f0 = 3000.0 * std::pow (2.0, i / 6.0), f1 = f0 * std::pow (2.0, 1.0 / 6.0);
                const int a = (int) (f0 / sr * N), e = std::max (a + 1, (int) (f1 / sr * N));
                double sum = 0; for (int j = a; j < e; ++j) sum += std::norm (s[j]);
                sum /= (e - a);
                harshPow[(size_t) i] += (sum - harshPow[(size_t) i]) * k;
                if (harshPow[(size_t) i] > bestP) { bestP = harshPow[(size_t) i]; best = i; }
            }
            oracle.harshPeakHz.store ((float) (3000.0 * std::pow (2.0, (best + 0.5) / 6.0)), std::memory_order_relaxed);
        }
        oracle.resonance.store ((float) resAcc, std::memory_order_relaxed);
    }

    //==========================================================================
    // ORACLE: time side, 10 ms frames of the raw input
    void analyseSample (float l, float r, bool isStereo)
    {
        if (! lpInit)
        {
            lpInit = true;
            lpL.lowpass (sr, 400, 0.707); lpR.lowpass (sr, 400, 0.707);
            lpM[0].lowpass (sr, 120, 0.541); lpM[1].lowpass (sr, 120, 1.307);
            midHp[0].highpass (sr, 250, 0.541); midHp[1].highpass (sr, 250, 1.307); midLp.lowpass (sr, 2000, 0.707);
        }
        const float m = 0.5f * (l + r);
        fAcc.ms += (double) m * m;
        fAcc.peak = std::max ({ fAcc.peak, std::abs (l), std::abs (r) });
        const float lo = lpM[1].process (lpM[0].process (m));
        fAcc.low += (double) lo * lo;
        const float mid = midLp.process (midHp[1].process (midHp[0].process (m)));
        fAcc.mid += (double) mid * mid;
        if (isStereo && std::abs (l - r) > 1e-6f) stereoSeen = true;
        const float ll = lpL.process (l), rr = lpR.process (r);
        fAcc.ll += (double) ll * ll; fAcc.rr += (double) rr * rr; fAcc.lr += (double) ll * rr;
        const bool hot = std::abs (l) >= 0.998f || std::abs (r) >= 0.998f;
        clipRun = hot ? clipRun + 1 : 0;
        if (clipRun == 3) oracle.clips.fetch_add (1, std::memory_order_relaxed);
        if (++fN >= frameLen) { endFrame(); fAcc = {}; fN = 0; }
    }

    void endFrame()
    {
        auto& o = oracle;
        const double ms = fAcc.ms / fN;
        const float db = powToDb (ms), lowDb = powToDb (fAcc.low / fN);
        runPeakDb = std::max (db, runPeakDb - 0.04f);   // falls 4 dB per second

        oracleActive = db > -60.0f && db > runPeakDb - 40.0f;
        if (oracleActive)
        {
            ++activeFrames;
            const double k = std::max (0.002, 1.0 / (double) activeFrames);
            levelPowAcc += (ms - levelPowAcc) * k;
            o.activeSeconds.store ((float) activeFrames * 0.01f, std::memory_order_relaxed);
            o.levelDb.store (powToDb (levelPowAcc), std::memory_order_relaxed);
            o.stereo.store (stereoSeen, std::memory_order_relaxed);
            if (db > runPeakDb - 25.0f) { sLL += fAcc.ll; sRR += fAcc.rr; sLR += fAcc.lr; }
            if (stereoSeen && sLL > 1e-12 && sRR > 1e-12)
                o.corrLow.store ((float) (sLR / std::sqrt (sLL * sRR)), std::memory_order_relaxed);
        }

        // HITS: the level jumps 6 dB over the last frame, well above the floor. A hit within 12 dB of the loudest
        // recent ones is a MAIN hit; quieter ones are bleed (or ghost notes). Each main hit is followed: its crest
        // (punch), how far its body has fallen 300 ms later (room / reverb printed on it) and how far its low end
        // has fallen 250 ms later (a flabby kick), as long as no other hit lands in between.
        const float midDb = powToDb (fAcc.mid / fN);
        const bool onset = refractory <= 0 && db > -55.0f && db > prevDb + 6.0f && db > runPeakDb - 30.0f;
        if (refractory > 0) --refractory;
        ++sinceOnset;
        bool started = false;
        if (onset) { cand = 0; sinceOnset = 0; refractory = 5; cPeak = db; cMid = midDb; cLow = lowDb; cSample = fAcc.peak; cBody = ms; }
        else if (cand >= 0 && cand < 2)
        {
            ++cand;
            cPeak = std::max (cPeak, db); cMid = std::max (cMid, midDb); cLow = std::max (cLow, lowDb); cSample = std::max (cSample, fAcc.peak); cBody += ms;
            if (cand == 2)
            {
                cand = -1;
                if (cPeak > runPeakDb - 12.0f)
                {
                    ++hitN;
                    o.hits.store (hitN, std::memory_order_relaxed);
                    hitAcc += (cPeak - hitAcc) * std::max (0.03, 1.0 / hitN);
                    o.hitDb.store ((float) hitAcc, std::memory_order_relaxed);
                    sinceHit = 2; started = true; hitMid = cMid; hitLowPeak = cLow; hitPeak = cPeak; hitSample = cSample; bodySum = 0;
                }
                else
                {
                    ++bleedN;
                    o.bleedHits.store (bleedN, std::memory_order_relaxed);
                    bleedAcc += (cPeak - bleedAcc) * std::max (0.03, 1.0 / bleedN);
                    o.bleedDb.store ((float) bleedAcc, std::memory_order_relaxed);
                }
            }
        }
        if (sinceHit >= 0 && ! started)
        {
            ++sinceHit;
            const bool clean = sinceOnset >= sinceHit;   // nothing else has landed since this hit
            if (sinceHit >= 4 && sinceHit <= 8) bodySum += ms;
            if (sinceHit == 8 && clean)
            {
                const double k = std::max (0.03, 1.0 / hitN);
                const float punch = gainToDb (hitSample) - 0.5f * (hitPeak + powToDb (bodySum / 5.0 + 1e-20));   // sample peak over the first 80 ms
                punchAcc += (punch - punchAcc) * (punchN++ == 0 ? 1.0 : k);
                o.punchDb.store ((float) punchAcc, std::memory_order_relaxed);
            }
            if (sinceHit == 25 && clean && hitLowPeak > hitPeak - 20.0f)   // only hits with real low end
            {
                const int n = o.lowHits.fetch_add (1, std::memory_order_relaxed) + 1;
                lowAcc += ((hitLowPeak - lowDb) - lowAcc) * std::max (0.05, 1.0 / n);
                o.lowDrop.store ((float) lowAcc, std::memory_order_relaxed);
            }
            if (sinceHit == 30 && clean)
            {
                const int n = o.roomHits.fetch_add (1, std::memory_order_relaxed) + 1;
                roomAcc += ((hitMid - midDb) - roomAcc) * std::max (0.05, 1.0 / n);
                o.roomDrop.store ((float) roomAcc, std::memory_order_relaxed);
            }
            if (sinceHit > 30) sinceHit = -1;
        }
        prevDb = db;
    }

    //==========================================================================
    double sr = 48000;
    int N = 2048, hop = 512, pos = 0, hopCount = 0, lookahead = 72;
    FFT fft;
    std::vector<float> win, hann;
    std::vector<float> inFifo[2], outAcc[2], preDelay[2], dryDelay[2], anaFifo, gateHist;
    std::vector<std::complex<float>> spec[2], anaSpec;
    std::vector<float> pw, fineDb, broadDb, gainDb, focus, smIn, smOut;
    std::vector<double> prefix;
    std::vector<int> fineHw, broadHw;
    std::array<int, kDisplayPoints> dispBin {};
    float lastFocus = -1, ringPeakDb = -140;

    Params target, smoothed;
    bool first = true;
    float fade[kStages] {}, deltaFade = 0;

    Biquad hp[2][2], harshBell[2], thumpF[2], boxF[2], crackF[2], airF[2], harshSc, midSc;
    float harshEnv = 0, fullEnv = 0, harshGr = 0, harshLong = -12.0f, harshEnvSlow = 0, midEnv = 0;
    float gateEnv = 0, gateGain = 1; int gateHold = 0; bool gateOpen = false;
    float tFastA = 0, tSlowA = 0, tFastR = 0, tSlowR = 0, transGainDb = 0;
    float glueEnv = 0, glueLong = 1e-4f, smashEnv = 0;

    // oracle state
    struct FrameAcc { double ms = 0, low = 0, mid = 0, ll = 0, rr = 0, lr = 0; float peak = 0; } fAcc;
    int fN = 0, frameLen = 480, clipRun = 0;
    bool oracleActive = false, stereoSeen = false, lpInit = false;
    Biquad lpL, lpR, lpM[2], midHp[2], midLp;
    std::array<double, OracleFeatures::kBands> bandPow {};
    std::array<double, 9> harshPow {};
    long activeFrames = 0, activeSpecFrames = 0, resN = 0;
    double levelPowAcc = 0, resAcc = 0, roomAcc = 0, lowAcc = 0, bleedAcc = 0, hitAcc = 0, punchAcc = 0, sLL = 0, sRR = 0, sLR = 0, bodySum = 0, cBody = 0;
    float runPeakDb = -120, prevDb = -140, hitPeak = 0, hitMid = 0, hitLowPeak = 0, hitSample = 0;
    float cPeak = 0, cMid = 0, cLow = 0, cSample = 0;
    int sinceHit = -1, cand = -1, sinceOnset = 1000, refractory = 0, hitN = 0, bleedN = 0, punchN = 0;
};
} // namespace makara
