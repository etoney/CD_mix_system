#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

APVTS::ParameterLayout SirenProcessor::createLayout()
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
            return String (roundToInt (v * 100.0f)) + "%";
        };
        auto fromText = [sfx] (const String& t)
        {
            auto s = t.trim().toLowerCase();
            float v = s.retainCharacters ("0123456789.-").getFloatValue();
            if (sfx == "Hz") return s.contains ("k") ? v * 1000.0f : v;
            if (sfx == "cut") return std::abs (v);
            if (sfx == "%") return v / 100.0f;
            return v;
        };
        ps.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
                        AudioParameterFloatAttributes().withStringFromValueFunction (toText).withValueFromStringFunction (fromText)));
    };
    auto sw = [&] (const char* id, const char* name, bool def) { ps.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };

    add ("inputDb", "Input", -24, 24, 0, 0, "dB");
    sw ("lowCutOn", "Low Cut On", true);   add ("lowCut", "Low Cut", 20, 300, 90, 90, "Hz");
    sw ("popOn", "Pops On", true);         add ("pops", "Pops", 0, 1, 0.5f, 0, "%");
    sw ("tameOn", "De-Mud On", true);      add ("tameDepth", "Resonance Depth", 0, 1, 0.45f, 0, "%");
    add ("mud", "Mud", 0, 1, 0.4f, 0, "%");
    add ("tameSharp", "Resonance Sharpness", 0, 1, 0.5f, 0, "%");
    sw ("deEssOn", "De-Ess On", true);     add ("deEss", "De-Ess", 0, 1, 0.45f, 0, "%");
    add ("deEssFreq", "De-Ess Freq", 3000, 10000, 6000, 6000, "Hz");
    sw ("listen", "Hear Esses", false);
    sw ("levelOn", "Leveler On", true);    add ("peaks", "Peaks", 0, 1, 0.4f, 0, "%");
    add ("ride", "Ride", 0, 1, 0.4f, 0, "%");
    sw ("sculptOn", "Sculpt On", true);
    add ("chest", "Chest", -6, 6, 0, 0, "dB");
    add ("box", "Box", 0, 10, 0, 0, "cut");
    add ("presence", "Presence", -6, 6, 0, 0, "dB");
    add ("air", "Air", -6, 6, 0, 0, "dB");
    sw ("polishOn", "Polish On", true);    add ("heat", "Heat", 0, 1, 0.15f, 0, "%");
    sw ("scream", "Scream Mode", false);
    add ("mix", "Mix", 0, 1, 1, 0, "%");
    add ("outputDb", "Output", -24, 24, 0, 0, "dB");
    sw ("delta", "Hear Removed", false);
    mixfit::addParams (ps, { "Lead Vocal", "Backing Vocals" });
    return { ps.begin(), ps.end() };
}

