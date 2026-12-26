#include "../../../Shared/Ui/PluginValueButton.h"
#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../../Inserts/GuitarPedalboard/GuitarPedalboardEditor.h"
#include "../../../Shared/Ui/UiLanguage.h"
#include <cmath>
#include <cstdio>

namespace plugin_tests
{
int PluginCases::testPedalboardState()
{
    {
        auto slot = dspFixture(std::make_unique<studio::GuitarPedalboard>(), 48000);
        if (!slot.live) return 1320;
        auto& board = static_cast<studio::GuitarPedalboard&>(*slot.live->instance);
        const auto legacy = board.chain();
        if (legacy[0] != 0 || legacy[6] != 6 || legacy[7] != -1) return 1320;
        for (size_t i = 0; i < legacy.size(); ++i) board.setPedal(i, -1);
        const auto render = [&](int offset, std::array<float, 512>& left, std::array<float, 512>& right) {
            for (size_t i = 0; i < left.size(); ++i)
            {
                const auto phase = juce::MathConstants<double>::twoPi * 165 * (offset + static_cast<int>(i)) / 48000;
                left[i] = 0.22f * static_cast<float>(std::sin(phase) + 0.28 * std::sin(phase * 3));
                right[i] = left[i] * 0.83f;
            }
            const auto original = left;
            slot.live->process(left.data(), right.data(), 512, offset, 48000, {120, {}, {}});
            if (!std::all_of(left.begin(), left.end(), [](float sample) { return std::isfinite(sample); }) ||
                !std::all_of(right.begin(), right.end(), [](float sample) { return std::isfinite(sample); })) return -1.0f;
            auto difference = 0.0f;
            for (size_t i = 0; i < left.size(); ++i) difference += std::abs(original[i] - left[i]);
            return difference / static_cast<float>(left.size());
        };
        std::array<float, 512> left, right;
        if (render(0, left, right) != 0) return 1321;
        for (size_t pedal = 7; pedal < static_cast<size_t>(studio::PedalType::split); ++pedal)
        {
            if (pedal == static_cast<size_t>(studio::PedalType::polyPitch)) continue;
            board.setPedal(0, static_cast<int>(pedal));
            auto& options = board.pedals[pedal];
            options.on->setValueNotifyingHost(1);
            if (pedal == 7) options.knobs[1]->setValueNotifyingHost(0.9f);
            auto difference = 0.0f;
            for (int offset = 0; offset < 12288; offset += 512)
            {
                const auto current = render(offset, left, right);
                if (current < 0) return 1322;
                difference = std::max(difference, current);
            }
            if (difference < 0.004f)
            {
                std::fprintf(stderr, "Pedal %s did not change the audio.\n", studio::GuitarPedalboard::names[pedal]);
                return 1323;
            }
        }
        board.setPedal(0, static_cast<int>(studio::PedalType::compressor));
        board.setPedal(8, 10);
        board.movePedal(0, 8);
        if (board.chain()[0] != 10 || board.chain()[8] != static_cast<int>(studio::PedalType::compressor)) return 1324;
        board.setPedal(9, 10);
        const auto copies = board.layout();
        if (copies[0].type != copies[9].type || copies[0].bank == copies[9].bank) return 1324;
        const auto firstDrive = board.controls(copies[0]).knobs[1]->getValue();
        board.controls(copies[9]).knobs[1]->setValueNotifyingHost(0.9f);
        if (board.controls(copies[0]).knobs[1]->getValue() != firstDrive || board.value(copies[9], 1) < 30) return 1327;
        board.setPedal(8, 16);
        const auto legacyState = [&](int version, int pedalTypes) {
            constexpr size_t legacySlots = 10;
            juce::MemoryBlock result;
            juce::MemoryOutputStream writer(result, false);
            writer.writeInt(version);
            const auto& parameters = board.getParameters();
            const auto firstNew = juce::String(pedalTypes) + "-on";
            for (const auto* parameter : parameters)
            {
                if (const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(parameter);
                    ranged && ranged->getParameterID() == firstNew) break;
                writer.writeFloat(parameter->getValue());
            }
            const auto layout = board.layout();
            const auto cells = version >= 7 ? 2 * legacySlots : legacySlots;
            for (size_t i = 0; i < cells; ++i)
            {
                const auto& entry = layout[i < legacySlots ? i : board.slotCount + i - legacySlots];
                writer.writeInt(entry.type);
                writer.writeInt(entry.bank >= static_cast<int>(board.pedalCount) ?
                    entry.bank - static_cast<int>(board.pedalCount) + pedalTypes : entry.bank);
            }
            writer.flush();
            return result;
        };
        slot.savedState = std::make_shared<const juce::MemoryBlock>(slot.live->captureState());
        juce::String error;
        const auto clone = PluginRuntime::load(slot, 48000, false, error);
        if (!clone || !containsComponentState(clone->captureState(), *slot.savedState)) return 1325;
        for (const auto [version, types] : {std::pair{3, 17}, std::pair{4, 18}, std::pair{5, 25},
                                           std::pair{6, 31}, std::pair{7, 33}, std::pair{9, 41},
                                           std::pair{10, 47}, std::pair{11, 48}})
        {
            const auto saved = legacyState(version, types);
            board.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
            const auto restored = board.layout();
            if (board.chain()[8] != 16 || restored[9].bank != copies[9].bank || board.value(restored[9], 1) < 30 ||
                board.controls(restored[0]).knobs[1]->getValue() != firstDrive) return 1350;
        }
        {
            const auto editor = slot.live->createEditor();
            auto* target = dynamic_cast<juce::DragAndDropTarget*>(editor.get());
            if (!target) return 1328;
            auto* library = editor->findChildWithID("pedal-library");
            auto* viewport = library ? dynamic_cast<juce::Viewport*>(library->findChildWithID("pedal-library-viewport")) : nullptr;
            auto* tiles = viewport ? viewport->getViewedComponent() : nullptr;
            if (!tiles) return 1328;
            for (size_t i = 0; i < board.pedalCount; ++i)
            {
                auto* tile = dynamic_cast<juce::Button*>(tiles->findChildWithID("pedal-palette-" + juce::String(static_cast<int>(i))));
                const auto type = static_cast<studio::PedalType>(i);
                const auto info = studio::describePedal(type);
                const auto reference = studio::pedalReference(type);
                const auto inspiration = reference.model ? juce::String(reference.model) : studio::tr(info.inspiration);
                if (!tile || !tile->getTooltip().contains(studio::tr(info.sound)) ||
                    !tile->getDescription().contains(studio::trf("Inspired by {0}", {inspiration}))) return 1926;
            }
            auto* search = dynamic_cast<juce::TextEditor*>(library->findChildWithID("pedal-library-search"));
            if (!search) return 1929;
            const auto query = [&](const char* text) {
                search->setText(text, false);
                search->onTextChange();
            };
            const auto visible = [&](studio::PedalType type) {
                auto* tile = tiles->findChildWithID("pedal-palette-" + juce::String(static_cast<int>(type)));
                return tile && tile->isVisible();
            };
            query("four-control Regenerative");
            if (!visible(studio::PedalType::railSweep) || visible(studio::PedalType::overdrive)) return 1929;
            query("BOARD INPUT Reduction");
            if (!visible(studio::PedalType::clearpathGate) || visible(studio::PedalType::railSweep)) return 1929;
            query("Boss BD-2");
            if (!visible(studio::PedalType::blues) || visible(studio::PedalType::super)) return 1929;
            query("boss bd2");
            if (!visible(studio::PedalType::blues) || visible(studio::PedalType::hardClip)) return 1929;
            query("Ibanez TS808");
            if (!visible(studio::PedalType::midDrive) || visible(studio::PedalType::blues)) return 1929;
            query("not a pedal query");
            if (visible(studio::PedalType::clearpathGate)) return 1929;
            query("");
            if (!visible(studio::PedalType::overdrive) || visible(studio::PedalType::railSweep)) return 1929;
            auto* source = tiles->findChildWithID("pedal-palette-10");
            const auto* empty = editor->findChildWithID("pedal-slot-3");
            if (!source || !empty || !empty->getBounds().intersects(editor->getLocalBounds())) return 1328;
            const juce::DragAndDropTarget::SourceDetails drop(10, source, empty->getBounds().getCentre());
            if (!target->isInterestedInDragSource(drop)) return 1328;
            target->itemDropped(drop);
            const auto added = board.layout();
            if (added[3].type != 10 || added[3].bank == copies[0].bank || added[3].bank == copies[9].bank)
                return 1328;
            editor->setVisible(true);
            static_cast<studio::GuitarPedalboardEditor&>(*editor).refreshDisplays();
            auto* libraryTip = dynamic_cast<juce::TooltipClient*>(source);
            const auto view = editor->getComponentAt(empty->getBounds().getCentre().withY(empty->getBottom() - 8));
            auto* boardTip = dynamic_cast<juce::TooltipClient*>(view);
            if (!libraryTip || !boardTip || libraryTip->getTooltip() != boardTip->getTooltip()) return 1926;
        }
        {
            const juce::TemporaryFile favoritesFile(".json");
            juce::MemoryBlock opening, afterFavorite;
            board.getStateInformation(opening);
            {
                studio::GuitarPedalboardEditor editor(board, favoritesFile.getFile());
                auto* target = static_cast<juce::DragAndDropTarget*>(&editor);
                auto* library = dynamic_cast<studio::PedalboardLibrary*>(editor.findChildWithID("pedal-library"));
                auto* tabs = library ? dynamic_cast<juce::TabbedButtonBar*>(library->findChildWithID("pedal-library-tabs")) : nullptr;
                auto* viewport = library ? dynamic_cast<juce::Viewport*>(library->findChildWithID("pedal-library-viewport")) : nullptr;
                auto* tiles = viewport ? viewport->getViewedComponent() : nullptr;
                auto* favoriteTab = tabs ? tabs->getTabButton(tabs->getNumTabs() - 1) : nullptr;
                auto* inserted = editor.findChildWithID("pedal-slot-3");
                auto* palette = tiles ? tiles->findChildWithID("pedal-palette-10") : nullptr;
                if (!favoriteTab || !inserted || !palette || favoriteTab->getComponentID() != "pedal-favorites-tab") return 1951;
                const auto point = editor.getLocalPoint(favoriteTab, favoriteTab->getLocalBounds().getCentre());
                if (!library->isFavoriteDropPoint(library->getLocalPoint(&editor, point))) return 1951;
                const auto pedal = studio::PedalType::overdrive;
                const juce::DragAndDropTarget::SourceDetails fromBoard(static_cast<int>(board.pedalCount) + 3, inserted, point);
                if (!target->isInterestedInDragSource(fromBoard)) return 1951;
                target->itemDropped(fromBoard);
                board.getStateInformation(afterFavorite);
                if (!library->showingFavorites() || !library->isFavorite(pedal) || !palette->isVisible() || opening != afterFavorite)
                    return 1951;
                target->itemDropped({10, palette, point});
                const auto saved = juce::JSON::parse(favoritesFile.getFile());
                if (!saved.getArray() || saved.getArray()->size() != 1) return 1951;
                const auto shot = juce::SystemStats::getEnvironmentVariable("UDAW_FAVORITES_SCREENSHOT", {});
                if (juce::File::isAbsolutePath(shot))
                {
                    auto stream = juce::File(shot).createOutputStream();
                    if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                        !juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()), *stream))
                        return 1951;
                }
            }
            studio::PedalboardLibrary reopened(favoritesFile.getFile());
            if (!reopened.isFavorite(studio::PedalType::overdrive) ||
                !reopened.setFavorite(studio::PedalType::overdrive, false) ||
                reopened.isFavorite(studio::PedalType::overdrive)) return 1951;
        }
        juce::MemoryBlock oldState;
        {
            juce::MemoryOutputStream writer(oldState, false);
            writer.writeInt(1);
            for (int i = 0; i < 31; ++i) writer.writeFloat(i == 2 ? 1.0f : 0.0f);
        }
        board.setStateInformation(oldState.getData(), static_cast<int>(oldState.getSize()));
        if (board.chain() != legacy || !board.enabled(2)) return 1326;
    }
    {
        using Board = studio::GuitarPedalboard;
        using Pedal = studio::PedalType;
        const auto board = std::make_unique<Board>();
        constexpr std::array types {Pedal::tuner, Pedal::delay, Pedal::reverb, Pedal::harmonist, Pedal::synth,
                                    Pedal::slicer, Pedal::feedback, Pedal::synth};
        for (size_t i = 0; i < types.size(); ++i)
            if (!board->setPedal(i, static_cast<int>(types[i]))) return 1550;
        const auto slots = board->layout();
        const auto& synth = board->controls(slots[4]);
        const auto& copy = board->controls(slots[7]);
        copy.knobs[1]->setValueNotifyingHost(0.5f);
        const auto editor = std::unique_ptr<juce::AudioProcessorEditor>(board->createEditor());
        const auto findSwitches = [&](const char* title) {
            std::vector<juce::Slider*> matches;
            for (const auto* face : editor->getChildren())
                for (auto* child : face->getChildren())
                    if (auto* slider = dynamic_cast<juce::Slider*>(child); slider && slider->getTitle() == studio::tr(title))
                        matches.push_back(slider);
            return matches;
        };
        const auto waves = findSwitches("Waveform");
        const auto octaves = findSwitches("Octave");
        if (waves.size() != 2 || octaves.size() != 2 || waves[0]->getValue() != 0 || waves[1]->getValue() != 1) return 1551;
        for (size_t i = 0; i < waves.size(); ++i)
            if (waves[i]->getParentComponent() != octaves[i]->getParentComponent() ||
                waves[i]->getBounds().intersects(octaves[i]->getBounds()) ||
                waves[i]->getSliderStyle() != juce::Slider::LinearHorizontal || octaves[i]->getSliderStyle() != juce::Slider::LinearHorizontal)
                return 1551;
        waves[0]->setValue(2, juce::sendNotificationSync);
        octaves[1]->setValue(2, juce::sendNotificationSync);
        if (synth.knobs[1]->getValue() != 1 || synth.knobs[2]->getValue() != 0 ||
            copy.knobs[1]->getValue() != 0.5f || copy.knobs[2]->getValue() != 1) return 1552;
        const auto steps = findSwitches("Steps per beat");
        if (steps.size() != 1 || steps[0]->getValue() != 3 || steps[0]->getTextFromValue(3) != "4") return 1553;
        steps[0]->setValue(7, juce::sendNotificationSync);
        if (board->controls(slots[5]).knobs[0]->getValue() != 1) return 1553;
        for (const auto* title : {"Tuning", "Display", "Flat tuning", "Mode", "Harmony interval", "Harmonic"})
        {
            const auto selectors = findSwitches(title);
            if (selectors.empty() || std::any_of(selectors.begin(), selectors.end(), [](const auto* selector) {
                return selector->getSliderStyle() != juce::Slider::LinearHorizontal || selector->getBounds().isEmpty() ||
                       !selector->getParentComponent()->getLocalBounds().contains(selector->getBounds());
            })) return 1554;
        }
        const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_SCREENSHOT", {});
        if (juce::File::isAbsolutePath(capture))
        {
            const auto file = juce::File(capture).getSiblingFile("Pedal selectors.png");
            auto stream = file.createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream))
                return 1555;
        }
    }
    {
        using Board = studio::GuitarPedalboard;
        const auto pedalboard = std::make_unique<Board>();
        const auto initial = pedalboard->layout();
        if (!pedalboard->insertPedal(3, 10)) return 1520;
        const auto leftShift = pedalboard->layout();
        if (leftShift[3].type != 10 || leftShift[4] != initial[3] || leftShift[7] != initial[6]) return 1520;
        if (!pedalboard->setPedal(2, Board::emptySlot) || !pedalboard->insertPedal(3, 11)) return 1521;
        const auto rightShift = pedalboard->layout();
        if (rightShift[3].type != 11 || rightShift[2] != leftShift[3] || rightShift[4] != initial[3]) return 1521;
        for (size_t i = 8; i < Board::slotCount; ++i)
            if (!pedalboard->insertPedal(i, static_cast<int>(i))) return 1522;
        const auto full = pedalboard->layout();
        constexpr auto last = Board::slotCount - 1;
        if (pedalboard->insertPedal(4, 12) || pedalboard->layout() != full || !pedalboard->insertMovedPedal(last, 4)) return 1522;
        const auto reordered = pedalboard->layout();
        if (reordered[4] != full[last] || reordered[5] != full[4] || reordered[last] != full[last - 1]) return 1522;
        const auto preview = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_SCREENSHOT", {});
        if (juce::File::isAbsolutePath(preview))
        {
            const auto editor = std::unique_ptr<juce::AudioProcessorEditor>(pedalboard->createEditor());
            auto result = juce::File(preview).getSiblingFile("Pedalboard 12 slots.png").createOutputStream();
            if (!result || !result->setPosition(0) || result->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *result))
                return 1522;
        }
        for (size_t slot = 0; slot < Board::slotCount; ++slot)
            if (!pedalboard->setPedal(slot, Board::emptySlot)) return 1523;
        constexpr auto lower = Board::slotCount;
        if (!pedalboard->insertPedal(1, static_cast<int>(studio::PedalType::split)) ||
            !pedalboard->insertPedal(5, static_cast<int>(studio::PedalType::routeMix)) ||
            !pedalboard->insertPedal(lower + 2, 8) || !pedalboard->insertPedal(lower + 3, 9)) return 1523;
        const auto split = pedalboard->layout();
        if (!pedalboard->insertPedal(lower + 2, 10)) return 1523;
        const auto filledBranch = pedalboard->layout();
        if (filledBranch[lower + 2].type != 10 || filledBranch[lower + 3] != split[lower + 2] ||
            filledBranch[lower + 4] != split[lower + 3] || !std::equal(split.begin(), split.begin() + lower, filledBranch.begin()) ||
            pedalboard->insertPedal(lower + 3, 11) || pedalboard->layout() != filledBranch) return 1523;
        if (!pedalboard->setPedal(2, 8)) return 1524;
        const auto savedLayout = pedalboard->layout();
        auto* duplicate = pedalboard->controls(savedLayout[2]).knobs[1];
        duplicate->setValueNotifyingHost(0.75f);
        juce::MemoryBlock oldBoard;
        juce::MemoryOutputStream oldWriter(oldBoard, false);
        oldWriter.writeInt(12);
        for (int i = 0; i < pedalboard->getParameters().size(); ++i)
        {
            auto* parameter = pedalboard->getHostedParameter(i);
            if (parameter->getParameterID() == "copy-19-on") break;
            oldWriter.writeFloat(parameter->getValue());
        }
        for (const auto base : {size_t{0}, lower})
            for (size_t col = 0; col < 10; ++col)
            {
                oldWriter.writeInt(savedLayout[base + col].type);
                const auto bank = savedLayout[base + col].bank;
                oldWriter.writeInt(bank < static_cast<int>(Board::pedalCount) ? bank : bank -
                    (static_cast<int>(Board::pedalCount) - static_cast<int>(studio::PedalType::expressionPitch)));
            }
        oldWriter.flush();
        const auto restored = std::make_unique<Board>();
        restored->setStateInformation(oldBoard.getData(), static_cast<int>(oldBoard.getSize()));
        const auto restoredLayout = restored->layout();
        if (restoredLayout[2].bank != savedLayout[2].bank || restoredLayout[lower + 3].type != 8 ||
            std::abs(restored->controls(restoredLayout[2]).knobs[1]->getValue() - 0.75f) > 1e-4f) return 1524;
        for (size_t style = 0; style < studio::pedalboardFactoryStyles.size(); ++style)
        {
            const auto& group = studio::pedalboardFactoryStyles[style];
            for (size_t patch = 0; patch < group.patches.size(); ++patch)
            {
                if (!pedalboard->loadFactoryPatch(style, patch)) return 1525;
                const auto chain = pedalboard->layout();
                for (size_t i = 0; i < group.patches[patch].pedals.size(); ++i)
                {
                    const auto& entry = group.patches[patch].pedals[i];
                    const auto type = entry.count >= 0 ? static_cast<int>(entry.type) : Board::emptySlot;
                    if (chain[i].type != type || (type != Board::emptySlot && !pedalboard->controls(chain[i]).on->get()))
                        return 1525;
                    if (type < 0) continue;
                    const auto& knobs = pedalboard->controls(chain[i]).knobs;
                    for (int k = 0; k < entry.count; ++k)
                    {
                        const auto index = static_cast<size_t>(k);
                        const auto range = knobs[index]->getNormalisableRange();
                        const auto value = entry.settings[index];
                        if (value < range.start || value > range.end)
                        {
                            std::fprintf(stderr, "Factory patch %s value %.2f is outside %s range %.2f–%.2f\n",
                                group.patches[patch].name, value, knobs[index]->getName(48).toRawUTF8(), range.start, range.end);
                            return 1525;
                        }
                        if (std::abs(knobs[index]->getValue() - knobs[index]->convertTo0to1(value)) > 1.0e-4f)
                            return 1525;
                    }
                }
            }
        }
        const juce::TemporaryFile patchSpace(".udaw-browser-test");
        const auto folder = patchSpace.getFile();
        const juce::ScopeGuard cleanup {[&] { folder.deleteRecursively(); }};
        const auto saved = folder.getChildFile("Guitar").getChildFile("Fixture saved.udawpedalboard");
        if (saved.getParentDirectory().createDirectory().failed() || pedalboard->savePatch(saved).isNotEmpty()) return 1525;
        studio::PedalboardPatchScanner scanner;
        studio::PedalboardPatchBrowser::ViewState browserState;
        studio::PedalboardPatchBrowser browser(scanner, browserState);
        browser.refreshSaved({folder.getChildFile("Missing"), {}, {}, ".udawpedalboard"});
        browser.refreshSaved({folder, {}, folder, ".udawpedalboard"});
        const auto find = [](const auto& self, juce::Component& component, const char* id) -> juce::Component* {
            if (component.getComponentID() == id) return &component;
            for (auto* child : component.getChildren())
                if (auto* found = self(self, *child, id)) return found;
            return nullptr;
        };
        auto* source = dynamic_cast<studio::PluginValueButton*>(find(find, browser, "pedal-patch-source"));
        auto* style = dynamic_cast<studio::PluginValueButton*>(find(find, browser, "pedal-patch-style"));
        auto* search = dynamic_cast<juce::TextEditor*>(find(find, browser, "pedal-patch-search"));
        auto* rows = dynamic_cast<juce::ListBox*>(find(find, browser, "pedal-patch-results"));
        if (!source || !style || !search || !rows || rows->getListBoxModel()->getNumRows() < 2) return 1525;
        const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_SCREENSHOT", {});
        if (juce::File::isAbsolutePath(capture))
        {
            auto png = juce::File(capture).getSiblingFile("Pedalboard Patch Browser.png").createOutputStream();
            if (!png || !png->setPosition(0) || png->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(browser.createComponentSnapshot(browser.getLocalBounds()), *png))
                return 1525;
        }
        auto* model = rows->getListBoxModel();
        for (int i = 2; i < style->getNumItems(); ++i)
            if (style->getItemText(i - 1).compareNatural(style->getItemText(i)) > 0) return 1525;
        source->setSelectedId(2, juce::sendNotificationSync);
        style->setSelectedId(2, juce::sendNotificationSync);
        if (model->getNumRows() != static_cast<int>(studio::pedalboardFactoryStyles.front().patches.size())) return 1525;
        source->setSelectedId(3, juce::sendNotificationSync);
        if (model->getNumRows() != 0 || style->isEnabled()) return 1525;
        const auto started = juce::Time::getMillisecondCounter();
        while (model->getNumRows() == 0 && juce::Time::getMillisecondCounter() - started < 2000)
        {
            juce::Thread::sleep(10);
            juce::Timer::callPendingTimersSynchronously();
        }
        if (model->getNumRows() != 1 || source->getSelectedId() != 3) return 1525;
        search->setText("no matching fixture", false);
        search->onTextChange();
        if (model->getNumRows() != 0) return 1525;
        search->setText("fixture saved", false);
        search->onTextChange();
        int previews = 0, uses = 0;
        const auto original = pedalboard->capturePatch();
        browser.onPreview = [&](const auto& patch) {
            if (patch.file != saved || patch.isFactory()) return juce::String("Unexpected patch");
            ++previews;
            return pedalboard->openPatch(saved, Board::PatchLoad::preview);
        };
        browser.onUse = [&](const auto&) { ++uses; };
        juce::MemoryBlock savedFixture;
        if (!saved.loadFileAsData(savedFixture) || !saved.replaceWithText("damaged patch")) return 1525;
        rows->selectRow(0);
        if (previews != 1 || uses != 0) return 1525;
        const auto click = [&](int button) {
            const auto now = juce::Time::getCurrentTime();
            const juce::Point<float> point(8, 8);
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys(button),
                                    0, 0, 0, 0, 0, rows, rows, now, point, now, 2, false);
        };
        model->listBoxItemDoubleClicked(0, click(juce::ModifierKeys::rightButtonModifier));
        if (previews != 1 || uses != 0) return 1525;
        model->returnKeyPressed(0);
        if (previews != 2 || uses != 0 ||
            !saved.replaceWithData(savedFixture.getData(), savedFixture.getSize())) return 1525;
        model->listBoxItemDoubleClicked(0, click(juce::ModifierKeys::leftButtonModifier));
        if (previews != 3 || uses != 1) return 1525;
        model->returnKeyPressed(0);
        if (model->getNumRows() != 1 || previews != 3 || uses != 2 ||
            !pedalboard->finishPatchPreview(original, false) || pedalboard->capturePatch() != original) return 1525;
        studio::PedalboardPatchBrowser reopened(scanner, browserState);
        const auto* reopenedSearch = dynamic_cast<juce::TextEditor*>(find(find, reopened, "pedal-patch-search"));
        const auto* reopenedSource = dynamic_cast<studio::PluginValueButton*>(find(find, reopened, "pedal-patch-source"));
        const auto* reopenedStyle = dynamic_cast<studio::PluginValueButton*>(find(find, reopened, "pedal-patch-style"));
        if (!reopenedSearch || reopenedSearch->getText() != "fixture saved" || !reopenedSource ||
            reopenedSource->getSelectedId() != 3 || !reopenedStyle ||
            reopenedStyle->getSelectedId() != 2 || reopenedStyle->isEnabled()) return 1525;
    }
    return 0;
}
}
