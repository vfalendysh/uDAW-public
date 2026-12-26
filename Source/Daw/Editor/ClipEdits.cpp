#include "Editor.h"
#include "../ClipNormalization.h"
#include "../ClipOverridesView.h"
#include "../ClipTimingView.h"
#include "../EditLockChecks.h"
#include "../RecordingEditDialog.h"

namespace studio::app
{
bool Editor::clipEditingAllowed(bool position) const
{
    if (timeline.hasMixedSelection()) return false;
    const auto project = session.arrangement();
    const auto selection = timeline.selection();
    return !selection.empty() && std::all_of(selection.begin(), selection.end(), [&](int index) {
        return juce::isPositiveAndBelow(index, static_cast<int>(project.clips.size())) &&
               !project.tracks[static_cast<size_t>(project.clips[static_cast<size_t>(index)].track)].frozen &&
               !studio::lockedClip(project, project.clips[static_cast<size_t>(index)], position);
    });
}

void Editor::addEditLockMenu(DawMenu& menu, int first, EditLock selectedLock)
{
    DawMenu options{appPreferences.keyBindings};
    constexpr std::array labels {"Unlocked", "Lock position", "Lock editing"};
    for (size_t i = 0; i < labels.size(); ++i)
    {
        const auto command = first + static_cast<int>(i);
        options.addItem(command, labels[i], enabledCommand(command), selectedLock == static_cast<EditLock>(i));
    }
    menu.addSubMenu("Edit lock", options);
}

std::optional<std::pair<int, int>> Editor::crossfadePair(const Arrangement& project) const
{
    if (!juce::isPositiveAndBelow(timeline.selected, static_cast<int>(project.clips.size())))
        return {};
    const auto& anchor = project.clips[static_cast<size_t>(timeline.selected)];
    if (project.tracks[static_cast<size_t>(anchor.track)].frozen)
        return {};
    const auto compatible = [&](int i) {
        const auto& clip = project.clips[static_cast<size_t>(i)];
        const auto& first = clip.start < anchor.start ? clip : anchor;
        const auto& last = clip.start < anchor.start ? anchor : clip;
        return clip.track == anchor.track && clip.lane == anchor.lane && first.start < last.start &&
               first.end() > last.start && first.end() <= last.end();
    };
    const auto selection = timeline.selection();
    if (selection.size() > 1)
    {
        for (const auto index : selection)
            if (compatible(index)) return std::pair{timeline.selected, index};
        return {};
    }
    int candidate = -1;
    for (size_t i = 0; i < project.clips.size(); ++i)
        if (compatible(static_cast<int>(i)) &&
            (candidate < 0 || std::abs(project.clips[i].start - anchor.start) <
             std::abs(project.clips[static_cast<size_t>(candidate)].start - anchor.start)))
            candidate = static_cast<int>(i);
    if (candidate < 0) return {};
    return std::pair{timeline.selected, candidate};
}

void Editor::applyCrossfade()
{
    if (const auto pair = crossfadePair(session.arrangement()); pair && session.crossfade(pair->first, pair->second))
    {
        refreshDirty();
        timeline.repaint();
    }
}

void Editor::showBatchFades()
{
    if (!enabledCommand(editBatchFades)) return;
    const auto project = session.arrangement();
    auto form = std::make_unique<RecordingEditDialog>("Batch fades", "Set fade lengths on the selected audio clips.",
        "Fade in (ms)", "10", 12, "0123456789.");
    form->addTextField("Fade out (ms)", 12);
    form->onSubmit = [safe = juce::Component::SafePointer<Editor>(this), edits = audioSelection(project),
                      revision = project.revision](const juce::String& in, int, const juce::String& out) mutable -> juce::String {
        const auto read = [](const juce::String& input) -> std::optional<double> {
            if (input.isEmpty()) return std::nullopt;
            const auto* first = input.toRawUTF8();
            const auto* end = first + input.getNumBytesAsUTF8();
            double milliseconds = 0;
            const auto result = std::from_chars(first, end, milliseconds, std::chars_format::fixed);
            if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(milliseconds) || milliseconds < 0)
                return std::nullopt;
            return milliseconds / 1000.0;
        };
        auto* editor = safe.getComponent();
        if (!editor || editor->session.revision() != revision)
            return "The clips changed before the fades could be applied.";
        const auto fadeIn = read(in), fadeOut = read(out);
        if ((!in.isEmpty() && !fadeIn) || (!out.isEmpty() && !fadeOut) || (!fadeIn && !fadeOut))
            return "Enter at least one valid fade length.";
        for (auto& [index, clip] : edits)
        {
            juce::ignoreUnused(index);
            if (fadeIn)
            {
                clip.fadeIn = std::min(*fadeIn, clip.duration());
                clip.fadeInOffset = 0;
            }
            if (fadeOut)
            {
                clip.fadeOut = std::min(*fadeOut, clip.duration());
                clip.fadeOutOffset = 0;
            }
        }
        if (editor->session.editClips(edits)) editor->midiEdited();
        return {};
    };
    launchRecordingEdit("Batch fades", std::move(form));
}

