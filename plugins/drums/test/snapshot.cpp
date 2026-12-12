// Headless checks run in CI:
//  1) feeds a simulated boxy drum kit with harsh cymbals through the real plugin and renders the editor to gui.png
//     (THE DEEP and THE ORACLE showing what they found)
//  2) AUTO-SET sets the chain from the drums (a kick mic full of bleed: it turns the GATE on)
//  3) user-preset round trip: save -> list -> change -> reload -> delete
//  4) state save / restore
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "drum_sim.h"
#include "TrackLinkTest.h"

static bool writePng (const juce::Image& img, const juce::File& f)
{
    f.deleteFile();
    if (auto os = f.createOutputStream()) return juce::PNGImageFormat().writeImageToStream (img, *os);
    return false;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir (argc > 1 ? juce::File (juce::String (argv[1])).getParentDirectory() : juce::File::getCurrentWorkingDirectory());
    int failures = 0;
    auto check = [&] (bool ok, const char* what) { std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what); if (! ok) ++failures; };
    {
        MakaraProcessor proc;
        const double sr = 48000;
        proc.setPlayConfigDetails (2, 2, sr, 512);
        proc.prepareToPlay (sr, 512);
        check (proc.getLatencySamples() == 2048, "reports 2048 samples of latency at 48 kHz");
        check (proc.getProgramName (proc.getCurrentProgram()) == "Default", "opens on Default");
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto* ke = dynamic_cast<MakaraEditor*> (ed.get());

        auto feed = [&] (const sim::Kit& k, float seconds)
        {
            std::vector<float> R; auto L = sim::render (k, (float) sr, seconds + 1.0f, &R);   // the sim leaves the last bit empty
            L.resize ((size_t) (seconds * sr)); R.resize (L.size());
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
            for (size_t i = 0; i + 512 <= L.size(); i += 512)
            {
                buf.copyFrom (0, 0, L.data() + i, 512); buf.copyFrom (1, 0, R.data() + i, 512);
                proc.processBlock (buf, midi);
            }
        };
        // 1) a boxy kit with harsh cymbals
        sim::Kit a; a.boxDb = 9; a.brightDb = 10;
        feed (a, 10.0f);
        ke->refreshForSnapshot();
        check (writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), dir.getChildFile ("gui.png")), "main snapshot");
        {
            const auto chain = proc.readParams();
            const auto r = makara::readOracle (proc.engine.oracle, &chain);
            bool box = false, harsh = false;
            for (auto& c : r.checks) std::printf (" %s:%c", c.name, "?o!X"[(int) c.lamp]);
            std::printf ("\n");
            for (auto& c : r.checks) { if (juce::String (c.name) == "BOX") box = c.lamp != makara::Lamp::Ok; if (juce::String (c.name) == "HARSH") harsh = c.lamp != makara::Lamp::Ok; }
            check (box, "the Oracle hears the boxiness");
            check (harsh, "the Oracle hears the harsh cymbals");
        }
        // 2) AUTO-SET on a kick mic full of snare and hat bleed
        {
            proc.apvts.getParameter ("source")->setValueNotifyingHost (proc.apvts.getParameter ("source")->convertTo0to1 (1.0f));
            check (proc.readParams().source == makara::kKick, "SOURCE switches to Kick");
            check (proc.apvts.getRawParameterValue ("gateOn")->load() < 0.5f, "GATE starts off");
            proc.startLearn();
            sim::Kit b; b.source = makara::kKick; b.bleedDb = -18;
            feed (b, 0.1f);                       // the reset happens on the audio thread
            check (proc.isLearning(), "AUTO-SET is listening");
            feed (b, 4.0f);
            ke->refreshForSnapshot();
            check (proc.isLearning(), "AUTO-SET is still counting halfway");
            check (writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), dir.getChildFile ("gui_autoset_playing.png")), "auto-set listening snapshot");
            feed (b, 7.0f);
            ke->refreshForSnapshot();   // the editor's timer applies the settings
            check (! proc.isLearning(), "AUTO-SET finishes after a few seconds of drums");
            check (proc.apvts.getRawParameterValue ("gateOn")->load() > 0.5f, "AUTO-SET turned the GATE on for the bleed");
            check (proc.readParams().source == makara::kKick, "AUTO-SET leaves SOURCE alone");
            check (proc.getCurrentPresetName() == "Auto-set", "preset name shows Auto-set");
            ke->refreshForSnapshot();
            check (writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), dir.getChildFile ("gui_learned.png")), "auto-set done snapshot");
        }
        // 3) user presets
        {
            const juce::String name = "Drums CI Test Preset";
            proc.apvts.getParameter ("glue")->setValueNotifyingHost (0.9f);
            check (proc.saveUserPreset (name), "save user preset");
            check (MakaraProcessor::fileForPresetName (name).existsAsFile(), "preset file exists");
            proc.loadProgram (0);
            check (proc.apvts.getRawParameterValue ("glue")->load() < 0.5f, "factory preset resets glue");
            check (proc.loadUserPreset (MakaraProcessor::fileForPresetName (name)), "load user preset");
            check (proc.apvts.getRawParameterValue ("glue")->load() > 0.85f, "user preset restored glue");
            MakaraProcessor::fileForPresetName (name).deleteFile();
        }
        // 4) every factory preset loads; state round trip
        for (int i = 0; i < proc.getNumPrograms(); ++i) proc.loadProgram (i);
        proc.loadProgram (1);
        juce::MemoryBlock mb; proc.getStateInformation (mb);
        MakaraProcessor other; other.setStateInformation (mb.getData(), (int) mb.getSize());
        check (other.apvts.getRawParameterValue ("lowCut")->load() == proc.apvts.getRawParameterValue ("lowCut")->load()
               && other.readParams().source == proc.readParams().source
               && other.getCurrentPresetName() == "Metal Kit", "state round trip");
        // a preset with no SOURCE of its own keeps the current one
        proc.loadProgram (4);   // Metal Kick
        const int srcBefore = proc.readParams().source;
        proc.loadProgram ((int) makara::factoryPresets().size() - 1);   // Gentle Touch
        check (srcBefore == makara::kKick && proc.readParams().source == makara::kKick, "a preset without a SOURCE keeps the current one");
        ed.reset();
    }
    {   // 5) Mix Bus: link, measurements, settings
        MakaraProcessor proc;
        auto chk = [&] (bool ok, const juce::String& what) { check (ok, what.toRawUTF8()); };
        mixfit::trackLinkChecks (proc, chk, { "drums", "Snare Top", "Snare", "glue", 0.01, "glueOn", {}, "attack" });
        MakaraProcessor other; other.apvts.getParameter ("t3g")->setValueNotifyingHost (other.apvts.getParameter ("t3g")->convertTo0to1 (-3.0f));
        other.loadProgram (1);
        check (std::abs (other.apvts.getRawParameterValue ("t3g")->load() + 3.0f) < 0.02f, "a preset never changes what Mix Bus set (MIX FIT)");
    }
    std::printf ("%s\n", failures == 0 ? "ALL PASSED" : "FAILED");
    return failures == 0 ? 0 : 1;
}
