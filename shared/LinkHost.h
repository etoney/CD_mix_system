#pragma once
// LINK HOST: runs one Mix System plugin outside a DAW, on the real Castle Danger Link, for the end-to-end
// tests (overlord/tests/test_mix_system_e2e.py). Each plugin runs in its own host process, as in a DAW
// where every plugin binary is separate; the first one to start becomes the link's hub.
//
// It answers a test-only kind, "testhost":
//   {"type": "host-play", "who": "<host name or *>", "seconds": 30}   plays that much of the test signal
//        through the plugin (faster than real time), then answers {"type": "host-played", "who": ...}
//   {"type": "host-quit"}                                               ends the process
// Every host plays the same signal at the same position, so Mix Bus hears the track the track plugins play.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include "CDLink.h"
#include <cmath>
#include <cstdio>
#include <functional>

namespace linkhost
{
// the test song: a sung-ish line (a phrase every half second, with esses) over a little room noise
inline float testSignal (juce::int64 pos, int ch, double sr)
{
    const double t = (double) pos / sr;
    const double env = 0.5 + 0.5 * std::sin (juce::MathConstants<double>::twoPi * 2.0 * t);
    const double f0 = 220.0 * (1.0 + 0.25 * std::floor (std::fmod (t, 4.0)));   // a little tune
    double v = 0.12 * env * (std::sin (juce::MathConstants<double>::twoPi * f0 * t) + 0.4 * std::sin (juce::MathConstants<double>::twoPi * 2.0 * f0 * t));
    juce::Random r (pos * 2 + ch);
    if (std::fmod (t, 1.7) < 0.08) v += 0.05 * (r.nextFloat() - 0.5);              // an "s"
    v += 0.002 * (r.nextFloat() - 0.5);
    return (float) v;
}

template <typename Proc>
int run (const juce::String& hostName, Proc& proc, std::function<void (Proc&)> afterPlay = {})
{
    const double sr = 48000.0;
    const int block = 512;
    proc.setPlayConfigDetails (2, 2, sr, block);
    proc.prepareToPlay (sr, block);
    juce::int64 pos = 0;
    bool quit = false;
    std::unique_ptr<cdlink::Endpoint> host;
    host = std::make_unique<cdlink::Endpoint> ("testhost", [&] (const juce::var& m)
    {
        const auto type = m.getProperty ("type", "").toString();
        if (type == "host-quit") { quit = true; return; }
        if (type != "host-play") return;
        const auto who = m.getProperty ("who", "*").toString();
        if (who != "*" && who != hostName) return;
        const double secs = m.getProperty ("seconds", 1.0);
        proc.setNonRealtime (true);
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        for (int b = 0; b < (int) (secs * sr / block); ++b, pos += block)
        {
            for (int i = 0; i < block; ++i)
                for (int c = 0; c < 2; ++c) buf.setSample (c, i, testSignal (pos + i, c, sr));
            proc.processBlock (buf, midi);
        }
        proc.setNonRealtime (false);
        if (afterPlay) afterPlay (proc);
        auto r = cdlink::Endpoint::makeMessage ("host-played");
        r->setProperty ("who", hostName);
        host->send (r, m.getProperty ("from", "*").toString());
    });
    std::printf ("READY %s\n", hostName.toRawUTF8());
    std::fflush (stdout);
    // the message loop, run in slices (as the plugins' own snapshot tests do: it works the same on macOS,
    // where a console app has no NSApplication run loop of its own)
    while (! quit)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    host.reset();
    return 0;
}
} // namespace linkhost
