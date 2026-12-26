#pragma once

#include "AutoScore.h"
#include "MuseChart.h"
#include "MuseWheel.h"
#include "MuseChordShapes.h"
#include "MuseProgressions.h"

namespace studio
{
struct MuseMatch
{
    MusicalKey key;
    int coverage = 0;
};

struct MuseAnalysis
{
    std::vector<MuseMatch> matches;
    unsigned sourcePitches = 0;
    std::vector<MuseNote> notes;
};

inline MuseAnalysis museMatches(const Arrangement& project, int row,
                                                const std::atomic<bool>& cancelled, juce::String& error, TimeRange range = {})
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(project.tracks.size()))) return {};
    const auto& track = project.tracks[static_cast<size_t>(row)];
    MuseAnalysis result;
    const auto timing = project.timing();
    const auto begin = range.valid() ? timing.quarterAtTime(range.start) : 0.0;
    const auto limit = range.valid() ? timing.quarterAtTime(range.end) : timing.quarterAtTime(Session::maxTime);
    constexpr size_t maximumNotes = 65536;
    std::array<double, 12> pitches {};
    double lastEnd = -1;
    int endingPitch = -1;
    const auto addNote = [&](int pitch, double start, double end, double weight = 1.0) {
        start = std::max(start, begin);
        end = std::min(end, limit);
        if (end <= start || weight <= 0 || !juce::isPositiveAndBelow(pitch, 128)) return;
        const auto note = static_cast<size_t>(pitch % 12);
        pitches[note] += (end - start) * weight;
        result.notes.push_back({start, end, pitch, weight});
        if (end >= lastEnd)
        {
            lastEnd = end;
            endingPitch = static_cast<int>(note);
        }
    };
    if (track.isMidi && !track.frozen)
    {
        for (const auto& clip : project.midiClips)
        {
            if (cancelled.load(std::memory_order_relaxed)) return {};
            if (clip.track != track.id || clip.muted || clip.takeLane != 0 || !clip.pattern) continue;
            const auto period = clip.pattern->beats;
            if (period <= 0) continue;
            for (const auto& note : clip.pattern->notes)
            {
                if (note.beat >= clip.length || note.chance <= 0 || clip.beat >= limit || clip.end() <= begin) continue;
                const auto duration = std::min(note.length, period - note.beat);
                const auto onset = clip.beat + note.beat;
                const auto first = std::max(0.0, std::floor((begin - onset - duration) / period) + 1.0);
                for (auto repeat = first; onset + repeat * period < std::min(limit, clip.end()); ++repeat)
                {
                    if (cancelled.load(std::memory_order_relaxed)) return {};
                    if (result.notes.size() == maximumNotes)
                    {
                        error = "Choose a shorter phrase to analyse.";
                        return {};
                    }
                    const auto start = onset + repeat * period;
                    addNote(transposedMidiKey(clip, track, timing, start, note.key), start,
                            std::min(start + duration, clip.end()), note.chance * 0.01);
                }
            }
        }
    }
    else
    {
        AutoScore notes;
        error = transcribeAutoScore(project, row, notes, cancelled, range.start, range.end);
        if (error.isNotEmpty()) return {};
        for (const auto& note : notes) addNote(note.pitch, timing.quarterAtTime(note.start), timing.quarterAtTime(note.end));
    }

    const auto total = std::accumulate(pitches.begin(), pitches.end(), 0.0);
    if (std::count_if(pitches.begin(), pitches.end(), [](double value) { return value > 0; }) < 2)
    {
        error = "Play a phrase with at least two different notes to compare keys.";
        return {};
    }
    struct Ranked { MuseMatch match; double score; };
    std::vector<Ranked> ranked;
    for (int root = 0; root < 12; ++root)
        for (int scale = 0; scale < static_cast<int>(MusicalKey::names.size()); ++scale)
        {
            const MusicalKey key {root, scale};
            double included = 0;
            for (int pitch = 0; pitch < 12; ++pitch)
                if (key.contains(pitch)) included += pitches[static_cast<size_t>(pitch)];
            const auto& intervals = MusicalKey::intervals[static_cast<size_t>(scale)];
            const auto third = pitches[static_cast<size_t>((root + intervals[2]) % 12)] / total;
            const auto fifth = pitches[static_cast<size_t>((root + intervals[4]) % 12)] / total;
            const auto tonic = pitches[static_cast<size_t>(root)] / total;
            const auto coverage = included / total;
            ranked.push_back({{key, juce::roundToInt(100 * coverage)},
                coverage + 0.19 * tonic + 0.08 * third + 0.08 * fifth + (endingPitch == root ? 0.09 : 0)});
        }
    std::stable_sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) { return a.score > b.score; });
    std::stable_sort(result.notes.begin(), result.notes.end(), [](const auto& a, const auto& b) { return a.from < b.from; });
    for (size_t i = 0; i < 5; ++i) result.matches.push_back(ranked[i].match);
    for (size_t pitch = 0; pitch < pitches.size(); ++pitch)
        if (pitches[pitch] > 0) result.sourcePitches |= 1u << pitch;
    return result;
}

class MuseLane final : public juce::Component
{
public:
    static constexpr int preferredHeight = 318, minimumHeight = trackLaneHeadingHeight;
    int laneHeight() const { return preferredHeight + (ideasOpen ? MuseIdeasView::height + 12 : 0); }
    struct Mode { const char* name; std::array<int, 7> intervals; };
    static constexpr std::array<Mode, 7> parallelModes {{
        {"Ionian (major)", MusicalKey::intervals[0]},
        {"Dorian", MusicalKey::intervals[3]},
        {"Phrygian", {0, 1, 3, 5, 7, 8, 10}},
        {"Lydian", {0, 2, 4, 6, 7, 9, 11}},
        {"Mixolydian", MusicalKey::intervals[4]},
        {"Aeolian (natural minor)", MusicalKey::intervals[1]},
        {"Locrian", {0, 1, 3, 5, 6, 8, 10}}
    }};

