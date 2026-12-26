#include "../../Editor/Editor.h"
#include "../../ProjectFiles.h"
#include "../../../Shared/Ui/InterfaceTheme.h"
#include "../../../Inserts/CabinetIR/CabinetIR.h"
#include "DispatchWindowMessages.h"
#include "FindSettingsControl.h"
#include <cstdio>

namespace studio::app
{
namespace
{
juce::Component* findDockChild(juce::Component& parent, const juce::String& id)
{
    if (parent.getComponentID() == id) return &parent;
    for (auto* child : parent.getChildren())
        if (auto* found = findDockChild(*child, id)) return found;
    return nullptr;
}

int countVisibleLabels(juce::Component& parent, const juce::String& text)
{
    if (!parent.isVisible()) return 0;
    auto* label = dynamic_cast<juce::Label*>(&parent);
    int count = label && label->getText() == text ? 1 : 0;
    for (auto* child : parent.getChildren())
        count += countVisibleLabels(*child, text);
    return count;
}
}

bool Editor::testDeviceDock(const juce::File& folder)
{
#if JUCE_WINDOWS
    const auto fail = [](const char* step) {
        std::fprintf(stderr, "Device dock: %s failed.\n", step);
        return false;
    };
    const auto first = session.addTrack({}, false, false, false, 0, false, false, "Vocal");
    const auto second = session.addTrack({}, true, false, false, 0, false, false, "Instrument");
    if (first < 0 || second < 0) return fail("fixture tracks");
    const auto initial = session.arrangement();
    auto channel = initial.tracks[static_cast<size_t>(first)];
    const auto stock = PluginRuntime::stockEffects();
    const auto external = PluginRuntime::installedUdawPlugin("uDAW Cabinet IR Loader");
    const auto install = [&](const juce::PluginDescription& description, std::shared_ptr<const juce::MemoryBlock> state = {}) {
        PluginSlot slot{description.name, description.createXml()->toString()};
        slot.savedState = std::move(state);
        juce::String error;
        slot.live = PluginRuntime::load(slot, session.sampleRate(), false, error);
        return slot;
    };
    if (!external || stock.size() < 6) return fail("stock and third-party fixtures");
    CabinetIR cabinet;
    if (cabinet.loadFactory(CabinetIR::Factory::princeton).isNotEmpty())
        return fail("create a factory cabinet impulse response");
    juce::MemoryBlock cabinetState;
    cabinet.getStateInformation(cabinetState);
    juce::XmlElement wrappedCabinetState("VST3PluginState");
    wrappedCabinetState.createNewChildElement("IComponent")->addTextElement(cabinetState.toBase64Encoding());
    auto cabinetFixture = std::make_shared<juce::MemoryBlock>();
    juce::AudioProcessor::copyXmlToBinary(wrappedCabinetState, *cabinetFixture);
    channel.plugins = {install(stock[5]), install(stock[2]), install(*external, cabinetFixture)};
    if (std::any_of(channel.plugins.begin(), channel.plugins.end(), [](const auto& slot) { return !slot.live; }))
        return fail("load fixtures");
    auto instrument = initial.tracks[static_cast<size_t>(second)];
    instrument.plugins = {install(stock[5])};
    if (!instrument.plugins.front().live ||
        !session.setTrackSettings(first, channel) || !session.setTrackSettings(second, instrument))
        return fail("install fixtures");
    const auto track = [&] { return session.arrangement().tracks[static_cast<size_t>(first)]; };
    const auto card = [&](int i) { return findDockChild(effectsRack, "rack-device-" + juce::String(i)); };
    const auto native = [&](int i) -> juce::AudioProcessorEditor* {
        if (auto* slot = card(i))
            return dynamic_cast<juce::AudioProcessorEditor*>(findDockChild(*slot, "stock-device-editor"));
        return nullptr;
    };
    auto* window = getTopLevelComponent();
    const auto openingBounds = window->getBounds();
    const juce::ScopeGuard cleanup{[&] {
        setDeviceDockVisible(false);
        if (computerKeyboard.isVisible()) toggleVirtualKeyboard();
        window->setBounds(openingBounds);
    }};
    window->setBounds(openingBounds.withSize(1380, 920));
    selectTrack(first);
    runCommand(viewDeviceDock);
    if (!checkedCommand(viewDeviceDock) || checkedCommand(viewEffectsRack) || effectsRack.displayedTrack() != channel.id ||
        !native(0) || !native(1) || native(2) || HostedPluginWindow::isOpen(*track().plugins.front().live))
        return fail("open two embedded stock editors and leave the hosted insert in its editor path");
    auto* auditionGain = findSettingsControl<juce::Slider>(*native(0), tr("Gain"));
    auto* threshold = findSettingsControl<juce::Slider>(*native(1), tr("Threshold"));
    auto* release = findSettingsControl<juce::Slider>(*native(1), tr("Release"));
    if (!auditionGain || !threshold || !release || release->getX() <= threshold->getX())
        return fail("stock controls and limiter order");
    for (int i : {0, 1})
    {
        auto* about = findDockChild(*native(i), "plugin-about");
        auto* graph = findSettingsControl<PluginGraph>(*native(i), tr("Input and output levels"));
        if (!about || !about->isVisible() || !about->isEnabled() || !graph ||
            graph->getRight() + SettingsPanel::padding > about->getX())
            return fail("embedded response plot clears About");
    }
    const auto firstBounds = effectsRack.getLocalArea(card(0), card(0)->getLocalBounds());
    const auto secondBounds = effectsRack.getLocalArea(card(1), card(1)->getLocalBounds());
    const auto gainBounds = effectsRack.getLocalArea(auditionGain, auditionGain->getLocalBounds());
    const auto thresholdBounds = effectsRack.getLocalArea(threshold, threshold->getLocalBounds());
    auto* bypass = dynamic_cast<juce::Button*>(card(1)->findChildWithID("rack-device-bypass"));
    if (!bypass) return fail("device bypass control");
    const auto bypassBounds = effectsRack.getLocalArea(bypass, bypass->getLocalBounds());
    if (!effectsRack.getLocalBounds().contains(firstBounds) || !effectsRack.getLocalBounds().contains(secondBounds) ||
        secondBounds.getX() - firstBounds.getRight() != leftPanelPadding || !firstBounds.contains(gainBounds) ||
        !secondBounds.contains(thresholdBounds) || !secondBounds.contains(bypassBounds) ||
        gainBounds.getWidth() < 26 || thresholdBounds.getHeight() < 26 || bypassBounds.getWidth() != channelButtonSize ||
        bypassBounds.getHeight() != channelButtonSize)
        return fail("rendered editor and knob bounds");

    const auto singleTitles = [&] {
        for (int i = 0; i < 2; ++i)
        {
            auto* title = dynamic_cast<juce::Label*>(card(i)->findChildWithID("rack-device-title"));
            if (!title || !title->isVisible() || title->getText().isEmpty()) return false;
            if (auto* editor = native(i))
                for (auto* page : editor->getChildren())
                    for (auto* child : page->getChildren())
                        if (auto* label = dynamic_cast<juce::Label*>(child);
                            label && label->isVisible() &&
                            (label->getText() == title->getText() || label->getText() == tr("Adjust the selected insert.")))
                            return false;
        }
        return true;
    };
    if (!singleTitles() || countVisibleLabels(effectsRack, tr("Device dock") + " \xc2\xb7 Vocal") != 1)
        return fail("stock card headings and dock context");

    const auto screenshots = juce::SystemStats::getEnvironmentVariable("UDAW_DEVICE_DOCK_SCREENSHOTS", {});
    const auto capture = [&](const char* name, juce::Rectangle<int> bounds) {
        if (!juce::File::isAbsolutePath(screenshots)) return true;
        const juce::File directory(screenshots);
        if (directory.createDirectory().failed()) return false;
        auto output = directory.getChildFile(name).createOutputStream();
        return output && output->setPosition(0) && output->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(bounds), *output);
    };
    if (juce::File::isAbsolutePath(screenshots))
        std::fprintf(stderr, "Device dock geometry: dock %s, first %s, second %s, gain %s, threshold %s, bypass %s\n",
                     effectsRack.getBounds().toString().toRawUTF8(), firstBounds.toString().toRawUTF8(),
                     secondBounds.toString().toRawUTF8(), gainBounds.toString().toRawUTF8(),
                     thresholdBounds.toString().toRawUTF8(), bypassBounds.toString().toRawUTF8());
    const auto captureSchemes = [&](const char* dark, const char* light) {
        if (!juce::File::isAbsolutePath(screenshots)) return true;
        const auto opening = interfaceColours;
        const auto apply = [&](const InterfaceColours& palette) {
            const auto previous = interfaceColours;
            interfaceColours = palette;
            refreshThemeColours(effectsRack, previous);
        };
        const juce::ScopeGuard restore{[&] { apply(opening); }};
        apply(colourPalettes[1]);
        if (!capture(dark, effectsRack.getBounds())) return false;
        apply(colourPalettes[6]);
        return capture(light, effectsRack.getBounds());
    };

