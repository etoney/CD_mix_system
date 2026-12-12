// Vocals on the real Castle Danger Link, outside a DAW, for Overlord's end-to-end tests (see shared/LinkHost.h).
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Source/PluginProcessor.h"
#include "LinkHost.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    SirenProcessor p;
    p.mix->setTrackName (argc > 1 ? juce::String (argv[1]) : juce::String ("Lead Vox"));
    return linkhost::run<SirenProcessor> ("vocals", p);
}