    MuseLane()
    {
        setComponentID("muse-lane");
        styleChannelTitle(title);
        setUiCaption(title, "Muse");
        title.setComponentID("muse-title");
        badge.setComponentID("muse-badge");
        badge.update(TrackBadge::initial, {}, interfaceColours.active);
        badge.setGlyph(makeMuseGlyph());
        badge.setTitle({});
        badge.setTooltip({});
        badge.setAccessible(false);
        badge.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(badge);
        close.setComponentID("muse-close");
        close.onClick = [this] { if (closeRequested) closeRequested(); };
        for (auto* label : {&title, &status})
        {
            addAndMakeVisible(*label);
            label->setBorderSize({});
        }
        status.setJustificationType(juce::Justification::centred);
        status.setColour(juce::Label::textColourId, secondary);
        for (auto* choice : {&source, &scale, &mode, &position})
        {
            addAndMakeVisible(*choice);
            SettingsPanel::styleChoice(*choice, {});
        }
        source.setComponentID("muse-source");
        source.setTextWhenNothingSelected(tr("Choose a track"));
        setUiTooltip(source, "Choose a track to analyze.");
        scale.setComponentID("muse-scale");
        setUiTooltip(scale, "Select a key and scale. The percentage shows how much of your phrase fits.");
        mode.setComponentID("muse-mode");
        setUiTitle(mode, "Scale mode");
        setUiTooltip(mode, "Try a mode on the tonic of the selected key.");
        mode.addItem(tr("Detected scale"), 1);
        for (size_t i = 0; i < parallelModes.size(); ++i)
            mode.addItem(tr(parallelModes[i].name), static_cast<int>(i) + 2);
        mode.setSelectedId(1, juce::dontSendNotification);
        mode.onChange = [this] {
            updateChords(true);
            if (viewChanged) viewChanged();
        };
        allScaleNotes.setComponentID("muse-all-scale-notes");
        allScaleNotes.onClick = [this] {
            if (showingShapes()) changeGuitarView(false);
            chooseChord(-1);
        };
        addAndMakeVisible(allScaleNotes);
        for (size_t i = 0; i < chordButtons.size(); ++i)
        {
            auto& button = chordButtons[i];
            button.setComponentID("muse-chord-" + juce::String(i + 1));
            button.onClick = [this, i] { chooseChord(static_cast<int>(i)); };
            addAndMakeVisible(button);
        }
        tuning.setComponentID("muse-tuning");
        SettingsPanel::styleChoice(tuning, "Guitar tuning");
        setUiTooltip(tuning, "Guitar tuning");
        for (const auto& option : museTunings) tuning.addItem(tr(option.name), tuning.getNumItems() + 1);
        tuning.setSelectedId(1, juce::dontSendNotification);
        addChildComponent(tuning);
        tuning.onChange = [this] {
            chart.tuning = museTunings[static_cast<size_t>(tuningIndex())].strings;
            updateGuitarShapes();
            updatePositions();
            if (viewChanged) viewChanged();
        };
        position.setComponentID("muse-position");
        setUiTooltip(position, "Choose a guitar position or piano inversion.");
        piano.setComponentID("muse-piano");
        guitar.setComponentID("muse-guitar");
        noteNames.setComponentID("muse-note-labels");
        scaleDegrees.setComponentID("muse-degree-labels");
        bothLabels.setComponentID("muse-both-labels");
        sourceNotes.setComponentID("muse-source-notes");
        connectWheel();
        for (auto* button : {&piano, &guitar, &noteNames, &scaleDegrees, &bothLabels, &sourceNotes})
            addAndMakeVisible(*button);
        piano.setToggleState(true, juce::dontSendNotification);
        noteNames.setToggleState(true, juce::dontSendNotification);
        refresh.setComponentID("muse-refresh");
        addAndMakeVisible(refresh);
        triads.setComponentID("muse-triads");
        full.setComponentID("muse-full-chords");
        addAndMakeVisible(triads);
        addAndMakeVisible(full);
        triads.onClick = [this] { changeChordMode(false); };
        full.onClick = [this] {
            if (showsGuitar() && fullChords) changeGuitarView(true);
            else changeChordMode(true);
        };
        fretboard.setComponentID("muse-fretboard-view");
        chordShapes.setComponentID("muse-chord-shapes-view");
        addChildComponent(fretboard);
        addChildComponent(chordShapes);
        fretboard.onClick = [this] { changeGuitarView(false); };
        chordShapes.onClick = [this] {
            if (!fullChords) changeChordMode(true);
            else changeGuitarView(true);
        };
        for (auto* button : {&previousFret, &nextFret}) addChildComponent(*button);
        previousFret.setComponentID("muse-previous-fret");
        nextFret.setComponentID("muse-next-fret");
        previousFret.onClick = [this] { movePosition(-1); };
        nextFret.onClick = [this] { movePosition(1); };
        fretPosition.setComponentID("muse-fret-position");
        fretPosition.setJustificationType(juce::Justification::centred);
        fretPosition.setColour(juce::Label::textColourId, text);
        fretPosition.setBorderSize({});
        addChildComponent(fretPosition);
        triads.setToggleState(true, juce::dontSendNotification);
        ideasToggle.setToggleable(true);
        ideasToggle.setWantsKeyboardFocus(true);
        ideasToggle.setComponentID("muse-ideas-toggle");
        addAndMakeVisible(ideasToggle);
        easyShapes.setComponentID("muse-easy-shapes");
        addAndMakeVisible(easyShapes);
        ideasToggle.onClick = [this] {
            ideasOpen = !ideasOpen;
            if (!ideasOpen && stopAudition) stopAudition();
            updateIdeasVisibility();
            if (laneLayoutChanged) laneLayoutChanged();
            if (viewChanged) viewChanged();
        };
        easyShapes.onClick = [this] {
            easy = !easy;
            updateButtons();
            updateGuitarShapes();
            updatePreview();
            if (viewChanged) viewChanged();
        };
        ideasViewport.setViewedComponent(&ideas, false);
        ideasViewport.setScrollBarsShown(false, true);
        ideasViewport.setScrollBarThickness(8);
        addChildComponent(ideasViewport);
        ideas.scopeChanged = [this] {
            if (requestAnalysis) requestAnalysis();
            if (viewChanged) viewChanged();
        };
        ideas.styleChanged = [this] {
            updateIdea();
            if (stylePreviewing) auditionSelection(0);
            if (viewChanged) viewChanged();
        };
        ideas.preferencesChanged = [this] { if (viewChanged) viewChanged(); };
        ideas.addSelected = [this] { ideas.append(selectedSketch()); };
        ideas.loadIdea = [this] { ideas.append(currentIdea); };
        ideas.audition = [this](int what) {
            if (wheelPreview && wheel.stop) wheel.stop();
            auditionSelection(what);
        };
        ideas.stopPreview = [this] {
            stylePreviewing = false;
            if (stopAudition) stopAudition();
        };
        ideas.commit = [this](bool asMidi) {
            if (commitSketch && !ideas.draft().empty()) commitSketch(ideas.draft(), asMidi, ideas.arpeggiates());
        };
        progressionViewport.setComponentID("muse-progressions");
        progressionViewport.setViewedComponent(&progressions, false);
        progressionViewport.setScrollBarsShown(false, true);
        progressionViewport.setScrollBarThickness(9);
        addAndMakeVisible(progressionViewport);
        progressions.previewChord = [this](int degree) {
            previewedDegree = degree;
            updatePreview();
        };
        progressions.chooseChord = [this](size_t degree) { chooseChord(static_cast<int>(degree)); };
        progressions.audition = [this](const std::array<size_t, 4>& degrees) {
            MuseSketch sequence;
            const auto length = std::clamp((ideaEnd - ideaStart) * 0.25, 0.125, 64.0);
            for (const auto degree : degrees) sequence.push_back(museStep(chords[degree], length));
            stylePreviewing = false;
            if (wheelPreview && wheel.stop) wheel.stop();
            if (auditionSketch) auditionSketch(sequence, false, true);
        };
        chartViewport.setComponentID("muse-chart");
        chartViewport.setViewedComponent(&chart, false);
        chartViewport.setScrollBarsShown(false, true);
        chartViewport.setScrollBarThickness(9);
        addAndMakeVisible(chartViewport);
        source.onChange = [this] {
            const auto row = source.getSelectedId() - 1;
            selected = juce::isPositiveAndBelow(row, static_cast<int>(sources.size())) ? sources[static_cast<size_t>(row)].first : juce::Uuid::null();
            updateSourceChoice();
            if (requestAnalysis) requestAnalysis();
        };
        refresh.onClick = [this] { if (requestAnalysis) requestAnalysis(); };
        scale.onChange = [this] { updateChords(); };
        piano.onClick = [this] { changeInstrument(false); };
        guitar.onClick = [this] { changeInstrument(true); };
        noteNames.onClick = [this] { changeLabels(MuseLabels::notes); };
        scaleDegrees.onClick = [this] { changeLabels(MuseLabels::degrees); };
        bothLabels.onClick = [this] { changeLabels(MuseLabels::both); };
        sourceNotes.onClick = [this] {
            chart.showSource = !chart.showSource;
            updateWheel();
            updateButtons();
            chart.repaint();
            if (viewChanged) viewChanged();
        };
        position.onChange = [this] { updateChart(); };
        addAndMakeVisible(close);
        display({}, "Choose a track");
    }

