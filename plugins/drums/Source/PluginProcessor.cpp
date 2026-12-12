#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

APVTS::ParameterLayout MakaraProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> ps;
    auto add = [&] (const char* id, const char* name, float lo, float hi, float def, float skewCentre, const char* suffix)
    {
        NormalisableRange<float> r (lo, hi);
        if (skewCentre > 0) r.setSkewForCentre (skewCentre);
        const String sfx (suffix);
        auto toText = [sfx] (float v, int)
        {
            if (sfx == "Hz") return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (roundToInt (v)) + " Hz";
            if (sfx == "dB") return (v > 0.04f ? "+" : "") + String (v, 1) + " dB";
            if (sfx == "cut") return v < 0.05f ? String ("0 dB") : "-" + String (v, 1) + " dB";
            if (sfx == "range") return String (v, 1) + " dB";
            if (sfx == "pm") return (v > 0.005f ? "+" : "") + String (roundToInt (v * 100.0f)) + "%";
            return String (roundToInt (v * 100.0f)) + "%";
        };
        auto fromText = [sfx] (const String& t)
        {
            auto s = t.trim().toLowerCase();
            float v = s.retainCharacters ("0123456789.-").getFloatValue();
            if (sfx == "Hz") return s.contains ("k") ? v * 1000.0f : v;
            if (sfx == "cut") return std::abs (v);
            if (sfx == "%" || sfx == "pm") return v / 100.0f;
            return v;
        };
        ps.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
                        AudioParameterFloatAttributes().withStringFromValueFunction (toText).withValueFromStringFunction (fromText)));
    };
    auto sw = [&] (const char* id, const char* name, bool def) { ps.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };

    ps.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "source", 1 }, "Source",
                                                          StringArray { "Kit Bus", "Kick", "Snare", "Toms", "Overheads" }, 0));
    add ("inputDb", "Input", -24, 24, 0, 0, "dB");
    sw ("lowCutOn", "Low Cut On", true);   add ("lowCut", "Low Cut", 20, 250, 30, 60, "Hz");
    sw ("gateOn", "Gate On", false);       add ("gateThr", "Gate Threshold", -80, 0, -40, 0, "dB");
    add ("gateRange", "Gate Range", 0, 40, 15, 0, "range");
    sw ("ringOn", "Ring On", true);        add ("ringDepth", "Ring Depth", 0, 1, 0.4f, 0, "%");
    add ("ringFocus", "Ring Focus", 0, 1, 0.5f, 0, "%");
    add ("ringSpeed", "Ring Speed", 0, 1, 0.5f, 0, "%");
    sw ("transOn", "Transient On", true);  add ("attack", "Attack", -1, 1, 0, 0, "pm");
    add ("sustain", "Sustain", -1, 1, 0, 0, "pm");
    sw ("harshOn", "Harshness On", true);  add ("harshAmount", "Harshness", 0, 1, 0.3f, 0, "%");
    add ("harshFreq", "Harshness Freq", 3000, 8000, 5000, 5000, "Hz");
    sw ("sculptOn", "Sculpt On", true);
    add ("thump", "Thump", -6, 6, 0, 0, "dB");
    add ("box", "Box", 0, 10, 0, 0, "cut");
    add ("crack", "Crack", -6, 6, 0, 0, "dB");
    add ("air", "Air", -6, 6, 0, 0, "dB");
    sw ("glueOn", "Glue On", true);        add ("glue", "Glue", 0, 1, 0.3f, 0, "%");
    add ("smash", "Smash", 0, 1, 0, 0, "%");
    sw ("clipOn", "Clip On", true);        add ("clip", "Clip", 0, 1, 0, 0, "%");
    add ("mix", "Mix", 0, 1, 1, 0, "%");
    add ("outputDb", "Output", -24, 24, 0, 0, "dB");
    sw ("delta", "Delta", false);
    mixfit::addParams (ps, { "Drums", "Kick", "Snare" });
    return { ps.begin(), ps.end() };
}

