// Kraken DSP engine (no JUCE, so the offline tests can build it on their own).
//
// Signal chain, in order:
//   input trim -> CLEANUP (low cut 24 dB/oct, high cut 12 dB/oct)
//   -> RESONANCE (STFT dynamic resonance suppressor: ducks only the narrow bumps that flare above the
//      spectrum's own smooth shape, frame by frame, linked across L/R)
//   -> HARSHNESS (dynamic bell, 2-6 kHz, cuts only while that band spikes above the rest of the signal)
//   -> SCULPT (Body, Mud cut, Bite, Air) -> GLUE (gentle program-relative compressor) -> mix / output trim.
// DELTA plays only what RESONANCE + HARSHNESS take out.
//
// The ORACLE analyser listens to the raw input (what comes out of the amp sim) and keeps running
// measurements: octave-band balance, saturation (crest factor + spectral flatness), reverb/delay tails after
// stops, stereo width, clipping, level and noise in the gaps. PluginProcessor turns them into advice.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstring>
#include <vector>

namespace kraken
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
struct Params
{
    float inputDb = 0;
    bool lowCutOn = true;  float lowCut = 80;      // Hz
    bool highCutOn = true; float highCut = 12000;  // Hz
    bool tameOn = true;    float tameDepth = 0.5f, tameSharp = 0.5f, tameSpeed = 0.5f;
    bool harshOn = true;   float harshAmount = 0.4f, harshFreq = 3500;
    bool sculptOn = true;  float body = 0, mud = 0, bite = 0, air = 0;   // dB; mud is a cut amount (0..10)
    bool glueOn = true;    float glue = 0.3f;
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
    std::atomic<float> crestDb { 0 }, flatness { 0 }, sideDb { -100 }, levelDb { -100 };
    std::atomic<int> stops { 0 }, wetStops { 0 }, echoStops { 0 }, clips { 0 }, gapFrames { 0 };
    std::atomic<float> gapDb { -140 }, resonance { 0 }, harshPeakHz { 3500 };
    std::atomic<bool> stereo { false };
    std::atomic<int> generation { 0 };   // bumped on reset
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

