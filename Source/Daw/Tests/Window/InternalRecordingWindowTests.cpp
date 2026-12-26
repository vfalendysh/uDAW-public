#include "../../Editor/Editor.h"
#include "../../TrackSettings.h"
#include "DispatchWindowMessages.h"
#include "FindSettingsControl.h"
#include <cstdio>

namespace studio::app
{
bool Editor::testInternalRecordingWindow()
{
    const auto fail = [](const char* stage) {
        std::fprintf(stderr, "Internal recording window: %s failed.\n", stage);
        return false;
    };
    const auto bus = session.addTrack({}, false, true, false, 0, false, false, "Print bus");
    const auto row = session.addTrack({}, false, false, false, 0, false, false, "Print destination");
    if (bus < 0 || row < 0) return fail("fixture tracks");
    const auto project = session.arrangement();
    const auto source = project.tracks[static_cast<size_t>(bus)].id;
    const auto id = project.tracks[static_cast<size_t>(row)].id;
    const juce::ScopeGuard cleanup{[&] {
        if (settingsWindow && settingsWindow->isCurrentlyModal()) settingsWindow->exitModalState(0);
        session.removeTrack(row);
        session.removeTrack(bus);
        midiEdited();
    }};
    midiEdited();
    showTrackSettings(row);
    if (!settingsWindow || !settingsWindow->getContentComponent()) return fail("open Track Settings");
    if (settingsWindow->getName() != "Track Settings") return fail("English Track Settings window caption");
    auto& form = *settingsWindow->getContentComponent();
    auto* tabs = findSettingsControl<juce::TabbedComponent>(form);
    if (!tabs || tabs->getTabNames().indexOf(tr("Recording Input")) != 1 ||
        findSettingsControl<juce::ComboBox>(form, tr("Recording mode"))) return fail("separate recording page");
    auto* strip = findSettingsControl<TrackHeader>(form);
    juce::Label* inputStatus = nullptr;
    if (strip)
        for (auto* child : strip->getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child); label && label->getText() == tr("Input"))
                inputStatus = label;
    if (!inputStatus || inputStatus->findColour(juce::Label::textColourId) != inputStatusColour(false, false))
        return fail("unassigned input status");
    tabs->setCurrentTabIndex(1);
    auto* device = findSettingsControl<juce::ComboBox>(form, tr("Input device"));
    auto* mode = findSettingsControl<juce::ComboBox>(form, tr("Recording mode"));
    auto* offset = findSettingsControl<juce::Slider>(form, tr("Recording offset"));
    auto* ok = findSettingsControl<juce::TextButton>(form, tr("OK"));
    auto* inputEffect = findSettingsControl<juce::ComboBox>(form, tr("Input FX"));
    if (!device || !mode || !offset || !ok || !inputEffect || !inputEffect->isEnabled())
        return fail("recording controls");
    int route = 0;
    for (int i = 0; i < device->getNumItems(); ++i)
        if (device->getItemText(i).contains("Print bus")) route = device->getItemId(i);
    if (route < 1 || !device->isItemEnabled(route)) return fail("eligible bus input");
    device->setSelectedId(route, juce::sendNotificationSync);
    mode->setSelectedId(2, juce::sendNotificationSync);
    auto* channel = findSettingsControl<juce::ComboBox>(form, tr("Stereo input"));
    const auto findFormat = [](auto&& self, juce::Component& parent) -> juce::Component* {
        if (parent.getComponentID() == "track-input-format") return &parent;
        for (auto* child : parent.getChildren())
            if (auto* found = self(self, *child)) return found;
        return nullptr;
    };
    auto* format = findFormat(findFormat, form);
    if (inputEffect->isEnabled() ||
        inputStatus->findColour(juce::Label::textColourId) != inputStatusColour(true, false) ||
        !channel || channel->isEnabled() || channel->getText() != tr("Left and right") ||
        !format || !format->isVisible() || session.arrangement().tracks[static_cast<size_t>(row)].monitor)
        return fail("fixed stereo format and capture-only route");
    const auto rows = std::array{mode->getBounds(), device->getBounds(), channel->getBounds(), format->getBounds(), offset->getBounds()};
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].getHeight() != SettingsPanel::rowHeight ||
            (i > 0 && rows[i].getY() - rows[i - 1].getBottom() != SettingsPanel::padding))
            return fail("24 px rows and 12 px gaps");
    const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_INTERNAL_RECORDING_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(screenshot))
    {
        const juce::File directory(screenshot);
        if (directory.createDirectory().failed()) return fail("screenshot folder");
        auto output = directory.getChildFile("internal-recording.png").createOutputStream();
        std::fprintf(stderr, "Internal recording geometry: Track Settings %s, device %s, fixed channel %s, tap %s, offset %s\n",
                     form.getLocalBounds().toString().toRawUTF8(), rows[1].toString().toRawUTF8(), rows[2].toString().toRawUTF8(),
                     rows[3].toString().toRawUTF8(), rows[4].toString().toRawUTF8());
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(form.createComponentSnapshot(form.getLocalBounds()), *output))
            return fail("rendered settings screenshot");
    }
    tabs->setCurrentTabIndex(0);
    if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_INTERNAL_RECORDING_SCREENSHOTS", {});
        juce::File::isAbsolutePath(path))
    {
        const auto capture = [&](const char* filename) {
            auto output = juce::File(path).getChildFile(filename).createOutputStream();
            return output && output->setPosition(0) && output->truncate().wasOk() &&
                juce::PNGImageFormat().writeImageToStream(form.createComponentSnapshot(form.getLocalBounds()), *output);
        };
        if (!capture("track-general.png")) return fail("rendered general page");
    }
    tabs->setCurrentTabIndex(1);
    if (device->getSelectedId() != route || mode->getSelectedId() != 2) return fail("preserve draft across tabs");
    ok->onClick();
    const auto assigned = session.arrangement().tracks[static_cast<size_t>(row)];
    if (assigned.id != id || assigned.internalInputSource != source || !assigned.stereoInput || assigned.monitor ||
        !session.undo() || session.arrangement().tracks[static_cast<size_t>(row)].hasInternalInput() ||
        !session.redo() || session.arrangement().tracks[static_cast<size_t>(row)].internalInputSource != source)
        return fail("apply and one-step history");
    const auto closes = [&] { return dispatchWindowMessagesUntil([&] { return settingsWindow == nullptr; }); };
    if (!closes()) return fail("OK closes Track Settings");
    for (const auto useEscape : {false, true})
    {
        // A tab stores its background at construction. Open a fresh dialog in each palette.
        const juce::ScopedValueSetter palette(interfaceColours, colourPalettes[useEscape ? 6 : 1]);
        showTrackSettings(row);
        if (!settingsWindow || !settingsWindow->getContentComponent()) return fail("reopen Track Settings");
        auto& draft = *settingsWindow->getContentComponent();
        auto* draftTabs = findSettingsControl<juce::TabbedComponent>(draft);
        if (!draftTabs) return fail("reopen recording tab");
        auto* draftStrip = findSettingsControl<TrackHeader>(draft);
        if (!draftStrip) return fail("reopen channel controls");
        bool assignedColour = false;
        for (auto* child : draftStrip->getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child); label && label->getText() == tr("Input"))
                assignedColour = label->findColour(juce::Label::textColourId) == inputStatusColour(true, false);
        if (!assignedColour) return fail("assigned status in current theme");
        if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_INTERNAL_RECORDING_SCREENSHOTS", {});
            juce::File::isAbsolutePath(path))
        {
            const auto filename = useEscape ? "track-general-windows-light.png" : "track-general-ocean-blue.png";
            auto output = juce::File(path).getChildFile(filename).createOutputStream();
            if (!output || !output->setPosition(0) || output->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(draft.createComponentSnapshot(draft.getLocalBounds()), *output))
                return fail("capture assigned status");
        }
        draftTabs->setCurrentTabIndex(1);
        auto* draftMode = findSettingsControl<juce::ComboBox>(draft, tr("Recording mode"));
        auto* cancel = findSettingsControl<juce::TextButton>(draft, tr("Cancel"));
        if (!draftMode || !cancel) return fail("recording draft controls");
        draftMode->setSelectedId(1, juce::sendNotificationSync);
        if (session.arrangement().tracks[static_cast<size_t>(row)].stereoInput)
            return fail("preview mono before dismissing");
        if (useEscape)
        {
            if (!static_cast<juce::Component&>(*settingsWindow).keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)))
                return fail("Escape dismisses Track Settings");
        }
        else cancel->onClick();
        if (!closes() || !session.arrangement().tracks[static_cast<size_t>(row)].stereoInput)
            return fail(useEscape ? "Escape rolls back the draft" : "Cancel rolls back the draft");
    }
    const auto captureFixture = [&](juce::Component& view, const juce::String& filename) {
        if (!juce::File::isAbsolutePath(screenshot)) return true;
        const juce::File directory(screenshot);
        if (directory.createDirectory().failed()) return false;
        auto output = directory.getChildFile(filename).createOutputStream();
        return output && output->setPosition(0) && output->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(view.createComponentSnapshot(view.getLocalBounds()), *output);
    };
    const auto findLabel = [](auto&& find, juce::Component& owner, const juce::String& caption) -> juce::Label* {
        for (auto* child : owner.getChildren())
        {
            if (!child->isVisible()) continue;
            if (auto* label = dynamic_cast<juce::Label*>(child); label && label->getText() == caption)
                return label;
            if (auto* label = find(find, *child, caption)) return label;
        }
        return nullptr;
    };
    const auto relativeLuminance = [](juce::Colour colour) {
        const auto linear = [](double channel) {
            return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(colour.getFloatRed()) + 0.7152 * linear(colour.getFloatGreen()) +
            0.0722 * linear(colour.getFloatBlue());
    };
    constexpr std::array routeProblems {"disabled in Settings", "unavailable"};
    constexpr std::array routeNames {"disabled", "unavailable"};
    for (const auto paletteIndex : {1, 6})
    {
        const juce::ScopedValueSetter palette(interfaceColours, colourPalettes[paletteIndex]);
        const auto themeName = paletteIndex == 1 ? "ocean-blue" : "windows-light";
        for (size_t i = 0; i < routeProblems.size(); ++i)
        {
            Track synthetic;
            synthetic.name = "Synthetic recording track";
            synthetic.inputDevice = "Synthetic recording input";
            TrackInputOptions inputs {{synthetic.inputDevice, synthetic.inputDevice, {}, routeProblems[i], {}},
                                      {"Available", "Available", {"Left", "Right"}, {}, {}}};
            TrackSettings fixture(pluginCatalog, row, synthetic, false, std::move(inputs),
                                  session.sampleRate(), mixerView.channelStripHeight());
            auto* fixtureTabs = findSettingsControl<juce::TabbedComponent>(fixture);
            auto* fixtureStrip = findSettingsControl<TrackHeader>(fixture);
            if (!fixtureTabs || !fixtureStrip) return fail("synthetic recording dialog");
            const auto* caption = findLabel(findLabel, *fixtureStrip, tr("Input"));
            const auto warning = " (" + tr(routeProblems[i]) + ")";
            const auto* routeText = findLabel(findLabel, *fixtureStrip,
                recordingRouteLabel(synthetic.inputDevice) + "  /  Ch 1" + warning);
            if (!caption || !routeText || caption->findColour(juce::Label::textColourId) != inputStatusColour(true, true) ||
                routeText->findColour(juce::Label::textColourId) != inputStatusColour(true, true))
                return fail(routeProblems[i]);
            const auto foreground = relativeLuminance(routeText->findColour(juce::Label::textColourId));
            const auto backdrop = relativeLuminance(background);
            if ((std::max(foreground, backdrop) + 0.05) / (std::min(foreground, backdrop) + 0.05) < 4.5)
                return fail("warning text contrast");
            const auto name = juce::String("track-input-") + routeNames[i] + "-" + themeName;
            if (!captureFixture(fixture, name + "-general.png")) return fail("capture input warning");
            fixtureTabs->setCurrentTabIndex(1);
            auto* input = findSettingsControl<juce::ComboBox>(fixture, tr("Input device"));
            auto* modeChoice = findSettingsControl<juce::ComboBox>(fixture, tr("Recording mode"));
            auto* effectChoice = findSettingsControl<juce::ComboBox>(fixture, tr("Input FX"));
            auto* print = findSettingsControl<juce::ToggleButton>(fixture, tr("Print FX to recording"));
            const auto* channelChoice = findSettingsControl<juce::ComboBox>(fixture, tr("Input channel"));
            if (!input || !input->isEnabled() || input->getSelectedId() == 0 || input->isItemEnabled(input->getSelectedId()) ||
                !modeChoice || modeChoice->isEnabled() || !effectChoice || effectChoice->isEnabled() ||
                !print || print->isEnabled() || print->findColour(juce::ToggleButton::tickDisabledColourId) != secondary ||
                input->findColour(juce::ComboBox::arrowColourId) != text ||
                !channelChoice || channelChoice->isEnabled() || channelChoice->getSelectedId() == 0 ||
                channelChoice->isItemEnabled(channelChoice->getSelectedId()) ||
                !captureFixture(fixture, name + "-recording.png"))
                return fail("selected unavailable route and disabled channel selector");
            input->setSelectedId(3, juce::sendNotificationSync);
            if (!modeChoice->isEnabled() || !channelChoice->isEnabled() || !effectChoice->isEnabled() || print->isEnabled())
                return fail("restore available recording controls");
            effectChoice->setSelectedId(2, juce::sendNotificationSync);
            if (!print->isEnabled()) return fail("enable Print FX with an available effect");
            print->setToggleState(true, juce::sendNotificationSync);
            if (!captureFixture(fixture, name + "-available.png")) return fail("available recording input capture");
        }
    }

    const auto fieldFits = [&](juce::Component& page, const char* labelText) {
        const auto translation = tr(labelText);
        const auto* label = findLabel(findLabel, page, translation);
        const auto* slider = findSettingsControl<juce::Slider>(page, translation);
        if (translation == labelText || !label || !slider || !slider->isVisible()) return false;
        const auto labelBounds = page.getLocalArea(label, label->getLocalBounds());
        const auto sliderBounds = page.getLocalArea(slider, slider->getLocalBounds());
        if (!page.getLocalBounds().contains(labelBounds) || !page.getLocalBounds().contains(sliderBounds) ||
            labelBounds.getHeight() != SettingsPanel::rowHeight || sliderBounds.getHeight() != labelBounds.getHeight() ||
            labelBounds.getY() != sliderBounds.getY() || sliderBounds.getX() - labelBounds.getRight() != SettingsPanel::padding)
            return false;
        const auto area = label->getBorderSize().subtractedFrom(label->getLocalBounds()).toFloat();
        juce::GlyphArrangement full, fitted;
        full.addLineOfText(label->getFont(), translation, 0.0f, 0.0f);
        fitted.addFittedText(label->getFont(), translation, area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                             label->getJustificationType(), 1, label->getMinimumHorizontalScale());
        if (full.getNumGlyphs() != fitted.getNumGlyphs()) return false;
        for (int i = 0; i < full.getNumGlyphs(); ++i)
            if (full.getGlyph(i).getCharacter() != fitted.getGlyph(i).getCharacter()) return false;
        return true;
    };
    const auto originalLanguage = appPreferences.language;
    const juce::ScopeGuard restoreLanguage{[&] { setUiLanguage(originalLanguage); }};
    const juce::ScopedValueSetter translationPalette(interfaceColours, colourPalettes[1]);
    for (const auto language : {"fr", "de", "es", "it", "uk"})
    {
        setUiLanguage(language);
        Track translated;
        translated.name = "Vocal";
        TrackSettings fixture(pluginCatalog, row, translated, false, {}, session.sampleRate(), mixerView.channelStripHeight());
        auto* fixtureTabs = findSettingsControl<juce::TabbedComponent>(fixture);
        if (!fixtureTabs || !fixtureTabs->getCurrentContentComponent() ||
            !fieldFits(*fixtureTabs->getCurrentContentComponent(), "Reverb send") ||
            !captureFixture(fixture, juce::String("track-reverb-send-") + language + ".png"))
        {
            std::fprintf(stderr, "Track Settings Reverb send: %s\n", language);
            return fail("translated Reverb send fits the settings grid");
        }
        fixtureTabs->setCurrentTabIndex(1);
        if (!fixtureTabs->getCurrentContentComponent() ||
            !fieldFits(*fixtureTabs->getCurrentContentComponent(), "Recording offset") ||
            !captureFixture(fixture, juce::String("track-recording-offset-") + language + ".png"))
        {
            std::fprintf(stderr, "Track Settings Recording offset: %s\n", language);
            return fail("translated Recording offset fits the settings grid");
        }
    }
    return true;
}
}