MakaraProcessor::MakaraProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "DRUMS", createLayout())
{
    mixfit::TrackLink::Spec spec;
    spec.chain = "drums"; spec.displayName = "Drums"; spec.roles = { "Drums", "Kick", "Snare" };
    // Mix Bus plans COMP and the transient shaper as it would on The Servant: here they're the GLUE and ATTACK / SUSTAIN.
    // An OFF from Mix Bus leaves your GLUE and TRANSIENT stage as they are.
    spec.toNative = [] (juce::DynamicObject& p, juce::AudioProcessorValueTreeState&)
    {
        if (mixfit::num (p, "compOn", 0.0) > 0.5 && p.hasProperty ("comp"))
        { p.setProperty ("glueOn", 1.0); p.setProperty ("glue", juce::jlimit (0.0, 1.0, mixfit::num (p, "comp", 0.0) / 100.0)); }
        if (mixfit::num (p, "transOn", 0.0) > 0.5)
        {
            if (p.hasProperty ("transAtk")) p.setProperty ("attack", juce::jlimit (-1.0, 1.0, mixfit::num (p, "transAtk", 0.0) / 100.0));
            if (p.hasProperty ("transSus")) p.setProperty ("sustain", juce::jlimit (-1.0, 1.0, mixfit::num (p, "transSus", 0.0) / 100.0));
        }
        else p.removeProperty ("transOn");
    };
    spec.toServant = [] (juce::DynamicObject& p, juce::AudioProcessorValueTreeState& s)
    {
        auto v = [&s] (const char* id) { return (double) s.getRawParameterValue (id)->load(); };
        p.setProperty ("compOn", v ("glueOn")); p.setProperty ("comp", v ("glue") * 100.0);
        p.setProperty ("transAtk", v ("attack") * 100.0); p.setProperty ("transSus", v ("sustain") * 100.0);
        p.setProperty ("deessOn", 0.0); p.setProperty ("lpf", 20000.0);
    };
    spec.servantName = [] (const juce::String& id) -> juce::String
    {
        if (id == "glueOn") return "compOn";
        if (id == "glue") return "comp";
        if (id == "attack") return "transAtk";
        if (id == "sustain") return "transSus";
        return id;
    };
    mix = std::make_unique<mixfit::TrackLink> (apvts, spec, JucePlugin_VersionString);
}

bool MakaraProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (in != out) return false;
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void MakaraProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    engine.setParams (readParams());
    mix->prepare (sampleRate);
    setLatencySamples (engine.latency());
}

makara::Params MakaraProcessor::readParams() const
{
    makara::Params k;
    auto f = [this] (const char* id) { return p (id)->load(); };
    auto b = [this] (const char* id) { return p (id)->load() > 0.5f; };
    k.source = juce::jlimit (0, makara::kNumSources - 1, juce::roundToInt (f ("source")));
    k.inputDb = f ("inputDb");
    k.lowCutOn = b ("lowCutOn"); k.lowCut = f ("lowCut");
    k.gateOn = b ("gateOn"); k.gateThr = f ("gateThr"); k.gateRange = f ("gateRange");
    k.ringOn = b ("ringOn"); k.ringDepth = f ("ringDepth"); k.ringFocus = f ("ringFocus"); k.ringSpeed = f ("ringSpeed");
    k.transOn = b ("transOn"); k.attack = f ("attack"); k.sustain = f ("sustain");
    k.harshOn = b ("harshOn"); k.harshAmount = f ("harshAmount"); k.harshFreq = f ("harshFreq");
    k.sculptOn = b ("sculptOn"); k.thump = f ("thump"); k.box = f ("box"); k.crack = f ("crack"); k.air = f ("air");
    k.glueOn = b ("glueOn"); k.glue = f ("glue"); k.smash = f ("smash");
    k.clipOn = b ("clipOn"); k.clip = f ("clip");
    k.mix = f ("mix"); k.outputDb = f ("outputDb"); k.delta = b ("delta");
    return k;
}

void MakaraProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numCh = juce::jmin (2, getTotalNumInputChannels());
    for (int ch = numCh; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, n);
    if (numCh == 0 || n == 0) return;
    if (oracleResetRequest.exchange (false)) engine.resetOracle();
    engine.setParams (readParams());
    float* chans[2] = { buffer.getWritePointer (0), buffer.getWritePointer (numCh > 1 ? 1 : 0) };
    mix->measureIn (chans[0], numCh > 1 ? chans[1] : nullptr, n);   // the raw recording, before INPUT
    engine.process (chans, numCh, n);
    mix->fitAndMeasureOut (chans, numCh, n);                         // MIX FIT, then what goes to the mix
}

//==============================================================================
void MakaraProcessor::startLearn()
{
    learnGeneration = engine.oracle.generation.load();
    learning = true;
    resetOracle();
}

float MakaraProcessor::learnProgress() const
{
    if (! learning || engine.oracle.generation.load() == learnGeneration) return 0.0f;
    return juce::jlimit (0.0f, 1.0f, engine.oracle.activeSeconds.load() / kLearnSeconds);
}

bool MakaraProcessor::pollLearn()
{
    if (! learning || engine.oracle.generation.load() == learnGeneration) return false;
    if (engine.oracle.activeSeconds.load() < kLearnSeconds) return false;
    learning = false;
    const auto k = makara::learnSettings (engine.oracle, readParams());
    setParam ("lowCut", k.lowCut);
    setParam ("gateOn", k.gateOn ? 1.0f : 0.0f);
    if (k.gateOn) { setParam ("gateThr", k.gateThr); setParam ("gateRange", k.gateRange); }
    setParam ("ringDepth", k.ringDepth); setParam ("attack", k.attack); setParam ("sustain", k.sustain);
    setParam ("harshAmount", k.harshAmount); setParam ("harshFreq", k.harshFreq);
    setParam ("thump", k.thump); setParam ("box", k.box); setParam ("crack", k.crack); setParam ("air", k.air);
    setParam ("glue", k.glue); setParam ("smash", k.smash); setParam ("clip", k.clip);
    for (auto id : { "lowCutOn", "ringOn", "transOn", "harshOn", "sculptOn", "glueOn", "clipOn" }) setParam (id, 1.0f);
    setParam ("delta", 0.0f);
    currentPresetName = "Auto-set";
    ++presetVersion;
    return true;
}

void MakaraProcessor::setParam (const char* id, float plainValue)
{
    if (auto* rp = apvts.getParameter (id)) setParamFromPreset (*rp, plainValue);
}

//==============================================================================
int MakaraProcessor::getNumPrograms() { return (int) makara::factoryPresets().size(); }

const juce::String MakaraProcessor::getProgramName (int index)
{
    return juce::isPositiveAndBelow (index, getNumPrograms()) ? makara::factoryPresets()[(size_t) index].name : "";
}

// The HOST's program change is ignored: presets are chosen only in the plugin's own preset menu (loadProgram).
// Some hosts (seen in Fender Studio Pro, also reported for Cubase, Live and Bitwig) send a program change with a
// stale "Program" value they remembered: after reopening a session, and even when playback starts. Obeying it threw
// away the saved settings and put the plugin back on an old preset (Torment went back to "Unease"). The saved session
// and the plugin's own preset menu are the only things that change the preset now.
void MakaraProcessor::setCurrentProgram (int) {}

void MakaraProcessor::loadProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms())) return;
    currentProgram = index;
    currentPresetName = makara::factoryPresets()[(size_t) index].name;
    std::map<juce::String, float> values;
    for (auto& [id, v] : makara::factoryPresets()[(size_t) index].values) values[id] = v;
    applyPresetValues (values);
    ++presetVersion;
}

