#include "Editor.h"
#include "../../Shared/UserWorkspace.h"
#include "../SoundLibraryView.h"

namespace studio::app
{
juce::File Editor::libraryFile() { return userWorkspace::root().getChildFile("Sound Library.json"); }

juce::File Editor::patchFolder() { return userWorkspace::folder(userWorkspace::patches); }

LibraryPreferences Editor::readLibraryPreferences()
{
    const auto file = libraryFile();
    return LibraryPreferences::read(file.existsAsFile() ? file : AppPreferences::defaultFile().getSiblingFile("Sound Library.json"));
}

void Editor::refreshLoopLibrary(juce::Component::SafePointer<SoundLibraryView> view)
{
    auto* browser = view.getComponent();
    if (!browser) return;
    browser->setStatus("Indexing sounds...");
    auto folders = browser->preferences.folders;
    folders.addIfNotAlreadyThere(userWorkspace::folder(userWorkspace::loops).getFullPathName());
    if (!juce::Thread::launch([view, folders = std::move(folders), request = ++browser->scanRequest] {
        std::vector<LibrarySound> sounds;
        try { sounds = scanLoopLibrary(folders); }
        catch (const std::exception&) {}
        juce::MessageManager::callAsync([view, request, sounds = std::move(sounds)]() mutable {
            if (auto* form = view.getComponent(); form && form->scanRequest == request)
            {
                if (sounds.empty()) form->setStatus("Could not index the sound library.");
                else form->replace(std::move(sounds));
            }
        });
    }))
        browser->setStatus("Could not index the sound library.");
}

void Editor::manageLibraryFolders(juce::Component::SafePointer<SoundLibraryView> view)
{
    auto* browser = view.getComponent();
    if (!browser) return;
    const auto folders = browser->preferences.folders;
    DawMenu menu{appPreferences.keyBindings}, remove{appPreferences.keyBindings};
    menu.addItem(1, "Add folder...");
    for (int i = 0; i < folders.size(); ++i) remove.addItem(2 + i, folders[i]);
    menu.addSubMenu("Remove folder", remove, !folders.isEmpty());
    menu.showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), view, folders](int action) {
        auto* editor = safe.getComponent();
        auto* form = view.getComponent();
        if (!editor || !form || action == 0) return;
        if (action == 1)
        {
            editor->choosePath("Add a sound folder", userWorkspace::folder(userWorkspace::loops), "*",
                              juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                [view](Editor&, const juce::File& folder) {
                    if (auto* panelView = view.getComponent(); panelView && folder.isDirectory() && panelView->preferences.folders.size() < 64)
                    {
                        panelView->preferences.folders.addIfNotAlreadyThere(folder.getFullPathName(), true);
                        if (panelView->save) panelView->save(panelView->preferences);
                        refreshLoopLibrary(view);
                    }
                });
        }
        else if (juce::isPositiveAndBelow(action - 2, folders.size()))
        {
            form->preferences.folders.removeString(folders[action - 2]);
            if (form->save) form->save(form->preferences);
            refreshLoopLibrary(view);
        }
    });
}

LibraryDestination Editor::soundLibraryDestination() const
{
    return resolveLibraryDestination(timeline.timing(), timeline.snapTime(session.position()));
}

