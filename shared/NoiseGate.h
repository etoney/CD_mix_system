#pragma once
// A noise gate for track plugins: closes on the noise between parts, opens for every note. THRESHOLD is in dB
// after the plugin's INPUT (the level the chain sees); RANGE is how far it turns the noise down. Soft knee of
// 4 dB of hysteresis, 0.5 ms attack, 50 ms hold, ~120 ms release, so notes keep their decay.
#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>

namespace mixfit
{
class NoiseGate
{
public:
    void prepare (double rate) { sr = rate; env = 0; gain = 1; holdLeft = 0; open = false; }

    // in place, before the chain. inputDb: the plugin's INPUT gain (the audio here hasn't had it yet)
    void process (float* const* ch, int numCh, int n, bool on, float thrDb, float rangeDb, float inputDb) noexcept
    {
        if (! on && gain >= 0.9999f) return;
        const float thrRaw = juce::Decibels::decibelsToGain (thrDb - inputDb);
        const float closeAt = thrRaw * 0.63f;   // -4 dB: hysteresis, no chatter
        const float floorG = on ? juce::Decibels::decibelsToGain (-juce::jlimit (0.0f, 80.0f, rangeDb)) : 1.0f;
        const float envRel = std::exp (-1.0f / (0.01f * (float) sr));
        const float atk = 1.0f - std::exp (-1.0f / (0.0005f * (float) sr)), rel = 1.0f - std::exp (-1.0f / (0.12f * (float) sr));
        const int hold = (int) (0.05 * sr);
        for (int i = 0; i < n; ++i)
        {
            float pk = 0;
            for (int c = 0; c < numCh; ++c) pk = std::max (pk, std::abs (ch[c][i]));
            env = std::max (pk, env * envRel);
            if (! on) open = true;
            else if (env >= thrRaw) { open = true; holdLeft = hold; }
            else if (env < closeAt && holdLeft <= 0) open = false;
            if (holdLeft > 0) --holdLeft;
            const float target = open ? 1.0f : floorG;
            gain += (target > gain ? atk : rel) * (target - gain);
            for (int c = 0; c < numCh; ++c) ch[c][i] *= gain;
        }
    }

private:
    double sr = 48000.0;
    float env = 0, gain = 1;
    int holdLeft = 0;
    bool open = false;
};
} // namespace mixfit
