// Headless checks run in CI:
//  1) feeds a simulated harsh, reverb-soaked amp through the real plugin and renders the editor to gui.png
//     (THE DEPTHS and THE ORACLE showing what they found)
//  2) LEARN sets the chain from the playing
//  3) user-preset round trip: save -> list -> change -> reload -> delete
//  4) state save / restore
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "guitar_sim.h"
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
        KrakenProcessor proc;
        const double sr = 48000;
        proc.setPlayConfigDetails (2, 2, sr, 512);
        proc.prepareToPlay (sr, 512);
        check (proc.getLatencySamples() == 2048, "reports 2048 samples of latency at 48 kHz");
        check (proc.getProgramName (proc.getCurrentProgram()) == "Default", "opens on Default");
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto* ke = dynamic_cast<KrakenEditor*> (ed.get());

        auto feed = [&] (const sim::Amp& a, float seconds)
        {
            std::vector<float> R; auto L = sim::render (a, (float) sr, seconds, &R);
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
            for (size_t i = 0; i + 512 <= L.size(); i += 512)
            {
                buf.copyFrom (0, 0, L.data() + i, 512); buf.copyFrom (1, 0, R.data() + i, 512);
                proc.processBlock (buf, midi);
            }
        };
        // 1) a harsh amp with reverb on it
        sim::Amp a; a.presenceDb = 9; a.reverb = 0.2f; a.resonanceDb = 10;
        feed (a, 8.0f);
        ke->refreshForSnapshot();
        check (writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), dir.getChildFile ("gui.png")), "main snapshot");
        {
            const auto r = kraken::readOracle (proc.engine.oracle);
            bool space = false, harsh = false;
            for (auto& c : r.checks) { if (juce::String (c.name) == "SPACE") space = c.lamp == kraken::Lamp::Warn; if (juce::String (c.name) == "HARSH") harsh = c.lamp != kraken::Lamp::Ok; }
            check (space, "the Oracle hears the reverb on the amp");
            check (harsh, "the Oracle hears the harshness");
        }
        // 2) LEARN on a boomy, fizzy amp
        {
            const float lc0 = proc.apvts.getRawParameterValue ("lowCut")->load();
            proc.startLearn();
            sim::Amp b; b.bassDb = 12; b.cabCut = 12000;
            feed (b, 0.1f);                       // the reset happens on the audio thread
            check (proc.isLearning(), "LEARN is listening");
            feed (b, 3.0f);
            ke->refreshForSnapshot();
            check (proc.isLearning(), "AUTO-SET is still counting halfway");
            check (writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), dir.getChildFile ("gui_autoset_playing.png")), "auto-set playing snapshot");
            feed (b, 4.5f);
            ke->refreshForSnapshot();   // the editor's timer applies the settings
            check (! proc.isLearning(), "AUTO-SET finishes after a few seconds of playing");
            check (proc.apvts.getRawParameterValue ("lowCut")->load() > lc0 + 20, "LEARN raised LOW CUT on a boomy amp");
            check (proc.getCurrentPresetName() == "Auto-set", "preset name shows Auto-set");
            ke->refreshForSnapshot();
            check (writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), dir.getChildFile ("gui_learned.png")), "learned snapshot");
        }
        // 3) user presets
        {
            const juce::String name = "Guitar CI Test Preset";
            proc.apvts.getParameter ("glue")->setValueNotifyingHost (0.9f);
            check (proc.saveUserPreset (name), "save user preset");
            check (KrakenProcessor::fileForPresetName (name).existsAsFile(), "preset file exists");
            proc.loadProgram (0);
            check (proc.apvts.getRawParameterValue ("glue")->load() < 0.5f, "factory preset resets glue");
            check (proc.loadUserPreset (KrakenProcessor::fileForPresetName (name)), "load user preset");
            check (proc.apvts.getRawParameterValue ("glue")->load() > 0.85f, "user preset restored glue");
            KrakenProcessor::fileForPresetName (name).deleteFile();
        }
        // 4) every factory preset loads; state round trip
        for (int i = 0; i < proc.getNumPrograms(); ++i) proc.loadProgram (i);
        proc.loadProgram (1);
        juce::MemoryBlock mb; proc.getStateInformation (mb);
        KrakenProcessor other; other.setStateInformation (mb.getData(), (int) mb.getSize());
        check (other.apvts.getRawParameterValue ("lowCut")->load() == proc.apvts.getRawParameterValue ("lowCut")->load()
               && other.getCurrentPresetName() == "Rhythm", "state round trip");
        ed.reset();
    }
    {   // 5) Mix Bus: link, measurements, settings
        KrakenProcessor proc;
        auto chk = [&] (bool ok, const juce::String& what) { check (ok, what.toRawUTF8()); };
        mixfit::trackLinkChecks (proc, chk, { "guitar", "Lead Gtr", "Lead Guitar", "glue", 0.01, "glueOn", {} });
        KrakenProcessor rhy; rhy.mix->setTrackName ("Rythm GTR L");
        check (rhy.mix->roleName() == "Rhythm Guitar", "ROLE from the track name: Rythm GTR L is a rhythm guitar");
        rhy.apvts.getParameter ("t3g")->setValueNotifyingHost (rhy.apvts.getParameter ("t3g")->convertTo0to1 (-3.0f));
        rhy.loadProgram (1);
        check (std::abs (rhy.apvts.getRawParameterValue ("t3g")->load() + 3.0f) < 0.02f, "a preset never changes what Mix Bus set (MIX FIT)");
    }
    std::printf ("%s\n", failures == 0 ? "ALL PASSED" : "FAILED");
    return failures == 0 ? 0 : 1;
}