    ~MuseLane() override { cancelAnalysis(); }
    std::function<void()> requestAnalysis, viewChanged, laneLayoutChanged, stopAudition, closeRequested;
    std::function<void(const MuseSketch&, bool, bool)> auditionSketch;
    std::function<void(const MuseSketch&, bool, bool)> commitSketch;

    int phraseScope() const { return ideas.scopeIndex(); }
    int ideaMood() const { return ideas.moodIndex(); }
    bool showsIdeas() const { return ideasOpen; }
    bool usesEasyShapes() const { return easy; }
    bool followsChords() const { return ideas.followsChords(); }
    bool ideaArpeggio() const { return ideas.arpeggiates(); }
    const MuseSketch& sketch() const { return ideas.draft(); }

    void restoreIdeas(bool open, bool easyShapesOn, MuseSketch sketch, int scope, int mood, bool follow, bool arp)
    {
        ideasOpen = open;
        easy = easyShapesOn;
        stylePreviewing = false;
        ideas.restore(std::move(sketch), scope, mood, follow, arp);
        updateIdeasVisibility();
        updateButtons();
    }

    void setIdeaRange(double first, double last)
    {
        if (ideaStart == first && ideaEnd == last) return;
        ideaStart = first;
        ideaEnd = last;
        updateIdea();
    }

    void auditionEnded()
    {
        stylePreviewing = false;
        if (std::exchange(wheelPreview, false)) wheel.setPlaying(false);
    }

    void updateTransport(std::optional<double> beat, unsigned chordTones)
    {
        unsigned held = 0;
        if (beat && ideasOpen)
            for (const auto& note : sourceNotesByBeat)
            {
                if (note.from > *beat) break;
                if (note.to > *beat) held |= 1u << (note.note % 12);
            }
        const auto played = beat && followsChords() ? chordTones : 0u;
        if (held != heldPitches)
        {
            heldPitches = held;
            updateFit();
        }
        if (played == chart.playingChordTones) return;
        chart.playingChordTones = played;
        updatePreview();
    }
    juce::Uuid selectedTrack() const { return selected; }
    bool showsWheel() const { return wheelOpen; }
    bool showsGuitar() const { return chart.guitar; }
    bool highlightsSourceNotes() const { return chart.showSource; }
    int labelMode() const { return static_cast<int>(chart.labels); }
    bool usesFullChords() const { return fullChords; }
    bool prefersChordShapes() const { return shapeView; }
    int tuningIndex() const { return std::max(0, tuning.getSelectedId() - 1); }
    int fretPositionIndex() const { return guitarPosition; }
    int modeIndex() const { return std::max(0, mode.getSelectedId() - 1); }

