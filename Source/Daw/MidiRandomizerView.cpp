#include "Editor/Editor.h"
#include "MidiRandomizer.h"
#include "SoundToolViews.h"

#if defined(UDAW_ENABLE_TESTS)
#include "Tests/Window/DialogAudit.h"
#endif

namespace studio::app
{
namespace
{
class MidiRandomizerView final : public SoundToolView
{
public:
    MidiRandomizerView(MusicalKey initial, randomizer::BarLengths lengthsIn)
        : SoundToolView("MIDI Randomizer", "Preview a melody and add it to the selected instrument track.",
                        TrackBadge::piano, "Phrase"), lengths(lengthsIn)
    {
        using Grid = SettingsPanel;
        setComponentID("midi-randomizer");
        constexpr std::array names {"Key", "Scale", "Octave", "Bars"};
        for (size_t i = 0; i < choices.size(); ++i)
        {
            Grid::styleChoice(choices[i], names[i]);
            addRow(labels[i], choices[i], names[i]);
            choices[i].onChange = [this] { refresh(); };
        }
        for (int i = 0; i < 12; ++i)
            choices[0].addItem(juce::MidiMessage::getMidiNoteName(60 + i, true, false, 4), i + 1);
        choices[0].setSelectedId(std::max(0, initial.root) + 1, juce::dontSendNotification);
        configureChoice(choices[1], MusicalKey::names, initial.scale);
        for (int i = 1; i <= 6; ++i) choices[2].addItem(juce::String(i), i);
        choices[2].setSelectedId(4, juce::dontSendNotification);
        for (int bars : {1, 2, 4, 8}) choices[3].addItem(juce::String(bars), bars);
        choices[3].setSelectedId(4, juce::dontSendNotification);
        constexpr std::array captions {"Density (%)", "Syncopation (%)", "Variation (%)", "Seed"};
        constexpr std::array defaults {55, 35, 40, 1};
        for (size_t i = 0; i < sliders.size(); ++i)
        {
            addRow(labels[i + 4], sliders[i], captions[i]);
            configureSlider(sliders[i], i == 3 ? 1 : 0, i == 3 ? 65535 : 100, 1, defaults[i]);
            sliders[i].onValueChange = [this] { refresh(); };
        }
        for (auto* button : {&reroll, &preview, &stop})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            panelContent.addAndMakeVisible(button);
        }
        reroll.onClick = [this] {
            const auto old = juce::roundToInt(sliders[3].getValue());
            const auto next = (old + juce::Random::getSystemRandom().nextInt(65534)) % 65535 + 1;
            sliders[3].setValue(next, juce::sendNotificationSync);
        };
        preview.onClick = [this] { if (audition) audition(pattern); };
        stop.onClick = [this] { if (silence) silence(); };
        apply = [this] {
            if (commit && commit(pattern)) return true;
            setStatus("The project changed. Reopen MIDI Randomizer.");
            return false;
        };
        panelContent.addAndMakeVisible(roll);
        layout = [this](juce::Rectangle<int> area) {
            // SettingsPanel includes its outline in the inset. Leave the
            // full shared padding clear inside the three visible strokes.
            area = withScrollGutter(area).reduced(outline, 0).withTrimmedBottom(outline);
            roll.setBounds(area.removeFromTop(rollHeight));
            area.removeFromTop(Grid::padding);
            for (size_t i = 0; i < choices.size(); ++i) placeRow(area, labels[i], choices[i]);
            for (size_t i = 0; i < sliders.size(); ++i) placeRow(area, labels[4 + i], sliders[i]);
            auto actions = area.removeFromTop(Grid::rowHeight);
            reroll.setBounds(Grid::nextColumn(actions, 3));
            preview.setBounds(Grid::nextColumn(actions, 2));
            stop.setBounds(actions);
        };
        setPreferredContentSize(580, content, content);
        refresh();
    }

