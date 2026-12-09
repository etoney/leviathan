// Factory presets (shared by the plugin and the offline tests).
#pragma once
#include <utility>
#include <vector>

namespace leviathan
{
struct Preset { const char* name; std::vector<std::pair<const char*, float>> values; };

// { id, value } pairs applied over the defaults. Input and output levels are never changed by a preset.
inline const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> p {
        { "Default", {} },
        { "Pick", { { "noise", 0.3f }, { "squash", 0.35f }, { "depth", 0.4f }, { "squeeze", 0.45f }, { "punch", 0.5f },
                    { "thump", 1 }, { "growl", 1 }, { "clank", 2 }, { "harmonics", 0.25f } } },
        { "Finger", { { "subCut", 30 }, { "noise", 0.45f }, { "squash", 0.2f }, { "squeeze", 0.45f }, { "punch", 0.35f },
                      { "sub", 1 }, { "thump", 1.5f }, { "growl", 0.5f }, { "clank", -1 }, { "harmonics", 0.3f } } },
        { "Slap", { { "noise", 0.15f }, { "squash", 0.5f }, { "depth", 0.4f }, { "squeeze", 0.6f }, { "punch", 0.6f },
                    { "thump", 1 }, { "growl", -2 }, { "clank", 3 }, { "harmonics", 0.15f } } },
        { "Fuzz", { { "splitHz", 180 }, { "grit", 0.6f }, { "squash", 0.4f }, { "monoLows", 1 }, { "depth", 0.45f },
                    { "squeeze", 0.5f }, { "growl", 2 }, { "clank", 1 }, { "heat", 0.2f } } },
        { "Drop Tuned", { { "subCut", 25 }, { "splitHz", 120 }, { "grit", 0.25f }, { "monoLows", 1 }, { "boom", 0.55f },
                          { "squeeze", 0.5f }, { "sub", 1 }, { "thump", 1.5f }, { "clank", 1.5f }, { "duck", 0.6f }, { "harmonics", 0.4f } } },
        { "Gentle Touch", { { "noise", 0.2f }, { "squash", 0.15f }, { "depth", 0.2f }, { "boom", 0.25f }, { "squeeze", 0.25f },
                            { "duck", 0.3f }, { "harmonics", 0.1f }, { "heat", 0.05f } } },
    };
    return p;
}
} // namespace leviathan
