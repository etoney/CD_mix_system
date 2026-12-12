// Factory presets (shared by the plugin and the offline tests).
#pragma once
#include <utility>
#include <vector>

namespace kraken
{
struct Preset { const char* name; std::vector<std::pair<const char*, float>> values; };

// { id, value } pairs applied over the defaults. Input and output levels are never changed by a preset.
inline const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> p {
        { "Default", {} },
        { "Rhythm", { { "lowCut", 100 }, { "highCut", 11000 }, { "tameDepth", 0.6f }, { "tameSharp", 0.5f },
                      { "harshAmount", 0.5f }, { "harshFreq", 3200 }, { "mud", 3 }, { "bite", 1 }, { "glue", 0.35f } } },
        { "Lead", { { "lowCut", 120 }, { "highCut", 13000 }, { "tameDepth", 0.45f }, { "harshAmount", 0.35f }, { "harshFreq", 3800 },
                    { "body", 1 }, { "mud", 2 }, { "bite", 2 }, { "air", 1 }, { "glue", 0.45f } } },
        { "Clean", { { "lowCut", 70 }, { "highCut", 18000 }, { "tameDepth", 0.3f }, { "tameSharp", 0.4f }, { "harshAmount", 0.2f },
                     { "harshFreq", 4000 }, { "mud", 1 }, { "bite", 0.5f }, { "air", 2 }, { "glue", 0.3f } } },
        { "Crunch", { { "lowCut", 90 }, { "highCut", 12000 }, { "tameDepth", 0.5f }, { "harshAmount", 0.4f }, { "harshFreq", 3000 },
                      { "mud", 2.5f }, { "bite", 1.5f }, { "glue", 0.35f } } },
        { "Doom / Fuzz", { { "lowCut", 60 }, { "highCut", 9500 }, { "tameDepth", 0.55f }, { "harshAmount", 0.45f }, { "harshFreq", 2600 },
                           { "body", 2 }, { "mud", 1.5f }, { "air", -1 }, { "glue", 0.3f } } },
        { "Modern Metal", { { "lowCut", 110 }, { "highCut", 10500 }, { "tameDepth", 0.7f }, { "tameSharp", 0.6f }, { "harshAmount", 0.6f },
                            { "harshFreq", 3400 }, { "body", -1 }, { "mud", 4 }, { "bite", 1.5f }, { "glue", 0.4f } } },
        { "Gentle Touch", { { "lowCut", 70 }, { "highCut", 16000 }, { "tameDepth", 0.25f }, { "harshAmount", 0.2f }, { "glue", 0.15f } } },
    };
    return p;
}
} // namespace kraken
