#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

APVTS::ParameterLayout KrakenProcessor::createLayout()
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
    sw ("gateOn", "Gate On", false);       add ("gateThr", "Gate Threshold", -80, 0, -60, 0, "dB");
    add ("gateRange", "Gate Range", 0, 40, 20, 0, "cut");
    sw ("lowCutOn", "Low Cut On", true);   add ("lowCut", "Low Cut", 20, 300, 80, 80, "Hz");
    sw ("highCutOn", "High Cut On", true); add ("highCut", "High Cut", 3000, 20000, 12000, 9000, "Hz");
    sw ("tameOn", "Resonance On", true);   add ("tameDepth", "Resonance Depth", 0, 1, 0.5f, 0, "%");
    add ("tameSharp", "Resonance Sharpness", 0, 1, 0.5f, 0, "%");
    add ("tameSpeed", "Resonance Speed", 0, 1, 0.5f, 0, "%");
    sw ("harshOn", "Harshness On", true);  add ("harshAmount", "Harshness", 0, 1, 0.4f, 0, "%");
    add ("harshFreq", "Harshness Freq", 2000, 6000, 3500, 3500, "Hz");
    sw ("sculptOn", "Sculpt On", true);
    add ("body", "Body", -6, 6, 0, 0, "dB");
    add ("mud", "Mud", 0, 10, 0, 0, "cut");
    add ("bite", "Bite", -6, 6, 0, 0, "dB");
    add ("air", "Air", -6, 6, 0, 0, "dB");
    sw ("glueOn", "Glue On", true);        add ("glue", "Glue", 0, 1, 0.3f, 0, "%");
    add ("mix", "Mix", 0, 1, 1, 0, "%");
    add ("outputDb", "Output", -24, 24, 0, 0, "dB");
    sw ("delta", "Delta", false);
    mixfit::addParams (ps, { "Rhythm Guitar", "Lead Guitar" });
    return { ps.begin(), ps.end() };
}

KrakenProcessor::KrakenProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "GUITAR", createLayout())
{
    mixfit::TrackLink::Spec spec;
    spec.chain = "guitar"; spec.displayName = "Guitar"; spec.roles = { "Rhythm Guitar", "Lead Guitar" };
    // Mix Bus plans COMP as it would on The Servant: here it's the GLUE. An OFF from Mix Bus leaves your GLUE alone.
    spec.toNative = [] (juce::DynamicObject& p, juce::AudioProcessorValueTreeState&)
    {
        if (mixfit::num (p, "compOn", 0.0) > 0.5 && p.hasProperty ("comp"))
        { p.setProperty ("glueOn", 1.0); p.setProperty ("glue", juce::jlimit (0.0, 1.0, mixfit::num (p, "comp", 0.0) / 100.0)); }
    };
    spec.toServant = [] (juce::DynamicObject& p, juce::AudioProcessorValueTreeState& s)
    {
        auto v = [&s] (const char* id) { return (double) s.getRawParameterValue (id)->load(); };
        p.setProperty ("compOn", v ("glueOn")); p.setProperty ("comp", v ("glue") * 100.0);
        p.setProperty ("deessOn", 0.0);
        p.setProperty ("lpf", v ("highCutOn") > 0.5 ? v ("highCut") : 20000.0);   // nothing above it is worth boosting
    };
    spec.servantName = [] (const juce::String& id) -> juce::String
    {
        if (id == "glueOn") return "compOn";
        if (id == "glue") return "comp";
        return id;
    };
    spec.sibHz = [] { return 6500.0f; };
    mix = std::make_unique<mixfit::TrackLink> (apvts, spec, JucePlugin_VersionString);
}

bool KrakenProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (in != out) return false;
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void KrakenProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    engine.setParams (readParams());
    mix->prepare (sampleRate);
    gate.prepare (sampleRate);
    setLatencySamples (engine.latency());
}

kraken::Params KrakenProcessor::readParams() const
{
    kraken::Params k;
    auto f = [this] (const char* id) { return p (id)->load(); };
    auto b = [this] (const char* id) { return p (id)->load() > 0.5f; };
    k.inputDb = f ("inputDb");
    k.lowCutOn = b ("lowCutOn");   k.lowCut = f ("lowCut");
    k.highCutOn = b ("highCutOn"); k.highCut = f ("highCut");
    k.tameOn = b ("tameOn"); k.tameDepth = f ("tameDepth"); k.tameSharp = f ("tameSharp"); k.tameSpeed = f ("tameSpeed");
    k.harshOn = b ("harshOn"); k.harshAmount = f ("harshAmount"); k.harshFreq = f ("harshFreq");
    k.sculptOn = b ("sculptOn"); k.body = f ("body"); k.mud = f ("mud"); k.bite = f ("bite"); k.air = f ("air");
    k.glueOn = b ("glueOn"); k.glue = f ("glue");
    k.mix = f ("mix"); k.outputDb = f ("outputDb"); k.delta = b ("delta");
    return k;
}

void KrakenProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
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
    gate.process (chans, numCh, n, p ("gateOn")->load() > 0.5f, p ("gateThr")->load(), p ("gateRange")->load(), p ("inputDb")->load());
    engine.process (chans, numCh, n);
    mix->fitAndMeasureOut (chans, numCh, n);                         // MIX FIT, then what goes to the mix
}

//==============================================================================
void KrakenProcessor::startLearn()
{
    learnGeneration = engine.oracle.generation.load();
    learning = true;
    resetOracle();
}

float KrakenProcessor::learnProgress() const
{
    if (! learning || engine.oracle.generation.load() == learnGeneration) return 0.0f;
    return juce::jlimit (0.0f, 1.0f, engine.oracle.activeSeconds.load() / kLearnSeconds);
}

bool KrakenProcessor::pollLearn()
{
    if (! learning || engine.oracle.generation.load() == learnGeneration) return false;
    if (engine.oracle.activeSeconds.load() < kLearnSeconds) return false;
    learning = false;
    const auto k = kraken::learnSettings (engine.oracle, readParams());
    setParam ("lowCut", k.lowCut);       setParam ("highCut", k.highCut);
    setParam ("mud", k.mud);             setParam ("harshAmount", k.harshAmount); setParam ("harshFreq", k.harshFreq);
    setParam ("tameDepth", k.tameDepth); setParam ("body", k.body); setParam ("bite", k.bite); setParam ("air", k.air);
    setParam ("glue", k.glue);
    for (auto id : { "lowCutOn", "highCutOn", "tameOn", "harshOn", "sculptOn", "glueOn" }) setParam (id, 1.0f);
    setParam ("delta", 0.0f);
    currentPresetName = "Auto-set";
    ++presetVersion;
    return true;
}

void KrakenProcessor::setParam (const char* id, float plainValue)
{
    if (auto* rp = apvts.getParameter (id)) setParamFromPreset (*rp, plainValue);
}

//==============================================================================
int KrakenProcessor::getNumPrograms() { return (int) kraken::factoryPresets().size(); }

const juce::String KrakenProcessor::getProgramName (int index)
{
    return juce::isPositiveAndBelow (index, getNumPrograms()) ? kraken::factoryPresets()[(size_t) index].name : "";
}

// The HOST's program change is ignored: presets are chosen only in the plugin's own preset menu (loadProgram).
// Some hosts (seen in Fender Studio Pro, also reported for Cubase, Live and Bitwig) send a program change with a
// stale "Program" value they remembered: after reopening a session, and even when playback starts. Obeying it threw
// away the saved settings and put the plugin back on an old preset (Torment went back to "Unease"). The saved session
// and the plugin's own preset menu are the only things that change the preset now.
void KrakenProcessor::setCurrentProgram (int) {}

void KrakenProcessor::loadProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms())) return;
    currentProgram = index;
    currentPresetName = kraken::factoryPresets()[(size_t) index].name;
    std::map<juce::String, float> values;
    for (auto& [id, v] : kraken::factoryPresets()[(size_t) index].values) values[id] = v;
    applyPresetValues (values);
    ++presetVersion;
}

void KrakenProcessor::setParamFromPreset (juce::RangedAudioParameter& rp, float plainValue)
{
    const auto& range = rp.getNormalisableRange();
    const float norm = rp.convertTo0to1 (juce::jlimit (range.start, range.end, plainValue));
    if (std::abs (rp.getValue() - norm) < 1.0e-7f) return;
    rp.beginChangeGesture();
    rp.setValueNotifyingHost (norm);
    rp.endChangeGesture();
}

void KrakenProcessor::applyPresetValues (const std::map<juce::String, float>& values)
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

juce::File KrakenProcessor::getUserPresetFolder()
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);   // ~/Library on macOS, %APPDATA% on Windows
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("Castle Danger").getChildFile ("Mix System").getChildFile ("Guitar").getChildFile ("Presets");
}

juce::Array<juce::File> KrakenProcessor::getUserPresets()
{
    auto files = getUserPresetFolder().findChildFiles (juce::File::findFiles, false, "*.kraken");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0; });
    return files;
}

juce::File KrakenProcessor::fileForPresetName (const juce::String& name)
{
    return getUserPresetFolder().getChildFile (juce::File::createLegalFileName (name.trim()) + ".kraken");
}

bool KrakenProcessor::saveUserPreset (const juce::String& rawName)
{
    const auto name = rawName.trim();
    if (name.isEmpty()) return false;
    const auto file = fileForPresetName (name);
    if (! file.getParentDirectory().createDirectory()) return false;
    juce::XmlElement xml ("GuitarPreset");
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

bool KrakenProcessor::loadUserPreset (const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! (xml->hasTagName ("GuitarPreset") || xml->hasTagName (apvts.state.getType()))) return false;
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

void KrakenProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("program", currentProgram, nullptr);
    state.setProperty ("presetName", currentPresetName, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void KrakenProcessor::setStateInformation (const void* data, int sizeInBytes)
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

juce::AudioProcessorEditor* KrakenProcessor::createEditor() { return new KrakenEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KrakenProcessor(); }
