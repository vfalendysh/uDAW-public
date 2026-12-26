#include "Editor/Editor.h"
#include "MidiCleanup.h"
#include "SoundToolViews.h"

#if defined(UDAW_ENABLE_TESTS)
#include "Tests/Window/DialogAudit.h"
#endif

namespace studio::app
{
namespace
{
using namespace cleanup;

struct CleanupRoll final : juce::Component
{
    const Result* result = nullptr;
    void paint(juce::Graphics& g) override
    {
        g.fillAll(background);
        g.setColour(grid);
        g.drawRect(getLocalBounds());
        if (!result || result->marks.empty()) return;
        const auto area = getLocalBounds().reduced(SettingsPanel::padding + 1).toFloat();
        auto first = result->marks.front().start, last = first;
        int low = 127, high = 0;
        for (const auto& n : result->marks)
        {
            first = std::min(first, n.start);
            last = std::max(last, n.start + n.duration);
            const int pitch = n.pitch < 0 ? n.original : n.pitch;
            low = std::min(low, pitch);
            high = std::max(high, pitch);
        }
        for (int i = 1; i < 16; ++i)
            g.drawVerticalLine(juce::roundToInt(area.getX() + i * area.getWidth() / 16), area.getY(), area.getBottom());
        const auto unit = area.getWidth() / (last - first);
        const auto step = (area.getHeight() - 4) / std::max(1, high - low);
        for (const auto& n : result->marks)
        {
            const auto colour = n.pitch < 0 ? 0xffed6170 : n.changed ? 0xffffbd45 : 0xff44c999;
            const auto lightInk = n.pitch < 0 ? 0xffb01f38 : n.changed ? 0xff946100 : 0xff087250;
            g.setColour(juce::Colour(static_cast<juce::uint32>(isLightScheme() ? lightInk : colour)));
            const auto pitch = n.pitch < 0 ? n.original : n.pitch;
            g.fillRect(area.getX() + static_cast<float>((n.start - first) * unit),
                       area.getCentreY() - 2 + (0.5f * (high + low) - pitch) * step,
                       std::max(2.f, static_cast<float>(unit * n.duration) - 1), 4.f);
        }
    }
};

class CleanupView final : public SoundToolView
{
    using Grid = SettingsPanel;
    enum Field { source, scope, mode, preset, root, scale, jumps, threshold, outside, passing, duplicates, overlap, count };
    enum Value { low, high, minimumMs, velocity, total };
    Arrangement project;
    std::vector<juce::Uuid> selected;
    SongMetadata info;
    MusicalKey detected;
    int coverage = 0;
    Result result;
    CleanupRoll roll;
    std::array<juce::ComboBox, count> choices;
    std::array<juce::Slider, total> sliders;
    std::array<juce::Label, static_cast<size_t>(count) + static_cast<size_t>(total)> labels;
    juce::TextButton before {tr("Original")}, after {tr("Cleaned")}, stop {tr("Stop")};

    int value(Field field) const { return choices[field].getSelectedId() - 1; }
    int number(Value field) const { return juce::roundToInt(sliders[field].getValue()); }
    void choose(Field field, int index) { choices[field].setSelectedId(index + 1, juce::dontSendNotification); }
    const Track& track() const { return project.tracks[static_cast<size_t>(value(source))]; }

    void analyse()
    {
        std::atomic<bool> cancelled {false};
        juce::String error;
        const auto analysis = museMatches(project, value(source), cancelled, error);
        const auto match = analysis.matches.empty() ? MuseMatch{} : analysis.matches.front();
        detected = match.key;
        coverage = match.coverage;
        const auto label = tr("Detect scale") + (detected.root < 0 ? " (—)" :
                                                " (" + juce::String(coverage) + "%)");
        const bool detecting = value(mode) == 0;
        choices[mode].changeItemText(1, label);
        if (detecting) choices[mode].setText(label, juce::dontSendNotification);
        const bool clips = std::any_of(project.midiClips.begin(), project.midiClips.end(), [&](const auto& clip) {
            return clip.track == track().id && std::find(selected.begin(), selected.end(), clip.id) != selected.end();
        });
        choices[scope].setItemEnabled(2, clips);
        if (!clips && value(scope) == 1) choose(scope, 0);
    }

    void usePreset()
    {
        const int index = value(preset);
        if (!index) return;
        constexpr std::array<std::array<int, 4>, 5> limits {{
            {28, 67, 45, 12}, {40, 88, 60, 12}, {40, 88, 35, 10}, {21, 108, 25, 6}, {0, 127, 40, 10}
        }};
        for (size_t i = 0; i < sliders.size(); ++i)
            sliders[i].setValue(limits[static_cast<size_t>(index - 1)][i], juce::dontSendNotification);
        choose(jumps, index == 4 ? 0 : 1);
        choose(threshold, 1);
        choose(outside, 1);
        choose(passing, 0);
        choose(duplicates, 1);
        choose(overlap, index == 4 ? 0 : 1);
    }

