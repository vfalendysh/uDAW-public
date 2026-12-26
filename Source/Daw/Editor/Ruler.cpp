#include "Editor.h"
#include "../ContextMenu.h"
#include "../../Shared/UserWorkspace.h"
#include "../RecordingEditDialog.h"

namespace studio::app
{
void Editor::finishTimeEdit(const juce::String& error)
{
    if (error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    if (!session.arrangement().range.valid())
    {
        session.setLoopEnabled(false);
        session.setPunchEnabled(false);
    }
    timeline.select(-1, timeline.selectedTrack);
    midiEdited();
}

void Editor::saveReusableSection(TimeRange range)
{
    if (!range.valid()) return;
    using Browser = juce::FileBrowserComponent;
    const auto folder = userWorkspace::folder(userWorkspace::sections);
    choosePath("Save reusable section", folder.getChildFile("Section.udawsection"), "*.udawsection",
        Browser::saveMode | Browser::canSelectFiles | Browser::warnAboutOverwriting,
        [range, revision = session.revision()](Editor& editor, const juce::File& file) {
            if (editor.session.revision() != revision)
            {
                editor.setStatus("The arrangement changed before the section could be saved.");
                return;
            }
            const auto error = editor.session.saveReusableSection(file, range);
            if (error.isNotEmpty()) editor.setStatus(error);
            else editor.showFileSaved(trf("Saved reusable section {0}.", {file.getFileNameWithoutExtension()}), file);
        });
}

void Editor::pasteReusableSection()
{
    using Browser = juce::FileBrowserComponent;
    const auto folder = userWorkspace::folder(userWorkspace::sections);
    choosePath("Insert reusable section", folder, "*.udawsection", Browser::openMode | Browser::canSelectFiles,
        [](Editor& editor, const juce::File& file) {
            const auto safe = juce::Component::SafePointer<Editor>(&editor);
            editor.setStatus("Reading reusable section...");
            if (!juce::Thread::launch([safe, file, revision = editor.session.revision(), at = editor.session.position()] {
                    Session::TimeClipboard contents;
                    const auto error = Session::readReusableSection(file, contents);
                    juce::MessageManager::callAsync([safe, contents = std::move(contents), error, revision, at]() mutable {
                        auto* current = safe.getComponent();
                        if (!current) return;
                        if (error.isNotEmpty()) { current->setStatus(error); return; }
                        if (current->session.revision() != revision)
                        {
                            current->setStatus("The arrangement changed before the section could be inserted.");
                            return;
                        }
                        const auto inserted = current->session.pasteTime(contents, at, true);
                        if (inserted.isNotEmpty()) current->setStatus(inserted);
                        else
                        {
                            current->midiEdited();
                            current->setStatus("Inserted reusable section.");
                        }
                    });
                })) editor.setStatus("Could not start the section import.");
        });
}

void Editor::editTimelineTime(Session::TimeEdit action)
{
    const auto error = session.editTime(bar.range, action, timeClipboard);
    if (action != Session::TimeEdit::copy || error.isNotEmpty())
        finishTimeEdit(error);
    else
        setStatus("Copied timeline time.");
}

void Editor::changeRange(TimeRange range)
{
    if (session.hasRecording())
        return;
    session.setRange(range);
    if (!range.valid())
    {
        session.setLoopEnabled(false);
        session.setPunchEnabled(false);
    }
    refreshDirty();
    updateControls();
    fitTimeline();
}

void Editor::jumpToMarker(const TimelineMarker& marker)
{
    if (marker.end)
        changeRange({marker.time, *marker.end});
    session.seek(marker.time);
    const auto target = timeline.xAt(marker.time);
    const auto visible = viewport.getViewArea();
    if (target < visible.getX() || target >= visible.getRight())
        viewport.setViewPosition(std::max(0, target - visible.getWidth() / 4), visible.getY());
    timerCallback();
}

void Editor::editMarker(TimelineMarker marker, int index)
{
    const auto heading = marker.end ? (index >= 0 ? "Rename song section" : "Name song section")
                                    : (index >= 0 ? "Rename marker" : "Add marker");
    const auto detail = marker.end ? "Give this ruler range a name for the song sections list."
                                   : "Name a position so you can return to it on the timeline.";
    auto form = std::make_unique<RecordingEditDialog>(heading, detail, "Name", marker.name, 96, juce::String{}, "Save");
    form->onSubmit = [safe = juce::Component::SafePointer<Editor>(this), marker = std::move(marker),
                      index, revision = session.revision()](const juce::String& name, int, const juce::String&) mutable -> juce::String {
        auto* editor = safe.getComponent();
        if (!editor || editor->session.hasRecording() || editor->session.revision() != revision)
            return "The project changed before the edit could be applied.";
        if (name.isEmpty()) return "Enter a name.";
        marker.name = name;
        editor->session.setMarker(marker, index);
        editor->refreshDirty();
        editor->updateControls();
        editor->fitTimeline();
        return {};
    };
    launchRecordingEdit(heading, std::move(form));
}

std::vector<TempoChange>::const_iterator Editor::nextOverrideSection(const Arrangement& project, int number)
{
    return std::upper_bound(project.tempoChanges.begin(), project.tempoChanges.end(), number,
        [](int at, const TempoChange& section) { return at < section.bar; });
}

TempoChange Editor::overrideDraft(const Arrangement& project, int number)
{
    const auto next = nextOverrideSection(project, number);
    auto result = next == project.tempoChanges.begin() ? TempoChange::inherited(number) : *std::prev(next);
    if (result.bar != number && result.overrides.endBpm != 0)
    {
        const auto map = project.timing();
        result.bpm = map.bpmAtTime(map.timeAtBar(number));
        result.overrides.inheritTempo = false;
    }
    result.bar = number;
    return result;
}

void Editor::changeLocalTiming(std::optional<double> bpm, std::optional<TimeSignature> meter)
{
    if (session.hasRecording()) return;
    const auto project = session.arrangement();
    const auto number = static_cast<int>(project.timing().atTime(session.position()).bar);
    auto section = overrideDraft(project, number);
    if ((bpm && section.overrides.inheritTempo) || (meter && section.overrides.inheritMeter))
    {
        if (bpm) session.setTempo(*bpm);
        if (meter) session.setTimeSignature(*meter);
    }
    else
    {
        if (bpm)
        {
            section.bpm = *bpm;
            section.overrides.inheritTempo = false;
        }
        if (meter)
        {
            section.meter = *meter;
            section.overrides.inheritMeter = false;
            section.overrides.clickAccents &= (1 << meter->numerator) - 1;
        }
        session.setTempoChange(number, section);
    }
    midiEdited();
}

void Editor::splitOverrideSection(int number)
{
    if (session.hasRecording()) return;
    if (session.splitOverrideSection(number))
        midiEdited();
    else
        setStatus("Split at an unused bar line inside the timeline.");
}

void Editor::showOverrideMenu(int section, int target)
{
    if (session.hasRecording()) return;
    const auto project = session.arrangement();
    const auto exists = [&](int number) {
        return std::any_of(project.tempoChanges.begin(), project.tempoChanges.end(),
            [number](const TempoChange& change) { return change.bar == number; });
    };
    DawMenu menu{appPreferences.keyBindings};
    menu.addItem(1, "Edit section overrides...");
    menu.addItem(2, "Split at this bar", target >= 2 && !exists(target) && project.timing().timeAtBar(target) < Session::maxTime);
    menu.addSeparator();
    menu.addItem(3, "Use project defaults", exists(section));
    menu.addItem(4, "Merge with previous section", section > 1);
    menu.showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), section, target,
                           revision = project.revision](int result) {
        auto* editor = safe.getComponent();
        if (!editor || editor->session.hasRecording() || editor->session.revision() != revision) return;
        if (result == 1) editor->editOverrideSection(section);
        else if (result == 2) editor->splitOverrideSection(target);
        else if (result == 3 || result == 4)
        {
            const auto reset = result == 3 && section != 1 ? std::optional{TempoChange::inherited(section)} : std::nullopt;
            if (editor->session.setTempoChange(section, reset))
                editor->midiEdited();
            else
                editor->setStatus("The section could not be changed. Check the project timeline.");
        }
    });
}

