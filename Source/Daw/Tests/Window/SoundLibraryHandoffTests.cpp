#include "../../Editor/Editor.h"
#include "../../SoundLibraryView.h"
#include "FindSettingsControl.h"
#include <cstdio>

namespace studio::app
{
bool Editor::testSoundLibraryHandoff()
{
    const auto fail = [](const char* message) { std::fprintf(stderr, "Sound Library handoff window: %s\n", message); return false; };
    SoundLibraryView view({}, 120);
    view.destination = [] { return LibraryDestination{100, {2, 0}}; };
    LibrarySound sound;
    sound.file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Tone [120bpm] [C major].wav");
    sound.name = sound.file.getFileNameWithoutExtension();
    sound.pack = "Workshop";
    sound.key = "C";
    sound.bpm = 120;
    sound.taggedKey = MusicalKey{0, 0};
    view.replace({sound});

    auto* tempo = findSettingsControl<juce::ToggleButton>(view, tr("Match project tempo"));
    auto* match = findSettingsControl<juce::ToggleButton>(view, tr("Match section key"));
    auto* overrideBox = findSettingsControl<juce::ComboBox>(view, tr("Semitone override"));
    auto* summary = findSettingsControl<juce::Label>(view, tr("Loop handoff"));
    auto* preview = findSettingsControl<juce::TextButton>(view, tr("Preview"));
    auto* insert = findSettingsControl<juce::TextButton>(view, tr("Insert"));
    if (!tempo || !match || !overrideBox || !summary || !preview || !insert || !tempo->getToggleState() ||
        !match->isEnabled() || match->getToggleState() || overrideBox->isEnabled() ||
        !summary->getText().contains("+2")) return fail("automatic proposal or initial options missing");
    for (auto* control : std::array<juce::Component*, 4>{tempo, match, overrideBox, summary})
        if (control->getWidth() < 100 || control->getHeight() < 20 ||
            !view.getLocalBounds().contains(view.getLocalArea(control, control->getLocalBounds())))
            return fail("handoff control clipped by the default window size");

    std::optional<LibraryHandoffOptions> previewed, inserted;
    view.audition = [&](const LibrarySound&, LibraryHandoffOptions options, int) { previewed = options; };
    view.insert = [&](const LibrarySound&, LibraryHandoffOptions options, int) { inserted = options; return false; };
    match->setToggleState(true, juce::sendNotificationSync);
    if (!overrideBox->isEnabled()) return fail("key correction did not enable override");
    overrideBox->setSelectedId(23, juce::sendNotificationSync);
    preview->onClick();
    insert->onClick();
    if (!previewed || !inserted || previewed != inserted || !previewed->matchTempo || !previewed->matchKey ||
        previewed->overrideSemitones != -3 || !summary->getText().contains("-3"))
        return fail("preview and insert did not use the selected override");

    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_LIBRARY_HANDOFF_SCREENSHOTS", {});
    const auto capture = [&](const char* filename) {
        if (path.isEmpty()) return true;
        if (!juce::File::isAbsolutePath(path)) return false;
        const juce::File folder(path);
        if (folder.createDirectory().failed()) return false;
        const auto target = folder.getChildFile(filename);
        if (target.existsAsFile() && !target.deleteFile()) return false;
        auto stream = target.createOutputStream();
        return stream && juce::PNGImageFormat().writeImageToStream(view.createComponentSnapshot(view.getLocalBounds()), *stream);
    };
    if (!capture("SoundLibrary-ManualKey.png")) return fail("could not capture manual key controls");
    sound.file = sound.file.getSiblingFile("Tone [120bpm] Version A.wav");
    sound.name = sound.file.getFileNameWithoutExtension();
    sound.key.clear();
    sound.taggedKey.reset();
    view.replace({sound});
    preview->onClick();
    insert->onClick();
    if (!previewed || !inserted || previewed != inserted || previewed->matchTempo || previewed->matchKey ||
        previewed->overrideSemitones || !tempo->isEnabled() || tempo->getToggleState() || match->isEnabled() ||
        overrideBox->isEnabled() || !summary->getText().contains(tr("Plain audio")))
        return fail("an untrusted key did not default both actions to plain audio");
    if (!capture("SoundLibrary-PlainAudio.png")) return fail("could not capture plain audio fallback");
    tempo->setToggleState(true, juce::sendNotificationSync);
    insert->onClick();
    return inserted && inserted->matchTempo && !inserted->matchKey && !inserted->overrideSemitones;
}
}
