#pragma once
// TRACK LINK: how a Mix System track plugin (Guitar, Vocals, Drums, Bass, Keys) talks to Mix Bus.
//
// Mix Bus already knows how to plan a track that The Servant sits on: it reads the track's measurements,
// plans its tone, level, compression and de-essing, and sends them. A track plugin speaks the same
// language, so Mix Bus plans it the same way:
//   - it joins Castle Danger Link as kind "servant", with extra.chain = "vocals" / "guitar" / ...
//   - it reports The Servant's measurements (MixFit.h) and The Servant's control names
//   - the controls The Servant has and this plugin doesn't are translated (Spec::toNative / toServant):
//     COMP becomes the Vocals LEVELER or the Guitar GLUE, the DE-ESSER becomes the Vocals DE-ESS...
//   - MIX FIT (tone EQ + TRIM, the same ids as The Servant's) is the plugin's own last stage
//   - anything else Mix Bus sends that the plugin has no use for is ignored
#include <juce_audio_processors/juce_audio_processors.h>
#include "CDLink.h"
#include "MixFit.h"
#include <functional>

namespace mixfit
{
// a number Mix Bus sent (or the fallback when it didn't send it)
inline double num (const juce::DynamicObject& p, const char* id, double fallback)
{
    return p.hasProperty (id) ? (double) p.getProperty (id) : fallback;
}

inline juce::String toneId (const char* what, int band) { return "t" + juce::String (band + 1) + what; }

// The Servant's role names, in its order (Mix Bus plans by these names)
inline const juce::StringArray& servantRoles()
{
    static const juce::StringArray r { "Lead Vocal", "Backing Vocals", "Lead Guitar", "Rhythm Guitar", "Bass", "Kick",
                                       "Snare", "Drums", "Keys / Pads", "Other" };
    return r;
}

// the controls that belong to the mix, not to the sound: presets neither save nor change them
inline bool isMixParam (const juce::String& id)
{
    if (id == "role" || id == "toneOn" || id == "trim" || id == "rebel") return true;
    return id.length() == 3 && id[0] == 't' && id[1] >= '1' && id[1] <= '6' && (id[2] == 'f' || id[2] == 'g' || id[2] == 'q');
}

// the controls every track plugin adds for Mix Bus: ROLE, MIX FIT (tone EQ + TRIM) and REBEL
inline void addParams (std::vector<std::unique_ptr<juce::RangedAudioParameter>>& ps, const juce::StringArray& roles)
{
    using namespace juce;
    auto dbAttr = AudioParameterFloatAttributes().withLabel ("dB")
        .withStringFromValueFunction ([] (float v, int) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; });
    auto hzAttr = AudioParameterFloatAttributes().withLabel ("Hz")
        .withStringFromValueFunction ([] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String (roundToInt (v)) + " Hz"; });
    auto qAttr = AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 2); });
    auto skewed = [] (float lo, float hi, float centre) { NormalisableRange<float> r (lo, hi); r.setSkewForCentre (centre); return r; };

    StringArray roleMenu { "Auto (track name)" };
    roleMenu.addArray (roles);
    ps.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "role", 1 }, "Role", roleMenu, 0));
    ps.push_back (std::make_unique<AudioParameterBool> (ParameterID { "toneOn", 1 }, "Mix Fit On", true));
    for (int i = 0; i < kTone; ++i)
    {
        const String n = "Mix Fit " + String (i + 1) + " ";
        ps.push_back (std::make_unique<AudioParameterFloat> (ParameterID { toneId ("f", i), 1 }, n + "Freq", skewed (20.0f, 20000.0f, 1000.0f), kDefaultToneHz[i], hzAttr));
        ps.push_back (std::make_unique<AudioParameterFloat> (ParameterID { toneId ("g", i), 1 }, n + "Gain", NormalisableRange<float> (-12.0f, 12.0f, 0.01f), 0.0f, dbAttr));
        ps.push_back (std::make_unique<AudioParameterFloat> (ParameterID { toneId ("q", i), 1 }, n + "Q", skewed (0.3f, 6.0f, 1.0f), 1.0f, qAttr));
    }
    ps.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "trim", 1 }, "Mix Trim", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f, dbAttr));
    ps.push_back (std::make_unique<AudioParameterBool> (ParameterID { "rebel", 1 }, "Rebel (Mix Bus Hands Off)", false));
}

inline FitParams readFit (juce::AudioProcessorValueTreeState& s)
{
    FitParams p;
    p.toneOn = s.getRawParameterValue ("toneOn")->load() > 0.5f;
    for (int i = 0; i < kTone; ++i)
    {
        p.f[i] = s.getRawParameterValue (toneId ("f", i))->load();
        p.g[i] = s.getRawParameterValue (toneId ("g", i))->load();
        p.q[i] = s.getRawParameterValue (toneId ("q", i))->load();
    }
    p.trimDb = s.getRawParameterValue ("trim")->load();
    return p;
}