void MakaraProcessor::setParamFromPreset (juce::RangedAudioParameter& rp, float plainValue)
{
    const auto& range = rp.getNormalisableRange();
    const float norm = rp.convertTo0to1 (juce::jlimit (range.start, range.end, plainValue));
    if (std::abs (rp.getValue() - norm) < 1.0e-7f) return;
    rp.beginChangeGesture();
    rp.setValueNotifyingHost (norm);
    rp.endChangeGesture();
}

void MakaraProcessor::applyPresetValues (const std::map<juce::String, float>& values)
{
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            const auto id = rp->getParameterID();
            if (id == "inputDb" || id == "outputDb") continue;   // keep the user's gain staging
            if (mixfit::isMixParam (id)) continue;               // and what Mix Bus set for this mix
            const auto it = values.find (id);
            if (id == "source" && it == values.end()) continue;   // a preset that doesn't name a source keeps the current one
            setParamFromPreset (*rp, it != values.end() ? it->second : rp->convertFrom0to1 (rp->getDefaultValue()));
        }
}

juce::File MakaraProcessor::getUserPresetFolder()
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);   // ~/Library on macOS, %APPDATA% on Windows
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("Castle Danger").getChildFile ("Mix System").getChildFile ("Drums").getChildFile ("Presets");
}

juce::Array<juce::File> MakaraProcessor::getUserPresets()
{
    auto files = getUserPresetFolder().findChildFiles (juce::File::findFiles, false, "*.makara");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0; });
    return files;
}

juce::File MakaraProcessor::fileForPresetName (const juce::String& name)
{
    return getUserPresetFolder().getChildFile (juce::File::createLegalFileName (name.trim()) + ".makara");
}

bool MakaraProcessor::saveUserPreset (const juce::String& rawName)
{
    const auto name = rawName.trim();
    if (name.isEmpty()) return false;
    const auto file = fileForPresetName (name);
    if (! file.getParentDirectory().createDirectory()) return false;
    juce::XmlElement xml ("DrumsPreset");
    xml.setAttribute ("name", name);
    xml.setAttribute ("pluginVersion", JucePlugin_VersionString);
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm); rp != nullptr && ! mixfit::isMixParam (rp->getParameterID()))
        {
            auto* e = xml.createNewChildElement ("PARAM");
            e->setAttribute ("id", rp->getParameterID());
            e->setAttribute ("value", (double) rp->convertFrom0to1 (rp->getValue()));
        }
    if (! xml.writeTo (file)) return false;
    currentPresetName = name;
    ++presetVersion;
    return true;
}

bool MakaraProcessor::loadUserPreset (const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! (xml->hasTagName ("DrumsPreset") || xml->hasTagName (apvts.state.getType()))) return false;
    std::map<juce::String, float> values;
    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
    {
        const auto id = e->getStringAttribute ("id").trim();
        const auto valueText = e->getStringAttribute ("value").trim();
        if (apvts.getParameter (id) == nullptr || valueText.isEmpty()) continue;
        if (valueText.equalsIgnoreCase ("true") || valueText.equalsIgnoreCase ("false")) values[id] = valueText.equalsIgnoreCase ("true") ? 1.0f : 0.0f;
        else if (valueText.containsAnyOf ("0123456789")) values[id] = (float) valueText.getDoubleValue();
    }
    applyPresetValues (values);
    currentPresetName = xml->getStringAttribute ("name", file.getFileNameWithoutExtension());
    if (currentPresetName.isEmpty()) currentPresetName = file.getFileNameWithoutExtension();
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
    ++presetVersion;
    return true;
}

void MakaraProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("program", currentProgram, nullptr);
    state.setProperty ("presetName", currentPresetName, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void MakaraProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto vt = juce::ValueTree::fromXml (*xml);
            currentProgram = vt.getProperty ("program", 0);
            currentPresetName = vt.getProperty ("presetName", getProgramName (currentProgram)).toString();
            apvts.replaceState (vt);
            ++presetVersion;
        }
}

juce::AudioProcessorEditor* MakaraProcessor::createEditor() { return new MakaraEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MakaraProcessor(); }
