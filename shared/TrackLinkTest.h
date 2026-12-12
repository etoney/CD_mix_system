#pragma once
// Checks shared by every Mix System track plugin's snapshot test: a fake Mix Bus on its own link node
// (a real socket, as between two plugin binaries) hears the track plugin, reads its measurements, and sets it.
#include <juce_audio_processors/juce_audio_processors.h>
#include "TrackLink.h"
#include <functional>
#include <cmath>

namespace mixfit
{
struct TrackLinkExpect
{
    juce::String chain, trackName, role;      // e.g. "vocals", "BGV 2", "Backing Vocals"
    juce::String compNative;                  // where COMP lands ("peaks", "glue")
    double compScale = 0.01;                  // native = comp % * this
    juce::String compOnNative;                // its on switch ("levelOn", "glueOn")
    juce::String deessNative;                 // where the DE-ESSER lands, or empty if the plugin has none
};

template <typename Proc>
void trackLinkChecks (Proc& proc, const std::function<void (bool, const juce::String&)>& check, const TrackLinkExpect& x)
{
    auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    const double sr = 48000.0;
    proc.mix->setTrackName (x.trackName);

    // MIX FIT at neutral settings: the audio passes through untouched
    {
        FitStage fs; fs.prepare (sr);
        juce::AudioBuffer<float> a (2, 4096), b (2, 4096);
        juce::Random rnd (7);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 4096; ++i) a.setSample (c, i, rnd.nextFloat() * 0.5f - 0.25f);
        b.makeCopyOf (a);
        FitParams neutral; neutral.toneOn = true;
        fs.process (a.getArrayOfWritePointers(), 2, 4096, neutral);
        float d = 0; for (int c = 0; c < 2; ++c) for (int i = 0; i < 4096; ++i) d = std::max (d, std::abs (a.getSample (c, i) - b.getSample (c, i)));
        check (d == 0.0f, "MIX FIT at neutral passes the audio through untouched");
        FitParams cut; cut.toneOn = true; cut.g[2] = -6.0f; cut.f[2] = 1000.0f;
        juce::AudioBuffer<float> s (2, 9600);
        for (int i = 0; i < 9600; ++i) for (int c = 0; c < 2; ++c) s.setSample (c, i, 0.5f * std::sin (juce::MathConstants<float>::twoPi * 1000.0f * (float) i / (float) sr));
        FitStage f2; f2.prepare (sr); f2.process (s.getArrayOfWritePointers(), 2, 9600, cut);
        const float lvl = 20.0f * std::log10 (s.getMagnitude (0, 4800, 4800) / 0.5f);
        check (std::abs (lvl + 6.0f) < 0.5f, "MIX FIT: a -6 dB band at 1 kHz takes a 1 kHz tone down 6 dB (" + juce::String (lvl, 2) + ")");
    }

