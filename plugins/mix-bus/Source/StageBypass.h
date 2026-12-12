#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

// A Mix Bus stage at neutral settings passes the audio through untouched: the engine keeps running (so it is
// warm when it turns on), but its output is swapped for the dry input delayed by the same latency. Turning a
// stage on or off crossfades over one block, so there is no click and the plugin's latency never changes.
struct StageBypass
{
    static constexpr int kMaxDelay = 16384;

    void prepare (int maxBlock)
    {
        for (auto& r : ring) r.assign ((size_t) kMaxDelay, 0.0f);
        for (auto& d : dry) d.assign ((size_t) juce::jmax (1, maxBlock), 0.0f);
        pos = 0; wasNeutral = true;
    }

    // before the engine: remember the dry input
    void capture (float* const* ch, int numCh, int n)
    {
        for (int c = 0; c < 2; ++c)
        {
            if ((int) dry[(size_t) c].size() < n) dry[(size_t) c].resize ((size_t) n);   // only if the host broke its promise
            const float* src = ch[juce::jmin (c, numCh - 1)];
            std::copy (src, src + n, dry[(size_t) c].begin());
        }
    }

    // after the engine: keep its output, or put back the dry input delayed by `latency` samples
    void apply (float* const* ch, int numCh, int n, int latency, bool neutral)
    {
        latency = juce::jlimit (0, kMaxDelay - 1, latency);
        const bool fade = neutral != wasNeutral;
        for (int c = 0; c < numCh && c < 2; ++c)
        {
            auto& r = ring[(size_t) c];
            int p = pos;
            for (int i = 0; i < n; ++i)
            {
                r[(size_t) p] = dry[(size_t) c][(size_t) i];
                int rd = p - latency; if (rd < 0) rd += kMaxDelay;
                const float d = r[(size_t) rd];
                if (fade)
                {
                    const float t = (float) (i + 1) / (float) n;            // 0 > 1 over the block
                    const float wetGain = neutral ? 1.0f - t : t;
                    ch[c][i] = ch[c][i] * wetGain + d * (1.0f - wetGain);
                }
                else if (neutral) ch[c][i] = d;
                if (++p == kMaxDelay) p = 0;
            }
        }
        pos = (pos + n) % kMaxDelay;
        wasNeutral = neutral;
    }

    std::vector<float> ring[2], dry[2];
    int pos = 0;
    bool wasNeutral = true;
};