    void refresh()
    {
        if (silence) silence();
        Options options;
        options.scope = static_cast<Scope>(value(scope));
        options.sectionKeys = value(mode) == 1;
        options.key = options.sectionKeys && !info.detectKey ? info.projectKey : detected;
        const bool manual = value(mode) == 2;
        if (manual) options.key = {value(root), value(scale)};
        else
        {
            choose(root, options.key.root);
            choose(scale, options.key.root < 0 ? -1 : options.key.scale);
        }
        choices[root].setEnabled(manual);
        choices[scale].setEnabled(manual);
        options.octaves = static_cast<Action>(value(jumps));
        options.jump = 12 + value(threshold) * 6;
        choices[threshold].setEnabled(value(jumps) != 0);
        options.outside = static_cast<Action>(value(outside));
        options.preservePassing = value(passing) == 0;
        choices[passing].setEnabled(value(outside) != 0);
        options.duplicates = value(duplicates) == 1;
        options.overlap = static_cast<Overlap>(value(overlap));
        options.low = number(low);
        options.high = number(high);
        options.minimumMs = number(minimumMs);
        options.velocity = number(velocity);
        result = process(project, track(), options, selected);
        roll.repaint();
        done.setEnabled(!result.replacements.empty());
        before.setEnabled(!result.marks.empty());
        after.setEnabled(result.marks.size() > static_cast<size_t>(result.removed));
        if (options.low > options.high) return setStatus("The lowest note must not exceed the highest.");
        if (result.marks.empty()) return setStatus("No editable notes in this range.");
        auto summary = tr("Corrected") + " " + juce::String(result.corrected) + "   " +
                       tr("Removed") + " " + juce::String(result.removed);
        if (result.skipped) summary += "   " + tr("Skipped clips") + " " + juce::String(result.skipped);
        if (!options.sectionKeys && options.key.root < 0) summary += "   " + tr("No scale detected");
        setStatus(summary);
    }

public:
    CleanupView(Arrangement snapshot, int row, std::vector<juce::Uuid> clips, SongMetadata metadata)
        : SoundToolView("Clean Up MIDI", "Green notes stay, yellow notes change and red notes are removed.",
                        TrackBadge::piano, "Note preview"),
          project(std::move(snapshot)), selected(std::move(clips)), info(std::move(metadata))
    {
        setComponentID("midi-cleanup");
        constexpr std::array captions {"Source track", "Range", "Scale source", "Preset", "Key", "Scale",
            "Octave jumps", "Jump (semitones)", "Outside scale", "Passing notes", "Duplicates", "Overlapping notes"};
        for (size_t i = 0; i < choices.size(); ++i)
        {
            Grid::styleChoice(choices[i], captions[i]);
            addRow(labels[i], choices[i], captions[i]);
            choices[i].onChange = [this, i] {
                if (i == source) analyse();
                if (i == preset) usePreset();
                if (i >= jumps) choose(preset, 0);
                if (i == mode && value(mode) == 2 && value(root) < 0)
                {
                    choose(root, 0);
                    choose(scale, 0);
                }
                refresh();
            };
        }
        for (size_t i = 0; i < project.tracks.size(); ++i)
            if (available(project.tracks[i]))
                choices[source].addItem(juce::String(static_cast<int>(i + 1)) + " · " + project.tracks[i].name,
                                        static_cast<int>(i + 1));
        choose(source, row);
        configureChoice(choices[scope], std::array {"Entire track", "Selected clips", "Time selection"}, 0);
        choices[scope].setItemEnabled(3, project.range.valid());
        const bool projectKey = info.detectKey || info.projectKey.root >= 0 ||
            std::any_of(project.tempoChanges.begin(), project.tempoChanges.end(),
                        [](const auto& change) { return change.overrides.key.root >= 0; });
        configureChoice(choices[mode], std::array {"Detect scale", "Project + sections", "Manual"}, projectKey ? 1 : 0);
        choices[mode].setItemEnabled(2, projectKey);
        configureChoice(choices[preset], std::array {"Custom", "Bass", "Vocals", "Guitar", "Piano", "Monophonic melody"}, 0);
        for (int i = 0; i < 12; ++i)
            choices[root].addItem(juce::MidiMessage::getMidiNoteName(60 + i, true, false, 4), i + 1);
        configureChoice(choices[scale], MusicalKey::names, 0);
        configureChoice(choices[jumps], std::array {"Keep", "Correct", "Delete"}, 1);
        configureChoice(choices[threshold], std::array {"12", "18", "24", "30", "36"}, 1);
        configureChoice(choices[outside], std::array {"Keep", "Move to nearest", "Delete"}, 1);
        configureChoice(choices[passing], std::array {"Protect", "Strict"}, 0);
        configureChoice(choices[duplicates], std::array {"Keep", "Merge"}, 1);
        configureChoice(choices[overlap], std::array {"Keep", "Trim", "Merge"}, 0);
        constexpr std::array limits {"Lowest note", "Highest note", "Minimum length (ms)", "Minimum velocity"};
        for (size_t i = 0; i < sliders.size(); ++i)
        {
            addRow(labels[count + i], sliders[i], limits[i]);
            if (i < minimumMs)
            {
                sliders[i].textFromValueFunction = [](double key) {
                    return juce::MidiMessage::getMidiNoteName(juce::roundToInt(key), true, true, 4);
                };
                sliders[i].valueFromTextFunction = [this, i](const juce::String& name) {
                    for (int k = 0; k < 128; ++k)
                        if (name.trim().equalsIgnoreCase(juce::MidiMessage::getMidiNoteName(k, true, true, 4))) return double(k);
                    return name.containsOnly("0123456789") ? name.getDoubleValue() : sliders[i].getValue();
                };
            }
            configureSlider(sliders[i], 0, i == minimumMs ? 500 : 127, 1, i == high ? 127 : 0);
            sliders[i].onValueChange = [this] { choose(preset, 0); refresh(); };
        }
        for (auto* button : {&before, &after, &stop})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            panelContent.addAndMakeVisible(button);
        }
        before.onClick = [this] { if (audition) audition(track(), result.audition(false)); };
        after.onClick = [this] { if (audition) audition(track(), result.audition(true)); };
        stop.onClick = [this] { if (silence) silence(); };
        apply = [this] {
            if (silence) silence();
            if (commit && !result.replacements.empty() && commit(result.replacements)) return true;
            setStatus("The pattern changed before the edit could be applied.");
            return false;
        };
        roll.result = &result;
        panelContent.addAndMakeVisible(roll);
        constexpr int height = 96;
        layout = [this](juce::Rectangle<int> area) {
            area = withScrollGutter(area).reduced(1, 0).withTrimmedBottom(1);
            roll.setBounds(area.removeFromTop(height));
            area.removeFromTop(Grid::padding);
            for (size_t i = 0; i < labels.size(); i += 2)
            {
                auto line = Grid::nextRow(area);
                for (size_t j : {i, i + 1})
                {
                    auto field = Grid::fieldBounds(j == i ? Grid::nextColumn(line, 2) : line, labels[j]);
                    if (j < count) choices[j].setBounds(field);
                    else sliders[j - count].setBounds(field);
                }
            }
            before.setBounds(Grid::nextColumn(area, 3));
            after.setBounds(Grid::nextColumn(area, 2));
            stop.setBounds(area);
        };
        constexpr int content = 1 + height + 9 * (Grid::rowHeight + Grid::padding);
        setPreferredContentSize(880, content, content);
        analyse();
        refresh();
    }

