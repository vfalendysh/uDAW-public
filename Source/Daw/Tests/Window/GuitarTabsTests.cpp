#include "../../GuitarTabLane.h"
#include "../../GuitarTabsView.h"
#include "../../GuitarTabSheet.h"
#include "../../GuitarHarmony.h"
#include "../../Session.h"
#include "FindSettingsControl.h"
#include "DispatchWindowMessages.h"

namespace studio::guitartab
{
bool testSources();
bool testFingeringPositions();

namespace
{
bool verifySheet(const juce::String& directory)
{
    const std::atomic<bool> cancel {true}, run {false};
    std::vector<Note> chord;
    for (int pitch : guitarTuning) chord.push_back({0, .5, pitch});
    if (!assign(chord, guitarTuning, 0, &cancel).hits.empty()) return false;
    const auto openShape = assign(chord, guitarTuning, 0);
    if (openShape.hits.size() != 6 || openShape.outside || openShape.conflicts) return false;
    for (int i = 0; i < 6; ++i)
    {
        const auto& hit = openShape.hits[static_cast<size_t>(i)];
        if (hit.string != i || hit.fret != 0) return false;
    }
    chord.push_back({.1, .25, 70});
    chord.push_back({1, .25, 39});
    chord.push_back({2, .25, 89});
    const auto crowded = assign(chord, guitarTuning, 0);
    if (crowded.conflicts != 1 || crowded.outside != 2 || crowded.hits.size() != 6) return false;
    const auto retuned = assign({{0, .5, 40}, {1, .5, 88}}, museTunings[1].strings, 2);
    if (retuned.hits.size() != 2 || retuned.hits.front().fret != 0 || retuned.hits.back().fret != 22) return false;

    Result rapid;
    rapid.hits = {{0, .01, 5, 0, 64}, {.02, .25, 4, 0, 59}, {.02, .25, 5, 0, 64}};
    const auto repeated = makeSheet(rapid, {120, {}, {}}, run);
    if (repeated.rows.empty() || repeated.rows[0].columns.size() < 2 ||
        repeated.rows[0].columns[0].fret[4] != -1 || repeated.rows[0].columns[1].fret[4] != 0 ||
        repeated.rows[0].columns[1].fret[5] != 0) return false;
    rapid.hits.clear();
    for (int i = 0; i < 4; ++i) rapid.hits.push_back({.75 + i / 16.0, .03, 5, 0, 64});
    const auto late = makeSheet(rapid, {120, {}, {}}, run);
    if (late.rows.empty() || late.rows[0].columns.size() < 16) return false;
    for (size_t i = 0; i < 16; ++i)
        if (late.rows[0].columns[i].fret[5] != (i < 12 ? -1 : 0)) return false;

    auto notes = openShape;
    notes.hits.push_back({8, .1, 5, 12, 76});
    notes.hits.push_back({8.001, .1, 4, 12, 71});
    for (int i = 0; i < 30; ++i) notes.hits.push_back({8.5 + .01 * i, .01, 2, i % 10, 50 + i % 10});
    std::array<TempoChange, 1> changes {};
    changes.front().bar = 3;
    changes.front().meter = {6, 8};
    const auto sheet = makeSheet(notes, {120, {}, changes}, run);
    if (sheet.rows.size() < 3 || sheet.rows[0].bar != 1 || sheet.rows[1].bar != 3 ||
        sheet.rows[1].meter != TimeSignature{6, 8} || sheet.rows[1].columns[0].fret[4] != 12 ||
        sheet.rows[1].columns[0].fret[5] != 12) return false;
    int count = 0;
    for (const auto& row : sheet.rows)
    {
        if (row.columns.empty() || row.columns.size() > 24) return false;
        for (const auto& column : row.columns)
            for (const auto fret : column.fret) count += fret >= 0;
    }
    if (count != sheet.placed || count != 38) return false;
    const auto body = plainText(sheet, {"E2", "A2", "D3", "G3", "B3", "E4"}, "Bar");
    if (!body.contains("Bar 3   6/8") || body.contains("Bar 2") || !body.contains("E4 |12-") ||
        !body.contains("B3 |12-") || body.indexOf("E4 |") >= body.indexOf("E2 |")) return false;
    const juce::TemporaryFile exportFile(".txt");
    if (!saveTabs(exportFile.getFile(), body) || saveTabs(exportFile.getFile(), {}) ||
        exportFile.getFile().loadFileAsString() != body) return false;
    if (juce::File::isAbsolutePath(directory))
    {
        const auto file = juce::File(directory).getChildFile("guitar-tabs.txt");
        if (!saveTabs(file, body) || file.loadFileAsString() != body) return false;
    }
    return true;
}

#if JUCE_WINDOWS
bool exerciseAudio(const juce::String& directory)
{
    Arrangement project;
    project.tracks.emplace_back().name = "Clean guitar";
    auto tone = std::make_shared<AudioSource>();
    tone->rate = 48000;
    tone->samples.setSize(1, 48000);
    tone->samples.clear();
    for (int key : {60, 64, 67})
    {
        const auto hz = juce::MidiMessage::getMidiNoteInHertz(key);
        for (int i = 0; i < tone->frameCount(); ++i)
            tone->samples.addSample(0, i, .15f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * hz * i / tone->rate)));
    }
    project.clips.push_back({tone, 0, 0, 1});
    // A pending single-note job must never replace the newer chord result.
    juce::ThreadPool workers(2);
    auto lane = std::make_shared<Lane>(workers);
    lane->sync(project, 0, accent);
    lane->header.change(0, 0, true);
    const auto ready = [&] { return lane->ready(); };
    if (!app::dispatchWindowMessagesUntil(ready)) return false;
    project.tracks[0].name = "Renamed";
    ++project.revision;
    lane->sync(project, 0, accent);
    if (!ready()) return false;
    project.clips[0].start = 1;
    ++project.revision;
    lane->sync(project, 0, accent);
    if (ready() || !app::dispatchWindowMessagesUntil(ready)) return false;
    for (size_t i = 0; i < colourPalettes.size(); ++i)
    {
        const juce::ScopedValueSetter palette(interfaceColours, colourPalettes[i]);
        lane->sync(project, 0, accent);
        for (auto* child : lane->header.getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child))
            {
                const auto ink = label->findColour(juce::Label::textColourId);
                if (ink != text && ink != secondary.interpolatedWith(text, .36f)) return false;
            }
        const int width = i % 2 == 0 ? 320 : 388;
        lane->header.setSmallTrackIcon(i % 2 == 0);
        lane->header.setSize(width, 175);
        juce::Image img(juce::Image::RGB, width + 800, 175, true);
        {
            juce::Graphics graphics(img);
            lane->header.paintEntireComponent(graphics, false);
            graphics.setOrigin(width, 0);
            const juce::Rectangle<int> body(0, 0, 800, 175);
            lane->paint(graphics, body, project.timing(), 280., body);
        }
        if (juce::File::isAbsolutePath(directory))
        {
            auto file = juce::File(directory).getChildFile("lane-" + juce::String(static_cast<int>(i)) + ".png").createOutputStream();
            if (!file || !file->setPosition(0) || file->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(img, *file)) return false;
        }
    }
    project.clips[0].start = 0;
    auto view = makeView(std::move(project), 0);
    if (!view) return false;
    auto* mode = app::findSettingsControl<juce::ComboBox>(*view, tr("Detection mode"));
    auto* copy = view->findChildWithID("guitar-tab-copy");
    auto* status = dynamic_cast<juce::Label*>(view->findChildWithID("guitar-tab-status"));
    if (!mode || !copy || !status || mode->getSelectedId() != 1) return false;
    mode->setSelectedId(2, juce::sendNotificationSync);
    if (!app::dispatchWindowMessagesUntil([&] { return copy->isEnabled(); }) ||
        !status->getText().startsWith(tr("Notes placed") + " 3 ")) return false;
    if (juce::File::isAbsolutePath(directory))
    {
        auto file = juce::File(directory).getChildFile("audio.png").createOutputStream();
        if (!file || !file->setPosition(0) || file->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *file))
            return false;
    }
    return true;
}

