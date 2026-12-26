#include "../../../Shared/Ui/PluginValueButton.h"
#include "PluginCases.h"
#include "../../../Inserts/AmpStudio/AmpStudioEditor.h"
#include "../../../Shared/Ui/UiLanguage.h"
#include <cmath>
#include <cstdio>

namespace plugin_tests
{
int PluginCases::testAmpStudio()
{
    {
        using Studio = studio::AmpStudio;
        Studio amp, restored;
        constexpr double rate = 48000;
        constexpr int frames = 512;
        amp.prepareToPlay(rate, frames);
        const auto findControl = [](Studio& processor, const char* key) -> juce::RangedAudioParameter& {
            for (auto* value : processor.getParameters())
                if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(value); parameter && parameter->getParameterID() == key)
                    return *parameter;
            std::abort();
        };
        const auto control = [&](const char* key) -> juce::RangedAudioParameter& { return findControl(amp, key); };
        const auto set = [&](const char* key, float value) {
            auto& parameter = control(key);
            parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
        };
        const auto render = [&](int blocks = 16) {
            juce::AudioBuffer<float> audio(2, frames);
            juce::MidiBuffer midi;
            amp.reset();
            for (int start = 0; start < blocks * frames; start += frames)
            {
                for (int i = 0; i < frames; ++i)
                {
                    const auto phase = juce::MathConstants<double>::twoPi * (start + i) / rate;
                    const auto sample = static_cast<float>(0.12 * std::sin(270 * phase) + 0.09 * std::sin(3500 * phase));
                    audio.setSample(0, i, sample);
                    audio.setSample(1, i, sample);
                }
                amp.processBlock(audio, midi);
            }
            return audio;
        };
        const auto difference = [&](const auto& before, const auto& after) {
            return std::inner_product(before.getReadPointer(0), before.getReadPointer(0) + frames, after.getReadPointer(0),
                0.0, std::plus<>{}, [](float a, float b) { return std::abs(a - b); });
        };
        const auto initial = render();
        set("cabinet", 7);
        if (difference(initial, render()) < 0.05) return 1560;
        const auto bright = render();
        set("microphone", 1);
        set("position", 100);
        set("distance", 60);
        set("angle", 60);
        if (difference(bright, render()) < 0.05) return 1561;
        const auto generic = render();
        set("micProfile", 2);
        if (difference(generic, render()) < 0.05) return 1561;
        const juce::TemporaryFile ampFavorites(".json");
        const auto editor = std::make_unique<studio::AmpStudioEditor>(amp, ampFavorites.getFile());
        const auto search = [&](const auto& locate, juce::Component& parent) -> studio::PluginValueButton* {
            for (auto* child : parent.getChildren())
            {
                if (auto* field = dynamic_cast<studio::PluginValueButton*>(child); field && field->getTitle() == studio::tr("Cabinet"))
                    return field;
                if (auto* nested = locate(locate, *child)) return nested;
            }
            return nullptr;
        };
        auto* selector = search(search, *editor);
        auto* combo = dynamic_cast<juce::Button*>(editor->findChildWithID("amp-model-" + juce::String(Studio::firstCombo)));
        auto* cabinetPanel = selector ? selector->getParentComponent() : nullptr;
        auto* speakerView = cabinetPanel ? cabinetPanel->findChildWithID("amp-studio-cabinet-view") : nullptr;
        if (!selector || !selector->isVisible() || !combo || !combo->onClick || !speakerView) return 1562;
        const auto before = speakerView->createComponentSnapshot(speakerView->getLocalBounds());
        set("cabinet", 1);
        const auto after = speakerView->createComponentSnapshot(speakerView->getLocalBounds());
        int changedPixels = 0;
        for (int y = 0; y < before.getHeight(); y += 4)
            for (int x = 0; x < before.getWidth() / 2; x += 4)
                if (before.getPixelAt(x, y) != after.getPixelAt(x, y)) ++changedPixels;
        if (changedPixels < 20) return 1562;
        set("cabinet", 7);
        set("position", 42);
        set("distance", 24);
        set("angle", 18);
        const auto current = [](juce::RangedAudioParameter& parameter) { return parameter.convertFrom0to1(parameter.getValue()); };
        if (!speakerView->keyPressed(juce::KeyPress(juce::KeyPress::leftKey)) || current(control("mic-x")) >= 0 ||
            std::abs(current(control("position")) - 42.0f) > 0.01f) return 1562;
        const auto oneMic = render();
        const auto dryTail = amp.getTailLengthSeconds();
        set("mic2", 1);
        if (difference(oneMic, render()) < 0.05 || !speakerView->keyPressed(juce::KeyPress('2'))) return 1568;
        if (!speakerView->keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::ctrlModifier, 0)) ||
            current(control("mic2-y")) <= -12.0f || current(control("mic-y")) != 0.0f) return 1568;
        const auto dryRoom = render();
        set("roomType", 2);
        if (difference(dryRoom, render()) < 0.05 || amp.getTailLengthSeconds() <= dryTail) return 1569;
        const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_SCREENSHOT", {});
        const auto screenshot = [&](const char* filename) {
            if (!juce::File::isAbsolutePath(capture)) return true;
            auto stream = juce::File(capture).getSiblingFile(filename).createOutputStream();
            return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
                   juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream);
        };
        if (!screenshot("Amp Studio.png")) return 1562;
        combo->onClick();
        if (!amp.isCombo() || !combo->getToggleState() || selector->isVisible() || amp.comboSpeaker() != studio::tr("Silver Cone Open 2x12") ||
            !screenshot("Amp Studio Combo.png")) return 1562;
        const auto stereo = render();
        float width = 0;
        for (int i = 0; i < frames; ++i) width += std::abs(stereo.getSample(0, i) - stereo.getSample(1, i));
        set("cabinet", 1);
        if (width < 0.05f || difference(stereo, render()) > 1e-5) return 1563;
        set("model", 0);
        juce::TemporaryFile impulse(".wav");
        if (!selector->isVisible() || !makeSource(impulse.getFile()) || amp.loadCustomIR(impulse.getFile()).isNotEmpty()) return 1564;
        const auto* irLabel = dynamic_cast<juce::Label*>(cabinetPanel->findChildWithID("amp-custom-ir"));
        if (!irLabel || irLabel->getText() != impulse.getFile().getFileName()) return 1564;
        juce::MemoryBlock saved, reloaded;
        amp.getStateInformation(saved);
        if (!impulse.getFile().deleteFile()) return 1564;
        restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        restored.getStateInformation(reloaded);
        if (restored.customName().isEmpty() || saved != reloaded) return 1565;
        const juce::TemporaryFile presetFile(Studio::presetExtension);
        if (amp.savePreset(presetFile.getFile()).isNotEmpty()) return 1948;
        restored.loadFactoryRig(0);
        if (restored.openPreset(presetFile.getFile()).isNotEmpty() || restored.captureRig() != saved) return 1948;
        const auto oldState = restored.captureRig();
        const juce::TemporaryFile damaged(Studio::presetExtension);
        juce::MemoryBlock payload;
        if (!presetFile.getFile().loadFileAsData(payload) || payload.getSize() < 80 ||
            !damaged.getFile().replaceWithData(payload.getData(), payload.getSize() - 1) ||
            restored.openPreset(damaged.getFile()).isEmpty() || restored.captureRig() != oldState) return 1948;
        const auto firstNew = control("mic-x").getParameterIndex();
        const auto modelExtensionIndex = control("studio-model").getParameterIndex();
        const auto bassExtensionIndex = control("bass-amp-model").getParameterIndex();
        const auto vintageExtensionIndex = control("vintage-combo-model").getParameterIndex();
        for (const auto version : {1, 2, 3, 4, 5})
        {
            juce::MemoryBlock legacy;
            juce::MemoryOutputStream output(legacy, false);
            output.writeInt(version);
            const auto* bytes = static_cast<const unsigned char*>(saved.getData());
            const auto count = version == 5 ? vintageExtensionIndex : version == 4 ? bassExtensionIndex :
                               version == 3 ? modelExtensionIndex :
                               firstNew - (version == 1);
            output.write(bytes + sizeof(int32_t), static_cast<size_t>(count) * sizeof(float));
            const auto impulseStart = sizeof(int32_t) + static_cast<size_t>(amp.getParameters().size()) * sizeof(float);
            output.write(bytes + impulseStart, saved.getSize() - impulseStart);
            output.flush();
            findControl(restored, "vintage-combo-model").setValueNotifyingHost(1.0f);
            restored.setStateInformation(legacy.getData(), static_cast<int>(legacy.getSize()));
            if (current(findControl(restored, "vintage-combo-model")) != 0) return 1565;
            if (version >= 3)
            {
                if (restored.captureRig() != saved) return 1565;
                continue;
            }
            if (restored.customName().isEmpty() || current(findControl(restored, "mic2")) != 0.0f ||
                current(findControl(restored, "mic-x")) != 0.0f || current(findControl(restored, "roomType")) != 0.0f ||
                current(findControl(restored, "micProfile")) != (version == 1 ? 0.0f : 2.0f)) return 1565;
        }
        auto* factory = dynamic_cast<studio::PluginValueButton*>(editor->findChildWithID("amp-factory-rig"));
        auto* buttonA = dynamic_cast<juce::Button*>(editor->findChildWithID("amp-bank-a"));
        auto* buttonB = dynamic_cast<juce::Button*>(editor->findChildWithID("amp-bank-b"));
        if (!factory || factory->getNumItems() != Studio::firstMeadowRig ||
            !buttonA || !buttonB || !buttonA->onClick || !buttonB->onClick) return 1566;
        const auto* cabinetChoices = dynamic_cast<juce::AudioParameterChoice*>(&control("cabinet"));
        const auto* modelChoices = dynamic_cast<juce::AudioParameterChoice*>(&control("model"));
        const auto* extensionChoices = dynamic_cast<juce::AudioParameterChoice*>(&control("studio-model"));
        if (!cabinetChoices || cabinetChoices->choices.size() != 13 ||
            !modelChoices || modelChoices->choices.size() != Studio::firstStudioExtension ||
            !extensionChoices || extensionChoices->choices.size() != static_cast<int>(Studio::originalExtensionCount) + 1)
            return 1566;
        set("studio-model", 4);
        set("bass-amp-model", 2);
        const auto bassOverride = amp.captureRig();
        juce::MemoryBlock harborV4;
        juce::MemoryOutputStream legacyHarbor(harborV4, false);
        legacyHarbor.writeInt(4);
        const auto* currentState = static_cast<const char*>(bassOverride.getData());
        const auto oldParameters = static_cast<size_t>(bassExtensionIndex) * sizeof(float);
        legacyHarbor.write(currentState + sizeof(int32_t), oldParameters);
        const auto impulseStart = sizeof(int32_t) + static_cast<size_t>(amp.getParameters().size()) * sizeof(float);
        legacyHarbor.write(currentState + impulseStart, bassOverride.getSize() - impulseStart);
        legacyHarbor.flush();
        restored.setStateInformation(harborV4.getData(), static_cast<int>(harborV4.getSize()));
        if (restored.effectiveModelIndex() != Studio::harborBass || restored.customName().isEmpty()) return 1565;
        set("bass-amp-model", 0);
        set("studio-model", 0);
        const auto legacyModel = control("model").getValue();
        const auto ampScreenshots = juce::SystemStats::getEnvironmentVariable("UDAW_AMP_STUDIO_SCREENSHOTS", {});
        const juce::File ampFolder = juce::File::isAbsolutePath(ampScreenshots) ? juce::File(ampScreenshots) : juce::File{};
        if (ampFolder != juce::File{} && ampFolder.createDirectory().failed()) return 1934;
        auto* tabs = dynamic_cast<juce::TabbedButtonBar*>(editor->findChildWithID("amp-type-tabs"));
        auto* bassIcon = editor->findChildWithID("amp-model-" + juce::String(Studio::foundryBass));
        const auto favoriteIndex = static_cast<int>(Studio::typeNames.size());
        if (!tabs || tabs->getNumTabs() != favoriteIndex + 1 || !bassIcon) return 1949;
        for (int i = 0; i < favoriteIndex; ++i)
            if (tabs->getTabNames()[i] != studio::tr(Studio::typeNames[static_cast<size_t>(i)])) return 1949;
        auto* favoriteTab = tabs->getTabButton(favoriteIndex);
        if (!favoriteTab || favoriteTab->getComponentID() != "amp-favorites-tab") return 1949;
        const auto beforeFilter = amp.captureRig();
        tabs->setCurrentTabIndex(static_cast<int>(Studio::Type::bass));
        if (!bassIcon->isVisible() || combo->isVisible() || amp.captureRig() != beforeFilter ||
            !screenshot("Amp Studio Bass tab.png")) return 1949;
        auto& dropTarget = static_cast<juce::DragAndDropTarget&>(*editor);
        const juce::DragAndDropTarget::SourceDetails drop {
            static_cast<int>(Studio::foundryBass), bassIcon,
            editor->getLocalArea(favoriteTab, favoriteTab->getLocalBounds()).getCentre()
        };
        if (!dropTarget.isInterestedInDragSource(drop)) return 1949;
        dropTarget.itemDropped(drop);
        if (tabs->getCurrentTabIndex() != favoriteIndex || !bassIcon->isVisible() || combo->isVisible() ||
            amp.captureRig() != beforeFilter || !screenshot("Amp Studio Favorites tab.png")) return 1949;
        {
            studio::AmpStudioEditor reopened(restored, ampFavorites.getFile());
            auto* reopenedTabs = dynamic_cast<juce::TabbedButtonBar*>(reopened.findChildWithID("amp-type-tabs"));
            if (!reopenedTabs) return 1949;
            reopenedTabs->setCurrentTabIndex(favoriteIndex);
            auto* favorite = reopened.findChildWithID("amp-model-" + juce::String(Studio::foundryBass));
            if (!favorite || !favorite->isVisible() || !favorite->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey))) return 1949;
        }
        tabs->setCurrentTabIndex(static_cast<int>(Studio::Type::clean));
        if (bassIcon->isVisible() || !combo->isVisible()) return 1949;
        tabs->setCurrentTabIndex(favoriteIndex);
        if (bassIcon->isVisible() || amp.captureRig() != beforeFilter) return 1949;
        juce::AudioBuffer<float> wideHead, cleanBass, compactJazz;
        for (size_t i = 0; i < Studio::firstMeadowExtension - Studio::firstStudioExtension; ++i)
        {
            const auto model = Studio::firstStudioExtension + static_cast<int>(i);
            auto* icon = dynamic_cast<juce::Button*>(editor->findChildWithID("amp-model-" + juce::String(model)));
            tabs->setCurrentTabIndex(static_cast<int>(Studio::studioAmpType(static_cast<size_t>(model))));
            if (!icon || !icon->isVisible() || !icon->onClick || !editor->getLocalBounds().contains(icon->getBounds())) return 1934;
            icon->onClick();
            if (!icon->getToggleState() || amp.effectiveModelIndex() != static_cast<size_t>(model) ||
                control("model").getValue() != legacyModel) return 1934;
            if ((model == Studio::silverline && amp.comboSpeaker() != studio::tr("American Open 2x12")) ||
                (model == Studio::harborBass && amp.comboSpeaker() != studio::tr("Deep Bass 1x15")) ||
                (model == Studio::sparkBass && amp.comboSpeaker() != studio::tr("Compact Bass 1x10")) ||
                (model == Studio::foundryBass && amp.comboSpeaker() != studio::tr("Warm Bass 2x10")) ||
                (model == Studio::compactJazz && (!amp.isStereoJazz() || amp.comboSpeaker() != studio::tr("Sealed Ceramic 2x10"))) ||
                (model == Studio::amberCube && (amp.isStereoJazz() || amp.comboSpeaker() != studio::tr("Small Open 1x10")))) return 1934;

            // Use the first factory rig for each new amp so the paired cab and mic are part of the check.
            const auto preset = model >= Studio::firstVintageExtension ? Studio::firstVintageRig + 2 * (model - Studio::firstVintageExtension) :
                                Studio::firstExtensionRig + 2 * static_cast<int>(i);
            factory->setSelectedId(preset + 1, juce::sendNotificationSync);
            if (amp.effectiveModelIndex() != static_cast<size_t>(model)) return 1934;
            const auto output = render();
            if (model == Studio::ironcrest) wideHead.makeCopyOf(output);
            if (model == Studio::needlepoint && difference(wideHead, output) < 0.05) return 1934;
            if (model == Studio::sparkBass) cleanBass.makeCopyOf(output);
            if (model == Studio::foundryBass && difference(cleanBass, output) < 0.05) return 1934;
            if (model == Studio::compactJazz)
            {
                compactJazz.makeCopyOf(output);
                float stereoDifference = 0;
                for (int frame = 0; frame < frames; ++frame)
                    stereoDifference += std::abs(output.getSample(0, frame) - output.getSample(1, frame));
                if (stereoDifference < 0.05f || difference(stereo, output) < 0.05) return 1934;
            }
            if (model == Studio::amberCube && difference(compactJazz, output) < 0.05) return 1934;
            const auto captured = amp.captureRig();
            restored.setStateInformation(captured.getData(), static_cast<int>(captured.getSize()));
            if (restored.effectiveModelIndex() != static_cast<size_t>(model) || restored.captureRig() != captured) return 1934;
            if (ampFolder != juce::File{})
            {
                auto image = ampFolder.getChildFile(juce::String(Studio::studioExtensions[i].name) + ".png").createOutputStream();
                if (!image || !image->setPosition(0) || image->truncate().failed() ||
                    !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *image))
                    return 1934;
            }
        }
        combo->onClick();
        if (!amp.isStereoJazz() || !combo->getToggleState()) return 1934;
        for (int rig = studio::legacyAmpTrackPatches; rig < factory->getNumItems(); ++rig)
        {
            factory->setSelectedId(rig + 1, juce::sendNotificationSync);
            const auto output = render();
            const auto peak = output.getMagnitude(0, 0, frames);
            if (!std::isfinite(peak) || peak < 0.005f || peak > 2.0f) return 1566;
        }
        factory->setSelectedId(2, juce::sendNotificationSync);
        auto* presets = dynamic_cast<juce::TextButton*>(editor->findChildWithID("amp-presets"));
        if (!presets || !presets->onClick) return 1950;
        const auto openLibrary = [&]() -> juce::DialogWindow* {
            presets->onClick();
            for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); i-- > 0;)
                if (auto* window = juce::TopLevelWindow::getTopLevelWindow(i); window &&
                    window->getComponentID() == "amp-presets-browser")
                    return dynamic_cast<juce::DialogWindow*>(window);
            return nullptr;
        };
        const auto selectPreset = [&](juce::DialogWindow& browser) {
            auto* page = browser.getContentComponent();
            const auto find = [](const auto& locate, juce::Component& parent, const char* id) -> juce::Component* {
                for (auto* child : parent.getChildren())
                {
                    if (child->getComponentID() == id) return child;
                    if (auto* result = locate(locate, *child, id)) return result;
                }
                return nullptr;
            };
            auto* source = dynamic_cast<studio::PluginValueButton*>(find(find, *page, "amp-preset-source"));
            auto* style = dynamic_cast<studio::PluginValueButton*>(find(find, *page, "amp-preset-style"));
            auto* query = dynamic_cast<juce::TextEditor*>(find(find, *page, "amp-preset-search"));
            auto* results = dynamic_cast<juce::ListBox*>(find(find, *page, "amp-preset-results"));
            if (!source || !style || !query || !results || style->getNumItems() != 5) return false;
            source->setSelectedId(2, juce::sendNotificationSync);
            style->setSelectedId(4, juce::sendNotificationSync);
            query->setText("softened highs", false);
            query->onTextChange();
            if (results->getListBoxModel()->getNumRows() != 1) return false;
            results->selectRow(0);
            return results->getSelectedRow() == 0;
        };
        const auto editorOpening = amp.captureRig();
        const auto openingSound = render();
        auto* browser = openLibrary();
        if (!browser || !browser->isVisible() || editor->isEnabled() || !selectPreset(*browser)) return 1950;
        if (ampFolder != juce::File{})
        {
            auto image = ampFolder.getChildFile("Amp Studio presets.png").createOutputStream();
            auto* page = browser->getContentComponent();
            if (!image || !image->setPosition(0) || image->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(page->createComponentSnapshot(page->getLocalBounds()), *image))
                return 1950;
        }
        if (amp.captureRig() != editorOpening || difference(openingSound, render()) < 0.05) return 1950;
        amp.setNonRealtime(true);
        const auto offline = render();
        amp.setNonRealtime(false);
        if (difference(openingSound, offline) > 1e-5) return 1950;
        browser->closeButtonPressed();
        if (browser->isVisible() || !editor->isEnabled() || amp.captureRig() != editorOpening ||
            difference(openingSound, render()) > 1e-5) return 1950;

        browser = openLibrary();
        if (!browser || !selectPreset(*browser)) return 1950;
        auto* page = browser->getContentComponent();
        auto* use = dynamic_cast<juce::TextButton*>(page->findChildWithID("amp-preset-use"));
        if (!use || !use->isEnabled() || !use->onClick) return 1950;
        use->onClick();
        if (browser->isVisible() || amp.captureRig() == editorOpening || amp.effectiveModelIndex() != Studio::firstCombo + 3)
            return 1950;

        if (amp.previewPreset({"Saved test rig", {}, presetFile.getFile()}).isNotEmpty()) return 1950;
        amp.finishPresetPreview(true);
        if (amp.captureRig() != saved) return 1950;

        factory->setSelectedId(2, juce::sendNotificationSync);
        const auto rigA = amp.captureRig();
        buttonB->onClick();
        factory->setSelectedId(4, juce::sendNotificationSync);
        const auto rigB = amp.captureRig();
        if (rigA == rigB || amp.isCombo() || !buttonB->getToggleState() || irLabel->getText().isNotEmpty()) return 1566;
        buttonA->onClick();
        if (amp.captureRig() != rigA || !amp.isCombo() || !buttonA->getToggleState()) return 1566;
        buttonB->onClick();
        if (amp.captureRig() != rigB || !screenshot("Amp Studio Compare.png")) return 1566;
        amp.auditionRig(nullptr, nullptr);
        set("cabinet", 0);
        set("master", -18);
        const auto quietRig = amp.captureRig();
        const auto quiet = render(48).getRMSLevel(0, 0, frames);
        set("master", -6);
        const auto loud = render(48).getRMSLevel(0, 0, frames);
        if (loud < 3 * quiet || quiet < 0.001f) return 1567;
        const auto unmatched = amp.captureRig();
        amp.auditionRig(nullptr, &quietRig);
        const auto matched = render(96).getRMSLevel(0, 0, frames);
        if (std::abs(juce::Decibels::gainToDecibels(matched / quiet)) > 0.4f || amp.captureRig() != unmatched)
        {
            std::fprintf(stderr, "Amp A/B levels: loud %.4f, quiet %.4f, matched %.4f\n", loud, quiet, matched);
            return 1567;
        }
        amp.auditionRig(nullptr, nullptr);
        if (std::abs(render(48).getRMSLevel(0, 0, frames) - loud) > 1e-5f) return 1567;
    }
    return 0;
}
}