void Editor::showClipTiming()
{
    if (!enabledCommand(editClipTiming)) return;
    const auto project = session.arrangement();
    const auto index = timeline.selected;
    const auto initial = project.clips[static_cast<size_t>(index)];
    auto form = std::make_unique<ClipTimingView>(initial, session.sampleRate());
    form->submit = [safe = juce::Component::SafePointer<Editor>(this), index, initial, revision = project.revision]
        (double start, double length, double offset) -> juce::String {
            auto* editor = safe.getComponent();
            if (!editor || editor->session.revision() != revision)
                return "The clip has changed. Reopen its timing settings.";
            if (length <= 0 || start + length > Session::maxTime || offset + length > initial.sourceLimit() + 1.0e-8)
                return "The clip must fit inside the timeline and its source.";
            auto clip = initial;
            clip.start = start;
            clip.in = offset;
            clip.out = std::min(offset + length, clip.sourceLimit());
            if (clip == initial) return {};
            if (!editor->session.editClips({{index, clip}}))
                return "The clip could not be edited.";
            editor->midiEdited();
            return {};
        };
    launchSettingsDialog(std::move(form), *this, tr("Clip timing"));
}

void Editor::healSplit()
{
    const auto selected = timeline.selection();
    if (selected.size() != 2) return;
    int index = -1;
    if (!session.healAudioClips(selected.front(), selected.back(), index))
    {
        setStatus("Select two unchanged adjacent pieces from the same audio source.");
        return;
    }
    timeline.select(index, session.snapshot()[static_cast<size_t>(index)].track);
    midiEdited();
}

void Editor::editClipSync(int command)
{
    if (!enabledCommand(command)) return;
    const auto clips = session.snapshot();
    auto clip = clips[static_cast<size_t>(timeline.selected)];
    const auto playhead = session.position();
    if (command == editSetClipSync)
        clip.syncPoint = clip.in + (playhead - clip.start);
    else if (command == editClearClipSync)
        clip.syncPoint.reset();
    else
        clip.start = playhead - clip.visibleSyncOffset().value_or(0.0);
    if (session.editClips({{timeline.selected, clip}}))
        midiEdited();
}

void Editor::nudgeClips(int direction)
{
    if (!enabledCommand(direction < 0 ? editNudgeLeft : editNudgeRight)) return;
    const std::array steps {1.0 / session.sampleRate(), 0.001, 0.01, 0.1};
    const auto delta = direction * steps[static_cast<size_t>(nudgeAmount)];
    if (timeline.hasMixedSelection())
    {
        editMixedSelection(Session::MixedClipEdit::move, delta);
        return;
    }
    const auto project = session.arrangement();
    if (!timeline.midiSelection().empty())
    {
        const auto timing = project.timing();
        auto clips = midiSelection(project);
        const auto valid = std::all_of(clips.begin(), clips.end(), [&](auto& clip) {
            const auto start = timing.timeAtQuarter(clip.beat) + delta;
            if (start < 0) return false;
            clip.beat = timing.quarterAtTime(start);
            return true;
        });
        if (valid && session.editMidiClips(std::move(clips), {}, project.revision))
        {
            midiEdited();
            return;
        }
    }
    else
    {
        auto clips = audioSelection(project);
        for (auto& item : clips) item.second.start += delta;
        if (session.editClips(clips))
        {
            midiEdited();
            return;
        }
    }
    setStatus("The nudge would move clips outside the timeline.");
}