    void restore(juce::Uuid track, bool showGuitar, int labels = 0, bool showSource = false, bool useFullChords = false,
                 bool showShapes = true, int positionIndex = 0, int scaleMode = 0, int savedTuning = 0, bool useWheel = false)
    {
        cancelAnalysis();
        selected = track;
        chart.guitar = showGuitar;
        wheelOpen = useWheel;
        chart.labels = static_cast<MuseLabels>(std::clamp(labels, 0, 2));
        chart.showSource = showSource;
        fullChords = useFullChords;
        shapeView = showShapes;
        if (!juce::isPositiveAndBelow(savedTuning, static_cast<int>(museTunings.size()))) savedTuning = 0;
        tuning.setSelectedId(savedTuning + 1, juce::dontSendNotification);
        chart.tuning = museTunings[static_cast<size_t>(savedTuning)].strings;
        guitarPosition = std::clamp(positionIndex, 0, guitarMaximumPosition);
        mode.setSelectedId(std::clamp(scaleMode, 0, static_cast<int>(parallelModes.size())) + 1, juce::dontSendNotification);
        updateButtons();
        updateSourceChoice();
        display({}, "Choose a track");
    }

    void updateSources(const Arrangement& project)
    {
        std::vector<std::pair<juce::Uuid, juce::String>> next;
        for (size_t row = 0; row < project.tracks.size(); ++row)
        {
            const auto& track = project.tracks[row];
            if (track.isGroup || track.drumKit) continue;
            const auto name = track.name.isEmpty() ? tr("Track") : track.name;
            const auto duplicate = std::any_of(project.tracks.begin(), project.tracks.end(), [&](const Track& other) {
                return other.id != track.id && other.name == track.name && !other.isGroup && !other.drumKit;
            });
            next.emplace_back(track.id, duplicate ? juce::String(row + 1) + ". " + name : name);
        }
        if (next == sources) return;
        sources = std::move(next);
        source.clear(juce::dontSendNotification);
        for (size_t i = 0; i < sources.size(); ++i)
            source.addItem(sources[i].second, static_cast<int>(i) + 1);
        updateSourceChoice();
    }

    void cancelAnalysis()
    {
        if (job) job->store(true, std::memory_order_relaxed);
        job.reset();
    }

    void analyze(Arrangement project, TimeRange phrase = {})
    {
        cancelAnalysis();
        const auto track = std::find_if(project.tracks.begin(), project.tracks.end(),
            [this](const Track& value) { return value.id == selected && !value.isGroup && !value.drumKit; });
        if (track == project.tracks.end())
        {
            selected = juce::Uuid::null();
            updateSourceChoice();
            display({}, "Choose a track");
            return;
        }
        if (track->isMidi && track->frozen)
        {
            display({}, "Unfreeze this MIDI track to analyze its notes.");
            return;
        }
        const auto row = static_cast<int>(track - project.tracks.begin());
        if (phraseScope() == 1 && !phrase.valid())
        {
            display({}, "Choose a loop or time range to analyse.");
            return;
        }
        display({}, "Analyzing track...");
        const auto cancelled = std::make_shared<std::atomic<bool>>(false);
        job = cancelled;
        const auto safe = juce::Component::SafePointer<MuseLane>(this);
        if (!juce::Thread::launch([safe, row, project = std::move(project), cancelled, phrase] {
            MuseAnalysis found;
            juce::String error;
            try { found = museMatches(project, row, *cancelled, error, phrase); }
            catch (const std::exception&) { error = "Could not analyze this track."; }
            if (cancelled->load(std::memory_order_relaxed)) return;
            juce::MessageManager::callAsync([safe, cancelled, found = std::move(found), error] {
                if (auto* lane = safe.getComponent(); lane && lane->job == cancelled)
                {
                    lane->job.reset();
                    lane->display(std::move(found), error);
                }
            });
        }))
        {
            job.reset();
            display({}, "Could not start track analysis.");
        }
    }

    void setSidebarLayout(int width, bool smallIcons)
    {
        if (sidebarWidth == width && smallTrackIcon == smallIcons) return;
        sidebarWidth = width;
        smallTrackIcon = smallIcons;
        resized();
    }