void Editor::loadLibraryLoop(juce::Component::SafePointer<SoundLibraryView> view, LibrarySound item,
                             LibraryHandoffOptions options, int bars, bool preview)
{
    auto* browser = view.getComponent();
    if (!browser || projectOpenJob || session.hasRecording()) return;
    const auto start = timeline.snapTime(session.position());
    const auto project = session.arrangement();
    const auto timing = project.timing();
    const auto local = timing.atTime(start);
    const auto destination = resolveLibraryDestination(timing, start);
    const auto tempo = destination.tempo;
    const auto handoff = resolveLibraryHandoff(item, destination, options);
    const auto sync = options.matchTempo && (item.builtIn() || item.kind == LibrarySound::Kind::midi || item.bpm > 0);
    const auto rate = session.sampleRate();
    const auto target = selectedTrackData();
    const auto midiTrack = target && target->isMidi ? std::optional{target->id} : std::nullopt;
    const auto audioTrack = target && target->acceptsAudio() && !target->frozen
        ? timeline.selectedTrack : static_cast<int>(project.tracks.size());
    if (preview)
    {
        stopSoundPreview();
        browser->previewRequest = soundPreviewRequest;
    }
    const auto request = browser->previewRequest;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    browser->setStatus(preview ? "Preparing preview..." : "Preparing loop...");
    if (!juce::Thread::launch([safe, view, item, sync, bars, preview, start, tempo, meter = local.meter, rate,
                               midiTrack, audioTrack, request, handoff, revision = project.revision,
                               budget = session.audioMemoryAvailable()] {
        juce::String error;
        std::shared_ptr<const AudioSource> audio;
        std::optional<MidiPattern> pattern;
        const auto loopTempo = sync || item.bpm == 0 ? tempo : item.bpm;
        try
        {
            if (item.kind == LibrarySound::Kind::midi)
            {
                pattern.emplace();
                if (item.builtIn()) *pattern = makeDrumLoop(item.preset, bars, sync ? meter : TimeSignature{});
                else error = Session::readMidiLoop(item.file, *pattern);
                if (preview && error.isEmpty())
                {
                    Track instrument;
                    instrument.isMidi = true;
                    instrument.drumKit = item.builtIn();
                    audio = Session::renderSoundPreview(std::move(instrument), {}, rate, loopTempo,
                                                       std::make_shared<MidiPattern>(*pattern));
                }
            }
            else if (item.builtIn())
                audio = Session::renderRhythmLoop(item.preset, bars, loopTempo, sync ? meter : TimeSignature{}, rate);
            else
                error = prepareLibraryAudio(item, handoff, rate, budget, preview, audio);
        }
        catch (const std::exception&) { error = "Could not prepare the sound."; }
        juce::MessageManager::callAsync([safe, view, item, preview, request, sync, revision, start, midiTrack, audioTrack,
                                        audio = std::move(audio), pattern = std::move(pattern), error]() mutable {
            auto* editor = safe.getComponent();
            auto* form = view.getComponent();
            if (!editor || !form || !form->isShowing()) return;
            if (preview && (editor->soundPreviewRequest != request || editor->session.revision() != revision || editor->projectOpenJob)) return;
            if (error.isNotEmpty()) { form->setStatus(error); return; }
            if (preview)
            {
                const auto playing = audio && editor->session.previewAudio(std::move(audio), sync);
                form->setStatus(playing ? "Previewing sound." : "Could not preview the sound.");
                return;
            }
            if (editor->projectOpenJob || editor->session.revision() != revision || editor->session.hasRecording())
            {
                form->setStatus("The project changed before the loop could be placed.");
                return;
            }
            if (pattern)
            {
                juce::Uuid id;
                if (!editor->session.placeLoopPattern(item.name, std::move(*pattern), start, midiTrack, item.builtIn(), revision, id))
                {
                    form->setStatus("Could not place the MIDI loop.");
                    return;
                }
                const auto placed = editor->findMidiClip(id);
                const auto current = editor->session.arrangement();
                const auto row = std::find_if(current.tracks.begin(), current.tracks.end(), [&](const Track& track) {
                    return placed && track.id == placed->track;
                });
                if (row != current.tracks.end()) editor->timeline.selectMidi(id, static_cast<int>(row - current.tracks.begin()));
            }
            else if (audio)
            {
                int index = -1;
                if (const auto failed = editor->session.pasteClip({audio, 0, 0, audio->duration()}, audioTrack, start, index); failed.isNotEmpty())
                {
                    form->setStatus(failed);
                    return;
                }
                editor->timeline.select(index, audioTrack);
            }
            else { form->setStatus("Could not prepare the sound."); return; }
            editor->midiEdited();
            form->setStatus("Placed a loop at the playhead.");
        });
    }))
        browser->setStatus("Could not prepare the sound.");
}
}
