#include "../../Editor/Editor.h"
#include "../../../Inserts/GuitarPedalboard/GuitarPedalboard.h"
#include "../../TrackPatchBrowser.h"
#include "FindSettingsControl.h"

namespace studio::app
{
bool Editor::testArrangerPedalboard()
{
    const auto board = std::make_unique<GuitarPedalboard>();
    board->prepareToPlay(session.sampleRate(), PluginRuntime::blockSize);
    const std::unique_ptr<juce::AudioProcessorEditor> editor(board->createEditor());
    if (!editor) return false;
    editor->setVisible(true);
    const auto* openPatch = findSettingsControl<juce::TextButton>(*editor, tr("Open patch..."));
    const auto* savePatch = findSettingsControl<juce::TextButton>(*editor, tr("Save patch..."));
    if (!openPatch || !savePatch || !openPatch->isVisible() || !savePatch->isVisible()) return false;
    const auto clickSwitch = [](juce::Slider& control, int x, int y) {
        const juce::Point<float> point(static_cast<float>(x), static_cast<float>(y));
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent press(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &control, &control, now, point, now, 1, false);
        static_cast<juce::Component&>(control).mouseDown(press);
        static_cast<juce::Component&>(control).mouseUp(press);
    };
    auto* gateMode = findSettingsControl<juce::Slider>(*editor, tr("Mode"));
    if (!gateMode || gateMode->getSliderStyle() != juce::Slider::LinearHorizontal ||
        gateMode->getValue() != 0 || gateMode->getTextFromValue(1) != tr("Mute")) return false;
    clickSwitch(*gateMode, 2, 5);
    if (gateMode->getValue() != 1) return false;
    clickSwitch(*gateMode, gateMode->getWidth() - 2, gateMode->getHeight() - 3);
    if (gateMode->getValue() != 0) return false;
    const auto serialEditorHeight = editor->getHeight();
    int visibleChildren = 0;
    for (auto* child : editor->getChildren())
        if (child->isVisible())
        {
            ++visibleChildren;
            if (child->getBounds().isEmpty() || !editor->getLocalBounds().contains(child->getBounds())) return false;
        }
    if (visibleChildren <= 8) return false;
    auto* viewport = findSettingsControl<juce::Viewport>(*editor);
    auto* tiles = viewport ? viewport->getViewedComponent() : nullptr;
    if (!tiles) return false;
    auto* categories = findSettingsControl<juce::TabbedButtonBar>(*editor);
    if (!categories || categories->getNumTabs() != 8 || categories->getCurrentTabName() != tr("Overdrive") ||
        !categories->getTabNames().contains(tr("Favorites"))) return false;
    const auto showCategory = [&](const char* label) {
        categories->setCurrentTabIndex(categories->getTabNames().indexOf(tr(label)));
    };
    showCategory("Distortion & fuzz");
    auto* source = dynamic_cast<juce::Button*>(tiles->findChildWithID("pedal-palette-11"));
    auto* slot = dynamic_cast<juce::Button*>(editor->findChildWithID("pedal-slot-7"));
    if (!source || !source->isVisible() || !slot || !source->onClick || !slot->onClick) return false;
    auto* target = dynamic_cast<juce::DragAndDropTarget*>(editor.get());
    const juce::DragAndDropTarget::SourceDetails drag(11, source, slot->getBounds().getCentre());
    if (!target || !target->isInterestedInDragSource(drag) || !editor->getWantsKeyboardFocus()) return false;
    const auto command = juce::ModifierKeys::commandModifier;
    const juce::KeyPress undoPedal('Z', command, 0);
    const juce::KeyPress redoPedal('Z', command | juce::ModifierKeys::shiftModifier, 0);
    const auto beforeDrop = board->capturePatch();
    target->itemDropped(drag);
    const auto afterDrop = board->capturePatch();
    if (beforeDrop == afterDrop || !editor->keyPressed(undoPedal) || board->capturePatch() != beforeDrop ||
        !editor->keyPressed(redoPedal) || board->capturePatch() != afterDrop) return false;
    source->onClick();
    slot->onClick();
    if (!slot->getTitle().contains(tr(GuitarPedalboard::names[static_cast<size_t>(PedalType::hyperFuzz)]))) return false;
    showCategory("Dynamics");
    auto* compressor = dynamic_cast<juce::Button*>(tiles->findChildWithID("pedal-palette-17"));
    auto* compressorSlot = dynamic_cast<juce::Button*>(editor->findChildWithID("pedal-slot-8"));
    if (!compressor || !compressor->isVisible() || source->isVisible() || !compressorSlot ||
        !compressor->onClick || !compressorSlot->onClick) return false;
    compressor->onClick();
    compressorSlot->onClick();
    auto* mode = findSettingsControl<juce::Slider>(*editor, tr("Compressor mode"));
    if (!mode || mode->getMaximum() != 3 || mode->getValue() != 0) return false;
    if (compressorSlot->getHeight() != 260 || compressorSlot->getWidth() <= 0 || compressorSlot->getWidth() > 134 ||
        2 * (compressor->getHeight() - 4) != compressorSlot->getHeight() ||
        (editor->getWidth() == 1748 && 2 * (compressor->getWidth() - 10) != compressorSlot->getWidth()) ||
        editor->getLocalArea(mode->getParentComponent(), mode->getParentComponent()->getLocalBounds()) != compressorSlot->getBounds() ||
        std::abs(editor->getLocalArea(mode, mode->getLocalBounds().toFloat()).getHeight() - 1.25f * mode->getHeight()) > 0.1f)
        return false;
    const auto modePosition = editor->getLocalPoint(mode, mode->getLocalBounds().getCentre());
    auto* hit = editor->getComponentAt(modePosition);
    if (hit != mode && !mode->isParentOf(hit)) return false;
    const auto beforeMode = board->capturePatch();
    mode->setValue(2, juce::sendNotificationSync);
    if (mode->getTextFromValue(mode->getValue()) != tr("Snap Comp")) return false;
    const auto afterMode = board->capturePatch();
    if (!editor->keyPressed(undoPedal) || board->capturePatch() != beforeMode ||
        !editor->keyPressed(redoPedal) || board->capturePatch() != afterMode) return false;
    const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_SCREENSHOT", {});
    const auto savePreview = [&](const juce::File& destination) {
        if (destination.getParentDirectory().createDirectory().failed()) return false;
        auto output = destination.createOutputStream();
        return output && output->setPosition(0) && output->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *output);
    };
    if (juce::File::isAbsolutePath(capture) && !savePreview(juce::File(capture))) return false;
    showCategory("Overdrive");
    if (categories->getCurrentTabName() != tr("Overdrive") || compressor->isVisible()) return false;
    for (int effect = 25; effect <= 30; ++effect)
    {
        if (effect == 29) showCategory("Distortion & fuzz");
        auto* miniature = dynamic_cast<juce::Button*>(tiles->findChildWithID("pedal-palette-" + juce::String(effect)));
        auto* destination = dynamic_cast<juce::Button*>(editor->findChildWithID("pedal-slot-" + juce::String(effect - 23)));
        if (!miniature || !miniature->isVisible() || !miniature->onClick || !destination || !destination->onClick) return false;
        miniature->onClick();
        destination->onClick();
        if (!destination->getTitle().contains(miniature->getTitle())) return false;
    }
    showCategory("Overdrive");
    auto* clipping = findSettingsControl<juce::Slider>(*editor, tr("Clipping"));
    if (!clipping || clipping->getMaximum() != 2 || clipping->getValue() != 0 ||
        // Pedals use slide switches. Only the board-wide Performance panel has menus.
        std::any_of(editor->getChildren().begin(), editor->getChildren().end(), [](juce::Component* child) {
            return child->getComponentID() != "pedal-performance" && findSettingsControl<juce::ComboBox>(*child) != nullptr;
        })) return false;
    clipping->setValue(2, juce::sendNotificationSync);
    if (clipping->getTextFromValue(clipping->getValue()) != tr("Asymmetric")) return false;
    if (juce::File::isAbsolutePath(capture))
        if (!savePreview(juce::File(capture).getSiblingFile("Drive Library.png"))) return false;
    const auto placePedal = [&](int type, int cell) {
        auto* tile = dynamic_cast<juce::Button*>(tiles->findChildWithID("pedal-palette-" + juce::String(type)));
        auto* cellTarget = dynamic_cast<juce::Button*>(editor->findChildWithID("pedal-slot-" + juce::String(cell)));
        if (!tile || !tile->isVisible() || !tile->onClick || !cellTarget || !cellTarget->isVisible() || !cellTarget->onClick)
            return false;
        tile->onClick();
        cellTarget->onClick();
        return cellTarget->getTitle().contains(tile->getTitle());
    };
    showCategory("Modulation");
    if (!placePedal(19, 9)) return false;
    const auto* saturation = findSettingsControl<juce::Slider>(*editor, tr("Saturation"));
    const auto* stages = findSettingsControl<juce::Slider>(*editor, tr("Stages"));
    if (!saturation || !stages || !saturation->getParentComponent() || !stages->getParentComponent()) return false;
    auto& daybreakPedal = *saturation->getParentComponent();
    auto& phaserPedal = *stages->getParentComponent();
    auto* details = findSettingsControl<juce::TextButton>(phaserPedal, tr("Details"));
    if (!details || stages->isVisible()) return false;
    details->setToggleState(true, juce::sendNotificationSync);
    if (!stages->isVisible()) return false;
    for (const auto& [driveName, phaserName] : {std::pair{"Level", "Rate"}, std::pair{"Drive", "Depth"},
                                              std::pair{"Bass", "Feedback"}, std::pair{"Treble", "Mix"}})
    {
        const auto* driveKnob = findSettingsControl<juce::Slider>(daybreakPedal, tr(driveName));
        const auto* phaserKnob = findSettingsControl<juce::Slider>(phaserPedal, tr(phaserName));
        if (!driveKnob || !phaserKnob || driveKnob->getBounds() != phaserKnob->getBounds()) return false;
    }
    const auto* bass = findSettingsControl<juce::Slider>(daybreakPedal, tr("Bass"));
    const auto* rate = findSettingsControl<juce::Slider>(phaserPedal, tr("Rate"));
    const auto* sweep = findSettingsControl<juce::Slider>(phaserPedal, tr("Sweep"));
    if (saturation->getX() != bass->getX() || saturation->getY() - bass->getY() != bass->getY() - rate->getY() ||
        !sweep || !sweep->isVisible() || stages->getBounds().intersects(sweep->getBounds()) ||
        stages->getBounds().getUnion(sweep->getBounds()) != clipping->getBounds()) return false;
    showCategory("Utility");
    if (!placePedal(31, 1) || !placePedal(32, 8)) return false;
    if (!placePedal(0, 1) || editor->getHeight() != serialEditorHeight || !placePedal(31, 1)) return false;
    constexpr int lowerRow = 12;
    showCategory("Dynamics");
    if (!placePedal(17, lowerRow + 2)) return false;
    showCategory("Modulation");
    if (!placePedal(18, lowerRow + 3)) return false;
    showCategory("Distortion & fuzz");
    if (!placePedal(8, lowerRow + 4)) return false;
    showCategory("Pitch");
    if (!placePedal(21, lowerRow + 5)) return false;
    showCategory("Utility");
    if (!placePedal(0, lowerRow + 6)) return false;
    showCategory("Delay & reverb");
    if (!placePedal(6, lowerRow + 7) || !placePedal(5, 9)) return false;
    showCategory("Utility");
    const auto* upper = editor->findChildWithID("pedal-slot-2");
    const auto* lower = editor->findChildWithID("pedal-slot-" + juce::String(lowerRow + 2));
    const auto* serial = editor->findChildWithID("pedal-slot-9");
    const auto* splitSlot = editor->findChildWithID("pedal-slot-1");
    const auto* mixerSlot = editor->findChildWithID("pedal-slot-8");
    const auto* closed = editor->findChildWithID("pedal-slot-" + juce::String(lowerRow + 9));
    auto* muteA = findSettingsControl<juce::Slider>(*editor, tr("Mute A"));
    const auto* muteB = findSettingsControl<juce::Slider>(*editor, tr("Mute B"));
    const std::array matchingCells {lower, serial, splitSlot, mixerSlot};
    if (!upper || !lower || !serial || !splitSlot || !mixerSlot || !closed || !upper->isVisible() ||
        !lower->isVisible() || closed->isVisible() || upper->getHeight() != compressorSlot->getHeight() ||
        lower->getY() - upper->getBottom() != SettingsPanel::padding || editor->getHeight() <= serialEditorHeight ||
        !std::all_of(matchingCells.begin(), matchingCells.end(),
            [upper](const auto* cell) { return cell->getLocalBounds() == upper->getLocalBounds(); }) ||
        serial->getBounds().getCentreY() != splitSlot->getBounds().getCentreY() ||
        serial->getBounds().getCentreY() != mixerSlot->getBounds().getCentreY() ||
        !findSettingsControl<juce::Slider>(*editor, tr("Split mode")) ||
        !muteA || !muteB || muteA->getMaximum() != 1 || muteB->getMaximum() != 1 ||
        muteA->getPositionOfValue(1) - muteA->getPositionOfValue(0) != 11 ||
        muteB->getPositionOfValue(1) - muteB->getPositionOfValue(0) != 11) return false;
    const auto mixerMute = [&] {
        for (int i = 0; i < board->getParameters().size(); ++i)
            if (const auto* parameter = board->getHostedParameter(i); parameter && parameter->getParameterID() == "32-a-mute")
                return parameter->getValue();
        return -1.0f;
    };
    if (muteA->getValue() != 1 || muteA->getTextFromValue(1) != tr("Open") ||
        muteA->getTextFromValue(0) != tr("Muted") || mixerMute() != 0) return false;
    clickSwitch(*muteA, muteA->getWidth() - 2, 5);
    if (muteA->getValue() != 0 || mixerMute() != 1) return false;
    clickSwitch(*muteA, 2, muteA->getHeight() - 3);
    if (muteA->getValue() != 1 || mixerMute() != 0) return false;
    if (juce::File::isAbsolutePath(capture))
        if (!savePreview(juce::File(capture).getSiblingFile("Split Pedalboard.png"))) return false;
    showCategory("Delay & reverb");
    auto* holdTile = findSettingsControl<juce::Button>(*tiles, tr("Chord Hold"));
    auto* holdSlot = dynamic_cast<juce::Button*>(editor->findChildWithID("pedal-slot-0"));
    if (!holdTile || !holdTile->isVisible() || !holdTile->onClick || !holdSlot || !holdSlot->onClick) return false;
    holdTile->onClick();
    holdSlot->onClick();
    auto* holdMode = findSettingsControl<juce::Slider>(*editor, tr("Hold mode"));
    if (!holdMode || !holdMode->getParentComponent()) return false;
    auto* holdSwitch = findSettingsControl<juce::Button>(*holdMode->getParentComponent(), tr("Chord Hold"));
    if (!holdSwitch || holdSwitch->getToggleState()) return false;
    holdMode->setValue(1, juce::sendNotificationSync);
    holdSwitch->setState(juce::Button::buttonDown);
    if (!holdSwitch->getToggleState()) return false;
    holdSwitch->setState(juce::Button::buttonNormal);
    if (holdSwitch->getToggleState()) return false;
    const auto openBrowser = [&]() -> juce::DialogWindow* {
        auto* button = findSettingsControl<juce::TextButton>(*editor, tr("Patches..."));
        if (!button || !button->onClick) return nullptr;
        button->onClick();
        for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
            if (auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::TopLevelWindow::getTopLevelWindow(i));
                dialog && dialog->isVisible() && dynamic_cast<PedalboardPatchBrowser*>(dialog->getContentComponent()))
                return dialog;
        return nullptr;
    };
    const auto original = board->capturePatch();
    auto* patches = openBrowser();
    if (!patches) return false;
    auto* patchList = findSettingsControl<juce::ListBox>(*patches, tr("Pedalboard patches"));
    auto* cancelPatch = findSettingsControl<juce::TextButton>(*patches, tr("Cancel"));
    if (!patchList || !cancelPatch || patchList->getSelectedRow() != 0 || !patches->isVisible() ||
        board->capturePatch() == original) return false;
    cancelPatch->onClick();
    if (patches->isVisible() || board->capturePatch() != original) return false;
    patches = openBrowser();
    if (!patches) return false;
    patchList = findSettingsControl<juce::ListBox>(*patches, tr("Pedalboard patches"));
    auto* usePatch = findSettingsControl<juce::TextButton>(*patches, tr("Use"));
    if (!patchList || !usePatch || !usePatch->isEnabled()) return false;
    patchList->selectRow(1);
    const auto previewed = board->capturePatch();
    if (previewed == original || !usePatch->isEnabled()) return false;
    usePatch->onClick();
    if (patches->isVisible() || board->capturePatch() != previewed) return false;
    if (!editor->keyPressed(undoPedal) || board->capturePatch() != original ||
        !editor->keyPressed(juce::KeyPress('Y', command, 0)) || board->capturePatch() != previewed) return false;
    if (juce::File::isAbsolutePath(capture))
    {
        TrackPatchBrowser browser(false, {});
        browser.replace(scanTrackPatches({}));
        const auto file = juce::File(capture).getSiblingFile("Track patches.png");
        auto output = file.createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(browser.createComponentSnapshot(browser.getLocalBounds()), *output))
            return false;
    }
    return true;
}
}