    ~CleanupView() override { if (silence) silence(); }
    std::function<bool(const std::vector<MidiClip>&)> commit;
    std::function<void(Track, MidiPattern)> audition;
    std::function<void()> silence;
};
}

void Editor::showMidiCleanup()
{
    if (!enabledCommand(trackCleanMidi)) return;
    auto project = session.arrangement();
    const auto revision = project.revision;
    const auto settings = session.projectSettingsRevision();
    const auto safe = juce::Component::SafePointer<Editor>(this);
    auto selected = timeline.midiSelection();
    if (selected.empty() && timeline.selectedMidi) selected.push_back(*timeline.selectedMidi);
    auto form = std::make_unique<CleanupView>(std::move(project), timeline.selectedTrack, std::move(selected),
                                              session.projectSongMetadata());
    const auto view = juce::Component::SafePointer<CleanupView>(form.get());
    const auto current = [safe, revision, settings] {
        return safe && !safe->projectOpenJob && !safe->session.hasRecording() &&
               safe->session.revision() == revision && safe->session.projectSettingsRevision() == settings;
    };
    auto ticket = std::make_shared<uint64_t>(0);
    form->silence = [safe, ticket] {
        if (safe && *ticket && safe->soundPreviewRequest == *ticket) safe->stopSoundPreview();
        *ticket = 0;
    };
    form->audition = [safe, view, current, ticket](Track sound, MidiPattern phrase) {
        if (!view) return;
        view->silence();
        if (!current()) return view->setStatus("The pattern changed before the edit could be applied.");
        sound.mix.muted = sound.mix.solo = false;
        if (phrase.notes.empty() || !phrase.valid() ||
            (sound.instrument && !sound.instrument->live && !sound.instrument->bypassed) ||
            !PluginRuntime::cloneTrackPlugins(sound, safe->session.sampleRate()))
            return view->setStatus("Could not preview the sound.");
        safe->previewTrackSound(std::move(sound), {}, std::make_shared<const MidiPattern>(std::move(phrase)), false, true);
        *ticket = safe->soundPreviewRequest;
    };
    form->commit = [safe, revision, current](const std::vector<MidiClip>& replacements) {
        if (!current() || !safe->session.editMidiClips(replacements, {}, revision)) return false;
        safe->midiEdited();
        return true;
    };
    midiGeneratorWindow = launchSettingsDialog(std::move(form), *this, tr("Clean Up MIDI"));
}
#if defined(UDAW_ENABLE_TESTS)
void captureCleanup(DialogAudit& audit)
{
    CleanupView view(audit.project, 1, {}, {});
    audit.capture("Clean Up MIDI", view);
}
#endif
}
