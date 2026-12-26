#include "../../Editor/Editor.h"
#include "../../SamplerPadView.h"
#include "DispatchWindowMessages.h"

#include "ShortDialogChecks.h"

namespace studio::app
{
bool Editor::testSamplerPadWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* detail) {
        std::fprintf(stderr, "Sampler pads window: %s\n", detail);
        return false;
    };
    const auto opening = session.arrangement();
    if (opening.clips.empty() || !opening.clips.front().source)
        return fail("missing timeline audio fixture");
    const juce::TemporaryFile temp(".drum-pads");
    const auto directory = temp.getFile();
    const auto sourceFile = directory.getChildFile("Border hit.wav");
    const auto otherFile = directory.getChildFile("Replacement.wav");
    const juce::ScopeGuard cleanUp{[&] { sourceFile.deleteFile(); otherFile.deleteFile(); directory.deleteFile(); }};
    const auto sampleFile = [](const juce::File& file, double frequency) {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000)
                                              .withNumChannels(1).withBitsPerSample(24));
        juce::AudioBuffer<float> data(1, 19200);
        auto* samples = data.getWritePointer(0);
        for (int i = 0; i < data.getNumSamples(); ++i)
            samples[i] = static_cast<float>(0.65 * std::sin(juce::MathConstants<double>::twoPi * frequency * i / 48000) *
                                           std::exp(-i / 5000.0));
        return writer && writer->writeFromAudioSampleBuffer(data, 0, data.getNumSamples()) && writer->flush();
    };
    if (directory.createDirectory().failed() || !sampleFile(sourceFile, 90) || !sampleFile(otherFile, 250))
        return fail("could not write the two pad fixture files");

    const auto row = session.addTrack({}, true);
    if (row < 0) return fail("could not add an instrument track");
    midiEdited();
    selectTrack(row);
    const auto revision = session.revision();
    if (!enabledCommand(trackDrumPads)) return fail("Drum pads was disabled for the MIDI track");
    runCommand(trackDrumPads);
    auto* view = samplerWindow ? samplerWindow->getContentComponent() : nullptr;
    if (!view || !view->isShowing()) return fail("the normal command did not show the pad editor");
    const auto find = [](auto&& self, juce::Component& item, const char* id) -> juce::Component* {
        if (item.getComponentID() == id) return &item;
        for (auto* child : item.getChildren())
            if (auto* found = self(self, *child, id)) return found;
        return nullptr;
    };
    {
        const auto restoreLanguage = juce::ScopeGuard{[&] { setUiLanguage(appPreferences.language); }};
        for (const auto* language : {"de", "es", "fr", "it", "uk"})
        {
            setUiLanguage(language);
            SamplerPadView translated(std::nullopt);
            const auto checkButton = [&](const juce::String& id, const juce::String& caption) {
                auto* button = dynamic_cast<juce::TextButton*>(find(find, translated, id.toRawUTF8()));
                if (!button || button->getButtonText() != caption || button->getWidth() <= 0) return false;
                const auto font = button->getLookAndFeel().getTextButtonFont(
                    *button, button->getHeight());
                return juce::GlyphArrangement::getStringWidth(font, caption) <= button->getWidth() - 8;
            };
            for (int i = 0; i < 4; ++i)
                if (!checkButton("sampler-pad-bank-" + juce::String(i),
                                 trf("Bank {0}", {juce::String::charToString('A' + i)})))
                    return fail("translated bank tab does not fit");
            if (!checkButton("sampler-pad-load", tr("Load file...")) ||
                !checkButton("sampler-pad-use-clip", tr("Use selected clip")) ||
                !checkButton("sampler-pad-clear", tr("Clear pad")))
                return fail("translated pad action does not fit");
        }
    }
    const auto control = [&](const char* id) { return find(find, *view, id); };
    const auto button = [&](const char* id) { return dynamic_cast<juce::TextButton*>(control(id)); };
    const auto bank = [&](int index) {
        const auto id = "sampler-pad-bank-" + juce::String(index);
        return button(id.toRawUTF8());
    };
    auto* a16 = button("sampler-pad-cell-15");
    auto* b01 = button("sampler-pad-cell-0");
    auto* title = dynamic_cast<juce::Label*>(control("sampler-pad-selected"));
    auto* waveform = control("sampler-pad-waveform");
    auto* gain = dynamic_cast<juce::Slider*>(control("sampler-pad-gain"));
    auto* reverse = dynamic_cast<juce::ToggleButton*>(control("sampler-pad-reverse"));
    auto* choke = dynamic_cast<juce::ComboBox*>(control("sampler-pad-choke"));
    auto* conflict = dynamic_cast<juce::Label*>(control("sampler-pad-conflict"));
    auto* apply = button("sampler-pads-apply");
    auto* cancel = button("sampler-pads-cancel");
    auto* preview = button("sampler-pad-preview");
    if (!a16 || !b01 || !title || !waveform || !gain || !reverse || !choke || !conflict || !apply || !cancel || !preview ||
        !bank(0) || !bank(1) || !bank(2) || !bank(3))
        return fail("required controls are missing");

    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_SAMPLER_PADS_SCREENSHOTS", {});
    const auto capture = [&](const char* name) {
        if (!juce::File::isAbsolutePath(folder)) return true;
        const juce::File output(folder);
        if (output.createDirectory().failed()) return false;
        auto stream = output.getChildFile(name).createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *stream);
    };

    const auto drop = [](juce::Component& target, const juce::File& file) {
        auto* browser = dynamic_cast<juce::FileDragAndDropTarget*>(&target);
        const juce::StringArray paths {file.getFullPathName()};
        if (!browser || !browser->isInterestedInFileDrag(paths)) return false;
        browser->filesDropped(paths, 0, 0);
        return true;
    };
    if (!drop(*a16, sourceFile) || !dispatchWindowMessagesUntil([&] { return a16->getButtonText().contains("Border hit"); }) ||
        !title->getText().contains("MIDI 51") || !preview->isEnabled())
        return fail("file drop did not assign A16 to MIDI 51");
    preview->onClick();
    if (!dispatchWindowMessagesUntil([&] { return session.isPreviewingAudio(); }) || session.revision() != revision)
        return fail("A16 did not preview as a draft");
    stopSoundPreview();
    gain->setValue(-6, juce::sendNotificationSync);
    reverse->setToggleState(true, juce::dontSendNotification);
    reverse->onClick();

    const auto& clip = opening.clips.front();
    const auto point = juce::Point<float>{static_cast<float>(timeline.xAt(clip.start + clip.duration() / 2)),
                                        static_cast<float>(timeline.trackTop(clip.track) + timeline.trackHeight(clip.track) / 2)};
    const auto time = juce::Time::getCurrentTime();
    const auto down = juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
        juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier,
        0, 0, 0, 0, 0, &timeline, &timeline, time, point, time, 1, false);
    bank(1)->onClick();
    auto* receiver = dynamic_cast<juce::DragAndDropTarget*>(b01);
    const juce::DragAndDropTarget::SourceDetails payload("udaw-sampler-clip", &timeline, {});
    timeline.mouseDown(down);
    if (!receiver || !receiver->isInterestedInDragSource(payload) || !timeline.samplerDragSample.valid())
        return fail("the existing sampler clip drag did not reach B01");
    receiver->itemDropped(payload);
    timeline.mouseUp(down);
    if (!title->getText().contains("MIDI 52") || !preview->isEnabled() || gain->getValue() != 0 || reverse->getToggleState())
        return fail("B01 copied settings across banks or lost the original clip audio");
    preview->onClick();
    if (!dispatchWindowMessagesUntil([&] { return session.isPreviewingAudio(); }))
        return fail("the B01 clip audition did not play");
    stopSoundPreview();

    if (!drop(*b01, otherFile) || !dispatchWindowMessagesUntil([&] { return conflict->isShowing(); }) ||
        apply->isEnabled() || !conflict->getText().contains("B01"))
        return fail("replacing an occupied pad did not show a decision");
    auto* keep = button("sampler-pad-keep");
    auto* replace = button("sampler-pad-replace");
    if (!keep || !replace) return fail("replacement actions were unavailable");
    if (preview->isShowing() || !keep->isShowing() || !replace->isShowing() ||
        keep->getX() - replace->getRight() != SettingsPanel::padding || !capture("drum-pads-conflict.png"))
        return fail("replacement prompt did not take over the action row");
    keep->onClick();
    if (conflict->isShowing() || !apply->isEnabled() || b01->getButtonText().contains("Replacement"))
        return fail("Keep pad changed the assigned source");

    bank(0)->onClick();
    if (!drop(*a16, otherFile) || !dispatchWindowMessagesUntil([&] { return conflict->isShowing(); }))
        return fail("could not request the A16 replacement");
    replace->onClick();
    if (!a16->getButtonText().contains("Replacement") || gain->getValue() != -6 || !reverse->getToggleState())
        return fail("replacing A16 did not retain its independent controls");

    const auto client = view->getScreenBounds();
    const auto right = apply->getScreenBounds(), left = cancel->getScreenBounds();
    if (right.getWidth() != settingsButtonWidth || right.getHeight() != settingsFooterHeight ||
        right.getY() != left.getY() || right.getX() - left.getRight() != SettingsPanel::padding ||
        left.getWidth() != right.getWidth() || left.getHeight() != right.getHeight() ||
        client.getRight() - right.getRight() != SettingsPanel::padding ||
        client.getBottom() - right.getBottom() != SettingsPanel::padding ||
        !preview->isShowing() || right.getY() - preview->getScreenBounds().getBottom() != 2 * SettingsPanel::padding ||
        a16->getWidth() != 85 || a16->getHeight() != 45 || !client.contains(waveform->getScreenBounds()))
        return fail("pad, waveform or footer bounds did not match the Settings layout");

    const auto checkFields = [&] {
        const auto* load = button("sampler-pad-load");
        const auto* useClip = button("sampler-pad-use-clip");
        if (!load || !useClip || load->getX() != choke->getX() || preview->getX() != choke->getX() ||
            load->getHeight() != SettingsPanel::rowHeight || preview->getHeight() != SettingsPanel::rowHeight ||
            useClip->getX() - load->getRight() != SettingsPanel::padding ||
            preview->getY() - load->getBottom() != SettingsPanel::padding ||
            gain->getX() != choke->getX() || reverse->getX() != choke->getX() ||
            reverse->getY() - choke->getBottom() != SettingsPanel::padding)
            return false;
        const auto rail = gain->createComponentSnapshot(gain->getLocalBounds());
        return rail.isValid() && !rail.getPixelAt(0, rail.getHeight() / 2).isTransparent();
    };
    if (!checkFields()) return fail("bank A pad controls do not share a field column");
    if (!checkShortDialog(*view, "Drum Pads")) return fail("short display keyboard workflow");
    if (!capture("drum-pads-bank-a.png")) return fail("could not capture the rendered A bank");
    bank(1)->onClick();
    if (!checkFields()) return fail("bank B pad controls do not share a field column");
    if (!capture("drum-pads-bank-b.png")) return fail("could not capture the rendered B bank");
    bank(3)->onClick();
    a16->onClick();
    if (!title->getText().contains("MIDI 99") || preview->isEnabled())
        return fail("the last empty drum pad did not map to MIDI 99");
    if (juce::File::isAbsolutePath(folder))
        std::fprintf(stderr, "Drum pads: pad %dx%d, footer %dx%d, gap %dpx\n",
                     a16->getWidth(), a16->getHeight(), right.getWidth(), right.getHeight(), right.getX() - left.getRight());

    apply->onClick();
    const auto saved = session.arrangement().tracks.back().sampleInstrument;
    if (samplerWindow->isShowing() || !saved || !saved->padBank ||
        !saved->padBank->pads[15].media || !saved->padBank->pads[15].media->source || !saved->padBank->pads[16].media ||
        saved->padBank->pads[15].media->source->name != "Replacement" ||
        saved->padBank->pads[16].media->source != clip.source)
        return fail("Apply did not retain the two assigned banks");
    runCommand(editUndo);
    if (session.arrangement().tracks.back().sampleInstrument) return fail("one Undo did not remove the bank assignment");
    runCommand(editRedo);
    if (session.arrangement().tracks.back().sampleInstrument != saved) return fail("Redo did not restore the same bank");
    selectTrack(row);
    const auto openingLanguage = appPreferences.language;
    const juce::ScopeGuard restoreLanguage{[&] { setUiLanguage(openingLanguage); }};
    setUiLanguage("de");
    runCommand(trackSampler);
    view = samplerWindow->getContentComponent();
    if (!view || !view->isShowing() || !control("sampler-pad-bank-3"))
        return fail("Sampler did not reopen the committed pad mode");
    const auto longName = juce::String("Schlagzeugaufnahme mit langem Nachhall");
    const auto longFile = directory.getChildFile(longName + ".wav");
    const juce::ScopeGuard removeFixture{[&] { longFile.deleteFile(); }};
    auto* cell = button("sampler-pad-cell-15");
    if (!cell || !sampleFile(longFile, 190)) return fail("long sample setup");
    for (const auto index : {1, 2})
    {
        bank(index)->onClick();
        if (!drop(*cell, longFile) ||
            !dispatchWindowMessagesUntil([&] { return cell->getTitle().contains(longName); }) ||
            !cell->getTooltip().contains(longName) || cell->getHeight() != 45 ||
            !capture(index == 1 ? "drum-pads-long-de-b.png" : "drum-pads-long-de-c.png"))
            return fail("long pad name should retain the full accessible name");
    }
    samplerWindow.reset();
    if (!session.undo() || !session.undo() || session.snapshot() != opening.clips ||
        session.arrangement().tracks.size() != opening.tracks.size())
        return fail("could not restore the opening arrangement");
    timeline.select(0, 0);
    midiEdited();
   #endif
    return true;
}
}
