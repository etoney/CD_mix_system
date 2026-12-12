// Factory presets (shared by the plugin and the offline tests).
#pragma once
#include <utility>
#include <vector>

namespace makara
{
struct Preset { const char* name; std::vector<std::pair<const char*, float>> values; };

// { id, value } pairs applied over the defaults. Input and output levels are never changed by a preset, and a
// preset that doesn't name a source keeps the SOURCE switch where it is. source: 0 kit bus, 1 kick, 2 snare,
// 3 toms, 4 overheads.
inline const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> p {
        { "Default", {} },
        { "Metal Kit", { { "source", 0 }, { "lowCut", 35 }, { "ringDepth", 0.45f }, { "attack", 0.35f }, { "sustain", -0.25f },
                         { "harshAmount", 0.45f }, { "harshFreq", 4500 }, { "thump", 2 }, { "box", 3 }, { "crack", 1.5f }, { "air", 1 },
                         { "glue", 0.45f }, { "smash", 0.3f }, { "clip", 0.3f } } },
        { "Punk Kit", { { "source", 0 }, { "lowCut", 30 }, { "ringDepth", 0.3f }, { "attack", 0.2f }, { "sustain", 0.1f },
                        { "harshAmount", 0.35f }, { "box", 2 }, { "crack", 2 }, { "glue", 0.5f }, { "smash", 0.45f }, { "clip", 0.25f } } },
        { "Room Tamer", { { "source", 0 }, { "ringDepth", 0.5f }, { "sustain", -0.45f }, { "box", 2.5f }, { "harshAmount", 0.35f },
                          { "glue", 0.3f }, { "smash", 0.1f } } },
        { "Metal Kick", { { "source", 1 }, { "lowCut", 30 }, { "gateOn", 1 }, { "gateThr", -30 }, { "gateRange", 20 }, { "attack", 0.5f },
                          { "sustain", -0.35f }, { "thump", 2.5f }, { "box", 5 }, { "crack", 3 }, { "glue", 0.25f }, { "clip", 0.2f } } },
        { "Punk Kick", { { "source", 1 }, { "lowCut", 35 }, { "gateOn", 1 }, { "gateThr", -32 }, { "gateRange", 12 }, { "attack", 0.3f },
                         { "sustain", -0.1f }, { "thump", 1.5f }, { "box", 3 }, { "crack", 1.5f }, { "glue", 0.3f }, { "clip", 0.15f } } },
        { "Snare Crack", { { "source", 2 }, { "lowCut", 80 }, { "gateOn", 1 }, { "gateThr", -30 }, { "gateRange", 12 }, { "ringDepth", 0.55f },
                           { "attack", 0.35f }, { "box", 2 }, { "crack", 2.5f }, { "air", 1 }, { "glue", 0.3f }, { "smash", 0.2f }, { "clip", 0.15f } } },
        { "Tight Toms", { { "source", 3 }, { "lowCut", 55 }, { "gateOn", 1 }, { "gateThr", -34 }, { "gateRange", 18 }, { "ringDepth", 0.55f },
                          { "attack", 0.3f }, { "sustain", -0.3f }, { "thump", 1.5f }, { "box", 4 }, { "crack", 1.5f }, { "glue", 0.2f } } },
        { "Smooth Overheads", { { "source", 4 }, { "lowCut", 120 }, { "ringDepth", 0.3f }, { "harshAmount", 0.55f }, { "harshFreq", 5000 },
                                { "box", 2 }, { "air", 0.5f }, { "glue", 0.25f } } },
        { "Gentle Touch", { { "ringDepth", 0.2f }, { "harshAmount", 0.15f }, { "glue", 0.15f } } },
    };
    return p;
}
} // namespace makara