bool exerciseView(const juce::String& directory, int theme)
{
    Arrangement project;
    auto& channel = project.tracks.emplace_back();
    channel.name = "Acoustic guitar";
    channel.isMidi = true;
    MidiPattern pattern;
    pattern.beats = 4;
    pattern.notes = {{0, .5, 40}, {0, .5, 47}, {0, .5, 52}, {0, .5, 56}, {0, .5, 59}, {0, .5, 64},
                     {1, .25, 40}, {1.5, .25, 47}, {2, .25, 52}, {2.5, .25, 56}, {3, .5, 59}, {3.5, .5, 64}};
    project.midiClips.push_back({juce::Uuid{}, channel.id, "Strings", 0, 4, std::make_shared<const MidiPattern>(pattern)});
    pattern.notes = {{0, .5, 76}, {.5, .25, 74}, {.75, .25, 72}, {1, .75, 71}, {2, .5, 67}, {3, .5, 64}};
    project.midiClips.push_back({juce::Uuid{}, channel.id, "High frets", 4, 4, std::make_shared<const MidiPattern>(pattern)});
    pattern.notes = {{0, 1, 48}, {0, 1, 52}, {0, 1, 55}, {0, 1, 60}, {0, 1, 64}, {1, .5, 52}, {2, .5, 55}, {3, .5, 60}};
    project.midiClips.push_back({juce::Uuid{}, channel.id, "Chord", 8, 16, std::make_shared<const MidiPattern>(pattern)});
    auto view = makeView(std::move(project), 0);
    if (!view) return false;
    auto* tuning = app::findSettingsControl<juce::ComboBox>(*view, tr("Tuning"));
    auto* capo = app::findSettingsControl<juce::ComboBox>(*view, tr("Capo"));
    auto* scroll = app::findSettingsControl<juce::Viewport>(*view, tr("Tablature"));
    auto* copy = view->findChildWithID("guitar-tab-copy");
    auto* save = view->findChildWithID("guitar-tab-save");
    auto* status = dynamic_cast<juce::Label*>(view->findChildWithID("guitar-tab-status"));
    auto* position = app::findSettingsControl<juce::ComboBox>(*view, tr("Position"));
    if (!position || position->getNumItems() < 13 || !tuning || !capo || !scroll || !copy || !save || !status ||
        tuning->getNumItems() != 9 || capo->getNumItems() != 13 ||
        !app::dispatchWindowMessagesUntil([&] { return copy->isEnabled() && save->isEnabled(); })) return false;
    if (capo->getRight() + 13 != capo->getParentWidth() || scroll->getX() != 13 ||
        scroll->getY() - capo->getBottom() != 12 || scroll->getBottom() + 13 != scroll->getParentHeight() ||
        save->getX() - copy->getRight() != 12 || !status->getText().contains("50")) return false;
    const auto image = view->createComponentSnapshot(view->getLocalBounds());
    if (!image.isValid()) return false;
    if (juce::File::isAbsolutePath(directory))
    {
        auto file = juce::File(directory).getChildFile(juce::String(theme) + ".png").createOutputStream();
        if (!file || !file->setPosition(0) || file->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(image, *file)) return false;
    }
    view->setSize(864, 440);
    scroll->setViewPosition(0, 500);
    if (scroll->getViewPositionY() == 0) return false;
    tuning->setSelectedId(2, juce::sendNotificationSync);
    capo->setSelectedId(4, juce::sendNotificationSync);
    if (copy->isEnabled() || save->isEnabled() ||
        !app::dispatchWindowMessagesUntil([&] { return copy->isEnabled() && save->isEnabled(); }) ||
        !status->getText().contains(tr("Out of range") + " 2") || scroll->getViewPositionY() != 0) return false;
    capo->setSelectedId(2, juce::sendNotificationSync); // Close during a remap.
    return true;
}
#endif
}

bool testGuitarTabs()
{
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_GUITAR_TABS_IMAGES", {});
    if (!testSources() || !testFingeringPositions()) return false;
    if (!verifySheet(path))
    {
        std::fprintf(stderr, "Guitar Tabs sheet or export check failed.\n");
        return false;
    }
   #if JUCE_WINDOWS
    if (!exerciseAudio(path))
    {
        std::fprintf(stderr, "Guitar Tabs audio dialog check failed.\n");
        return false;
    }
    for (size_t i = 0; i < colourPalettes.size(); ++i)
    {
        const juce::ScopedValueSetter palette(interfaceColours, colourPalettes[i]);
        if (!exerciseView(path, static_cast<int>(i)))
        {
            std::fprintf(stderr, "Guitar Tabs theme %d failed.\n", static_cast<int>(i));
            return false;
        }
    }
   #endif
    return true;
}
}
