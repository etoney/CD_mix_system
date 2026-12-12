// Mix Bus on the real Castle Danger Link, outside a DAW, for Overlord's end-to-end tests (see shared/LinkHost.h).
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Source/PluginProcessor.h"
#include "LinkHost.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    MasterProcessor p;
    if (argc > 1) p.setGenreChoice (juce::String (argv[1]));   // e.g. "rock"
    return linkhost::run<MasterProcessor> ("mixbus", p, [] (MasterProcessor& mb)
    {
        mb.getWorker().waitUntilIdle (8000);      // what it heard is in before the test asks
        mb.getPostWorker().waitUntilIdle (8000);
    });
}