void Editor::showClipOverrides(juce::Point<int> pointer)
{
    if (!enabledCommand(editClipOverrides))
        return;
    const auto project = session.arrangement();
    const auto index = timeline.selected;
    const auto initial = project.clips[static_cast<size_t>(index)];
    auto form = std::make_unique<ClipOverridesView>(initial);
    form->onEdit = [safe = juce::Component::SafePointer<Editor>(this), index, revision = project.revision]
                   (const Clip& updated, bool undoable) mutable {
        auto* editor = safe.getComponent();
        if (!editor || editor->session.revision() != revision || editor->session.hasRecording())
            return false;
        if (!editor->session.editClips({{index, updated}}, undoable))
            return false;
        revision = editor->session.revision();
        editor->refreshDirty();
        editor->timeline.repaint();
        return true;
    };
    form->onTranspose = [safe = juce::Component::SafePointer<Editor>(this), index] {
        if (auto* editor = safe.getComponent(); editor && editor->timeline.selected == index &&
            editor->enabledCommand(editTransposeAudio))
            editor->showAudioTranspose();
    };
    const auto local = getLocalPoint(nullptr, pointer);
    const juce::Rectangle<int> anchor(local.x, local.y, 1, 1);
    auto& popup = juce::CallOutBox::launchAsynchronously(std::move(form), anchor, this);
    popup.setAlwaysOnTop(true);
    popup.setColour(DawLookAndFeel::calloutSurfaceColourId, panel);
    popup.setDismissalMouseClicksAreAlwaysConsumed(false);
    if (viewport.getBounds().contains(local)) popup.updatePosition(anchor, viewport.getBounds());
}

void Editor::repeatAudioClip()
{
    if (!enabledCommand(editRepeatAudio))
        return;
    auto form = std::make_unique<RecordingEditDialog>("Repeat Clip", "Place copies end to end after the selected clip.",
        "Additional copies", "3", 3, "0123456789", "Repeat");
    form->onSubmit = [safe = juce::Component::SafePointer<Editor>(this), index = timeline.selected,
         revision = session.revision()](juce::String value, int, juce::String) -> juce::String {
            auto* editor = safe.getComponent();
            if (editor == nullptr || editor->session.revision() != revision)
                return {};
            const auto copies = value.getIntValue();
            if (copies <= 0 || copies > Session::maxClipRepeats)
                return trf("Enter a repeat count from 1 to {0}.", {juce::String(Session::maxClipRepeats)});
            const auto last = editor->session.repeatClip(index, copies);
            if (last < 0) return "The copies do not fit on the timeline.";
            const auto clipped = editor->session.snapshot();
            const auto track = clipped[static_cast<size_t>(last)].track;
            std::vector<int> created;
            for (int i = last - copies + 1; i <= last; ++i)
                created.push_back(i);
            editor->timeline.selectMany(created, track);
            editor->midiEdited();
            editor->setStatus(copies == 1 ? tr("Repeated the clip once.")
                                          : trf("Repeated the clip {0} times.", {juce::String(copies)}));
            return {};
        };
    launchRecordingEdit("Repeat Clip", std::move(form));
}