    // display data for the DEPTHS screen (dB), written by the audio thread
    std::array<std::atomic<float>, kDisplayPoints> dispIn {}, dispOut {}, dispCut {};
    std::atomic<float> grTame { 0 }, grHarsh { 0 }, grGlue { 0 };   // dB of reduction, for the plates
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
        anaFifo.assign ((size_t) N, 0.0f); anaSpec.assign ((size_t) N, {});
        pw.assign ((size_t) nb, 0.0f); fineDb.assign ((size_t) nb, 0.0f); broadDb.assign ((size_t) nb, 0.0f);
        prefix.assign ((size_t) nb + 1, 0.0); gainDb.assign ((size_t) nb, 0.0f); focus.assign ((size_t) nb, 0.0f);
        smIn.assign ((size_t) nb, -120.0f); smOut.assign ((size_t) nb, -120.0f);
        fineHw.assign ((size_t) nb, 1); broadHw.assign ((size_t) nb, 1);
        for (int k = 0; k < nb; ++k)
        {
            const float f = binHz (k);
            // the suppressor works from 100 Hz to 15 kHz, fading in and out at the edges
            const float lo = std::clamp ((std::log2 (std::max (f, 1.0f)) - std::log2 (100.0f)) / 1.0f, 0.0f, 1.0f);
            const float hi = std::clamp ((std::log2 (15000.0f) - std::log2 (std::max (f, 1.0f))) / 0.5f, 0.0f, 1.0f);
            focus[(size_t) k] = lo * hi;
            broadHw[(size_t) k] = std::max (3, (int) std::lround ((double) k * (std::pow (2.0, 0.75) - 1.0)));
        }
        lastSharp = -1;
        for (int p = 0; p < kDisplayPoints; ++p)
        {
            dispIn[(size_t) p] = -120; dispOut[(size_t) p] = -120; dispCut[(size_t) p] = 0;
            const float f = 20.0f * std::pow (1000.0f, (float) p / (float) (kDisplayPoints - 1));
            dispBin[(size_t) p] = std::min (nb - 1, std::max (1, (int) std::lround (f / (float) sr * (float) N)));
        }
        pos = 0; hopCount = 0;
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
        o.crestDb = 0; o.flatness = 0; o.sideDb = -100; o.levelDb = -100;
        o.stops = 0; o.wetStops = 0; o.echoStops = 0; o.clips = 0; o.gapFrames = 0; o.gapDb = -140; o.resonance = 0; o.harshPeakHz = 3500;
        o.stereo = false;
        ++o.generation;
        bandPow.fill (0); harshPow.fill (0); activeFrames = 0; activeSpecFrames = 0;
        crestAcc = 0; flatAcc = 0; midPowAcc = 0; sidePowAcc = 0; levelPowAcc = 0; resAcc = 0; gapPowAcc = 0;
        runPeakDb = -120; watch = -1; hist.fill (-120); histPos = 0;
        clipRun = 0; stereoSeen = false;
        fAcc = {}; fN = 0;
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
            lp[c].reset(); harshBell[c].reset();
            bodyF[c].reset(); mudF[c].reset(); biteF[c].reset(); airF[c].reset();
        }
        harshSc.reset(); midSc.reset(); harshEnv = 0; fullEnv = 0; harshGr = 0; harshLong = -12.0f; harshEnvSlow = 0; midEnv = 0;
        glueEnv = 0; glueLong = 1e-4f; glueGrDb = 0;
        std::fill (gainDb.begin(), gainDb.end(), 0.0f);
    }

    static float approach (float cur, float tgt, float k) { return cur + (tgt - cur) * k; }

    void updateParams()
    {
        const float k = first ? 1.0f : 0.25f;   // ~4 ms per 32-sample chunk at 48 kHz
        auto& s = smoothed; const auto& t = target;
        s.inputDb = approach (s.inputDb, t.inputDb, k);
        s.lowCut = approach (s.lowCut, t.lowCut, k);       s.highCut = approach (s.highCut, t.highCut, k);
        s.harshFreq = approach (s.harshFreq, t.harshFreq, k);
        s.harshAmount = approach (s.harshAmount, t.harshAmount, k);
        s.body = approach (s.body, t.body, k); s.mud = approach (s.mud, t.mud, k);
        s.bite = approach (s.bite, t.bite, k); s.air = approach (s.air, t.air, k);
        s.glue = approach (s.glue, t.glue, k); s.mix = approach (s.mix, t.mix, k);
        s.outputDb = approach (s.outputDb, t.outputDb, k);
        s.tameDepth = approach (s.tameDepth, t.tameDepth, k); s.tameSharp = t.tameSharp; s.tameSpeed = t.tameSpeed;
        // switches fade rather than click
        for (int i = 0; i < 6; ++i)
        {
            const bool on = i == 0 ? t.lowCutOn : i == 1 ? t.highCutOn : i == 2 ? t.tameOn : i == 3 ? t.harshOn : i == 4 ? t.sculptOn : t.glueOn;
            fade[i] = first ? (on ? 1.0f : 0.0f) : approach (fade[i], on ? 1.0f : 0.0f, 0.2f);
            if (std::abs (fade[i] - (on ? 1.0f : 0.0f)) < 1e-3f) fade[i] = on ? 1.0f : 0.0f;
        }
        s.delta = t.delta;
        deltaFade = first ? (t.delta ? 1.0f : 0.0f) : approach (deltaFade, t.delta ? 1.0f : 0.0f, 0.2f);
        first = false;

        // the cuts crossfade in and out when switched (and are skipped entirely when off)
        const float lc = s.lowCut, hc = s.highCut;
        for (int c = 0; c < 2; ++c)
        {
            hp[c][0].highpass (sr, lc, 0.5412); hp[c][1].highpass (sr, lc, 1.3066);   // 4th-order Butterworth
            lp[c].lowpass (sr, hc, 0.7071);
            const float sc = fade[4];
            bodyF[c].peak (sr, 180, 0.8, s.body * sc);
            mudF[c].peak (sr, 400, 1.1, -s.mud * sc);
            biteF[c].peak (sr, 2200, 0.9, s.bite * sc);
            airF[c].highShelf (sr, 7500, s.air * sc);
        }
        harshSc.bandpass (sr, s.harshFreq, 1.6);
        midSc.bandpass (sr, 1000.0, 1.6);
    }

    void processChunk (float* d[2], int numCh, int n)
    {
        const float inG = dbToGain (smoothed.inputDb), outG = dbToGain (smoothed.outputDb);
        const float aHarshA = std::exp (-1.0f / (0.0015f * (float) sr)), aHarshR = std::exp (-1.0f / (0.07f * (float) sr));
        const float aFullA = std::exp (-1.0f / (0.01f * (float) sr)), aFullR = std::exp (-1.0f / (0.15f * (float) sr));
        const float aGlueA = std::exp (-1.0f / (0.015f * (float) sr)), aGlueR = std::exp (-1.0f / (0.16f * (float) sr));
        const float aLong = std::exp (-1.0f / (1.5f * (float) sr));
        const float aSlow = std::exp (-1.0f / (0.3f * (float) sr));
        float peakIn = 0, peakOut = 0, maxHarsh = 0, maxGlue = 0;

        // harshness bell gain for this chunk, from the detector state at its start
        {
            const float amt = smoothed.harshAmount * fade[3];
            // spikes: the band jumps above its own recent level relative to the whole signal (pick attack,
            // ice-pick notes). steady: the band sits hotter than the 1 kHz mids allow for (an amp that's harsh all
            // the time). A real cab + mic falls about 5 dB per octave above 1 kHz, so that is the yardstick.
            const float ratioDb = powToDb (harshEnv + 1e-12) - powToDb (fullEnv + 1e-12);
            const float vsMidsDb = powToDb (harshEnvSlow + 1e-12) - powToDb (midEnv + 1e-12);
            if (fullEnv > 1e-7f) harshLong += (ratioDb - harshLong) * (float) n / (float) (0.8 * sr);
            const float spike = std::max (0.0f, ratioDb - harshLong - 3.0f) * 0.8f;
            const float tilt = -5.0f * std::log2 (std::max (1.0f, smoothed.harshFreq / 1000.0f));
            const float steady = std::max (0.0f, vsMidsDb - tilt - (4.0f - 4.0f * amt)) * 0.9f;
            const float gr = std::min (14.0f * amt, (spike + steady) * amt * 1.4f);
            const bool loudEnough = fullEnv > 1e-7f;
            harshGr = loudEnough ? gr : 0.0f;
            for (int c = 0; c < 2; ++c) harshBell[c].peak (sr, smoothed.harshFreq, 1.4, -harshGr);
            maxHarsh = harshGr;
        }

        for (int i = 0; i < n; ++i)
        {
            float x[2], raw[2];
            for (int c = 0; c < 2; ++c) raw[c] = c < numCh ? d[c][i] : d[0][i];
            analyseSample (raw[0], raw[1], numCh > 1);
            for (int c = 0; c < 2; ++c) { x[c] = raw[c] * inG; peakIn = std::max (peakIn, std::abs (x[c])); }

            // CLEANUP
            for (int c = 0; c < 2; ++c)
            {
                if (fade[0] > 0) { const float v = hp[c][1].process (hp[c][0].process (x[c])); x[c] += (v - x[c]) * fade[0]; }
                else { hp[c][0].reset(); hp[c][1].reset(); }
                if (fade[1] > 0) { const float v = lp[c].process (x[c]); x[c] += (v - x[c]) * fade[1]; }
                else lp[c].reset();
            }

            // STFT (RESONANCE): read the delayed output, write the input
            float tamed[2], pre[2], dry[2];
            for (int c = 0; c < 2; ++c)
            {
                tamed[c] = outAcc[c][(size_t) pos]; outAcc[c][(size_t) pos] = 0.0f;
                pre[c] = preDelay[c][(size_t) pos]; preDelay[c][(size_t) pos] = x[c];
                dry[c] = dryDelay[c][(size_t) pos]; dryDelay[c][(size_t) pos] = raw[c] * inG;
                inFifo[c][(size_t) pos] = x[c];
            }
            anaFifo[(size_t) pos] = 0.5f * (raw[0] + raw[1]);
            pos = (pos + 1) % N;
            if (++hopCount >= hop) { hopCount = 0; processFrame(); }

            // HARSHNESS detector (on the tamed signal) + bell
            {
                const float m = 0.5f * (tamed[0] + tamed[1]);
                const float b = harshSc.process (m);
                const float mb = midSc.process (m);
                const float pb = b * b, pf = m * m;
                harshEnvSlow = aSlow * harshEnvSlow + (1 - aSlow) * pb;
                midEnv = aSlow * midEnv + (1 - aSlow) * mb * mb;
                harshEnv = pb > harshEnv ? aHarshA * harshEnv + (1 - aHarshA) * pb : aHarshR * harshEnv + (1 - aHarshR) * pb;
                fullEnv = pf > fullEnv ? aFullA * fullEnv + (1 - aFullA) * pf : aFullR * fullEnv + (1 - aFullR) * pf;
            }
            float y[2];
            for (int c = 0; c < 2; ++c) y[c] = harshBell[c].process (tamed[c]);
            // what RESONANCE + HARSHNESS removed
            float removed[2] = { pre[0] - y[0], pre[1] - y[1] };

            // SCULPT
            for (int c = 0; c < 2; ++c) y[c] = airF[c].process (biteF[c].process (mudF[c].process (bodyF[c].process (y[c]))));

            // GLUE: program-relative compressor (threshold rides ~5 dB over the long-term level)
            {
                const float g = smoothed.glue * fade[5];
                const float lvl = 0.5f * (y[0] * y[0] + y[1] * y[1]);
                glueEnv = lvl > glueEnv ? aGlueA * glueEnv + (1 - aGlueA) * lvl : aGlueR * glueEnv + (1 - aGlueR) * lvl;
                glueLong = aLong * glueLong + (1 - aLong) * std::max (lvl, 1e-9f);
                const float envDb = powToDb (glueEnv), thrDb = powToDb (glueLong) + 6.0f - 8.0f * g;
                const float ratio = 1.0f + 3.0f * g, knee = 6.0f;
                const float over = envDb - thrDb;
                float grDb = 0;
                if (over > knee * 0.5f) grDb = over * (1 - 1 / ratio);
                else if (over > -knee * 0.5f) { const float t = over + knee * 0.5f; grDb = (1 - 1 / ratio) * t * t / (2 * knee); }
                if (glueEnv < 1e-8f) grDb = 0;
                glueGrDb = grDb;
                maxGlue = std::max (maxGlue, grDb);
                const float gain = dbToGain (-grDb + 2.0f * g);
                y[0] *= gain; y[1] *= gain;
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
        grHarsh.store (maxHarsh, std::memory_order_relaxed);
        grGlue.store (maxGlue, std::memory_order_relaxed);
        inLevel.store (std::max (inLevel.load (std::memory_order_relaxed), peakIn), std::memory_order_relaxed);
        outLevel.store (std::max (outLevel.load (std::memory_order_relaxed), peakOut), std::memory_order_relaxed);
    }

    //==========================================================================
    void processFrame()
    {
        const int nb = N / 2 + 1;
        // analysis frames (window, FFT) for both channels; oldest sample at pos
        for (int c = 0; c < 2; ++c)
        {
            auto* s = spec[c].data();
            for (int j = 0; j < N; ++j) s[j] = { inFifo[c][(size_t) ((pos + j) % N)] * win[(size_t) j], 0.0f };
            fft.forward (s);
        }
        for (int k = 0; k < nb; ++k) pw[(size_t) k] = std::norm (spec[0][(size_t) k]) + std::norm (spec[1][(size_t) k]);

        // fine envelope: mean power over +-sharpness/2 octaves (removes the harmonic comb, keeps resonant bumps)
        if (std::abs (smoothed.tameSharp - lastSharp) > 1e-4f)
        {
            lastSharp = smoothed.tameSharp;
            const double oct = 1.0 / 3.0 * std::pow (0.25, (double) lastSharp);   // 1/3 oct (broad) .. 1/12 oct (surgical)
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

        // gain per bin: cut the excess of the fine envelope over the broad one, only where it flares
        const float depth = smoothed.tameDepth * fade[2];
        const float thr = 2.0f;
        const float maxCut = 3.0f + 15.0f * depth;
        const float frameRate = (float) sr / (float) hop;
        const float relSec = 0.03f + 0.25f * (1.0f - smoothed.tameSpeed);
        const float aAtt = std::exp (-1.0f / (0.004f * frameRate)), aRel = std::exp (-1.0f / (relSec * frameRate));
        double resSum = 0, resW = 0, grSum = 0, grW = 0;
        for (int k = 1; k < nb; ++k)
        {
            const float excess = fineDb[(size_t) k] - broadDb[(size_t) k];
            const float audible = std::clamp ((fineDb[(size_t) k] - (frameMax - 60.0f)) / 12.0f, 0.0f, 1.0f);
            const float w = focus[(size_t) k] * audible;
            const float over = std::max (0.0f, excess - thr);
            resSum += over * w; resW += w;
            const float tgt = -std::min (maxCut, over * (0.35f + 0.75f * depth)) * w * std::min (1.0f, depth * 2.5f);
            float& g = gainDb[(size_t) k];
            g = tgt < g ? aAtt * g + (1 - aAtt) * tgt : aRel * g + (1 - aRel) * tgt;
            const float pp = pw[(size_t) k];
            grSum += (double) -g * pp; grW += pp;
        }
        gainDb[0] = 0;
        if (oracleActive && resW > 0) resAcc += (resSum / resW - resAcc) * 0.01;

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
        grTame.store (grW > 0 ? (float) (grSum / grW) : 0.0f, std::memory_order_relaxed);

        // DEPTHS display: smoothed input / output spectra and the cut curve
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
        const double k = std::max (0.004, 1.0 / (double) activeSpecFrames);   // running mean, then ~6 s memory
        for (int b = 0; b < OracleFeatures::kBands; ++b)
        {
            const int a = std::max (1, (int) (bandLo (b) / sr * N)), e = std::min (nb - 1, (int) (bandHi (b) / sr * N));
            double sum = 0; for (int j = a; j < e; ++j) sum += std::norm (s[j]);
            bandPow[(size_t) b] += (sum - bandPow[(size_t) b]) * k;
            oracle.bandDb[(size_t) b].store (powToDb (bandPow[(size_t) b] + 1e-20) - 10.0f * std::log10 ((float) N * (float) N), std::memory_order_relaxed);
        }
        // spectral flatness 1-5 kHz (distortion fills the gaps between harmonics). Each bin is measured against
        // the mean of its own 1/3 octave, so the cab's overall tilt (real cabs fall fast above 2 kHz) doesn't count.
        {
            const int a = (int) (1000.0 / sr * N), e = (int) (5000.0 / sr * N);
            const int lo = std::max (1, (int) (a / 1.13)), hi = std::min (nb - 1, (int) (e * 1.13) + 1);
            flatCum.assign ((size_t) (hi - lo + 2), 0.0);
            for (int j = lo; j <= hi; ++j) flatCum[(size_t) (j - lo + 1)] = flatCum[(size_t) (j - lo)] + std::norm (s[j]);
            double lg = 0, tot = 0; int cnt = 0;
            for (int j = a; j < e; ++j)
            {
                const int j0 = std::max (lo, (int) (j / 1.12)), j1 = std::min (hi, (int) (j * 1.12) + 1);
                const double local = (flatCum[(size_t) (j1 - lo + 1)] - flatCum[(size_t) (j0 - lo)]) / (j1 - j0 + 1) + 1e-20;
                lg += std::log ((std::norm (s[j]) + 1e-20) / local); tot += local; ++cnt;
            }
            if (cnt > 0 && tot > 1e-16)
            {
                const double fl = std::exp (lg / cnt);
                flatAcc += (fl - flatAcc) * k;
                oracle.flatness.store ((float) flatAcc, std::memory_order_relaxed);
            }
        }
        // where the harshness lives: the loudest 1/6-octave band from 2 to 6 kHz
        {
            int best = 0; double bestP = -1;
            for (int i = 0; i < (int) harshPow.size(); ++i)
            {
                const double f0 = 2000.0 * std::pow (2.0, i / 6.0), f1 = f0 * std::pow (2.0, 1.0 / 6.0);
                const int a = (int) (f0 / sr * N), e = std::max (a + 1, (int) (f1 / sr * N));
                double sum = 0; for (int j = a; j < e; ++j) sum += std::norm (s[j]);
                sum /= (e - a);
                harshPow[(size_t) i] += (sum - harshPow[(size_t) i]) * k;
                if (harshPow[(size_t) i] > bestP) { bestP = harshPow[(size_t) i]; best = i; }
            }
            oracle.harshPeakHz.store ((float) (2000.0 * std::pow (2.0, (best + 0.5) / 6.0)), std::memory_order_relaxed);
        }
        oracle.resonance.store ((float) resAcc, std::memory_order_relaxed);
    }

    //==========================================================================
    // ORACLE: time side, 10 ms frames of the raw input
    void analyseSample (float l, float r, bool isStereo)
    {
        const float m = 0.5f * (l + r), sd = 0.5f * (l - r);
        fAcc.mid += (double) m * m; fAcc.side += (double) sd * sd;
        fAcc.peak = std::max (fAcc.peak, std::abs (m));
        if (isStereo && std::abs (l - r) > 1e-6f) stereoSeen = true;
        const bool hot = std::abs (l) >= 0.998f || std::abs (r) >= 0.998f;
        clipRun = hot ? clipRun + 1 : 0;
        if (clipRun == 3) oracle.clips.fetch_add (1, std::memory_order_relaxed);
        if (++fN >= frameLen) { endFrame(); fAcc = {}; fN = 0; }
    }

    void endFrame()
    {
        auto& o = oracle;
        const double ms = fAcc.mid / fN;
        const float db = powToDb (ms);
        runPeakDb = std::max (db, runPeakDb - 0.06f);   // falls 6 dB per second
        hist[(size_t) histPos] = db; histPos = (histPos + 1) % (int) hist.size();
        auto ago = [this] (int f) { return hist[(size_t) ((histPos - 1 - f + 2 * (int) hist.size()) % (int) hist.size())]; };

        oracleActive = db > -55.0f && db > runPeakDb - 20.0f;
        if (oracleActive)
        {
            ++activeFrames;
            const double k = std::max (0.0025, 1.0 / (double) activeFrames);
            const float crest = gainToDb (fAcc.peak) - db;   // peak dB - rms dB
            crestAcc += (crest - crestAcc) * k;
            levelPowAcc += (ms - levelPowAcc) * k;
            midPowAcc += (fAcc.mid / fN - midPowAcc) * k; sidePowAcc += (fAcc.side / fN - sidePowAcc) * k;
            o.activeSeconds.store ((float) activeFrames * 0.01f, std::memory_order_relaxed);
            o.crestDb.store ((float) crestAcc, std::memory_order_relaxed);
            o.levelDb.store (powToDb (levelPowAcc), std::memory_order_relaxed);
            o.sideDb.store (powToDb (sidePowAcc + 1e-20) - powToDb (midPowAcc + 1e-20), std::memory_order_relaxed);
            o.stereo.store (stereoSeen, std::memory_order_relaxed);
        }
        const float playDb = powToDb (levelPowAcc + 1e-20);

        // stops: the level falls 12 dB below the loudest of the last 200 ms; then watch the next 450 ms.
        // A dry amp goes quiet at once; reverb leaves a decaying tail, an echo comes back; what is left and
        // steady at the end is the noise floor (hiss, hum).
        if (watch < 0)
        {
            float before = -200; for (int f = 1; f < 20; ++f) before = std::max (before, ago (f));
            if (activeFrames > 20 && before > -50.0f && before > playDb - 10.0f && db < before - 8.0f)
            {
                watch = 0; watchRef = before; watchMin = db; watchBumps = 0; watchA = -200; watchPrev = db;
                watchLo = 200; watchHi = -200; watchSum = 0;
            }
        }
        else
        {
            ++watch;
            const float rel = db - watchRef;
            if (rel > -6.0f) watch = -1;   // playing again: not a stop (or it was too short to judge)
            else
            {
                if (db > watchPrev + 3.0f && watch > 4 && rel > -45.0f) ++watchBumps;   // an echo comes back
                watchMin = std::min (watchMin, db);
                watchPrev = db;
                if (watch == 10) watchA = rel;                       // 100 ms into the stop
                if (watch >= 30) { watchLo = std::min (watchLo, db); watchHi = std::max (watchHi, db); watchSum += ms; }
                if (watch == 45)                                     // 450 ms into the stop
                {
                    o.stops.fetch_add (1, std::memory_order_relaxed);
#ifdef KRAKEN_DEBUG_STOPS
                    std::printf ("  stop ref %.1f A %.1f B %.1f bumps %d lo %.1f hi %.1f\n", watchRef, watchA, rel, watchBumps, watchLo, watchHi);
#endif
                    const float b = rel;
                    const bool decaying = watchA - b > 3.0f;
                    if (b > -45.0f && decaying) o.wetStops.fetch_add (1, std::memory_order_relaxed);
                    if (watchBumps > 0) o.echoStops.fetch_add (1, std::memory_order_relaxed);
                    if (watchHi - watchLo < 4.0f)   // steady: the floor
                    {
                        const int g = o.gapFrames.fetch_add (1, std::memory_order_relaxed) + 1;
                        gapPowAcc += (watchSum / 16.0 - gapPowAcc) * std::max (0.1, 1.0 / g);
                        o.gapDb.store (powToDb (gapPowAcc), std::memory_order_relaxed);
                    }
                    watch = -1;
                }
            }
        }
    }

    //==========================================================================
    double sr = 48000;
    int N = 2048, hop = 512, pos = 0, hopCount = 0;
    FFT fft;
    std::vector<float> win, hann;
    std::vector<float> inFifo[2], outAcc[2], preDelay[2], dryDelay[2], anaFifo;
    std::vector<std::complex<float>> spec[2], anaSpec;
    std::vector<float> pw, fineDb, broadDb, gainDb, focus, smIn, smOut;
    std::vector<double> prefix;
    std::vector<int> fineHw, broadHw;
    std::array<int, kDisplayPoints> dispBin {};
    float lastSharp = -1;

    Params target, smoothed;
    bool first = true;
    float fade[6] {}, deltaFade = 0;

    Biquad hp[2][2], lp[2], harshBell[2], bodyF[2], mudF[2], biteF[2], airF[2], harshSc;
    float harshEnv = 0, fullEnv = 0, harshGr = 0, harshLong = -12.0f, harshEnvSlow = 0, midEnv = 0;
    Biquad midSc;
    float glueEnv = 0, glueLong = 1e-4f, glueGrDb = 0;

    // oracle state
    struct FrameAcc { double mid = 0, side = 0; float peak = 0; } fAcc;
    int fN = 0, frameLen = 480, clipRun = 0;
    bool oracleActive = false, stereoSeen = false;
    std::array<double, OracleFeatures::kBands> bandPow {};
    std::vector<double> flatCum;
    std::array<double, 7> harshPow {};
    long activeFrames = 0, activeSpecFrames = 0;
    double crestAcc = 0, flatAcc = 0, midPowAcc = 0, sidePowAcc = 0, levelPowAcc = 0, resAcc = 0, gapPowAcc = 0;
    float runPeakDb = -120;
    std::array<float, 64> hist {};
    int histPos = 0;
    int watch = -1, watchBumps = 0;
    float watchRef = 0, watchMin = 0, watchA = 0, watchPrev = 0, watchLo = 0, watchHi = 0;
    double watchSum = 0;
};
} // namespace kraken