//==============================================================================
class TrackLink
{
public:
    struct Spec
    {
        juce::String chain;                    // "vocals", "guitar", ...
        juce::String displayName;              // "Vocals"
        juce::StringArray roles;               // this plugin's ROLE menu, in Servant role names ("Lead Vocal", "Backing Vocals")
        juce::String inputId { "inputDb" };    // the plugin's INPUT gain (reported to Mix Bus and Overlord as "input")
        // The Servant's controls > this plugin's, in place (anything left that the plugin doesn't have is dropped)
        std::function<void (juce::DynamicObject& params, juce::AudioProcessorValueTreeState& s)> toNative;
        // this plugin's controls > The Servant's names, added to what it reports
        std::function<void (juce::DynamicObject& params, juce::AudioProcessorValueTreeState& s)> toServant;
        std::function<juce::String (const juce::String& nativeId)> servantName;   // a changed control, as Mix Bus knows it
        std::function<float()> sibHz;          // where the sibilance is measured (the de-esser's split)
    };

    TrackLink (juce::AudioProcessorValueTreeState& state, Spec specIn, const juce::String& version)
        : apvts (state), spec (std::move (specIn))
    {
        juce::StringArray ids { "role", "toneOn", "trim", spec.inputId };
        for (int i = 0; i < kTone; ++i) for (auto* w : { "f", "g", "q" }) ids.add (toneId (w, i));
        for (auto* rp : apvts.processor.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (rp)) ids.addIfNotAlreadyThere (r->getParameterID());
        link = std::make_unique<Link> ("servant", spec.displayName, version, apvts, ids);
        link->filterSet = [this] (juce::DynamicObject& prm) { translateIn (prm); };
        link->decorateParams = [this] (juce::DynamicObject& prm) { translateOut (prm); };
        link->reportName = [this] (const juce::String& id)
        {
            if (id == spec.inputId) return juce::String ("input");
            return spec.servantName ? spec.servantName (id) : id;
        };
        link->onOtherMessage = [this] (const juce::var& m)
        {
            const auto type = m.getProperty ("type", "").toString();
            if (type == "measure-reset") requestReset();             // Mix Bus's RESET: listen again
            else if (type == "analyze-finish")                       // its PRESCRIBE: nothing to decide here, just say so
            {
                finishedSeq = juce::jmax (finishedSeq, (int) m.getProperty ("seq", 0));
                link->sendStatusNow();
            }
        };
        link->extraStatus = [this] { return status(); };
    }

    // ---- audio thread
    void prepare (double sampleRate)
    {
        noise.prepare (sampleRate);
        inMeter.prepare (sampleRate);
        out.prepare (sampleRate);
        fit.prepare (sampleRate);
    }
    // the raw recording, BEFORE the plugin's INPUT gain
    void measureIn (const float* L, const float* R, int n) noexcept { inMeter.push (L, R, n); noise.push (L, R, n); }
    // MIX FIT, then what leaves the track for the mix
    void fitAndMeasureOut (float* const* ch, int numCh, int n) noexcept
    {
        fit.process (ch, numCh, n, readFit (apvts));
        if (spec.sibHz) out.setSibHz (spec.sibHz());
        const float* R = numCh > 1 ? ch[1] : nullptr;
        out.process (ch[0], R, n);
        double pw = 0;
        for (int i = 0; i < n; ++i) { const double l = ch[0][i], r = R != nullptr ? R[i] : l; pw += 0.5 * (l * l + r * r); }
        pw /= juce::jmax (1, n);
        link->env.addPowers (pw, pw, n);   // a track: what matters is what it sends on
    }
    // ---- message thread
    void setTrackName (const juce::String& n) { const juce::ScopedLock sl (nameLock); trackName = n; }
    juce::String getTrackName() const { const juce::ScopedLock sl (nameLock); return trackName; }
    juce::String roleName() const
    {
        const int r = (int) apvts.getRawParameterValue ("role")->load();
        if (r > 0 && r <= spec.roles.size()) return spec.roles[r - 1];
        return guessRole (getTrackName());
    }
    // the plugin's own ROLE menu, guessed from the DAW's track name ("BGV 2", "Lead Gtr")
    juce::String guessRole (const juce::String& name) const
    {
        const auto n = name.toLowerCase();
        auto has = [&] (std::initializer_list<const char*> w) { for (auto* x : w) if (n.contains (x)) return true; return false; };
        for (auto& r : spec.roles)
        {
            if (r == "Backing Vocals" && (has ({ "backing", "bgv", "bg vox", "bgvox", "harmony", "harm", "double", "dbl", "choir" }))) return r;
            if (r == "Rhythm Guitar" && has ({ "rhythm", "rythm", "rhy" })) return r;
            if (r == "Lead Guitar" && has ({ "lead", "solo" })) return r;
            if (r == "Kick" && has ({ "kick", "bd" })) return r;
            if (r == "Snare" && has ({ "snare", "sn " })) return r;
        }
        return spec.roles.isEmpty() ? juce::String ("Other") : spec.roles[0];
    }
    bool masterNearby() const { return link->masterNearby(); }
    juce::String getLastNote() const { return link->getLastNote(); }
    void requestReset() { out.requestReset(); noise.resetRequested = true; inMeter.resetRequested = true; }