    // play a few seconds of a quiet recording (a sung-ish tone with noise, about -30 dBFS)
    proc.setNonRealtime (true);
    proc.setPlayConfigDetails (2, 2, sr, 512);
    proc.prepareToPlay (sr, 512);
    juce::Random rnd (3);
    juce::MidiBuffer midi;
    double ph = 0;
    auto play = [&] (double seconds)
    {
        juce::AudioBuffer<float> buf (2, 512);
        for (int b = 0; b < (int) (seconds * sr / 512); ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                ph += 220.0 / sr;
                const float env = 0.5f + 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * ph / 220.0 * 2.0);   // a phrase every half second
                const float v = 0.03f * env * (float) std::sin (juce::MathConstants<double>::twoPi * ph) + 0.004f * (rnd.nextFloat() - 0.5f);
                buf.setSample (0, i, v); buf.setSample (1, i, v);
            }
            proc.processBlock (buf, midi);
        }
    };
    play (4.0);

    // a fake Mix Bus in another binary
    auto node = cdlink::Node::createIsolatedForTesting();
    juce::var status, applied;
    juce::String trackId;
    cdlink::Endpoint bus ("master", [&] (const juce::var& m)
    {
        const auto type = m.getProperty ("type", "").toString();
        if (type == "status" && m.getProperty ("kind", "").toString() == "servant") { status = m; trackId = m.getProperty ("from", "").toString(); }
        if (type == "applied") applied = m;
    }, node);
    bus.send (cdlink::Endpoint::makeMessage ("hello"));
    for (int i = 0; i < 60 && ! status.isObject(); ++i) pump (50);
    const auto ex = status.getProperty ("extra", {});
    const auto prm = status.getProperty ("params", {});
    check (status.isObject() && ex.getProperty ("chain", "").toString() == x.chain && status.getProperty ("name", "").toString().isNotEmpty(),
           "joins Castle Danger Link as a track Mix Bus plans (kind servant, chain " + ex.getProperty ("chain", "?").toString() + ")");
    check (ex.getProperty ("track", "").toString() == x.trackName && ex.getProperty ("role", "").toString() == x.role,
           "reports its DAW track and ROLE from the track name (" + ex.getProperty ("role", "").toString() + ")");
    const auto* bp = ex.getProperty ("bandPow", {}).getArray();
    check (bp != nullptr && bp->size() == 10 && (double) ex.getProperty ("seconds", 0.0) > 3.0 && (double) ex.getProperty ("pow", 0.0) > 0.0,
           "reports what it sends to the mix in Mix Bus's 10 bands (" + juce::String ((double) ex.getProperty ("seconds", 0.0), 1) + " s heard)");
    const auto in = ex.getProperty ("input", {});
    const double lvl = in.getProperty ("levelDb", -120.0);
    check (lvl > -40.0 && lvl < -25.0 && (double) in.getProperty ("seconds", 0.0) > 3.0,
           "reports the raw recording's level before INPUT, for gain staging (" + juce::String (lvl, 1) + " dBFS)");
    check (ex.getProperty ("sib", {}).isObject() && ex.getProperty ("trans", {}).isObject() && ex.getProperty ("noise", {}).isObject(),
           "reports sibilance, transients and the noise floor, like The Servant");
    check (prm.hasProperty ("input") && prm.hasProperty ("trim") && prm.hasProperty ("t2g") && prm.hasProperty ("comp") && prm.hasProperty ("compOn"),
           "reports its controls under The Servant's names (input, trim, tone EQ, comp)");

    // Mix Bus's settings, as it sends them to a Servant
    {
        auto set = cdlink::Endpoint::makeMessage ("set");
        auto* p = new juce::DynamicObject();
        p->setProperty ("input", 4.5); p->setProperty ("toneOn", 1.0);
        p->setProperty ("t2f", 300.0); p->setProperty ("t2g", -2.5); p->setProperty ("t2q", 1.4);
        p->setProperty ("trim", -1.5); p->setProperty ("compOn", 1.0); p->setProperty ("comp", 45.0);
        p->setProperty ("deessOn", 1.0); p->setProperty ("deess", 50.0); p->setProperty ("deessHz", 7000.0);
        p->setProperty ("transOn", 1.0); p->setProperty ("transAtk", 30.0); p->setProperty ("hpf", 140.0);
        set->setProperty ("params", juce::var (p));
        set->setProperty ("note", "Mix Bus: rock prescription");
        bus.send (set, trackId);
        for (int i = 0; i < 60 && ! applied.isObject(); ++i) pump (50);
    }
    auto v = [&proc] (const juce::String& id) { return (double) proc.apvts.getRawParameterValue (id)->load(); };
    check (std::abs (v ("inputDb") - 4.5) < 0.05 && std::abs (v ("t2g") + 2.5) < 0.02 && std::abs (v ("t2f") - 300.0) < 2.0 && std::abs (v ("trim") + 1.5) < 0.05,
           "takes Mix Bus's INPUT, MIX FIT tone EQ and TRIM");
    check (v (x.compOnNative) > 0.5 && std::abs (v (x.compNative) - 45.0 * x.compScale) < 0.01,
           "COMP goes to " + x.compNative.toUpperCase() + " (" + juce::String (v (x.compNative), 2) + ")");
    if (x.deessNative.isNotEmpty())
        check (std::abs (v (x.deessNative) - 0.5) < 0.01, "the DE-ESSER goes to " + x.deessNative.toUpperCase());
    const auto changed = juce::StringArray::fromTokens (applied.getProperty ("changed", "").toString(), ",", "");
    check (changed.contains ("input") && changed.contains ("t2g") && changed.contains ("trim") && changed.contains ("comp") && ! changed.contains ("inputDb"),
           "answers with what changed under the names Mix Bus sent (" + changed.joinIntoString (",") + ")");
    check (std::abs ((double) applied.getProperty ("params", {}).getProperty ("input", 0.0) - 4.5) < 0.05,
           "its answer reports INPUT as Mix Bus knows it");

    // COMP off from Mix Bus leaves the plugin's own control alone
    {
        const double before = v (x.compOnNative);
        applied = juce::var();
        auto set = cdlink::Endpoint::makeMessage ("set");
        auto* p = new juce::DynamicObject();
        p->setProperty ("compOn", 0.0); p->setProperty ("comp", 0.0); p->setProperty ("trim", 0.0);
        set->setProperty ("params", juce::var (p));
        bus.send (set, trackId);
        for (int i = 0; i < 60 && ! applied.isObject(); ++i) pump (50);
        check (applied.isObject() && v (x.compOnNative) == before && std::abs (v (x.compNative) - 45.0 * x.compScale) < 0.01 && std::abs (v ("trim")) < 0.05,
               "COMP off from Mix Bus never switches off your " + x.compNative.toUpperCase());
    }

    // REBEL: Mix Bus's hands off
    {
        proc.apvts.getParameter ("rebel")->setValueNotifyingHost (1.0f);
        applied = juce::var();
        auto set = cdlink::Endpoint::makeMessage ("set");
        auto* p = new juce::DynamicObject(); p->setProperty ("trim", -6.0);
        set->setProperty ("params", juce::var (p));
        bus.send (set, trackId);
        for (int i = 0; i < 60 && ! applied.isObject(); ++i) pump (50);
        check ((bool) applied.getProperty ("rebel", false) && std::abs (v ("trim")) < 0.05, "REBEL on: nothing Mix Bus sends changes it");
        proc.apvts.getParameter ("rebel")->setValueNotifyingHost (0.0f);
    }

    // Mix Bus's RESET: the track starts measuring again
    {
        auto m = cdlink::Endpoint::makeMessage ("measure-reset");
        bus.send (m, trackId);
        pump (200);
        play (0.5);
        status = juce::var();
        for (int i = 0; i < 40 && ! status.isObject(); ++i) pump (50);
        const double secs = status.getProperty ("extra", {}).getProperty ("seconds", 99.0);
        check (secs < 1.0, "RESET from Mix Bus: it measures from the start again (" + juce::String (secs, 2) + " s)");
        juce::var fin;
        auto f = cdlink::Endpoint::makeMessage ("analyze-finish"); f->setProperty ("seq", 7);
        bus.send (f, trackId);
        for (int i = 0; i < 40 && (int) status.getProperty ("extra", {}).getProperty ("finished", 0) < 7; ++i) pump (50);
        check ((int) status.getProperty ("extra", {}).getProperty ("finished", 0) == 7 && ! (bool) status.getProperty ("extra", {}).getProperty ("listening", true),
               "PRESCRIBE: says it's ready straight away (nothing of its own to decide)");
    }
    proc.setNonRealtime (false);
}
} // namespace mixfit
