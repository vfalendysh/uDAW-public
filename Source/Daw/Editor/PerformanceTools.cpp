#include "Editor.h"
#include "../GuitarHarmony.h"
#include "../SceneLauncherView.h"
#include "../SongSectionsView.h"
#include "../TunerView.h"

namespace studio::app
{
void Editor::updateGuitarHarmony()
{
    if (auto* view = dynamic_cast<GuitarHarmonyView*>(guitarHarmonyWindow->getContentComponent()))
        view->setProjectKey(bar.timing().atTime(session.position()).overrides.key);
}

void Editor::showSceneLauncher(std::optional<TimeRange> selected)
{
    if (session.hasRecording()) return;
    if (!selected && sceneWindow && sceneWindow->isVisible()) { sceneWindow->setVisible(false); return; }
    const auto project = session.arrangement();
    if (!sceneWindow)
    {
        auto form = std::make_unique<SceneLauncherView>(project);
        const juce::Component::SafePointer<Editor> safe(this);
        form->getState = [safe] {
            if (const auto* editor = safe.getComponent()) return editor->session.sceneLauncherState();
            return Session::SceneLauncherState{};
        };
        form->onLaunch = [safe](TimeRange range, Session::SceneQuantize timing, bool repeat) -> juce::String {
            auto* editor = safe.getComponent();
            if (!editor) return "Could not launch the selected scene.";
            if (editor->session.hasRecording()) return "Finish recording before launching a scene.";
            if (!editor->devices.getCurrentAudioDevice()) return "Select a playback device before launching a scene.";
            if (!editor->session.launchScene(range, timing, repeat)) return "Could not launch the selected scene.";
            editor->updateControls();
            return {};
        };
        form->onStop = [safe] {
            if (auto* editor = safe.getComponent()) { editor->session.stop(); editor->updateControls(); }
        };
        form->onCapture = [safe](bool enabled) {
            if (auto* editor = safe.getComponent()) editor->session.recordScenePerformance(enabled);
        };
        form->onShowClipLauncher = [safe] { if (auto* editor = safe.getComponent()) editor->showClipLauncher(); };
        form->onClear = [safe] {
            if (auto* editor = safe.getComponent()) editor->session.clearScenePerformance();
        };
        form->onAppend = [safe] {
            auto* editor = safe.getComponent();
            if (!editor) return juce::String{};
            TimeRange added;
            if (const auto error = editor->session.appendScenePerformance(added); error.isNotEmpty()) return error;
            editor->session.seek(added.start);
            editor->midiEdited();
            return juce::String("Added the scene performance to the timeline.");
        };
        sceneWindow.reset(createSettingsDialog(std::move(form), *this, tr("Scene launcher")));
    }
    if (auto* view = dynamic_cast<SceneLauncherView*>(sceneWindow->getContentComponent()))
    {
        view->update(project);
        if (selected) view->select(*selected);
    }
    sceneWindow->setVisible(true);
    sceneWindow->toFront(true);
}

void Editor::showSongSections()
{
    if (!sectionsWindow)
    {
        auto view = std::make_unique<SongSectionsView>(session.arrangement());
        const auto safe = juce::Component::SafePointer<SongSectionsView>(view.get());
        view->seek = [this](TimeRange section, bool start) {
            if (session.hasRecording()) return;
            if (start) changeRange(section);
            session.seek(section.start);
            timeline.repaint();
            if (start && !session.isPlaying() && play.isEnabled()) togglePlayback();
        };
        view->moveSection = [this, safe](int from, int to, int row) {
            if (const auto error = session.reorderSection(from, to); error.isNotEmpty())
            {
                if (safe) safe->setStatus(error);
            }
            else
            {
                if (safe) safe->update(session.arrangement(), row);
                midiEdited();
            }
        };
        view->openScene = [this](TimeRange range) { showSceneLauncher(range); };
        view->duplicateSection = [this, safe](int marker) {
            if (const auto error = session.placeSection(marker, timeline.snapTime(session.position()), false); error.isNotEmpty())
            {
                if (safe) safe->setStatus(error);
            }
            else midiEdited();
        };
        sectionsWindow.reset(createSettingsDialog(std::move(view), *this, tr("Song sections")));
    }
    if (auto* view = dynamic_cast<SongSectionsView*>(sectionsWindow->getContentComponent())) view->update(session.arrangement());
    sectionsWindow->setName(tr("Song sections"));
    sectionsWindow->setVisible(true);
    sectionsWindow->toFront(true);
}

void Editor::showGuitarHarmony()
{
    if (!guitarHarmonyWindow)
        guitarHarmonyWindow.reset(createSettingsDialog(std::make_unique<GuitarHarmonyView>(), *this, tr("Guitar Harmony")));
    updateGuitarHarmony();
    guitarHarmonyWindow->setVisible(true);
    guitarHarmonyWindow->toFront(true);
}

void Editor::showTuner()
{
    if (tunerWindow && tunerWindow->isVisible())
    {
        tunerWindow->closeButtonPressed();
        return;
    }
    const auto track = selectedTrackData();
    if (session.hasRecording() || !track || !track->acceptsAudio() || track->frozen || track->inputDevice.isEmpty() ||
        assignedInputProblem(*track).isNotEmpty())
    {
        setStatus("Select an audio track with an available input and stop recording to use the tuner.");
        return;
    }
    if (!tunerWindow)
    {
        tunerWindow = std::make_unique<AudioToolWindow>("Tuner", *this, std::make_unique<TunerView>());
        tunerWindow->onClose = [this] {
            tunerTrack.reset();
            updateMonitoring(session.arrangement());
            getTopLevelComponent()->toFront(true);
        };
    }
    tunerTrack = track->id;
    auto& tuner = *static_cast<TunerView*>(tunerWindow->getContentComponent());
    static_assert(tunerStyles.size() == AppPreferences::tunerVisualizationCount);
    tuner.setStyle(appPreferences.tunerVisualization);
    tuner.onStyleChanged = [this](int mode) {
        appPreferences.tunerVisualization = mode;
        preferences.saveTunerVisualization(mode);
    };
    tuner.setTransportWidth(stop.getWidth());
    tunerWindow->openCentredOn(*this);
    updateMonitoring(session.arrangement());
    tuner.update(tunerSource, {});
}
}