void Editor::showAudioStretch()
{
    if (!enabledCommand(editStretchAudio))
        return;
    const auto project = session.arrangement();
    const auto index = timeline.selected;
    const auto clip = project.clips[static_cast<size_t>(index)];
    const auto tempo = project.timing().bpmAtTime(clip.start);
    const auto firstBar = project.timing().barAtTime(clip.start);
    const auto bars = project.timing().barAtTime(clip.end()) - firstBar;
    auto form = std::make_unique<RecordingEditDialog>("Time Stretch", "Set a new length or match the clip tempo to this project.",
        "Value", juce::String(clip.duration(), 6), 12, "0123456789.,", "Stretch");
    form->addMode("Stretch by", {tr("Length in seconds"), tr("Length in bars"), tr("Source BPM")},
        [seconds = clip.duration(), bars, tempo](int mode) {
            return juce::String(mode == 3 ? tempo : mode == 2 ? bars : seconds, 6);
        });
    form->onSubmit = [safe = juce::Component::SafePointer<Editor>(this), index, clip, firstBar, tempo,
         revision = project.revision](juce::String value, int selected, juce::String) -> juce::String {
            auto* editor = safe.getComponent();
            if (editor == nullptr || editor->session.revision() != revision || editor->stretchBusy)
                return {};
            const auto entered = value.replaceCharacter(',', '.');
            const auto amount = entered.getDoubleValue();
            if (amount <= 0 || entered.indexOfChar('.') != entered.lastIndexOfChar('.'))
                return "Enter a positive stretch value.";
            const auto duration = selected == 2 ? editor->bar.timing().timeAtBar(firstBar + amount) - clip.start :
                                  selected == 3 ? clip.duration() * amount / tempo : amount;
            editor->startAudioStretch(index, clip, duration, revision);
            return {};
        };
    launchRecordingEdit("Time Stretch", std::move(form));
}

void Editor::promptText(const char* title, const char* label, juce::String initial, int limit,
                const char* allowed, std::function<void(juce::String)> callback)
{
    auto form = std::make_unique<RecordingEditDialog>(title, "Apply a setting to the selected material.", label, initial, limit, allowed);
    form->onApply = [callback = std::move(callback)](juce::String value, int, int) { callback(value); };
    launchRecordingEdit(title, std::move(form));
}

void Editor::launchRecordingEdit(const char* title, std::unique_ptr<juce::Component> form)
{
    launchSettingsDialog(std::move(form), *this, tr(title));
}

void Editor::renameAudioRegion()
{
    const auto project = session.arrangement();
    const auto index = timeline.selected;
    if (!juce::isPositiveAndBelow(index, static_cast<int>(project.clips.size())))
        return;
    auto clip = project.clips[static_cast<size_t>(index)];
    const auto take = clip.lane > 0;
    promptText(take ? "Rename take" : "Rename clip", take ? "Take name" : "Clip name",
        take && clip.name.isEmpty() ? tr("Take") + " " + juce::String(clip.lane) : clip.displayName(), 120, {},
        [safe = juce::Component::SafePointer<Editor>(this), index, clip, revision = project.revision](juce::String name) mutable {
            if (auto* editor = safe.getComponent(); editor && editor->session.revision() == revision)
            {
                clip.name = name == clip.source->name ? juce::String{} : name;
                if (editor->session.editClips({{index, clip}})) editor->midiEdited();
            }
        });
}

void Editor::showAudioLoop()
{
    const auto project = session.arrangement();
    if (!enabledCommand(editAudioLoop)) return;
    const auto index = timeline.selected;
    const auto initial = project.clips[static_cast<size_t>(index)];
    const auto range = initial.loop.value_or(AudioLoop{initial.in, initial.out});
    auto form = std::make_unique<RecordingEditDialog>("Audio loop", "Choose a source range to repeat. Drag the clip edge to set its length.",
        "Source loop start (s)", juce::String(range.begin, 9), 24, "0123456789.");
    form->addTextField("Source loop end (s)", 24, juce::String(range.end, 9), "0123456789.");
    form->onSubmit = [safe = juce::Component::SafePointer<Editor>(this), index, initial,
                      revision = project.revision](juce::String start, int, juce::String end) -> juce::String {
        auto* editor = safe.getComponent();
        if (!editor || editor->session.revision() != revision || editor->session.hasRecording())
            return "The clip changed before the loop could be applied.";
        const auto valid = [](const juce::String& value) {
            return value.containsAnyOf("0123456789") && value.containsOnly("0123456789.") &&
                   value.indexOfChar('.') == value.lastIndexOfChar('.');
        };
        if (!valid(start) || !valid(end)) return "Choose a loop start and end within the source audio.";
        auto clip = initial;
        const auto rate = clip.source->rate;
        clip.loop = AudioLoop{std::round(start.getDoubleValue() * rate) / rate, std::round(end.getDoubleValue() * rate) / rate};
        if (initial.loop) clip.loop->cycleBeats = initial.loop->cycleBeats;
        if (!initial.loop) { clip.in = 0; clip.out = initial.duration(); }
        clip.syncPoint.reset();
        if (!clip.validSourceBounds()) return "Choose a loop start and end within the source audio.";
        if (editor->session.editClips({{index, clip}})) editor->midiEdited();
        return {};
    };
    launchRecordingEdit("Audio loop", std::move(form));
}