    const auto gainValue = [&] { return track().plugins.front().live->describeParameters(1).front().value; };
    const auto initialGain = gainValue();
    auto revision = session.revision();
    // The parameter attachment brackets a real drag with host gestures.
    const auto dragDial = [](juce::Slider& dial, float distance) {
        const auto start = dial.getLocalBounds().toFloat().getCentre();
        const auto time = juce::Time::getCurrentTime();
        const juce::MouseEvent down(juce::Desktop::getInstance().getMainMouseSource(), start,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &dial, &dial, time, start, time, 1, false);
        dial.mouseDown(down);
        const auto end = down.withNewPosition(start.translated(0, distance));
        dial.mouseDrag(end);
        dial.mouseUp(end);
    };
    dragDial(*auditionGain, -48.0f);
    if (!dispatchWindowMessagesUntil([&] { return session.revision() > revision; }) || gainValue() <= initialGain)
        return fail("live gain gesture and history");
    const auto editedGain = gainValue();
    const auto editsBeforeLimiter = track().plugins[1].live->captureState();
    revision = session.revision();
    dragDial(*threshold, 48.0f);
    if (!dispatchWindowMessagesUntil([&] { return session.revision() > revision; }) ||
        track().plugins[1].live->captureState() == editsBeforeLimiter)
        return fail("second device gesture");
    const auto editor = juce::Component::SafePointer<juce::AudioProcessorEditor>(native(1));
    bypass->onClick();
    if (!dispatchWindowMessagesUntil([&] { return track().plugins[1].bypassed; }) || editor.getComponent() != native(1))
        return fail("bypass in the retained editor");