    ~MidiRandomizerView() override { if (silence) silence(); }
    std::function<bool(const MidiPattern&)> commit;
    std::function<void(const MidiPattern&)> audition;
    std::function<void()> silence, startPreview;

private:
    static constexpr int outline = 1;
    static constexpr int rollHeight = 96;
    static constexpr int content = outline + rollHeight + 9 * (SettingsPanel::rowHeight + SettingsPanel::padding);
    struct Roll final : juce::Component
    {
        MidiPattern notes;
        randomizer::BarLengths bars{};
        void paint(juce::Graphics& g) override
        {
            g.fillAll(background);
            g.setColour(grid);
            g.drawRect(getLocalBounds());
            if (notes.notes.empty()) return;
            auto inside = getLocalBounds().reduced(1 + SettingsPanel::padding);
            const float unit = inside.getWidth() / static_cast<float>(notes.beats);
            const auto x = [&](double beat) { return inside.getX() + static_cast<float>(beat) * unit; };
            double at = 0;
            for (const auto length : bars)
            {
                at += length;
                if (at >= notes.beats) break;
                g.drawVerticalLine(juce::roundToInt(x(at)), static_cast<float>(inside.getY()), static_cast<float>(inside.getBottom()));
            }
            const auto base = notes.notes.front().key;
            g.setColour(accent);
            for (const auto& note : notes.notes)
                g.fillRect(x(note.beat), static_cast<float>(inside.getBottom() - 4 - (note.key - base) * 5),
                           std::max(1.0f, unit * static_cast<float>(note.length)), 4.f);
        }
    } roll;
    randomizer::BarLengths lengths;
    MidiPattern pattern;
    std::array<juce::ComboBox, 4> choices;
    std::array<juce::Slider, 4> sliders;
    std::array<juce::Label, 8> labels;
    juce::TextButton reroll {tr("New seed")}, preview {tr("Preview")}, stop {tr("Stop")};

    void refresh()
    {
        if (silence) silence();
        const auto read = [&](size_t i) { return juce::roundToInt(sliders[i].getValue()); };
        const MusicalKey key {choices[0].getSelectedItemIndex(), choices[1].getSelectedItemIndex()};
        pattern = randomizer::compose({key, choices[3].getSelectedId(), read(3), read(0), read(1), read(2),
                                       choices[2].getSelectedId()}, lengths);
        roll.notes = pattern;
        roll.bars = lengths;
        roll.repaint();
        setStatus({});
    }
};
}

