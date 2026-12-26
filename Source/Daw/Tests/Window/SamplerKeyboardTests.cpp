#include "../../Editor/Editor.h"
#include "DispatchWindowMessages.h"

#include "ShortDialogChecks.h"

namespace studio::app
{
bool Editor::testSamplerKeyboardWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* detail) {
        std::fprintf(stderr, "Sampler keyboard map: %s\n", detail);
        return false;
    };
    const juce::TemporaryFile temporary(".sampler-zones");
    const auto fixtures = temporary.getFile();
    const auto low = fixtures.getChildFile("Zulu bass.wav");
    const auto high = fixtures.getChildFile("Amber lead.wav");
    const juce::ScopeGuard cleanUp{[&] {
        low.deleteFile();
        high.deleteFile();
        fixtures.deleteFile();
    }};
    const auto makeSample = [](const juce::File& file, int note) {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000)
                                           .withNumChannels(1).withBitsPerSample(24));
        constexpr int frames = 28800;
        const auto frequency = juce::MidiMessage::getMidiNoteInHertz(note);
        juce::AudioBuffer<float> samples(1, frames);
        auto* data = samples.getWritePointer(0);
        for (int i = 0; i < frames; ++i)
            data[i] = static_cast<float>(0.34 * std::sin(juce::MathConstants<double>::twoPi * frequency * i / 48000));
        return writer && writer->writeFromAudioSampleBuffer(samples, 0, frames) && writer->flush();
    };
    if (fixtures.createDirectory().failed() || !makeSample(low, 48) || !makeSample(high, 72))
        return fail("could not create the audio fixtures");

    const auto opening = session.arrangement();
    const auto row = session.addTrack({}, true);
    if (row < 0) return fail("could not create an instrument track");
    midiEdited();
    selectTrack(row);
    const auto revision = session.revision();
    const juce::StringArray files {low.getFullPathName(), high.getFullPathName()};
    const auto find = [](auto&& self, juce::Component& item, const char* id) -> juce::Component* {
        if (item.getComponentID() == id) return &item;
        for (auto* child : item.getChildren())
            if (auto* found = self(self, *child, id)) return found;
        return nullptr;
    };
    const auto control = [&](const char* id) -> juce::Component* {
        return samplerWindow && samplerWindow->getContentComponent() ?
            find(find, *samplerWindow->getContentComponent(), id) : nullptr;
    };
    const auto ready = [&] {
        auto* button = control("sampler-zones-apply");
        return samplerWindow && samplerWindow->isShowing() && button && button->isEnabled();
    };
    runCommand(trackSampler);
    auto* original = samplerWindow ? dynamic_cast<juce::FileDragAndDropTarget*>(samplerWindow->getContentComponent()) : nullptr;
    if (!original || !original->isInterestedInFileDrag(files)) return fail("Sampler did not accept multiple audio files");
    original->filesDropped(files, 0, 0);
    if (!dispatchWindowMessagesUntil(ready)) return fail("dropping files in Sampler did not load a keyboard map");
    auto* cancel = dynamic_cast<juce::TextButton*>(control("sampler-zones-cancel"));
    if (!cancel) return fail("the map Cancel button is missing");
    cancel->onClick();
    if (samplerWindow->isShowing() || session.revision() != revision || session.arrangement().tracks.back().sampleInstrument)
        return fail("Cancel changed the track");

    const auto target = getLocalPoint(&timeline, juce::Point<int>{timeline.xAt(0.1), timeline.trackTop(row) + timeline.trackHeight(row) / 2});
    if (!viewport.getLocalBounds().contains(viewport.getLocalPoint(this, target)))
        return fail("the instrument drop target is not visible");
    filesDropped(files, target.x, target.y);
    if (!dispatchWindowMessagesUntil(ready)) return fail("dropping files onto the MIDI track did not load a keyboard map");

    auto* map = control("sampler-zone-map");
    auto* choice = dynamic_cast<juce::ComboBox*>(control("sampler-zone-choice"));
    auto* upper = dynamic_cast<juce::Slider*>(control("sampler-zone-high"));
    auto* root = dynamic_cast<juce::Slider*>(control("sampler-zone-root"));
    auto* trim = dynamic_cast<juce::Slider*>(control("sampler-zone-in"));
    auto* preview = dynamic_cast<juce::TextButton*>(control("sampler-zone-preview"));
    auto* apply = dynamic_cast<juce::TextButton*>(control("sampler-zones-apply"));
    cancel = dynamic_cast<juce::TextButton*>(control("sampler-zones-cancel"));
    if (!map || !choice || !upper || !root || !trim || !preview || !apply || !cancel ||
        choice->getNumItems() != 2 || !choice->getItemText(0).contains("Zulu bass") ||
        !choice->getItemText(1).contains("Amber lead") || upper->getValue() != 63 || root->getValue() != 48)
        return fail("the file order, default edge or inferred root changed");

    const auto time = juce::Time::getCurrentTime();
    const auto mapWidth = static_cast<float>(map->getWidth());
    const auto origin = juce::Point<float>{mapWidth * 0.5f, 10.0f};
    const auto end = juce::Point<float>{mapWidth * 70.0f / 128.0f, 10.0f};
    const auto gesture = [&](juce::Point<float> at, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier,
                                0, 0, 0, 0, 0, map, map, time, origin, time, 1, dragged);
    };
    map->mouseDown(gesture(origin, false));
    map->mouseDrag(gesture(end, true));
    map->mouseUp(gesture(end, true));
    if (upper->getValue() != 69) return fail("dragging the keyboard edge did not resize the zone");
    auto* lower = dynamic_cast<juce::Slider*>(control("sampler-zone-low"));
    const auto format = [](int note) { return juce::MidiMessage::getMidiNoteName(note, true, true, 4); };
    if (!lower || lower->getTextFromValue(lower->getValue()) != format(0) ||
        upper->getTextFromValue(upper->getValue()) != format(69) ||
        lower->getValueFromText(format(0)) != 0 || upper->getValueFromText("69") != 69 ||
        root->getValueFromText("not a note") != root->getValue())
        return fail("the note fields did not format and parse the keyboard pitches consistently");
    if (root->getValueFromText(format(50).toLowerCase()) != 50)
        return fail("the root note field did not accept a note name");
    root->showTextBox();
    juce::TextEditor* rootEditor = nullptr;
    for (auto* child : root->getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child))
            rootEditor = label->getCurrentTextEditor();
    if (!rootEditor) return fail("the root note value box did not open");
    rootEditor->setText("50", false);
    root->hideTextBox(false);
    if (root->getValue() != 50 || root->getTextFromValue(root->getValue()) != format(50) ||
        root->getX() != choice->getX())
        return fail("the root note entry or note field alignment changed");
    const auto* load = control("sampler-zone-load");
    const auto* relink = control("sampler-zone-relink");
    if (!load || !relink || load->getX() != choice->getX() || load->getHeight() != SettingsPanel::rowHeight ||
        relink->getX() - load->getRight() != SettingsPanel::padding || relink->getY() != load->getY())
        return fail("zone actions did not start at the field column");
    const auto rail = root->createComponentSnapshot(root->getLocalBounds());
    if (!rail.isValid() || rail.getPixelAt(0, rail.getHeight() / 2).isTransparent())
        return fail("the rendered note rail did not align with the zone choice");
    if (!checkShortDialog(*samplerWindow->getContentComponent(), "Sampler Keyboard Map")) return fail("short display keyboard workflow");
    trim->setValue(0.09, juce::sendNotificationSync);
    choice->setSelectedId(2, juce::sendNotificationSync);
    if (root->getValue() != 72 || trim->getValue() != 0)
        return fail("changing the first zone changed the second zone's root or trim");
    choice->setSelectedId(1, juce::sendNotificationSync);
    if (root->getValue() != 50 || !juce::approximatelyEqual(trim->getValue(), 0.09))
        return fail("reselecting the first zone did not restore its draft");
    preview->onClick();
    if (!dispatchWindowMessagesUntil([&] { return session.isPreviewingAudio(); }) || session.revision() != revision)
        return fail("preview did not play or unexpectedly committed the map");

    const auto* content = samplerWindow->getContentComponent();
    const auto primary = apply->getBounds(), secondaryButton = cancel->getBounds();
    const auto mapInView = content->getLocalArea(map, map->getLocalBounds());
    if (primary.getWidth() != settingsButtonWidth || primary.getHeight() != settingsFooterHeight ||
        secondaryButton.getWidth() != primary.getWidth() || secondaryButton.getHeight() != primary.getHeight() ||
        secondaryButton.getY() != primary.getY() || primary.getX() - secondaryButton.getRight() != SettingsPanel::padding ||
        content->getWidth() - primary.getRight() != SettingsPanel::padding ||
        content->getHeight() - primary.getBottom() != SettingsPanel::padding ||
        !content->getLocalBounds().contains(mapInView) || mapInView.getWidth() < 550 || mapInView.getHeight() != 61)
        return fail("map or footer bounds clipped the rendered controls");
    const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_SAMPLER_ZONES_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(screenshot))
    {
        const juce::File output(screenshot);
        if (output.createDirectory().failed()) return fail("could not create the screenshot directory");
        auto stream = output.getChildFile("sampler-keyboard-map.png").createOutputStream();
        auto* view = samplerWindow->getContentComponent();
        if (!stream || !stream->setPosition(0) || !stream->truncate().wasOk() ||
            !juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *stream))
            return fail("could not capture the rendered keyboard map");
        std::fprintf(stderr, "Sampler map: %dx%d, footer %dx%d, gap %dpx\n",
                     mapInView.getWidth(), mapInView.getHeight(), primary.getWidth(), primary.getHeight(),
                     primary.getX() - secondaryButton.getRight());
    }

    apply->onClick();
    const auto sample = session.arrangement().tracks.back().sampleInstrument;
    if (samplerWindow->isShowing() || !sample || !sample->keyboard || sample->keyboard->zones[0].high != 69 ||
        sample->keyboard->zones[0].root != 50 || !juce::approximatelyEqual(sample->keyboard->zones[0].in, 0.09))
        return fail("Apply did not commit the dragged boundary, root and trim");
    runCommand(editUndo);
    if (session.arrangement().tracks.back().sampleInstrument)
        return fail("one Undo did not restore the unassigned track");
    runCommand(editRedo);
    if (session.arrangement().tracks.back().sampleInstrument != sample)
        return fail("Redo did not restore the map");
    runCommand(trackSampler);
    if (!ready() || !control("sampler-zone-map"))
        return fail("reopening the Sampler did not show the committed map");
    auto* reopenedRoot = dynamic_cast<juce::Slider*>(control("sampler-zone-root"));
    if (!reopenedRoot || reopenedRoot->getValue() != 50 ||
        reopenedRoot->getTextFromValue(reopenedRoot->getValue()) != format(50))
        return fail("the committed root did not reopen with the same note name");
    samplerWindow.reset();
    if (!session.undo() || !session.undo() || session.snapshot() != opening.clips ||
        session.arrangement().tracks.size() != opening.tracks.size())
        return fail("could not restore the opening project");
    timeline.select(0, 0);
    midiEdited();
   #endif
    return true;
}
}