    runCommand(editUndo);
    if (track().plugins[1].bypassed) return fail("undo bypass");
    runCommand(editUndo);
    if (track().plugins[1].live->captureState() != editsBeforeLimiter || std::abs(gainValue() - editedGain) > 0.002f)
        return fail("undo only the last gesture");
    runCommand(editUndo);
    if (std::abs(gainValue() - initialGain) > 0.002f) return fail("undo gain gesture");
    runCommand(editRedo);
    if (std::abs(gainValue() - editedGain) > 0.002f) return fail("redo gain gesture");

    auto render = track().plugins.front().live;
    std::array<float, 12> left, right;
    left.fill(0.05f);
    right.fill(0.05f);
    render->process(left.data(), right.data(), static_cast<int>(left.size()), 0, session.sampleRate(), session.arrangement().timing());
    if (left.front() <= 0.06f || left.back() != right.back()) return fail("audio follows the edited gain");

    const auto closeFloating = [&] {
        auto& desktop = juce::Desktop::getInstance();
        for (int i = desktop.getNumComponents(); --i >= 0;)
            if (auto* pluginWindow = dynamic_cast<HostedPluginWindow*>(desktop.getComponent(i)))
                pluginWindow->closeButtonPressed();
        refreshDeviceDock();
    };
    editTrackInsert(first, 0, InsertAction::edit);
    if (!HostedPluginWindow::isOpen(*render) || native(0)) return fail("one editor for a stock runtime");
    closeFloating();
    if (!dispatchWindowMessagesUntil([&] { return native(0) != nullptr; })) return fail("restore the inline stock editor");
    const auto floating = track().plugins[2].live;
    editTrackInsert(first, 2, InsertAction::edit);
    if (!HostedPluginWindow::isOpen(*floating) || native(2)) return fail("third-party floating editor");
    closeFloating();
    if (!dispatchWindowMessagesUntil([&] { return !floating->hasActiveEditor(); })) return fail("close hosted editor");
    const auto savedCabinet = floating->captureState();
    const auto savedCabinetXml = juce::AudioProcessor::getXmlFromBinary(
        savedCabinet.getData(), static_cast<int>(savedCabinet.getSize()));
    const auto* componentState = savedCabinetXml ? savedCabinetXml->getChildByName("IComponent") : nullptr;
    juce::MemoryBlock savedResponse;
    if (!componentState || !savedResponse.fromBase64Encoding(componentState->getAllSubText()) ||
        savedResponse.getSize() < 1024)
        return fail("hosted cabinet retains the impulse response");

