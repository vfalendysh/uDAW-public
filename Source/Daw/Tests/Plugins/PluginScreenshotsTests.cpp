#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../../Inserts/CabinetIR/CabinetIR.h"
#include "../../../Inserts/BloomReverb/BloomReverb.h"
#include "../../../Inserts/Counterphrase/Counterphrase.h"
#include "../../../Inserts/EchoChamber/EchoChamber.h"
#include "../../../Inserts/PulseGrid/PulseGrid.h"
#include "../../../Inserts/InteractiveDynamicEq/InteractiveDynamicEq.h"
#include "../../../Inserts/TempoCurveShaper/TempoCurveShaper.h"
#include "../../../Shared/Ui/FaderControls.h"
#include "../../../Shared/Ui/InstrumentPanel.h"
#include "../../../Shared/Ui/ReverbLab.h"
#include "../../../Shared/Ui/SettingsPanel.h"
#include <cmath>
#include <cstdio>

namespace plugin_tests
{
int PluginCases::testPluginScreenshots()
{
    {
        const auto screenshots = juce::SystemStats::getEnvironmentVariable("UDAW_STOCK_PLUGIN_SCREENSHOTS", {});
        auto catalog = PluginRuntime::stockEffects();
        catalog.addArray(PluginRuntime::stockInstruments());
        const std::array editorFixtures {studio::InteractiveDynamicEq::description(), studio::TempoCurveShaper::description(),
                                         studio::BloomReverb::description(), studio::CabinetIR::description()};
        for (const auto& fixture : editorFixtures)
        {
            if (std::any_of(catalog.begin(), catalog.end(), [&](const auto& entry) {
                    return entry.fileOrIdentifier == fixture.fileOrIdentifier;
                })) return 1310;
            catalog.add(fixture);
        }
        for (const auto& description : catalog)
        {
            PluginSlot slot {description.name, description.createXml()->toString(), {}, {}, false};
            juce::String error;
            const auto id = description.fileOrIdentifier;
            if (id == studio::InteractiveDynamicEq::id) slot = dspFixture(std::make_unique<studio::InteractiveDynamicEq>());
            else if (id == studio::TempoCurveShaper::id) slot = dspFixture(std::make_unique<studio::TempoCurveShaper>());
            else if (id == studio::BloomReverb::id) slot = dspFixture(std::make_unique<studio::BloomReverb>());
            else if (id == studio::CabinetIR::identifier) slot = dspFixture(std::make_unique<studio::CabinetIR>());
            else slot.live = PluginRuntime::load(slot, 48000, false, error, description.isInstrument);
            if (!slot.live) return 1310;
            const auto state = slot.live->captureState();
            {
                const auto editor = slot.live->createEditor();
                if (!editor || editor->getWidth() <= 0 || editor->getHeight() <= 0) return 1311;
                const auto snapshot = [&](const juce::String& name) {
                    if (!juce::File::isAbsolutePath(screenshots)) return true;
                    const juce::File folder(screenshots);
                    if (folder.createDirectory().failed()) return false;
                    const auto file = folder.getChildFile(juce::File::createLegalFileName(name) + ".png");
                    auto stream = file.createOutputStream();
                    return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
                           juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream);
                };
                if (!snapshot(description.name)) return 1312;
                const auto isEq = description.fileOrIdentifier == studio::InteractiveDynamicEq::id;
                const auto isCurve = description.fileOrIdentifier == studio::TempoCurveShaper::id;
                const auto isBloom = description.fileOrIdentifier == "udaw.bloom-reverb";
                const auto isCabinet = description.fileOrIdentifier == studio::CabinetIR::identifier;
                if (isEq || isCurve || isBloom || isCabinet)
                {
                    std::vector<juce::Component*> pending {editor.get()};
                    std::array<juce::Button*, studio::CabinetIR::factoryNames.size() + 1> cabinets {};
                    juce::Component* cabinetScreen = nullptr;
                    juce::Component* firstCabinetDial = nullptr;
                    juce::Component* rackDial = nullptr;
                    juce::Component* rackButton = nullptr;
                    std::array<juce::Button*, 8> modeButtons {};
                    juce::Button* useMode = nullptr;
                    juce::Button* cancelCabinet = nullptr;
                    int sliders = 0, choices = 0;
                    while (!pending.empty())
                    {
                        auto* component = pending.back();
                        pending.pop_back();
                        if (component != editor.get() && !component->isVisible()) continue;
                        if (auto* slider = dynamic_cast<juce::Slider*>(component))
                        {
                            ++sliders;
                            rackDial = slider;
                            const auto* look = &slider->getLookAndFeel();
                            const bool correctLook = dynamic_cast<const studio::reverbLab::HardwareLook*>(look) != nullptr;
                            if (!dynamic_cast<studio::ValueHintSlider*>(slider) || !correctLook ||
                                slider->getSliderStyle() != juce::Slider::RotaryHorizontalVerticalDrag ||
                                slider->getBounds().isEmpty()) return 1620;
                        }
                        if (dynamic_cast<juce::ComboBox*>(component)) ++choices;
                        const auto id = component->getComponentID();
                        if (id == "bloom-mode-0" || id == "eq-band-0" || id == "tempo-curve-lane-0")
                            rackButton = component;
                        if (id.startsWith("bloom-mode-"))
                        {
                            const auto mode = id.fromFirstOccurrenceOf("bloom-mode-", false, false).getIntValue();
                            if (!juce::isPositiveAndBelow(mode, static_cast<int>(modeButtons.size()))) return 1621;
                            modeButtons[static_cast<size_t>(mode)] = dynamic_cast<juce::Button*>(component);
                        }
                        if (id == "bloom-edit-ok" || id == "cabinet-ir-ok") useMode = dynamic_cast<juce::Button*>(component);
                        if (id.startsWith("cabinet-ir-model-"))
                        {
                            const auto model = id.fromFirstOccurrenceOf("cabinet-ir-model-", false, false).getIntValue();
                            if (!juce::isPositiveAndBelow(model, static_cast<int>(cabinets.size() - 1))) return 1622;
                            cabinets[static_cast<size_t>(model)] = dynamic_cast<juce::Button*>(component);
                        }
                        if (id == "cabinet-ir-custom") cabinets.back() = dynamic_cast<juce::Button*>(component);
                        if (id == "cabinet-ir-screen") cabinetScreen = component;
                        if (id == "cabinet-ir-mix") firstCabinetDial = component;
                        if (id == "cabinet-ir-cancel") cancelCabinet = dynamic_cast<juce::Button*>(component);
                        for (auto* child : component->getChildren()) pending.push_back(child);
                    }
                    if (sliders != (isEq ? 5 : isCabinet ? 2 : 3)) return 1620;
                    if (isEq || isCurve || isBloom)
                    {
                        using Controls = studio::instrumentPanel::SpaceControls;
                        if (!rackButton || !rackDial) return 1620;
                        const auto button = editor->getLocalArea(rackButton, rackButton->getLocalBounds());
                        const auto dial = editor->getLocalArea(rackDial, rackDial->getLocalBounds());
                        const auto dialTop = juce::roundToInt(studio::reverbLab::HardwareLook::indicatorTop(dial));
                        const auto screenBottom = dial.getY() - Controls::dialTop;
                        // The selector row now includes a caption below the keys.
                        const auto captionBottom = button.getBottom() + studio::reverbLab::selectorCaptionHeight;
                        if (button.getHeight() != studio::reverbLab::selectorSize || button.getWidth() != button.getHeight() ||
                            button.getY() - screenBottom != Controls::selectorTop || dialTop - captionBottom < Controls::padding)
                        {
                            std::fprintf(stderr, "%s selector %s, top inset %d, dial clearance %d\n",
                                         description.name.toRawUTF8(), button.toString().toRawUTF8(),
                                         button.getY() - screenBottom, dialTop - captionBottom);
                            return 1620;
                        }
                    }
                    if (isEq)
                    {
                        auto* page = rackButton->findParentComponentOfClass<studio::SettingsPage>();
                        if (!page) return 1620;
                        auto* advanced = dynamic_cast<juce::Button*>(page->findChildWithID("advanced-settings"));
                        auto* drawer = dynamic_cast<juce::Button*>(page->findChildWithID("dynamic-eq-preset-toggle"));
                        auto* panel = page->findChildWithID("detector-timing");
                        if (!advanced || !drawer || !drawer->onClick || !panel || panel->isVisible()) return 1620;
                        const auto initial = editor->getLocalBounds();
                        advanced->setToggleState(true, juce::sendNotificationSync);
                        if (!panel->isVisible() || rackButton->isVisible() || rackDial->isVisible() ||
                            editor->getLocalBounds() != initial || !snapshot("Dynamic EQ Advanced")) return 1620;
                        for (const auto* key : {"detector-attack", "detector-release"})
                        {
                            auto* dial = dynamic_cast<juce::Slider*>(panel->findChildWithID(key));
                            if (!dial || !dial->isVisible() || !panel->getLocalBounds().contains(dial->getBounds())) return 1620;
                            dial->setValue(45., juce::sendNotificationSync);
                        }
                        drawer->onClick();
                        if (!panel->isVisible() || editor->getWidth() <= initial.getWidth() ||
                            !snapshot("Dynamic EQ Advanced Open")) return 1620;
                        drawer->onClick();
                        advanced->setToggleState(false, juce::sendNotificationSync);
                        if (panel->isVisible() || !rackButton->isVisible() || !rackDial->isVisible() ||
                            editor->getLocalBounds() != initial) return 1620;
                    }
                    if (isBloom)
                    {
                        if (choices != 0 || !useMode || !useMode->onClick) return 1621;
                        auto* mode = slot.live->instance->getHostedParameter(3);
                        if (!mode || mode->getParameterID() != "mode") return 1621;
                        const auto original = mode->getValue();
                        for (size_t i = 0; i < modeButtons.size(); ++i)
                        {
                            if (!modeButtons[i] || !modeButtons[i]->onClick || modeButtons[i]->getTooltip().isEmpty()) return 1621;
                            const auto previous = mode->getValue();
                            modeButtons[i]->onClick();
                            if (mode->getValue() != previous || !useMode->isEnabled() ||
                                std::count_if(modeButtons.begin(), modeButtons.end(), [](auto* b) { return b && b->getToggleState(); }) != 1 ||
                                !modeButtons[i]->getToggleState()) return 1621;
                            useMode->onClick();
                            if (std::abs(mode->getValue() - static_cast<float>(i) / 7.0f) > 0.0001f) return 1621;
                        }
                        mode->setValueNotifyingHost(original);
                    }
                    if (isCabinet)
                    {
                        constexpr auto size = studio::reverbLab::selectorSize;
                        constexpr auto padding = studio::SettingsPanel::padding;
                        constexpr auto rowCount = cabinets.size() / 2;
                        if (choices != 0 || !cabinetScreen || !firstCabinetDial || !useMode || !cancelCabinet ||
                            editor->getWidth() < studio::instrumentPanel::SpaceControls::width ||
                            editor->getHeight() != studio::instrumentPanel::SpaceControls::height ||
                            std::any_of(cabinets.begin(), cabinets.end(), [](auto* key) {
                                return !key || key->getWidth() != size || key->getHeight() != size ||
                                       key->getTooltip().isEmpty() || key->getToggleState() || !key->onClick;
                            })) return 1622;
                        // JUCE only hit-tests visible components, even in this offscreen fixture.
                        editor->setVisible(true);
                        const auto first = cabinets.front()->getBounds();
                        for (size_t i = 0; i < cabinets.size(); ++i)
                        {
                            const auto position = first.translated(static_cast<int>(i % rowCount) * (size + padding),
                                                                   static_cast<int>(i / rowCount) * (size + padding));
                            const auto bounds = editor->getLocalArea(cabinets[i], cabinets[i]->getLocalBounds());
                            if (cabinets[i]->getBounds() != position || !editor->getLocalBounds().contains(bounds) ||
                                editor->getComponentAt(bounds.getCentre()) != cabinets[i])
                            {
                                std::fprintf(stderr, "Cabinet %zu hit target %s in %s failed\n", i,
                                             bounds.toString().toRawUTF8(), editor->getLocalBounds().toString().toRawUTF8());
                                return 1622;
                            }
                        }
                        if (first.getX() != cabinetScreen->getX() || cabinets.back()->getRight() != cabinetScreen->getRight() ||
                            first.getY() - cabinetScreen->getBottom() != padding ||
                            firstCabinetDial->getY() - cabinets.back()->getBottom() != padding) return 1622;

                        auto& ir = *cabinets.back();
                        auto& factory = *cabinets[static_cast<size_t>(studio::CabinetIR::Factory::rectifier)];
                        if (ir.isEnabled()) return 1622;
                        factory.onClick();
                        if (!factory.getToggleState() || ir.getToggleState() || slot.live->captureState() != state ||
                            !snapshot("Cabinet IR Loader - 4x12")) return 1622;
                        cancelCabinet->onClick();
                        if (factory.getToggleState() || ir.isEnabled() || slot.live->captureState() != state) return 1622;

                        factory.onClick();
                        useMode->onClick();
                        if (slot.live->captureState() == state) return 1622;
                        slot.live->instance->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
                    }
                }
            }
            if (id == studio::CabinetIR::identifier)
            {
                const auto fail = [](const char* step) {
                    std::fprintf(stderr, "Cabinet IR slot: %s\n", step);
                    return 1622;
                };
                const juce::TemporaryFile wav(".wav");
                auto& processor = static_cast<studio::CabinetIR&>(*slot.live->instance);
                if (!makeSource(wav.getFile()) || processor.loadWav(wav.getFile()).isNotEmpty())
                    return fail("could not load WAV fixture");
                const auto savedWav = slot.live->captureState();
                {
                    const auto editor = slot.live->createEditor();
                    if (!editor) return fail("could not reopen editor with a loaded WAV");
                    std::vector<juce::Component*> pending {editor.get()};
                    juce::Button *ir = nullptr, *factory = nullptr, *clear = nullptr, *cancel = nullptr;
                    while (!pending.empty())
                    {
                        auto* component = pending.back();
                        pending.pop_back();
                        const auto componentId = component->getComponentID();
                        if (componentId == "cabinet-ir-custom") ir = dynamic_cast<juce::Button*>(component);
                        if (componentId == "cabinet-ir-model-0") factory = dynamic_cast<juce::Button*>(component);
                        if (componentId == "cabinet-ir-clear") clear = dynamic_cast<juce::Button*>(component);
                        if (componentId == "cabinet-ir-cancel") cancel = dynamic_cast<juce::Button*>(component);
                        for (auto* child : component->getChildren()) pending.push_back(child);
                    }
                    if (!ir || !factory || !clear || !cancel || !ir->isEnabled() || !ir->getToggleState())
                        return fail("a saved WAV did not activate its slot");
                    factory->onClick();
                    if (!factory->getToggleState() || !ir->isEnabled() || ir->getToggleState())
                        return fail("factory selection did not keep the WAV available");
                    ir->onClick();
                    if (factory->getToggleState() || !ir->getToggleState() || processor.loadedName() != wav.getFile().getFileName() ||
                        slot.live->captureState() != savedWav) return fail("could not audition the saved WAV");
                    clear->onClick();
                    if (ir->isEnabled() || ir->getToggleState()) return fail("Clear did not deactivate IR");
                    cancel->onClick();
                    if (!ir->isEnabled() || !ir->getToggleState() || slot.live->captureState() != savedWav)
                        return fail("Cancel did not restore the opening WAV");
                }
                processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
            }
            for (const auto rate : {44100.0, 96000.0})
            {
                slot.live->prepare(rate);
                std::array<float, 512> left {}, right {};
                auto peak = 0.0f;
                for (int offset = 0; offset < 8192; offset += 512)
                {
                    juce::MidiBuffer midi;
                    if (description.isInstrument && offset == 0)
                    {
                        const auto note = description.fileOrIdentifier == studio::PulseGrid::identifier ? 36 : 60;
                        midi.addEvent(juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(100)), 0);
                    }
                    for (size_t i = 0; i < left.size(); ++i)
                    {
                        const auto phase = 365.0 * (offset + static_cast<int>(i)) / rate;
                        left[i] = description.isInstrument ? 0.0f : 0.35f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * phase));
                        right[i] = left[i] * 0.55f;
                    }
                    slot.live->process(left.data(), right.data(), 512, offset, rate, {120, {}, {}}, description.isInstrument ? &midi : nullptr);
                    for (size_t i = 0; i < left.size(); ++i)
                    {
                        if (!std::isfinite(left[i]) || !std::isfinite(right[i])) return 1313;
                        peak = std::max(peak, std::max(std::abs(left[i]), std::abs(right[i])));
                    }
                }
                if (peak < 0.001f || peak > 2) return 1314;
            }
            const auto reopened = slot.live->createEditor();
            if (!reopened || slot.live->captureState() != state) return 1315;
        }
        const auto effect = std::find_if(catalog.begin(), catalog.end(), [](const auto& info) {
            return info.fileOrIdentifier == "udaw.live-loop";
        });
        if (effect == catalog.end()) return 1580;
        PluginSlot loop {effect->name, effect->createXml()->toString(), {}, {}, false};
        juce::String error;
        loop.live = PluginRuntime::load(loop, 48000, false, error);
        if (!loop.live) return 1581;
        std::array<float, 512> left {}, right {};
        for (int offset = 0; offset < 24000; offset += 512)
        {
            left.fill(0.5f);
            right.fill(0.5f);
            loop.live->process(left.data(), right.data(), 512, offset, 48000, {120, {}, {}});
        }
        if (!loop.live->toggleLiveLoop()) return 1582;
        for (int offset = 24064; offset < 28160; offset += 512)
        {
            left.fill(-0.5f);
            right.fill(-0.5f);
            loop.live->process(left.data(), right.data(), 512, offset, 48000, {120, {}, {}});
        }
        if (left.back() < 0.1f || right.back() < 0.1f) return 1583;
        loop.live->toggleLiveLoop();
        for (int offset = 28160; offset < 32256; offset += 512)
        {
            left.fill(-0.5f);
            right.fill(-0.5f);
            loop.live->process(left.data(), right.data(), 512, offset, 48000, {120, {}, {}});
        }
        if (left.back() > -0.49f || right.back() > -0.49f) return 1584;

        const auto setValue = [](PluginRuntime& processor, const juce::String& id, float value) {
            for (auto* control : processor.instance->getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(control); ranged && ranged->getParameterID() == id)
                {
                    ranged->setValueNotifyingHost(ranged->convertTo0to1(value));
                    return true;
                }
            return false;
        };
        loop.live->reset();
        if (!setValue(*loop.live, "length", 4) || !setValue(*loop.live, "mix", 100)) return 1604;
        constexpr int barFrames = 24 * 48000;
        const TempoMap longBar {30, {12, 4}, {}};
        for (int offset = 0; offset < barFrames; offset += 512)
        {
            const auto input = offset < 48000 ? 0.5f : 0.15f;
            left.fill(input);
            right.fill(input);
            loop.live->process(left.data(), right.data(), 512, offset, 48000, longBar);
        }
        if (!loop.live->toggleLiveLoop()) return 1604;
        for (int offset = 0; offset < barFrames + 2048; offset += 512)
        {
            left.fill(0.25f);
            right.fill(0.25f);
            loop.live->process(left.data(), right.data(), 512, barFrames + offset, 48000, longBar);
            if ((offset == 1536 || offset == barFrames + 1536) &&
                (std::abs(left.back() - 0.5f) > 0.01f || std::abs(right.back() - 0.5f) > 0.01f))
                return 1604;
        }

        const auto reference = std::find_if(catalog.begin(), catalog.end(), [](const auto& info) {
            return info.fileOrIdentifier == "udaw.reference-ab";
        });
        const juce::TemporaryFile referenceFile(".wav");
        if (reference == catalog.end() || !makeSource(referenceFile.getFile())) return 1585;
        const auto referenceState = [](const juce::File& file) {
            juce::MemoryBlock state;
            {
                juce::MemoryOutputStream settings(state, false);
                settings.writeInt(1);
                settings.writeFloat(1.0f); // Reference
                settings.writeFloat(0.0f); // Level matching off
                settings.writeFloat(2.0f / 3.0f); // 0 dB
                settings.writeString(file.getFullPathName());
            }
            return state;
        };
        PluginSlot comparison {reference->name, reference->createXml()->toString(), {}, {}, false};
        comparison.savedState = std::make_shared<juce::MemoryBlock>(referenceState(referenceFile.getFile()));
        const auto verify = [&](PluginRuntime& processor, float target) {
            for (int offset = 0; offset < 10240; offset += 512)
            {
                left.fill(-0.2f);
                right.fill(-0.2f);
                processor.process(left.data(), right.data(), 512, offset, 48000, {120, {}, {}});
            }
            return std::abs(left.back() - target) < 0.01f && std::abs(right.back() - target) < 0.01f;
        };
        const auto onlineReference = PluginRuntime::load(comparison, 48000, false, error);
        const auto offlineReference = PluginRuntime::load(comparison, 48000, true, error);
        if (!onlineReference || !offlineReference || !verify(*onlineReference, 0.3f) || !verify(*offlineReference, -0.2f))
            return 1586;
        for (const auto& file : {juce::File{}, referenceFile.getFile().withFileExtension(".missing.wav")})
        {
            onlineReference->restorePreviewState(referenceState(file), 0);
            if (!verify(*onlineReference, -0.2f)) return 1601;
            onlineReference->restorePreviewState(*comparison.savedState, 0);
            if (!verify(*onlineReference, 0.3f)) return 1601;
        }

        const Files safeFiles;
        auto author = std::make_unique<Session>();
        auto safe = std::make_unique<Session>();
        if (author->addTrack("Reference") != 0 || author->addTrack("Instrument", true) != 1) return 1602;
        auto arrangement = author->arrangement();
        arrangement.tracks[0].plugins.push_back(comparison);
        arrangement.master.plugins.push_back(comparison);
        const auto instrument = PluginRuntime::stockInstruments().getFirst();
        PluginSlot keys {instrument.name, instrument.createXml()->toString()};
        keys.live = PluginRuntime::load(keys, 48000, false, error, true);
        if (!keys.live || !author->setTrackSettings(0, arrangement.tracks[0]) ||
            !author->setMasterSettings(arrangement.master) || !author->setMidiInstrument(arrangement.tracks[1].id, keys))
            return 1602;
        author->renameTrack(0, "Reference after edit");
        if (author->saveProject(safeFiles.project).isNotEmpty() ||
            safe->openProject(safeFiles.project, nullptr, {}, true).isNotEmpty()) return 1602;
        const auto savedSlotsAreDormant = [&] {
            const auto project = safe->arrangement();
            const auto dormant = [](const PluginSlot& slot) { return !slot.live && slot.savedState; };
            return project.tracks[0].plugins.size() == 1 && dormant(project.tracks[0].plugins.front()) &&
                project.master.plugins.size() == 1 && dormant(project.master.plugins.front()) &&
                project.tracks[1].instrument && dormant(*project.tracks[1].instrument);
        };
        if (!savedSlotsAreDormant() || !safe->undo() || !savedSlotsAreDormant() || !safe->redo() ||
            !savedSlotsAreDormant() || safe->addTrack("New track") != 2 || !savedSlotsAreDormant()) return 1603;

        const auto runtime = dspFixture(std::make_unique<studio::Counterphrase>()).live;
        float replyPeak = 0;
        for (int offset = 0; offset < 24576; offset += 512)
        {
            const auto call = offset < 8192;
            const auto interrupted = offset >= 21504;
            const auto input = call ? 0.36f : interrupted ? -0.3f : 0.0f;
            left.fill(input);
            right.fill(input);
            runtime->process(left.data(), right.data(), 512, offset, 48000, {120, {}, {}});
            if ((call || offset < 16384) && std::abs(left.back() - input) > 1.0e-5f) return 1588;
            if (!call && !interrupted)
                for (const auto sample : left) replyPeak = std::max(replyPeak, std::abs(sample));
            if (offset >= 24064 && std::abs(left.back() - input) > 0.001f) return 1589;
        }
        if (replyPeak < 0.08f) return 1590;
        runtime->reset();
        if (!setValue(*runtime, "history", 4) || !setValue(*runtime, "gap", 650) || !setValue(*runtime, "level", 100))
            return 1605;
        constexpr int phraseFrames = 4 * 48000;
        float maximumReply = 0;
        for (int offset = 0; offset < phraseFrames * 3; offset += 512)
        {
            for (int i = 0; i < 512; ++i)
            {
                const auto frame = offset + i;
                const auto level = frame < 24000 ? 0.7f : frame < phraseFrames ? 0.2f : 0.0f;
                left[i] = right[i] = level * static_cast<float>(std::sin(0.08 * frame));
            }
            runtime->process(left.data(), right.data(), 512, offset, 48000, {120, {}, {}});
            if (offset >= phraseFrames)
                for (const auto sample : left) maximumReply = std::max(maximumReply, std::abs(sample));
        }
        if (maximumReply < 0.60f) return 1605;

        auto room = dspFixture(std::make_unique<studio::EchoChamber>());
        auto& chamber = static_cast<studio::EchoChamber&>(*room.live->instance);
        const auto firstReflection = [&](double bpm, float rightPolarity = 1.0f) {
            room.live->reset();
            for (int offset = 0; offset < 16384; offset += 512)
            {
                left.fill(0);
                right.fill(0);
                if (offset == 0)
                {
                    left.front() = 1;
                    right.front() = rightPolarity;
                }
                room.live->process(left.data(), right.data(), 512, offset, 48000, {bpm, {}, {}});
                for (int i = offset == 0 ? 1 : 0; i < 512; ++i)
                    if (std::abs(left[static_cast<size_t>(i)]) > 0.001f)
                        return left[static_cast<size_t>(i)] > right[static_cast<size_t>(i)] ? offset + i : -1;
            }
            return -1;
        };
        if (firstReflection(120) != 7500 || firstReflection(60) != 15000 ||
            firstReflection(120, -1.0f) != 7500) return 1592;
        chamber.toggleFreeze();
        chamber.toggleFreeze();
        left.fill(0);
        right.fill(0);
        room.live->process(left.data(), right.data(), 512, 0, 48000, {120, {}, {}});
        chamber.toggleFreeze();
        const auto frozen = room.live->captureState();
        room.live->process(left.data(), right.data(), 512, 512, 48000, {120, {}, {}});
        if (room.live->captureState() != frozen) return 1593;
        const auto& controls = room.live->instance->getParameters();
        auto* direct = controls[controls.size() - 2];
        auto* width = controls.getLast();
        direct->setValueNotifyingHost(0.0f);
        width->setValueNotifyingHost(0.0f);
        room.live->reset();
        float reflection = 0;
        for (int offset = 0; offset < 12288; offset += 512)
        {
            left.fill(0);
            right.fill(0);
            if (offset == 0) left.front() = right.front() = 0.5f;
            room.live->process(left.data(), right.data(), 512, offset, 48000, {120, {}, {}});
            if (left != right || (offset == 0 && left.front() != 0.0f)) return 1594;
            for (const auto sample : left) reflection = std::max(reflection, std::abs(sample));
        }
        if (reflection < 0.005f) return 1594;
        {
            juce::MemoryBlock previous;
            juce::MemoryOutputStream output(previous, false);
            output.writeInt(1);
            const auto* bytes = static_cast<const char*>(frozen.getData());
            output.write(bytes + sizeof(int), static_cast<size_t>(controls.size() - 2) * sizeof(float));
            output.write(bytes + frozen.getSize() - sizeof(float), sizeof(float));
            output.flush();
            room.live->instance->setStateInformation(previous.getData(), static_cast<int>(previous.getSize()));
            if (room.live->captureState() != frozen) return 1595;
        }
        const auto boardPreview = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_SCREENSHOT", {});
        if (juce::File::isAbsolutePath(boardPreview))
        {
            const auto editor = room.live->createEditor();
            auto result = juce::File(boardPreview).getSiblingFile("Echo Chamber.png").createOutputStream();
            if (!editor || !result || !result->setPosition(0) || result->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *result))
                return 1595;
        }
    }
    return 0;
}
}