void Editor::disableAudioLoop()
{
    if (!enabledCommand(editDisableAudioLoop)) return;
    const auto index = timeline.selected;
    auto clip = session.snapshot()[static_cast<size_t>(index)];
    const auto start = clip.sourceTime(0);
    clip.out = std::min(start + clip.duration(), clip.loop->end);
    clip.in = start;
    clip.loop.reset();
    if (session.editClips({{index, clip}})) midiEdited();
}

void Editor::setLoopTempo(double beats)
{
    if (!enabledCommand(editLoopTempo)) return;
    const auto index = timeline.selected;
    auto clip = session.snapshot()[static_cast<size_t>(index)];
    clip.loop->cycleBeats = beats;
    if (session.editClips({{index, clip}})) midiEdited();
}

void Editor::showNormalizeClipPeak()
{
    if (!enabledCommand(editNormalizeClipPeak)) return;
    const auto project = session.arrangement();
    auto form = std::make_unique<RecordingEditDialog>("Normalize clip peaks", "Set a peak target for each selected clip, measured after its envelope and fades.",
        "Peak target (dBFS)", "-1", 12, "-0123456789.");
    form->onSubmit = [safe = juce::Component::SafePointer<Editor>(this), edits = audioSelection(project), revision = project.revision,
                      bpm = project.bpm, meter = project.signature, map = project.tempoChanges]
        (juce::String input, int, juce::String) -> juce::String {
            auto* editor = safe.getComponent();
            if (!editor || editor->session.revision() != revision || editor->session.hasRecording() || editor->stretchBusy)
                return "The clips changed before their peaks could be normalized.";
            const auto digits = input.startsWithChar('-') ? input.substring(1) : input;
            const auto target = input.getDoubleValue();
            if (!digits.containsAnyOf("0123456789") || !digits.containsOnly("0123456789.") ||
                digits.indexOfChar('.') != digits.lastIndexOfChar('.') || target < -60 || target > 0)
                return "Choose a peak level between -60 and 0 dBFS.";
            editor->startClipRender(edits, revision, "Normalizing clip peaks...", [target, bpm, meter, map](Clip& clip, int64_t) {
                return studio::normalizeClipPeak(clip, target, {bpm, meter, map});
            });
            return {};
        };
    launchRecordingEdit("Normalize clip peaks", std::move(form));
}

void Editor::showLoopTempo()
{
    if (!enabledCommand(editLoopTempo)) return;
    const auto project = session.arrangement();
    const auto& clip = project.clips[static_cast<size_t>(timeline.selected)];
    const auto initial = clip.loop->followsTempo() ? clip.loop->cycleBeats : clip.loop->length() * project.timing().bpmAtTime(clip.start) / 60;
    auto form = std::make_unique<RecordingEditDialog>("Follow tempo", "Set the length of one repeat in quarter-note beats. Playback speed and pitch follow tempo.",
        "Beats per repeat", juce::String(std::clamp(initial, 1.0 / 64, 128.0), 6), 12, "0123456789.");
    form->onSubmit = [safe = juce::Component::SafePointer<Editor>(this), selected = timeline.selected, revision = project.revision]
        (juce::String input, int, juce::String) -> juce::String {
            auto* editor = safe.getComponent();
            if (!editor || editor->session.revision() != revision || editor->timeline.selected != selected)
                return "The clip changed before the loop could be applied.";
            const auto beats = input.getDoubleValue();
            if (input.indexOfChar('.') != input.lastIndexOfChar('.') || beats < 1.0 / 64 || beats > 128)
                return "Choose 0.015625 to 128 quarter-note beats.";
            editor->setLoopTempo(beats);
            return {};
        };
    launchRecordingEdit("Follow tempo", std::move(form));
}
}
