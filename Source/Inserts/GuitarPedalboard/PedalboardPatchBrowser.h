#pragma once

#include "PedalboardFactoryPatches.h"
#include "../../Shared/Ui/SoundPresetBrowser.h"

namespace studio
{
using PedalboardPatchScanner = PresetLibraryScanner;

class PedalboardPatchBrowser final : public SoundPresetBrowser
{
public:
    PedalboardPatchBrowser(PedalboardPatchScanner& scanner, ViewState& state, bool ivoryStyle = false)
        : SoundPresetBrowser(scanner, state, factoryOptions(ivoryStyle)) {}

private:
    static Options factoryOptions(bool ivory)
    {
        Options options {"Pedalboard patches", "Find a factory patch or open one you saved.",
                         TrackBadge::electricGuitar, "pedal-patch", {}, {}};
        options.instrument = options.sidePanel = ivory;
        for (size_t group = 0; group < pedalboardFactoryStyles.size(); ++group)
        {
            const auto& style = pedalboardFactoryStyles[group];
            options.groups.push_back(tr(style.name));
            for (size_t preset = 0; preset < style.patches.size(); ++preset)
                options.factory.push_back({tr(style.patches[preset].name), options.groups.back(), {}, group, preset});
        }
        return options;
    }
};
}