    void lookAndFeelChanged() override { badge.update(TrackBadge::initial, {}, interfaceColours.active); }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(panel);
        g.setColour(grid.interpolatedWith(accent, 0.32f));
        g.fillRect(0, 0, getWidth(), 1);
        g.fillRect(0, 0, smallTrackFrameWidth, getHeight());
        g.fillRect(0, getHeight() - 1, getWidth(), 1);
        if (sidebarWidth > 0 && sidebarWidth < getWidth())
        {
            g.setColour(grid.interpolatedWith(secondary, 0.32f));
            g.fillRect(sidebarWidth - 1, 0, 2, getHeight());
        }
    }

    void resized() override
    {
        constexpr auto gap = leftPanelPadding;
        auto area = getLocalBounds();
        const auto sidebar = area.removeFromLeft(sidebarWidth);
        auto left = sidebar.reduced(smallTrackFrameWidth).reduced(leftPanelPadding);
        constexpr auto closeInset = laneFrameInset;
        close.setBounds(sidebar.getRight() - closeInset - channelButtonSize, closeInset, channelButtonSize, channelButtonSize);
        const int badgeSize = smallTrackIcon ? trackLaneBadgeSize : primaryBadgeSize;
        badge.setBounds(left.withSize(badgeSize, badgeSize));
        left.setLeft(badge.getRight() + leftPanelPadding);
        title.setBounds(left.removeFromTop(channelTitleHeight).withRight(close.getX() - leftPanelPadding));
        left.removeFromTop(channelButtonGap);
        auto actions = left.removeFromTop(channelButtonSize);
        const auto put = [&](TrackIcon& button, int width = channelButtonSize) {
            button.setBounds(actions.removeFromLeft(width));
            actions.removeFromLeft(channelButtonGap);
        };
        put(piano);
        put(guitar);
        put(noteNames);
        put(scaleDegrees);
        put(bothLabels);
        put(sourceNotes);
        wheelToggle.setBounds(actions.removeFromLeft(channelButtonSize));
        left.removeFromTop(gap);
        const auto rowStep = SettingsPanel::rowHeight + gap;
        const int fullHeight = 4 * rowStep + channelButtonSize + (showsGuitar() ? channelButtonSize + gap : 0);
        const bool compact = left.getHeight() < fullHeight;
        auto sourceRow = left.removeFromTop(SettingsPanel::rowHeight);
        if (compact)
        {
            ideasToggle.setBounds(sourceRow.removeFromRight(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
            sourceRow.removeFromRight(channelButtonGap);
        }
        refresh.setBounds(sourceRow.removeFromRight(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
        source.setBounds(sourceRow.withTrimmedRight(gap));
        left.removeFromTop(gap);
        scale.setBounds(left.removeFromTop(SettingsPanel::rowHeight));
        left.removeFromTop(gap);
        auto chordMode = left.removeFromTop(SettingsPanel::rowHeight);
        triads.setBounds(chordMode.removeFromLeft(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
        chordMode.removeFromLeft(channelButtonGap);
        full.setBounds(chordMode.removeFromLeft(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
        tuning.setBounds(chordMode.withTrimmedLeft(gap));
        left.removeFromTop(gap);
        auto modeRow = compact ? left.removeFromTop(SettingsPanel::rowHeight) : juce::Rectangle<int>{};
        if (showsGuitar())
        {
            constexpr int viewWidth = 3 * channelButtonSize + 2 * channelButtonGap;
            auto views = compact ? modeRow.removeFromLeft(viewWidth).withSizeKeepingCentre(viewWidth, channelButtonSize)
                                 : left.removeFromTop(channelButtonSize);
            fretboard.setBounds(views.removeFromLeft(channelButtonSize));
            views.removeFromLeft(channelButtonGap);
            chordShapes.setBounds(views.removeFromLeft(channelButtonSize));
            views.removeFromLeft(channelButtonGap);
            easyShapes.setBounds(views.removeFromLeft(channelButtonSize));
            if (compact) modeRow.removeFromLeft(gap);
            else left.removeFromTop(gap);
        }
        mode.setBounds(compact ? modeRow : left.removeFromTop(SettingsPanel::rowHeight));
        if (!compact)
        {
            left.removeFromTop(gap);
            ideasToggle.setBounds(left.removeFromTop(channelButtonSize).removeFromLeft(channelButtonSize));
        }

        area = area.withTrimmedLeft(1).reduced(gap, gap + 1);
        status.setBounds(area);
        auto harmonyRow = area.removeFromTop(SettingsPanel::rowHeight);
        const auto iconRow = [&](TrackIcon& button) {
            const auto cell = harmonyRow.removeFromLeft(channelButtonSize);
            button.setBounds(cell.withHeight(channelButtonSize));
            harmonyRow.removeFromLeft(channelButtonGap);
        };
        iconRow(allScaleNotes);
        for (auto& button : chordButtons) iconRow(button);
        constexpr int positionWidth = 150;
        if (harmonyRow.getWidth() < gap - channelButtonGap + positionWidth)
        {
            area.removeFromTop(gap);
            harmonyRow = area.removeFromTop(SettingsPanel::rowHeight);
        }
        else harmonyRow.removeFromLeft(gap - channelButtonGap);
        auto positionArea = harmonyRow.removeFromLeft(positionWidth);
        position.setBounds(positionArea);
        positionArea = positionArea.withSizeKeepingCentre(positionArea.getWidth(), channelButtonSize);
        previousFret.setBounds(positionArea.removeFromLeft(channelButtonSize));
        nextFret.setBounds(positionArea.removeFromRight(channelButtonSize));
        fretPosition.setBounds(positionArea);
        area.removeFromTop(gap);
        if (wheelOpen)
        {
            // At the narrowest divider position the wheel takes the chart's
            // place. Keep adjacent views usable as soon as both can fit.
            const auto limit = area.getWidth() >= 268 ? area.getWidth() - 132 : area.getWidth();
            const auto width = std::min({222, std::max(0, limit), std::max(136, area.getHeight())});
            wheel.setBounds(area.removeFromLeft(width));
            area.removeFromLeft(gap);
        }
        const auto progressionWidth = MuseProgressions::contentWidth;
        const auto scroll = area.getWidth() < progressionWidth ? progressionViewport.getScrollBarThickness() : 0;
        const auto strip = area.removeFromBottom(MuseProgressions::cardHeight + scroll);
        progressionViewport.setBounds(strip);
        progressions.setSize(progressionWidth, std::max(0, strip.getHeight() - scroll));
        area.removeFromBottom(gap);
        if (ideasOpen)
        {
            const auto horizontal = area.getWidth() < MuseIdeasView::minimumWidth ? ideasViewport.getScrollBarThickness() : 0;
            const auto dock = area.removeFromBottom(std::min(area.getHeight() / 2, MuseIdeasView::height + horizontal));
            ideasViewport.setBounds(dock);
            ideas.setSize(std::max(dock.getWidth(), MuseIdeasView::minimumWidth), std::max(0, dock.getHeight() - horizontal));
            area.removeFromBottom(gap);
        }
        chartViewport.setBounds(area);
        layoutChart();
    }

private:
    void connectWheel();
    void updateWheel();
    void transposeWheel(int steps);
    void updateButtons()
    {
        piano.setToggleState(!chart.guitar, juce::dontSendNotification);
        guitar.setToggleState(chart.guitar, juce::dontSendNotification);
        noteNames.setToggleState(chart.labels == MuseLabels::notes, juce::dontSendNotification);
        scaleDegrees.setToggleState(chart.labels == MuseLabels::degrees, juce::dontSendNotification);
        bothLabels.setToggleState(chart.labels == MuseLabels::both, juce::dontSendNotification);
        sourceNotes.setToggleState(chart.showSource, juce::dontSendNotification);
        triads.setToggleState(!fullChords, juce::dontSendNotification);
        full.setToggleState(fullChords, juce::dontSendNotification);
        fretboard.setToggleState(showsGuitar() && !showingShapes(), juce::dontSendNotification);
        chordShapes.setToggleState(showingShapes(), juce::dontSendNotification);
        easyShapes.setToggleState(easy, juce::dontSendNotification);
    }

    void changeInstrument(bool value)
    {
        if (chart.guitar == value) return;
        chart.guitar = value;
        updateButtons();
        updateGuitarShapes();
        updateChordSelection();
        resized();
        if (viewChanged) viewChanged();
    }

    void changeLabels(MuseLabels value)
    {
        if (chart.labels == value) return;
        chart.labels = value;
        updateWheel();
        updateButtons();
        chart.repaint();
        if (viewChanged) viewChanged();
    }

    void changeChordMode(bool value)
    {
        if (fullChords == value) return;
        fullChords = value;
        if (value && showsGuitar()) shapeView = true;
        updateButtons();
        updateChords(true);
        if (viewChanged) viewChanged();
    }

    bool showingShapes() const { return showsGuitar() && fullChords && shapeView; }

    void changeGuitarView(bool show)
    {
        if (shapeView == show) return;
        shapeView = show;
        updateButtons();
        updateChordSelection();
        layoutChart();
        if (viewChanged) viewChanged();
    }

    void movePosition(int direction)
    {
        const auto next = std::clamp(guitarPosition + direction, 0, guitarMaximumPosition);
        if (next == guitarPosition) return;
        guitarPosition = next;
        updateGuitarShapes();
        updatePreview();
        layoutChart();
        if (viewChanged) viewChanged();
    }

    void updateGuitarShapes()
    {
        if (matches.empty() || !showsGuitar() || !fullChords) return;
        for (size_t i = 0; i < chords.size(); ++i)
            fingerings[i] = guitarShapeAtPosition(chords[i], guitarPosition, easy, chart.tuning);
        gallery.update(chords, fingerings, guitarPosition, chart.chordColour());
        fretPosition.setText(guitarPosition == 0 ? tr("Open position") :
            trf("Frets {0}-{1}", {juce::String(guitarPosition), juce::String(guitarPosition + 3)}), juce::dontSendNotification);
        previousFret.setEnabled(guitarPosition > 0);
        nextFret.setEnabled(guitarPosition < guitarMaximumPosition);
    }

    void visibilityChanged() override
    {
        if (!isVisible()) progressions.clearPreview();
    }

    void layoutChart()
    {
        const auto shapesVisible = showingShapes();
        auto* content = shapesVisible ? static_cast<juce::Component*>(&gallery) : static_cast<juce::Component*>(&chart);
        if (chartViewport.getViewedComponent() != content) chartViewport.setViewedComponent(content, false);
        const auto width = chartViewport.getWidth();
        const auto minimumWidth = shapesVisible ? gallery.minimumWidth() : chart.minimumWidth();
        const auto scrollbar = width < minimumWidth ? chartViewport.getScrollBarThickness() : 0;
        content->setSize(std::max(width, minimumWidth), std::max(0, chartViewport.getHeight() - scrollbar));
    }

    void updateSourceChoice()
    {
        const auto row = std::find_if(sources.begin(), sources.end(), [this](const auto& item) { return item.first == selected; });
        source.setSelectedId(row == sources.end() ? 0 : static_cast<int>(row - sources.begin()) + 1, juce::dontSendNotification);
        refresh.setEnabled(row != sources.end());
        if (!selected.isNull() && row == sources.end())
        {
            cancelAnalysis();
            selected = juce::Uuid::null();
            display({}, "Choose a track");
        }
    }

    void display(MuseAnalysis result, const juce::String& message)
    {
        matches = std::move(result.matches);
        detectedCount = static_cast<int>(matches.size());
        coverageProfile.reset();
        sourceNotesByBeat = std::move(result.notes);
        chart.sourcePitches = result.sourcePitches;
        updateIdeasVisibility();
        status.setText(tr(message), juce::dontSendNotification);
        const auto available = !matches.empty();
        status.setVisible(!available);
        if (!available) progressions.clearPreview();
        for (auto* control : std::array<juce::Component*, 13>{&scale, &allScaleNotes, &mode, &chartViewport, &progressionViewport,
                            &piano, &guitar, &noteNames, &scaleDegrees, &bothLabels, &sourceNotes, &triads, &full})
            control->setVisible(available);
        for (auto& button : chordButtons) button.setVisible(available);
        updatePositionControls();
        scale.clear(juce::dontSendNotification);
        for (size_t i = 0; i < matches.size(); ++i)
        {
            const auto& match = matches[i];
            scale.addItem(juce::String(ChordEvent::roots[static_cast<size_t>(match.key.root)]) + " " +
                tr(MusicalKey::names[static_cast<size_t>(match.key.scale)]) + "  " + juce::String(match.coverage) + "%",
                static_cast<int>(i) + 1);
        }
        if (available)
        {
            scale.setSelectedId(1, juce::dontSendNotification);
            updateChords();
        }
        else
        {
            updateWheel();
            ideas.setHasSelectedChord(false);
            updateIdea();
        }
    }

    void updateChords(bool preserveSelection = false)
    {
        if (matches.empty() || scale.getSelectedId() <= 0) return;
        if (wheelPreview && wheel.stop) wheel.stop();
        if (!preserveSelection) selectedDegree = wheelOpen ? 0 : -1;
        const auto key = matches[static_cast<size_t>(scale.getSelectedId() - 1)].key;
        const auto scaleMode = modeIndex();
        chords = scaleMode == 0 ? guitarChordsInKey(key, fullChords)
            : guitarChordsInScale(key.root, parallelModes[static_cast<size_t>(scaleMode - 1)].intervals, fullChords);
        chart.setScale(key.root, chords, fullChords);
        for (size_t i = 0; i < chords.size(); ++i)
        {
            const auto label = chords[i].degree + "  " + chords[i].label;
            chordButtons[i].setButtonText(chords[i].degree);
            setUiTitle(chordButtons[i], label);
            setUiTooltip(chordButtons[i], label);
            chordButtons[i].setColour(juce::TextButton::buttonOnColourId, chart.chordColour());
        }
        progressions.setChords(chords, chart.chordColour());
        updateIdea();
        updateGuitarShapes();
        updateChordSelection();
        layoutChart();
    }

    void chooseChord(int degree)
    {
        progressions.clearPreview();
        if (selectedDegree == degree) return;
        if (wheelPreview && wheel.stop) wheel.stop();
        selectedDegree = degree;
        ideas.setHasSelectedChord(degree >= 0);
        updateChordSelection();
    }

    void updateChordSelection()
    {
        allScaleNotes.setToggleState(selectedDegree < 0 && !showingShapes(), juce::dontSendNotification);
        for (size_t i = 0; i < chordButtons.size(); ++i)
            chordButtons[i].setToggleState(selectedDegree == static_cast<int>(i), juce::dontSendNotification);
        updatePositions();
    }

    void updatePositionControls()
    {
        const auto available = !matches.empty();
        const auto shapesVisible = available && showingShapes();
        tuning.setVisible(available && showsGuitar());
        fretboard.setVisible(available && showsGuitar());
        easyShapes.setVisible(available && showsGuitar());
        chordShapes.setVisible(available && showsGuitar());
        position.setVisible(available && !shapesVisible);
        previousFret.setVisible(shapesVisible);
        nextFret.setVisible(shapesVisible);
        fretPosition.setVisible(shapesVisible);
    }

    void updatePositions()
    {
        updatePositionControls();
        position.clear(juce::dontSendNotification);
        shapes.clear();
        const auto chosen = selectedDegree;
        if (chosen >= 0 && !showingShapes())
        {
            if (showsGuitar())
            {
                shapes = guitarVoicings(chords[static_cast<size_t>(chosen)], chart.tuning);
                for (size_t i = 0; i < shapes.size(); ++i)
                    position.addItem(trf("Position {0}", {juce::String(i + 1)}), static_cast<int>(i) + 1);
            }
            else
            {
                position.addItem(tr("Root position"), 1);
                position.addItem(tr("First inversion"), 2);
                position.addItem(tr("Second inversion"), 3);
                if (fullChords) position.addItem(tr("Third inversion"), 4);
            }
        }
        position.setEnabled(position.getNumItems() > 0);
        position.setSelectedId(position.getNumItems() > 0 ? 1 : 0, juce::dontSendNotification);
        updateChart();
    }

    void updateChart()
    {
        const auto selectedChord = selectedDegree;
        const auto shape = position.getSelectedId() - 1;
        chart.voicing = selectedChord >= 0 && shape >= 0;
        chart.noteCount = 0;
        if (chart.voicing && chart.guitar)
            chart.frets = shapes[static_cast<size_t>(shape)];
        else if (chart.voicing)
        {
            const auto& active = chords[static_cast<size_t>(selectedChord)];
            const auto start = active.root;
            for (int i = 0; i < 12; ++i)
                if ((active.tones & (1u << ((start + i) % 12))) != 0) chart.notes[static_cast<size_t>(chart.noteCount++)] = start + i;
            for (int i = 0; i < shape; ++i) chart.notes[static_cast<size_t>(i)] += 12;
            // Center the voicing on the extended keyboard when it fits one octave higher.
            const auto top = std::max_element(chart.notes.begin(), chart.notes.begin() + chart.noteCount);
            if (*top < 24)
                for (int i = 0; i < chart.noteCount; ++i) chart.notes[static_cast<size_t>(i)] += 12;
        }
        updatePreview();
    }

    void updatePreview()
    {
        chart.previewFrets.reset();
        chart.previewChordTones = previewedDegree < 0 ? 0u : chords[static_cast<size_t>(previewedDegree)].tones;
        if (previewedDegree >= 0 && showsGuitar() && fullChords && !showingShapes())
        {
            const auto degree = static_cast<size_t>(previewedDegree);
            chart.previewFrets = fingerings[degree];
            if (!chart.previewFrets) chart.previewFrets = guitarShapeAtPosition(chords[degree], 0, easy, chart.tuning);
        }
        int live = -1;
        if (chart.playingChordTones != 0)
            for (size_t degree = 0; degree < chords.size(); ++degree)
                if (chords[degree].tones == chart.playingChordTones) { live = static_cast<int>(degree); break; }
        gallery.highlight(selectedDegree, previewedDegree >= 0 ? previewedDegree : live);
        updateWheel();
        chart.repaint();
        ideas.setHasSelectedChord(!matches.empty() && selectedDegree >= 0);
        updateFit();
    }

    void updateIdeasVisibility()
    {
        ideasToggle.setToggleState(ideasOpen, juce::dontSendNotification);
        ideasViewport.setVisible(ideasOpen);
    }

    MuseSketch selectedSketch() const
    {
        if (matches.empty() || selectedDegree < 0) return {};
        return {museStep(chords[static_cast<size_t>(selectedDegree)])};
    }

    void auditionSelection(int what)
    {
        auto selection = what == 0 ? currentIdea : what == 1 ? selectedSketch() : ideas.draft();
        if (selection.empty() || !auditionSketch) return;
        if (what == 1) selection.front().beats = std::clamp(ideaEnd - ideaStart, 0.125, 64.0);
        stylePreviewing = what == 0;
        auditionSketch(selection, what == 2 && ideas.arpeggiates(), true);
    }

    void updateIdea()
    {
        phraseProfile = musePitchProfile(sourceNotesByBeat, ideaStart, ideaEnd);
        currentIdea = matches.empty() ? MuseSketch{} : makeMuseIdea(chords, sourceNotesByBeat, ideaStart, ideaEnd, ideaMood());
        ideas.setIdea(currentIdea);
        updateFit();
    }

    void updateFit()
    {
        if (matches.empty())
        {
            ideas.setFit({});
            return;
        }
        const auto degree = previewedDegree >= 0 ? previewedDegree : selectedDegree;
        const auto spell = [&](unsigned mask) {
            juce::StringArray names;
            for (int pitch = 0; pitch < 12; ++pitch)
                if (mask & (1u << pitch)) names.add(ChordEvent::roots[static_cast<size_t>(pitch)]);
            return names.joinIntoString(", ");
        };
        if (heldPitches != 0)
        {
            juce::StringArray fitting;
            for (const auto& chord : chords)
                if ((chord.tones & heldPitches) == heldPitches) fitting.add(chord.label);
            if (degree < 0 || !fitting.isEmpty())
            {
                ideas.setFit(fitting.isEmpty() ? trf("Held: {0}", {spell(heldPitches)})
                                             : trf("{0} fits {1}", {spell(heldPitches), fitting.joinIntoString(", ")}));
                return;
            }
        }
        if (degree < 0)
        {
            ideas.setFit(tr("Select a chord to see which notes fit."));
            return;
        }
        const auto& chord = chords[static_cast<size_t>(degree)];
        unsigned shared = 0;
        for (size_t pitch = 0; pitch < phraseProfile.size(); ++pitch)
            if (phraseProfile[pitch] > 0 && (chord.tones & (1u << pitch))) shared |= 1u << pitch;
        const auto fit = juce::String(juce::roundToInt(100.0 * museFit(phraseProfile, chord.tones))) + "%";
        ideas.setFit(shared ? trf("{0} shares {1} ({2})", {chord.label, spell(shared), fit})
                            : trf("{0} has no shared notes in this phrase.", {chord.label}));
    }

    TrackBadgeButton badge;
    juce::Label title, status, fretPosition;
    juce::ComboBox source, scale, mode, position, tuning;
    TrackIcon refresh {TrackIcon::Kind::refresh, "Refresh", "Analyze the selected track again."},
        ideasToggle {TrackIcon::Kind::ideas, "Ideas", "Open the harmony ideas and progression sketch."},
        previousFret {TrackIcon::Kind::previousFret, "Previous fret position", "Move the chord shapes one fret toward the nut."},
        nextFret {TrackIcon::Kind::nextFret, "Next fret position", "Move the chord shapes one fret toward the bridge."};
    using Icon = TrackIcon::Kind;
    TrackIcon close {Icon::remove, "Hide Muse", "Hide Muse"};
    TrackIcon piano {Icon::pianoView, "Piano view", "Show the scale on piano keys."},
        guitar {Icon::guitarView, "Guitar view", "Show the scale on the guitar fretboard."},
        noteNames {Icon::noteNames, "Note names", "Label the diagram with note names."},
        scaleDegrees {Icon::scaleDegrees, "Scale degrees", "Label the diagram with Roman-numeral scale degrees."},
        bothLabels {Icon::notesAndDegrees, "Notes and scale degrees", "Show note names and scale degrees together."},
        sourceNotes {Icon::sourceNotes, "Source notes", "Mark notes used by the source track in amber."},
        allScaleNotes {Icon::scaleNotes, "Scale notes", "Show all notes in the selected scale."},
        fretboard {Icon::guitarFretboard, "Fretboard", "Show scale notes across the guitar neck."},
        chordShapes {Icon::horizontalChordShapes, "Chord shapes", "Show the playable seventh chords in horizontal diagrams."},
        triads {Icon::triadChord, "Triads", "Triads. Use the root, third, and fifth of each chord."},
        full {Icon::seventhChord, "Seventh chords", "Seventh chords. Add the diatonic seventh above each chord root."},
        easyShapes {Icon::easyChordShapes, "Easy shapes", "Easy shapes. Favor open strings, fewer fingers, and shorter stretches."};
    std::array<TrackIcon, 7> chordButtons {{
        {Icon::chordDegree, {}, {}}, {Icon::chordDegree, {}, {}}, {Icon::chordDegree, {}, {}},
        {Icon::chordDegree, {}, {}}, {Icon::chordDegree, {}, {}}, {Icon::chordDegree, {}, {}},
        {Icon::chordDegree, {}, {}}
    }};
    MuseWheelButton wheelToggle;
    MuseWheel wheel;
    bool wheelOpen = false, wheelPreview = false;
    int detectedCount = 0;
    std::optional<std::array<double, 12>> coverageProfile;
    MuseChart chart;
    MuseChordShapes gallery;
    MuseChordShapes::Shapes fingerings;
    juce::Viewport chartViewport;
    MuseProgressions progressions;
    juce::Viewport progressionViewport;
    MuseIdeasView ideas;
    juce::Viewport ideasViewport;
    MuseSketch currentIdea;
    std::vector<MuseNote> sourceNotesByBeat;
    std::array<double, 12> phraseProfile {};
    double ideaStart = 0, ideaEnd = 0;
    unsigned heldPitches = 0;
    bool fullChords = false, shapeView = true, ideasOpen = false, easy = false, stylePreviewing = false;
    int sidebarWidth = 210, selectedDegree = -1, previewedDegree = -1, guitarPosition = 0;
    bool smallTrackIcon = false;
    juce::Uuid selected = juce::Uuid::null();
    std::vector<std::pair<juce::Uuid, juce::String>> sources;
    std::vector<MuseMatch> matches;
    std::array<GuitarChord, 7> chords;
    std::vector<GuitarShape> shapes;
    std::shared_ptr<std::atomic<bool>> job;
};
}