void Editor::showMidiRandomizer()
{
    if (!enabledCommand(trackMidiRandomizer)) return;
    const auto track = selectedTrackData();
    if (!track) return;
    const auto project = session.arrangement();
    const auto timing = project.timing();
    const auto firstBar = static_cast<int>(std::floor(timing.barAtTime(project.range.valid() ? project.range.start : session.position()) + 1.0e-9));
    const auto start = timing.timeAtBar(firstBar);
    const auto at = timing.quarterAtBar(firstBar);
    const auto id = track->id;
    const auto revision = project.revision;
    auto form = std::make_unique<MidiRandomizerView>(timing.keyAtQuarter(at), randomizer::barLengths(timing, firstBar));
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto view = juce::Component::SafePointer<MidiRandomizerView>(form.get());
    struct Preview
    {
        uint64_t ticket = 0;
        bool posted = false;
        std::optional<MidiPattern> pending;
        std::shared_ptr<std::atomic<bool>> cancel;
        randomizer::PreviewCache cache;
    };
    auto preview = std::make_shared<Preview>();
    form->silence = [safe, preview] {
        preview->pending.reset();
        if (preview->cancel) preview->cancel->store(true);
        if (safe && preview->ticket && preview->ticket == safe->soundPreviewRequest) safe->stopSoundPreview();
        preview->ticket = 0;
    };
    form->startPreview = [safe, view, id, revision, start, at, preview] {
        preview->posted = false;
        if (!safe || !view || !view->isShowing() || preview->cancel || !preview->pending) return;
        auto pattern = std::move(*preview->pending);
        preview->pending.reset();
        const auto ticket = preview->ticket;
        if (ticket != safe->soundPreviewRequest) return;
        if (safe->projectOpenJob || safe->session.revision() != revision || safe->session.hasRecording())
            return view->setStatus("The project changed. Reopen MIDI Randomizer.");
        const auto current = safe->session.arrangement();
        const auto it = std::find_if(current.tracks.begin(), current.tracks.end(), [id](const Track& t) { return t.id == id; });
        if (current.revision != revision || it == current.tracks.end())
            return view->setStatus("The project changed. Reopen MIDI Randomizer.");

        const auto rate = safe->session.sampleRate();
        const auto live = it->instrument && !it->instrument->bypassed ? it->instrument->live : nullptr;
        const auto changes = live ? live->changes() : 0;
        randomizer::PreviewKey key {std::move(pattern), rate, revision, changes, live};
        view->setStatus({});
        if (auto audio = preview->cache.find(key))
        {
            if (!safe->session.previewAudio(std::move(audio))) view->setStatus("Could not preview the sound.");
            return;
        }

        Arrangement isolated;
        isolated.bpm = current.bpm;
        isolated.signature = current.signature;
        isolated.tempoChanges = current.tempoChanges;
        isolated.tracks.push_back(*it);
        auto& sound = isolated.tracks.front();
        sound.plugins.clear();
        sound.outputGroup = juce::Uuid::null();
        sound.sends = {};
        sound.automation = {};
        sound.mix.muted = sound.mix.solo = false;

        std::shared_ptr<PluginRuntime> offline;
        if (sound.instrument)
        {
            if (!sound.instrument->bypassed)
            {
                juce::String error;
                if (live) offline = PluginRuntime::cloneForOffline(*sound.instrument, rate, error, true);
                if (!offline) return view->setStatus("Could not preview the sound.");
            }
            sound.instrument->live = offline;
        }
        isolated.midiClips.push_back({juce::Uuid{}, id, "MIDI Randomizer", at, key.pattern.beats,
                                       std::make_shared<const MidiPattern>(key.pattern)});

        auto cancel = preview->cancel = std::make_shared<std::atomic<bool>>(false);
        // Keep the hosted instance alive through the message-thread completion.
        // The worker only processes audio on the independent offline instance.
        auto complete = [safe, view, preview, ticket, key = std::move(key), offline]
                              (std::shared_ptr<const AudioSource> audio) mutable {
            offline.reset();
            preview->cancel.reset();
            if (!safe || !view || !view->isShowing()) return;
            if (ticket == safe->soundPreviewRequest)
            {
                const auto live = key.instrument.lock();
                if (!audio || safe->projectOpenJob || safe->session.revision() != key.revision ||
                    safe->session.hasRecording() || safe->session.sampleRate() != key.rate ||
                    (live && live->changes() != key.instrumentChanges) || !safe->session.previewAudio(audio))
                    view->setStatus("Could not preview the sound.");
                else
                    preview->cache.store(std::move(key), std::move(audio));
            }
            view->startPreview();
        };
        if (!juce::Thread::launch([start, rate, cancel, isolated = std::move(isolated), complete = std::move(complete)]() mutable {
            auto audio = randomizer::render(std::move(isolated), start, rate, *cancel);
            juce::MessageManager::callAsync([complete = std::move(complete), audio = std::move(audio)]() mutable {
                complete(std::move(audio));
            });
        }))
        {
            preview->cancel.reset();
            view->setStatus("Could not preview the sound.");
        }
    };
    form->audition = [safe, view, preview](const MidiPattern& pattern) {
        if (!safe || !view) return;
        view->silence();
        preview->ticket = ++safe->soundPreviewRequest;
        preview->pending = pattern;
        if (preview->cancel || preview->posted) return;
        preview->posted = juce::MessageManager::callAsync([view] { if (view) view->startPreview(); });
        if (!preview->posted) view->setStatus("Could not preview the sound.");
    };
    form->commit = [safe, id, revision, start, row = timeline.selectedTrack, view](const MidiPattern& pattern) {
        juce::Uuid clip;
        if (!safe || safe->projectOpenJob || safe->session.hasRecording() ||
            !safe->session.placeLoopPattern(tr("MIDI Randomizer"), pattern, start, id, false, revision, clip)) return false;
        if (view) view->silence();
        safe->timeline.selectMidi(clip, row);
        safe->midiEdited();
        return true;
    };
    midiGeneratorWindow = launchSettingsDialog(std::move(form), *this, tr("MIDI Randomizer"));
}
#if defined(UDAW_ENABLE_TESTS)
void captureRandomizer(DialogAudit& audit)
{
    MidiRandomizerView view({0, 0}, randomizer::barLengths(audit.project.timing(), 1));
    audit.capture("MIDI Randomizer", view);
}
#endif
}
