#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../../Inserts/AmpStudio/AmpHead.h"
#include "../../../Shared/Ui/InstrumentPanel.h"
#include "../../../Shared/Ui/PluginPresetPanel.h"
#include "../../../Shared/Ui/ReverbLab.h"
#include "../../../Shared/Ui/SoundPresetBrowser.h"
#include "../../../Shared/Ui/UiLanguage.h"
#include <cmath>
#include <cstdio>

namespace plugin_tests
{
int PluginCases::testAmpHead()
{
    {
        const auto description = studio::AmpHead::description();
        const auto failed = [](const char* check) {
            std::fprintf(stderr, "Amp Head: %s\n", check);
            return 1290;
        };
        PluginSlot slot {description.name, description.createXml()->toString(), {}, {}, false};
        juce::String error;
        slot.live = PluginRuntime::load(slot, 48000, false, error);
        auto editor = slot.live ? slot.live->createEditor() : nullptr;
        if (!editor || slot.live->latencySamples() <= 0 || slot.live->latencySamples() > 48)
            return failed("editor creation or declared latency");
        const auto screenshots = juce::SystemStats::getEnvironmentVariable("UDAW_STOCK_PLUGIN_SCREENSHOTS", {});
        const auto save = [&](const char* name) {
            if (!juce::File::isAbsolutePath(screenshots)) return true;
            auto stream = juce::File(screenshots).getChildFile(name).createOutputStream();
            return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
                juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream);
        };
        auto* page = editor->findChildWithID("amp-head-face");
        auto* panelToggle = page ? dynamic_cast<juce::Button*>(page->findChildWithID("amp-head-presets")) : nullptr;
        auto* cancel = dynamic_cast<juce::Button*>(editor->findChildWithID("amp-head-preset-cancel"));
        auto* ok = dynamic_cast<juce::Button*>(editor->findChildWithID("amp-head-preset-use"));
        auto* screen = page ? page->findChildWithID("amp-head-transfer") : nullptr;
        auto* typeName = screen ? dynamic_cast<juce::Label*>(screen->findChildWithID("amp-head-screen-type")) : nullptr;
        auto* modelName = screen ? dynamic_cast<juce::Label*>(screen->findChildWithID("amp-head-screen-model")) : nullptr;
        if (!panelToggle || !cancel || !ok || !typeName || !modelName || !save("Amp Head.png"))
            return failed("preset toggle, footer or screen");
        const auto original = slot.live->captureState();
        juce::MemoryBlock legacy;
        juce::MemoryOutputStream legacyState(legacy, false);
        legacyState.writeInt(1);
        const auto& parameters = slot.live->instance->getParameters();
        for (int i = 0; i < 7; ++i)
            legacyState.writeFloat(i == 0 ? 0.5f : parameters[i]->getValue());
        legacyState.flush();
        auto& classic = *parameters[0];
        auto& expanded = *parameters[7];
        using studio::ampHeadLibrary::models;
        for (size_t i = 0; i < models.size(); ++i)
        {
            const auto type = static_cast<int>(studio::AmpHead::studioAmpType(models[i].profile));
            auto* filter = dynamic_cast<studio::instrumentPanel::SwitchButton*>(
                page->findChildWithID("amp-head-type-" + juce::String(type)));
            auto* button = dynamic_cast<studio::instrumentPanel::SwitchButton*>(
                page->findChildWithID("amp-head-model-" + juce::String(static_cast<int>(i))));
            if (!filter || !filter->onClick || !filter->icon || filter->getTooltip().isEmpty() ||
                !button || !button->onClick || !button->icon || button->getTooltip().isEmpty())
                return failed("missing model or category icon");
            filter->onClick();
            if (!button->isVisible() || button->getBounds().getWidth() != studio::reverbLab::selectorSize)
                return failed(models[i].name);
            if (i == 1 && typeName->getText() != studio::trf("Browsing {0}", {studio::tr("Crunch")}))
                return failed("screen did not show the category being browsed");
            button->onClick();
            if (!button->getToggleState() || typeName->getText() != studio::tr(studio::AmpHead::typeNames[static_cast<size_t>(type)]) ||
                modelName->getText() != studio::tr(models[i].name) || slot.live->captureState() != original)
                return failed("screen model or audition state");
        }
        const auto closedWidth = editor->getWidth();
        panelToggle->onClick();
        auto* browser = dynamic_cast<studio::SoundPresetBrowser*>(page->findChildWithID("amp-head-preset-browser"));
        if (!browser || !browser->isVisible() || editor->getWidth() != closedWidth + studio::PluginPresetPanel::width)
            return failed("preset panel dimensions");
        const auto find = [](const auto& locate, juce::Component& parent, const char* id) -> juce::Component* {
            for (auto* child : parent.getChildren())
            {
                if (child->getComponentID() == id) return child;
                if (auto* result = locate(locate, *child, id)) return result;
            }
            return nullptr;
        };
        auto* search = dynamic_cast<juce::TextEditor*>(find(find, *browser, "effect-presets-search"));
        auto* list = dynamic_cast<juce::ListBox*>(find(find, *browser, "effect-presets-results"));
        if (!search || !list || list->getListBoxModel()->getNumRows() != studio::ampHeadLibrary::presets.size())
            return failed("factory preset count");
        search->setText("Needlepoint Attack", false);
        search->onTextChange();
        if (list->getListBoxModel()->getNumRows() != 1) return failed("preset search");
        list->selectRow(0);
        const auto readout = dynamic_cast<juce::Label*>(page->findChildWithID("amp-head-current-preset"));
        if (!readout || readout->getText() != studio::tr("Needlepoint Attack") || !modelName->isVisible() ||
            modelName->getText() != studio::tr("Needlepoint Lead") ||
            slot.live->captureState() != original || !save("Amp Head presets.png")) return failed("preset audition or screenshot");
        cancel->onClick();
        if (slot.live->captureState() != original) return failed("cancel changed saved state");
        list->deselectAllRows();
        list->selectRow(0);
        ok->onClick();
        const auto committed = slot.live->captureState();
        if (committed == original || expanded.getValue() <= 0) return failed("OK did not commit expanded amp");
        editor.reset();
        editor = slot.live->createEditor();
        page = editor ? editor->findChildWithID("amp-head-face") : nullptr;
        browser = page ? dynamic_cast<studio::SoundPresetBrowser*>(page->findChildWithID("amp-head-preset-browser")) : nullptr;
        if (!browser || !browser->isVisible()) return failed("preset panel did not reopen");
        editor.reset();
        studio::AmpHead restoredHead;
        restoredHead.setStateInformation(committed.getData(), static_cast<int>(committed.getSize()));
        juce::MemoryBlock saved;
        restoredHead.getStateInformation(saved);
        if (saved != committed) return failed("expanded amp settings did not round-trip");
        slot.live->instance->setStateInformation(legacy.getData(), static_cast<int>(legacy.getSize()));
        if (classic.getValue() != 0.5f || expanded.getValue() != 0) return failed("legacy amp selection changed");
        const auto measure = [&](float input, float model) {
            slot.live->instance->getParameters()[0]->setValueNotifyingHost(model);
            slot.live->reset();
            std::array<float, 512> left {}, right {};
            double fundamental = 0, harmonic = 0;
            for (int block = 0; block < 32; ++block)
            {
                right.fill(0);
                for (int i = 0; i < 512; ++i)
                    left[static_cast<size_t>(i)] = input * std::sin(juce::MathConstants<float>::twoPi * (i % 128) / 128);
                slot.live->process(left.data(), right.data(), 512, 512 * block, 48000, {120, {}, {}});
                if (block < 24) continue;
                if (std::any_of(right.begin(), right.end(), [](float sample) { return sample != 0; })) return 1.0;
                for (int i = 0; i < 512; ++i)
                {
                    const auto phase = juce::MathConstants<double>::twoPi * i / 128;
                    fundamental += left[static_cast<size_t>(i)] * std::sin(phase);
                    harmonic += left[static_cast<size_t>(i)] * std::sin(phase * 3);
                }
            }
            return std::abs(harmonic / fundamental);
        };
        const auto clean = measure(0.6f, 0);
        const auto blues = measure(0.6f, 0.5f);
        const auto crunch = measure(0.6f, 1);
        if (!(clean < blues && blues < crunch && crunch < 0.8 && measure(0.06f, 0.5f) < blues * 0.5)) return 1291;
        slot.live->instance->setStateInformation(committed.getData(), static_cast<int>(committed.getSize()));
        const auto cascade = measure(0.6f, 0);
        if (!std::isfinite(cascade) || std::abs(cascade - clean) < 0.02) return 1291;
        auto session = std::make_unique<Session>();
        session->addTrack();
        auto track = session->arrangement().tracks.front();
        track.plugins.push_back(slot);
        Files files;
        if (!session->setTrackSettings(0, track) || session->saveProject(files.project).isNotEmpty() ||
            session->openProject(files.project).isNotEmpty()) return 1292;
        const auto restored = session->arrangement().tracks.front().plugins.front().live;
        if (!restored || restored->captureState() != slot.live->captureState()) return 1293;
    }
    return 0;
}
}