    NoiseMeter noise;
    InputMeter inMeter;
    OutListener out;
    FitStage fit;

private:
    using Link = cdlink::PluginLink<juce::AudioProcessorValueTreeState>;

    void translateIn (juce::DynamicObject& prm)
    {
        if (prm.hasProperty ("input")) { prm.setProperty (spec.inputId, prm.getProperty ("input")); prm.removeProperty ("input"); }
        if (spec.toNative) spec.toNative (prm, apvts);
        // what The Servant has and no track plugin does: left alone
        for (auto* id : { "role", "amount", "match", "hpf", "lpf", "compStyle", "resOn", "resDepth", "resSharp", "resSpeed",
                          "cleanOn", "toneLock", "compare", "transOn", "transAtk", "transSus", "compOn", "comp", "deessOn", "deess", "deessHz" })
            prm.removeProperty (id);
    }
    void translateOut (juce::DynamicObject& prm)
    {
        prm.setProperty ("input", prm.getProperty (spec.inputId));
        prm.setProperty ("role", (double) mixfit::servantRoles().indexOf (roleName()));
        if (spec.toServant) spec.toServant (prm, apvts);
    }

    juce::var status()
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("track", getTrackName());
        o->setProperty ("role", roleName());
        o->setProperty ("chain", spec.chain);
        juce::Array<juce::var> b;
        for (auto& v : out.bands.out) b.add (v.load());
        o->setProperty ("bandPow", b);
        o->setProperty ("pow", out.bands.outTotal.load());
        o->setProperty ("peak", (double) out.bands.outPeak.load());
        o->setProperty ("seconds", out.bands.outSeconds.load());
        float p50, p95, perMin, secs; out.sib.read (p50, p95, perMin, secs);
        auto* so = new juce::DynamicObject();
        so->setProperty ("p50", p50); so->setProperty ("p95", p95); so->setProperty ("perMin", perMin); so->setProperty ("seconds", secs);
        so->setProperty ("hz", spec.sibHz ? spec.sibHz() : 6500.0f);
        o->setProperty ("sib", juce::var (so));
        float tp95, tsecs; out.trans.read (tp95, tsecs);
        auto* to = new juce::DynamicObject();
        to->setProperty ("p95", tp95); to->setProperty ("seconds", tsecs);
        o->setProperty ("trans", juce::var (to));
        o->setProperty ("listening", false);   // nothing of its own to decide at PRESCRIBE
        o->setProperty ("finished", finishedSeq);
        {
            auto* nz = new juce::DynamicObject();
            const auto nm = noise.read();
            nz->setProperty ("floorDb", (double) nm.floorDb); nz->setProperty ("loudDb", (double) nm.loudDb);
            nz->setProperty ("humHz", nm.humHz); nz->setProperty ("humDb", (double) nm.humDb);
            nz->setProperty ("humSeconds", nm.humSec); nz->setProperty ("quietSeconds", nm.quietSec); nz->setProperty ("seconds", nm.seconds);
            o->setProperty ("noise", juce::var (nz));
        }
        {   // the raw recording's level, before INPUT (Overlord's GAIN STAGE)
            auto* in = new juce::DynamicObject();
            const auto im = inMeter.read();
            in->setProperty ("levelDb", (double) im.levelDb); in->setProperty ("hitDb", (double) im.hitDb);
            in->setProperty ("peakDb", (double) im.peakDb); in->setProperty ("seconds", (double) im.seconds);
            in->setProperty ("gainDb", (double) apvts.getRawParameterValue (spec.inputId)->load());
            o->setProperty ("input", juce::var (in));
        }
        return juce::var (o);
    }

    juce::AudioProcessorValueTreeState& apvts;
    Spec spec;
    std::unique_ptr<Link> link;
    juce::CriticalSection nameLock;
    juce::String trackName;
    int finishedSeq = 0;
};
} // namespace mixfit