void Editor::editOverrideSection(int number)
{
    if (session.hasRecording()) return;
    const auto project = session.arrangement();
    const auto next = nextOverrideSection(project, number);
    auto form = std::make_unique<OverrideSectionForm>(overrideDraft(project, number), project.signature, project.bpm,
        next == project.tempoChanges.end() ? 0 : next->bar);
    form->onApply = [safe = juce::Component::SafePointer<Editor>(this), revision = project.revision](TempoChange section) {
        auto* editor = safe.getComponent();
        if (!editor || editor->session.hasRecording() || editor->session.revision() != revision) return false;
        const auto current = editor->session.arrangement();
        const auto end = nextOverrideSection(current, section.bar);
        if (end != current.tempoChanges.begin() && *std::prev(end) == section)
            return true;
        if (!editor->session.setTempoChange(section.bar, section)) return false;
        editor->midiEdited();
        return true;
    };
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = tr("Section overrides");
    options.dialogBackgroundColour = panel;
    options.content.setOwned(form.release());
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.escapeKeyTriggersCloseButton = true;
    options.launchAsync();
}

void Editor::showRulerMenu(double time, int x)
{
    if (session.hasRecording())
        return;
    ContextMenu groups{appPreferences.keyBindings};
    auto& menu = groups.primary();
    DawMenu jumps{appPreferences.keyBindings};
    const auto project = session.arrangement();
    const auto number = static_cast<int>(std::floor(project.timing().barAtTime((x + bar.offset + 0.5) / bar.scale) + 1.0e-9));
    int hit = -1;
    if (x >= 0)
    {
        const auto tempoPoint = std::any_of(project.tempoChanges.begin(), project.tempoChanges.end(),
            [number](const TempoChange& item) { return item.bar == number; });
        menu.addItem(704, tempoPoint ? "Edit tempo / meter change..." : "Add tempo / meter change...", number >= 2);
        if (tempoPoint)
            groups.destructive().addItem(705, "Remove tempo / meter change");
        menu.addSeparator();
        menu.addItem(rulerMarker, "Add marker here...");
        menu.addItem(rulerNamedRange, "Name range as song section...", project.range.valid());
        menu.addSeparator();
        DawMenu timeEdits{appPreferences.keyBindings};
        timeEdits.addItem(rulerCutTime, "Cut time", enabledCommand(rulerCutTime));
        timeEdits.addItem(rulerCopyTime, "Copy time", enabledCommand(rulerCopyTime));
        timeEdits.addItem(rulerPasteTime, "Paste time at playhead", enabledCommand(rulerPasteTime));
        timeEdits.addItem(rulerDuplicateTime, "Duplicate time", enabledCommand(rulerDuplicateTime));
        timeEdits.addSeparator();
        timeEdits.addItem(rulerInsertGap, "Insert gap", enabledCommand(rulerInsertGap));
        timeEdits.addSeparator();
        timeEdits.addItem(editBounceDryRange, "Bounce dry range to new track", enabledCommand(editBounceDryRange));
        timeEdits.addItem(editBounceProcessedRange, "Render selected paths...", enabledCommand(editBounceProcessedRange));
        timeEdits.addSeparator();
        timeEdits.addItem(rulerRemoveTime, "Remove time", enabledCommand(rulerRemoveTime));
        menu.addSubMenu("Timeline edits", timeEdits);
        DawMenu sections{appPreferences.keyBindings};
        sections.addItem(rulerPasteReusableSection, "Insert reusable section...", enabledCommand(rulerPasteReusableSection));
        sections.addItem(rulerSaveReusableSection, "Save reusable section...", enabledCommand(rulerSaveReusableSection));
        menu.addSubMenu("Reusable sections", sections);
        menu.addItem(rulerClearRange, "Clear ruler range", project.range.valid());
        for (size_t i = 0; i < project.markers.size(); ++i)
            if (std::abs(bar.xAt(project.markers[i].time) - x) <= 8)
                hit = static_cast<int>(i);
        if (hit < 0)
            for (size_t i = 0; i < project.markers.size(); ++i)
                if (const auto& section = project.markers[i]; section.end && time >= section.time && time < *section.end)
                    hit = static_cast<int>(i);
        if (hit >= 0)
        {
            menu.addSeparator();
            DawMenu selected{appPreferences.keyBindings};
            if (project.markers[static_cast<size_t>(hit)].end)
            {
                selected.addItem(700, "Rename song section...");
                selected.addItem(702, "Move section to playhead");
                selected.addItem(703, "Duplicate section to playhead");
                selected.addItem(706, "Open as scene");
                selected.addSeparator();
                selected.addItem(701, "Remove section label");
                menu.addSubMenu("Song section", selected);
            }
            else
            {
                selected.addItem(700, "Rename marker...");
                selected.addSeparator();
                selected.addItem(701, "Remove marker");
                menu.addSubMenu("Marker", selected);
            }
        }
    }
    for (size_t i = 0; i < project.markers.size(); ++i)
    {
        const auto& marker = project.markers[i];
        jumps.addItem(1000 + static_cast<int>(i), marker.name + "  " + elapsedTimeText(marker.time));
    }
    if (x < 0)
        menu = std::move(jumps);
    else if (project.markers.size() == 1)
    {
        const auto& marker = project.markers.front();
        groups.visibility().addItem(1000, tr("Jump to marker or section") + "  " + marker.name + "  " + elapsedTimeText(marker.time));
    }
    else if (!project.markers.empty())
        groups.visibility().addSubMenu("Jump to marker or section", jumps);
    groups.build().showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), time, hit, project, number](int command) {
        auto* editor = safe.getComponent();
        if (!editor || command == 0 || editor->session.hasRecording() || editor->session.revision() != project.revision)
            return;
        if (command == rulerMarker)
            editor->editMarker({{}, time, std::nullopt});
        else if (command == 700)
            editor->editMarker(project.markers[static_cast<size_t>(hit)], hit);
        else if (command == 701)
        {
            editor->session.removeMarker(hit);
            editor->refreshDirty();
            editor->updateControls();
            editor->fitTimeline();
        }
        else if (command == 702 || command == 703)
        {
            const auto at = project.timing().snap(editor->session.position(), 0);
            const auto error = editor->session.placeSection(hit, at, command == 702);
            if (error.isEmpty())
            {
                editor->session.seek(at);
                editor->timeline.select(-1, editor->timeline.selectedTrack);
                editor->midiEdited();
            }
            editor->setStatus(error.isEmpty() ? (command == 702 ? "Moved song section." : "Duplicated song section.") : error);
        }
        else if (command == 706)
        {
            const auto& marker = project.markers[static_cast<size_t>(hit)];
            if (marker.end) editor->showSceneLauncher(TimeRange{marker.time, *marker.end});
        }
        else if (command == 704)
            editor->editOverrideSection(number);
        else if (command == 705)
        {
            auto section = overrideDraft(project, number);
            auto local = section.overrides;
            local.inheritTempo = local.inheritMeter = false;
            local.endBpm = 0;
            const auto hasOtherOverrides = local != SectionOverrides{};
            section.overrides.inheritTempo = section.overrides.inheritMeter = true;
            section.overrides.endBpm = 0;
            if (editor->session.setTempoChange(number, hasOtherOverrides ? std::optional{section} : std::nullopt))
                editor->midiEdited();
            else
                editor->setStatus("Removing this change would put MIDI or another tempo change beyond the timeline.");
        }
        else if (command >= 1000)
            editor->jumpToMarker(project.markers[static_cast<size_t>(command - 1000)]);
        else
            editor->runCommand(command);
    });
}
}
