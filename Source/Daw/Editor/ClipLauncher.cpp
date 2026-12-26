#include "Editor.h"
#include "../ClipLauncherView.h"

namespace studio::app
{
void Editor::refreshClipLauncher(const Arrangement& project)
{
    if (clipLauncherWindow && clipLauncherWindow->isVisible())
        if (auto* view = dynamic_cast<ClipLauncherView*>(clipLauncherWindow->getContentComponent()))
        {
            view->update(project);
            view->updatePlayback(session.launcherTrackStates());
            view->updateCapture(session.launcherCaptureState(), session.isPlaying());
        }
}

void Editor::refreshClipLauncherPlayback()
{
    if (clipLauncherWindow && clipLauncherWindow->isVisible())
        if (auto* view = dynamic_cast<ClipLauncherView*>(clipLauncherWindow->getContentComponent()))
        {
            view->updatePlayback(session.launcherTrackStates());
            view->updateCapture(session.launcherCaptureState(), session.isPlaying());
        }
}

void Editor::showClipLauncher()
{
    if (session.hasRecording()) return;
    if (clipLauncherWindow && clipLauncherWindow->isVisible())
    {
        clipLauncherWindow->setVisible(false);
        return;
    }
    const auto project = session.arrangement();
    if (!clipLauncherWindow)
    {
        auto form = std::make_unique<ClipLauncherView>(project);
        const juce::Component::SafePointer<Editor> safe(this);
        const juce::Component::SafePointer<ClipLauncherView> view(form.get());
        form->addScene = [safe, view](juce::String name) -> juce::String {
            auto* owner = safe.getComponent();
            if (!owner) return {};
            juce::Uuid created;
            const auto error = owner->session.addLauncherScene(name, owner->session.revision(), created);
            if (error.isEmpty())
            {
                owner->midiEdited();
                if (view) view->selectScene(created);
            }
            return error;
        };
        form->editScene = [safe](juce::Uuid id, Session::LauncherSceneEdit edit, juce::String name) -> juce::String {
            auto* owner = safe.getComponent();
            if (!owner) return {};
            const auto error = owner->session.editLauncherScene(id, edit, name, owner->session.revision());
            if (error.isEmpty()) owner->midiEdited();
            return error;
        };
        form->editCell = [safe](juce::Uuid scene, juce::Uuid track, juce::String name, bool loop, bool clear) -> juce::String {
            auto* owner = safe.getComponent();
            if (!owner) return {};
            const auto error = owner->session.editLauncherCell(scene, track, name, loop, clear, owner->session.revision());
            if (error.isEmpty()) owner->midiEdited();
            return error;
        };
        form->useSelection = [safe](juce::Uuid scene, juce::Uuid track) -> juce::String {
            auto* owner = safe.getComponent();
            if (!owner || owner->timeline.hasMixedSelection()) return "Select one audio or MIDI clip in the arrangement.";
            const auto audio = owner->timeline.selection();
            const auto& midi = owner->timeline.midiSelection();
            if (audio.size() + midi.size() != 1) return "Select one audio or MIDI clip in the arrangement.";
            const auto event = audio.empty() ? std::variant<int, juce::Uuid>{midi.front()}
                                             : std::variant<int, juce::Uuid>{audio.front()};
            const auto error = owner->session.putLauncherClip(scene, track, event, owner->session.revision());
            if (error.isEmpty()) owner->midiEdited();
            return error;
        };
        form->dropClip = [safe](juce::Uuid scene, juce::Uuid track, const juce::DragAndDropTarget::SourceDetails& details)
            -> juce::String {
            auto* owner = safe.getComponent();
            if (!owner || details.sourceComponent.get() != &owner->timeline || details.description.toString() != "udaw-launcher-clip" ||
                !owner->timeline.launcherDrag)
                return "Drop an audio or MIDI clip from the arrangement.";
            const auto drag = std::exchange(owner->timeline.launcherDrag, std::nullopt);
            const auto error = owner->session.putLauncherClip(scene, track, drag->event, drag->revision);
            if (error.isEmpty()) owner->midiEdited();
            return error;
        };
        form->launch = [safe](juce::Uuid scene, std::optional<juce::Uuid> track, Session::SceneQuantize grid) -> juce::String {
            auto* owner = safe.getComponent();
            if (!owner || owner->projectOpenJob) return "The clip launcher is unavailable.";
            const auto error = owner->session.launchClipCells(scene, track, grid);
            if (error.isEmpty())
            {
                owner->stopSoundPreview();
                owner->refreshClipLauncherPlayback();
            }
            return error;
        };
        form->returnToArrangement = [safe](std::optional<juce::Uuid> track, Session::SceneQuantize grid) -> juce::String {
            auto* owner = safe.getComponent();
            if (!owner || owner->projectOpenJob) return "The clip launcher is unavailable.";
            const auto error = owner->session.returnLauncherToArrangement(track, grid);
            owner->refreshClipLauncherPlayback();
            return error;
        };
        form->preview = [safe, view](juce::Uuid sceneId, juce::Uuid trackId) -> juce::String {
            auto* owner = safe.getComponent();
            if (!owner || owner->session.hasRecording()) return "Finish recording before previewing a clip.";
            const auto project = owner->session.arrangement();
            const auto* scene = project.clipLauncher ? findLauncherScene(*project.clipLauncher, sceneId) : nullptr;
            const auto* cell = scene ? findLauncherCell(*scene, trackId) : nullptr;
            const auto* source = cell ? findLauncherSource(*project.clipLauncher, *cell) : nullptr;
            if (!source || !launcherSourceAvailable(*source)) return "The clip audio or MIDI source is unavailable.";
            const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& item) { return item.id == trackId; });
            if (track == project.tracks.end() || !launcherTrackAccepts(*track, std::holds_alternative<MidiClip>(*source)))
                return "The destination track cannot preview this clip.";
            const auto finished = [view](bool playing) {
                if (view) view->setStatus(playing ? "Previewing the launcher clip." : "Could not preview the launcher clip.");
            };
            if (const auto* audio = std::get_if<LauncherAudio>(source))
                owner->previewTrackSound(*track, audio->clip, {}, false, false, false, finished);
            else
            {
                const auto& midi = std::get<MidiClip>(*source);
                auto pattern = std::make_shared<MidiPattern>(*midi.pattern);
                for (auto& note : pattern->notes) note.key += midi.transpose;
                std::erase_if(pattern->notes, [](const auto& note) { return !juce::isPositiveAndBelow(note.key, 128); });
                owner->previewTrackSound(*track, {}, std::move(pattern), false, false, false, finished);
            }
            return "Preparing clip preview...";
        };
        bindLauncherCapture(*form);
        clipLauncherWindow.reset(createSettingsDialog(std::move(form), *this, tr("Clip Launcher")));
    }
    clipLauncherWindow->setVisible(true);
    refreshClipLauncher(project);
    clipLauncherWindow->toFront(true);
}
}