    const auto showsResponse = [&] {
        auto* response = card(2)->findChildWithID("rack-cabinet-response");
        if (!response || !response->isShowing() || response->getHeight() < 16 ||
            response->getTitle() != tr(cabinet.loadedName())) return false;
        for (int i = 0; i < 3; ++i)
            if (auto* knob = card(2)->findChildWithID("rack-parameter-" + juce::String(i));
                knob && knob->isVisible() && (knob->getY() < response->getBottom() || knob->getHeight() < 28)) return false;
        return true;
    };
    if (!showsResponse()) return fail("wide cabinet response above grouped controls");
    const auto controls = floating->describeParameters(3);
    const auto binary = std::find_if(controls.begin(), controls.end(), [](const auto& field) { return field.steps == 2; });
    if (binary == controls.end()) return fail("cabinet binary parameter metadata");
    const auto number = juce::String(static_cast<int>(binary - controls.begin()));
    auto* parameterToggle = dynamic_cast<juce::ToggleButton*>(card(2)->findChildWithID("rack-parameter-toggle-" + number));
    auto* bypassDial = card(2)->findChildWithID("rack-parameter-" + number);
    if (!parameterToggle || !parameterToggle->isVisible() || !bypassDial || bypassDial->isVisible())
        return fail("binary cabinet control replaces its dial");
    auto* repeatedState = card(2)->findChildWithID("rack-parameter-value-" + number);
    if (!repeatedState || repeatedState->isVisible() || parameterToggle->getTitle() != binary->name)
        return fail("cabinet bypass has a single named checkbox state");
    const auto hostBypassed = [&] {
        const auto state = floating->describeAutomationParameter(binary->id);
        return state && state->value >= 0.5f;
    };
    const auto openingBypass = hostBypassed();
    const auto bypassChanged = [&] {
        return hostBypassed() != openingBypass && parameterToggle->getToggleState() != openingBypass;
    };
    parameterToggle->triggerClick();
    if (!dispatchWindowMessagesUntil(bypassChanged)) return fail("cabinet bypass button updates host");
    parameterToggle->grabKeyboardFocus();
    if (!dispatchWindowMessagesUntil([&] { return parameterToggle->hasKeyboardFocus(false); }) ||
        !static_cast<juce::Component&>(*parameterToggle).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) ||
        !dispatchWindowMessagesUntil([&] {
            return hostBypassed() == openingBypass && parameterToggle->getToggleState() == openingBypass;
        }))
        return fail("cabinet bypass keyboard updates host");
    if (!floating->setPatchParameter(binary->id, openingBypass ? 0.0f : 1.0f) ||
        !dispatchWindowMessagesUntil(bypassChanged) ||
        !captureSchemes("device-dock-wide.png", "device-dock-wide-light.png"))
        return fail("cabinet bypass follows host and wide capture");
    if (!floating->setPatchParameter(binary->id, openingBypass ? 1.0f : 0.0f))
        return fail("restore cabinet bypass");

    editingViews.push_back(captureEditingView("Docked editing"));
    auto firstEditor = juce::Component::SafePointer<juce::AudioProcessorEditor>(native(0));
    selectMixerChannel(second);
    if (effectsRack.displayedTrack() != instrument.id || firstEditor || render->hasActiveEditor())
        return fail("mixer selection closes old editors");
    runCommand(viewDeviceDock);
    if (effectsRack.isVisible() || !recallEditingView(editingViews.size() - 1) ||
        !effectsRack.docked() || effectsRack.displayedTrack() != instrument.id || !native(0))
        return fail("recall the dock without changing the selected channel");
    selectMixerChannel(-1);
    if (effectsRack.displayedTrack() != session.arrangement().master.id || native(0)) return fail("Master selection");
    selectTrack(first);

    auto longChain = track();
    for (int i = static_cast<int>(longChain.plugins.size()); i < 9; ++i) longChain.plugins.push_back(install(stock[5]));
    if (!session.setTrackSettings(first, longChain)) return fail("long chain fixture");
    updateControls();
    auto* scroll = dynamic_cast<juce::Viewport*>(findDockChild(effectsRack, "device-dock-viewport"));
    auto* last = card(8);
    auto* lastBypass = last ? last->findChildWithID("rack-device-bypass") : nullptr;
    if (!scroll || !lastBypass || scroll->getViewedComponent()->getWidth() <= scroll->getWidth())
        return fail("long chain scrolling");
    lastBypass->grabKeyboardFocus();
    if (!dispatchWindowMessagesUntil([&] { return lastBypass->hasKeyboardFocus(false) && scroll->getViewPositionX() > 0; }))
        return fail("keyboard focus scrolls to the last device");

    for (int height = 480; height <= 900; height += 12)
    {
        window->setBounds(openingBounds.withSize(955, height));
        if (effectsRack.getHeight() >= 174) break;
    }
    scroll->setViewPosition(0, 0);
    if (native(0) || effectsRack.getHeight() < 174 || !card(0) || !card(2) ||
        !card(0)->isShowing() || !card(2)->isShowing() || !singleTitles() || !showsResponse() ||
        !captureSchemes("device-dock-compact.png", "device-dock-compact-light.png"))
        return fail("compact device controls and titles");

    auto* compactThreshold = findSettingsControl<juce::Slider>(*card(1), tr("Threshold"));
    auto* compactRelease = findSettingsControl<juce::Slider>(*card(1), tr("Release"));
    if (!compactThreshold || !compactRelease || compactThreshold->getX() >= compactRelease->getX())
        return fail("compact limiter order");

    window->setBounds(openingBounds.withSize(955, 580));
    runCommand(viewVirtualKeyboard);
    const auto dockBounds = effectsRack.getBounds();
    if (viewport.getHeight() < 75 || dockBounds.getBottom() > computerKeyboard.getY() ||
        !computerKeyboard.isVisible() || native(0))
        return fail("compact window keeps timeline and Virtual Keyboard available");
    scroll->setViewPosition(0, 0);
    if (!singleTitles() || !captureSchemes("device-dock-collapsed.png", "device-dock-collapsed-light.png"))
        return fail("compact headings and screenshots");
    window->setBounds(openingBounds.withSize(1100, 710));
    selectTrack(second);
    {
        auto send = computerKeyboard.send;
        int notes = 0;
        bool keyHeld = false;
        const juce::ScopeGuard restoreKeyboard{[&] {
            computerKeyboard.releaseAll();
            computerKeyboard.testKeyDown = {};
            computerKeyboard.send = std::move(send);
        }};
        computerKeyboard.send = [&](const juce::Uuid& target, int, int velocity) {
            if (target == instrument.id) notes += velocity > 0 ? 1 : -1;
        };
        computerKeyboard.testKeyDown = [&keyHeld](int key) { return key == 'Z' && keyHeld; };
        computerKeyboard.focusKeyboard();
        if (!dispatchWindowMessagesUntil([&] { return computerKeyboard.hasKeyboardFocus(false); }))
            return fail("focus the Virtual Keyboard");
        keyHeld = true;
        if (!computerKeyboard.keyPressed(juce::KeyPress('Z')) || notes != 1)
            return fail("keyboard plays the selected instrument beside the dock");
        effectsRack.closeDock.grabKeyboardFocus();
        if (!dispatchWindowMessagesUntil([&] { return effectsRack.closeDock.hasKeyboardFocus(false); }) || notes != 0)
            return fail("moving focus to the dock releases the keyboard note");
    }
    runCommand(viewVirtualKeyboard);
    selectTrack(first);

    const auto file = folder.getChildFile(projectFiles::manifest);
    ProjectLoadInfo info;
    Session restored;
    if (session.saveProject(file, true, projectView()).isNotEmpty() || restored.openProject(file, &info).isNotEmpty() ||
        !info.view.showDeviceDock || info.view.editingViews.empty() || !info.view.editingViews.back().layout.showDeviceDock)
        return fail("save and reopen the device state and editing views");
    const auto restoredChannel = restored.arrangement().tracks[static_cast<size_t>(first)];
    const auto restoredPlugin = restoredChannel.plugins.front().live;
    if (!restoredPlugin || std::abs(restoredPlugin->describeParameters(1).front().value - editedGain) > 0.002f)
        return fail("reopen the edited parameter");
    if (decodeProjectView(juce::var{}).showDeviceDock) return fail("legacy workspace default");
    return true;
#else
    juce::ignoreUnused(folder);
    return true;
#endif
}
}