SirenProcessor::SirenProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VOCALS", createLayout())
{
    mixfit::TrackLink::Spec spec;
    spec.chain = "vocals"; spec.displayName = "Vocals"; spec.roles = { "Lead Vocal", "Backing Vocals" };
    // Mix Bus plans COMP and the DE-ESSER as it would on The Servant: here they're the LEVELER's PEAKS and DE-ESS.
    // An OFF from Mix Bus leaves your LEVELER and DE-ESS as they are.
    spec.toNative = [] (juce::DynamicObject& p, juce::AudioProcessorValueTreeState&)
    {
        if (mixfit::num (p, "compOn", 0.0) > 0.5 && p.hasProperty ("comp"))
        { p.setProperty ("levelOn", 1.0); p.setProperty ("peaks", juce::jlimit (0.0, 1.0, mixfit::num (p, "comp", 0.0) / 100.0)); }
        if (mixfit::num (p, "deessOn", 0.0) > 0.5)
        {
            p.setProperty ("deEssOn", 1.0);
            if (p.hasProperty ("deess")) p.setProperty ("deEss", juce::jlimit (0.0, 1.0, mixfit::num (p, "deess", 0.0) / 100.0));
        }
        if (p.hasProperty ("deessHz")) p.setProperty ("deEssFreq", juce::jlimit (3000.0, 10000.0, mixfit::num (p, "deessHz", 6000.0)));
    };
    spec.toServant = [] (juce::DynamicObject& p, juce::AudioProcessorValueTreeState& s)
    {
        auto v = [&s] (const char* id) { return (double) s.getRawParameterValue (id)->load(); };
        p.setProperty ("compOn", v ("levelOn")); p.setProperty ("comp", v ("peaks") * 100.0);
        p.setProperty ("deessOn", v ("deEssOn")); p.setProperty ("deess", v ("deEss") * 100.0); p.setProperty ("deessHz", v ("deEssFreq"));
        p.setProperty ("lpf", 20000.0);
    };
    spec.servantName = [] (const juce::String& id) -> juce::String
    {
        if (id == "levelOn") return "compOn";
        if (id == "peaks") return "comp";
        if (id == "deEssOn") return "deessOn";
        if (id == "deEss") return "deess";
        if (id == "deEssFreq") return "deessHz";
        return id;
    };
    spec.sibHz = [this] { return apvts.getRawParameterValue ("deEssFreq")->load(); };
    mix = std::make_unique<mixfit::TrackLink> (apvts, spec, JucePlugin_VersionString);
}

bool SirenProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (in != out) return false;
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void SirenProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    engine.setParams (readParams());
    mix->prepare (sampleRate);
    setLatencySamples (engine.latency());
}

siren::Params SirenProcessor::readParams() const
{
    siren::Params k;
    auto f = [this] (const char* id) { return p (id)->load(); };
    auto b = [this] (const char* id) { return p (id)->load() > 0.5f; };
    k.inputDb = f ("inputDb");
    k.lowCutOn = b ("lowCutOn"); k.lowCut = f ("lowCut");
    k.popOn = b ("popOn"); k.pops = f ("pops");
    k.tameOn = b ("tameOn"); k.tameDepth = f ("tameDepth"); k.mud = f ("mud"); k.tameSharp = f ("tameSharp");
    k.deEssOn = b ("deEssOn"); k.deEss = f ("deEss"); k.deEssFreq = f ("deEssFreq"); k.listen = b ("listen");
    k.levelOn = b ("levelOn"); k.peaks = f ("peaks"); k.ride = f ("ride");
    k.sculptOn = b ("sculptOn"); k.chest = f ("chest"); k.box = f ("box"); k.presence = f ("presence"); k.air = f ("air");
    k.polishOn = b ("polishOn"); k.heat = f ("heat"); k.scream = b ("scream");
    k.mix = f ("mix"); k.outputDb = f ("outputDb"); k.delta = b ("delta");
    return k;
}

void SirenProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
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
void SirenProcessor::startLearn()
{
    learnGeneration = engine.oracle.generation.load();
    learning = true;
    resetOracle();
}

float SirenProcessor::learnProgress() const
{
    if (! learning || engine.oracle.generation.load() == learnGeneration) return 0.0f;
    return juce::jlimit (0.0f, 1.0f, engine.oracle.activeSeconds.load() / kLearnSeconds);
}

bool SirenProcessor::pollLearn()
{
    if (! learning || engine.oracle.generation.load() == learnGeneration) return false;
    if (engine.oracle.activeSeconds.load() < kLearnSeconds) return false;
    learning = false;
    const auto k = siren::learnSettings (engine.oracle, readParams());
    setParam ("lowCut", k.lowCut);       setParam ("pops", k.pops);
    setParam ("mud", k.mud);             setParam ("tameDepth", k.tameDepth);
    setParam ("deEss", k.deEss);         setParam ("deEssFreq", k.deEssFreq);
    setParam ("chest", k.chest); setParam ("box", k.box); setParam ("presence", k.presence); setParam ("air", k.air);
    for (auto id : { "lowCutOn", "popOn", "tameOn", "deEssOn", "levelOn", "sculptOn" }) setParam (id, 1.0f);
    setParam ("delta", 0.0f); setParam ("listen", 0.0f);
    currentPresetName = "Auto-set";
    ++presetVersion;
    return true;
}

