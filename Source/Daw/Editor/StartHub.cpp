#include "Editor.h"
#include "../StartHubView.h"

namespace studio::app
{
using startHub::StartHubView;
void Editor::showStartHub()
{
    if (!enabledCommand(fileStartHub)) return;
    auto view = std::make_unique<StartHubView>();
    const auto safe = juce::Component::SafePointer<Editor>(this);
    view->enabled = [safe](int command) { return safe && safe->enabledCommand(command); };
    view->open = [safe](int command) {
        if (!safe || !safe->startHubWindow) return;
        safe->startHubWindow->closeButtonPressed();
        juce::MessageManager::callAsync([safe, command] {
            if (!safe || !safe->enabledCommand(command)) return;
            if (command == appSettings) safe->showAppSettings(AppSettingsView::Page::playback);
            else safe->runCommand(command);
        });
    };
    const auto preview = std::make_shared<std::shared_ptr<const AudioSource>>();
    view->play = [safe, preview](const Clip& clip) {
        if (!safe || !safe->devices.getCurrentAudioDevice() || safe->session.isPlaying() ||
            safe->session.isPreviewingAudio() || safe->session.hasRecording() ||
            safe->looperSession.isPlaying() || safe->looperSession.hasRecording())
            return false;
        auto audio = Session::renderSoundPreview(Track{}, clip, safe->session.sampleRate(), 120);
        if (!audio || !safe->session.previewAudio(audio)) return false;
        *preview = std::move(audio);
        return true;
    };
    view->stop = [safe, preview] {
        if (safe && *preview) safe->session.stopPreviewOf(**preview);
        preview->reset();
    };
    view->refreshLinks();
    auto* form = view.get();
    startHubWindow = launchSettingsDialog(std::move(view), *this, tr("Start Hub"));
    form->focusFirstLink();
}
}