void SirenProcessor::setParam (const char* id, float plainValue)
{
    if (auto* rp = apvts.getParameter (id)) setParamFromPreset (*rp, plainValue);
}

//==============================================================================
int SirenProcessor::getNumPrograms() { return (int) siren::factoryPresets().size(); }

const juce::String SirenProcessor::getProgramName (int index)
{
    return juce::isPositiveAndBelow (index, getNumPrograms()) ? siren::factoryPresets()[(size_t) index].name : "";
}

// The HOST's program change is ignored: presets are chosen only in the plugin's own preset menu (loadProgram).
// Some hosts (seen in Fender Studio Pro, also reported for Cubase, Live and Bitwig) send a program change with a
// stale "Program" value they remembered: after reopening a session, and even when playback starts. Obeying it threw
// away the saved settings and put the plugin back on an old preset (Torment went back to "Unease"). The saved session
// and the plugin's own preset menu are the only things that change the preset now.
void SirenProcessor::setCurrentProgram (int) {}

void SirenProcessor::loadProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms())) return;
    currentProgram = index;
    currentPresetName = siren::factoryPresets()[(size_t) index].name;
    std::map<juce::String, float> values;
    for (auto& [id, v] : siren::factoryPresets()[(size_t) index].values) values[id] = v;
    applyPresetValues (values);
    ++presetVersion;
}

void SirenProcessor::setParamFromPreset (juce::RangedAudioParameter& rp, float plainValue)
{
    const auto& range = rp.getNormalisableRange();
    const float norm = rp.convertTo0to1 (juce::jlimit (range.start, range.end, plainValue));
    if (std::abs (rp.getValue() - norm) < 1.0e-7f) return;
    rp.beginChangeGesture();
    rp.setValueNotifyingHost (norm);
    rp.endChangeGesture();
}

void SirenProcessor::applyPresetValues (const std::map<juce::String, float>& values)
{
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            const auto id = rp->getParameterID();
            if (id == "inputDb" || id == "outputDb") continue;   // keep the user's gain staging
            if (mixfit::isMixParam (id)) continue;               // and what Mix Bus set for this mix
            const auto it = values.find (id);
            setParamFromPreset (*rp, it != values.end() ? it->second : rp->convertFrom0to1 (rp->getDefaultValue()));
        }
}

juce::File SirenProcessor::getUserPresetFolder()
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);   // ~/Library on macOS, %APPDATA% on Windows
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("Castle Danger").getChildFile ("Mix System").getChildFile ("Vocals").getChildFile ("Presets");
}

juce::Array<juce::File> SirenProcessor::getUserPresets()
{
    auto files = getUserPresetFolder().findChildFiles (juce::File::findFiles, false, "*.siren");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0; });
    return files;
}

juce::File SirenProcessor::fileForPresetName (const juce::String& name)
{
    return getUserPresetFolder().getChildFile (juce::File::createLegalFileName (name.trim()) + ".siren");
}

bool SirenProcessor::saveUserPreset (const juce::String& rawName)
{
    const auto name = rawName.trim();
    if (name.isEmpty()) return false;
    const auto file = fileForPresetName (name);
    if (! file.getParentDirectory().createDirectory()) return false;
    juce::XmlElement xml ("VocalsPreset");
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

bool SirenProcessor::loadUserPreset (const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! (xml->hasTagName ("VocalsPreset") || xml->hasTagName (apvts.state.getType()))) return false;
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

void SirenProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("program", currentProgram, nullptr);
    state.setProperty ("presetName", currentPresetName, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void SirenProcessor::setStateInformation (const void* data, int sizeInBytes)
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

juce::AudioProcessorEditor* SirenProcessor::createEditor() { return new SirenEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SirenProcessor(); }
