#pragma once

#include "TimelineControls.h"
#include "ChordTrack.h"
#include "../Shared/Ui/SettingsPanel.h"
#include "TempoMap.h"
#include <bit>
#include <limits>
#include <numeric>
#include <optional>

namespace studio
{
struct GuitarChord
{
    int root = 0;
    unsigned tones = 0;
    juce::String label, degree, noteName;
};

inline auto guitarChordsInScale(int root, const std::array<int, 7>& scale, bool sevenths)
{
    std::array<GuitarChord, 7> chords;
    constexpr std::array degrees {"I", "II", "III", "IV", "V", "VI", "VII"};
    constexpr std::array letters {'C', 'D', 'E', 'F', 'G', 'A', 'B'};
    constexpr std::array natural {0, 2, 4, 5, 7, 9, 11};
    const auto tonic = ChordEvent::roots[static_cast<size_t>(root)][0];
    const auto firstLetter = static_cast<size_t>(std::find(letters.begin(), letters.end(), tonic) - letters.begin());
    for (size_t i = 0; i < scale.size(); ++i)
    {
        const auto interval = [&](size_t step) { return (scale[(i + step) % scale.size()] - scale[i] + 12) % 12; };
        const auto third = interval(2), fifth = interval(4), seventh = interval(6);
        const auto minor = third == 3;
        const auto diminished = minor && fifth == 6;
        const auto augmented = fifth == 8;
        const auto* suffix = diminished ? (sevenths ? (seventh == 9 ? "dim7" : "m7b5") : "dim")
            : augmented ? (sevenths ? "augMaj7" : "aug")
            : minor ? (sevenths ? (seventh == 11 ? "mMaj7" : "m7") : "m")
            : sevenths ? (seventh == 11 ? "maj7" : "7") : "";
        auto& chord = chords[i];
        chord.root = (root + scale[i]) % 12;
        chord.degree = minor ? juce::String(degrees[i]).toLowerCase() : juce::String(degrees[i]);
        const auto letter = (firstLetter + i) % letters.size();
        const auto alteration = (chord.root - natural[letter] + 18) % 12 - 6;
        chord.noteName = juce::String::charToString(static_cast<juce::juce_wchar>(letters[letter])) +
            juce::String::repeatedString(alteration >= 0 ? "#" : "b", std::abs(alteration));
        chord.label = chord.noteName + suffix;
        for (const auto tone : {0, third, fifth})
            chord.tones |= 1u << ((chord.root + tone) % 12);
        if (sevenths) chord.tones |= 1u << ((chord.root + seventh) % 12);
    }
    return chords;
}

inline auto guitarChordsInKey(MusicalKey key, bool sevenths)
{
    if (!key.valid() || key.root < 0) return std::array<GuitarChord, 7>{};
    return guitarChordsInScale(key.root, MusicalKey::intervals[static_cast<size_t>(key.scale)], sevenths);
}

using GuitarTuning = std::array<int, 6>;
inline constexpr GuitarTuning guitarTuning {40, 45, 50, 55, 59, 64};
struct MuseTuning { const char* name; GuitarTuning strings; };
// Stored by index in the project view. Append new tunings at the end.
inline constexpr std::array museTunings {
    MuseTuning{"Standard", guitarTuning}, MuseTuning{"Drop D", {38, 45, 50, 55, 59, 64}},
    MuseTuning{"DADGAD", {38, 45, 50, 55, 57, 62}}, MuseTuning{"Open G", {38, 43, 50, 55, 59, 62}},
    MuseTuning{"Open D", {38, 45, 50, 54, 57, 62}}, MuseTuning{"Open E", {40, 47, 52, 56, 59, 64}},
    MuseTuning{"E flat standard", {39, 44, 49, 54, 58, 63}}, MuseTuning{"D standard", {38, 43, 48, 53, 57, 62}},
    MuseTuning{"Drop C", {36, 43, 48, 53, 57, 62}}
};
inline constexpr int guitarLastFret = 24;
using GuitarShape = std::array<int, guitarTuning.size()>;

inline std::pair<int, int> guitarFretSpan(const GuitarShape& shape)
{
    int low = guitarLastFret, high = 0;
    for (const auto fret : shape)
        if (fret > 0) { low = std::min(low, fret); high = std::max(high, fret); }
    return {high == 0 ? 0 : low, high};
}

inline int guitarFingeringCount(const GuitarShape& shape, int barreFret)
{
    int fingers = 0, barre = 0, longestBarre = 0;
    for (const auto fret : shape)
    {
        if (fret <= 0) barre = 0;
        else
        {
            ++fingers;
            if (fret == barreFret) longestBarre = std::max(longestBarre, ++barre);
        }
    }
    return fingers - std::max(0, longestBarre - 1);
}

template <typename Accept>
void visitGuitarVoicings(const GuitarChord& chord, int first, int last, const GuitarTuning& tuning, Accept&& accept)
{
    GuitarShape frets {};
    const auto search = [&](auto&& visit, size_t string, unsigned notes, int lowest, int sounding) -> void {
        if (string == frets.size())
        {
            if (notes == chord.tones && sounding >= 3) accept(frets, lowest % 12, sounding);
            return;
        }
        if (std::popcount(chord.tones & ~notes) > static_cast<int>(frets.size() - string)) return;
        frets[string] = -1;
        visit(visit, string + 1, notes, lowest, sounding);
        for (int fret = first; fret <= last; ++fret)
        {
            const auto pitch = tuning[string] + fret;
            const auto tone = 1u << (pitch % 12);
            if ((chord.tones & tone) == 0) continue;
            frets[string] = fret;
            visit(visit, string + 1, notes | tone, std::min(lowest, pitch), sounding + 1);
        }
    };
    search(search, 0, 0, 128, 0);
}

inline std::vector<GuitarShape> guitarVoicings(const GuitarChord& chord, const GuitarTuning& tuning = guitarTuning)
{
    struct Choice { int score; GuitarShape frets; };
    std::vector<Choice> best;
    for (int first = 0; first <= 12; ++first)
        visitGuitarVoicings(chord, first, first + 3, tuning, [&](const GuitarShape& frets, int bass, int sounding) {
            if (bass != chord.root) return;
            const auto [low, high] = guitarFretSpan(frets);
            const auto open = static_cast<int>(std::count(frets.begin(), frets.end(), 0));
            const auto begins = std::find_if(frets.begin(), frets.end(), [](int fret) { return fret >= 0; });
            const auto gaps = static_cast<int>(std::count(begins, frets.end(), -1));
            const auto fretted = sounding - open;
            const auto barreStrings = static_cast<int>(std::count(frets.begin(), frets.end(), low));
            if (fretted > 4 && fretted - barreStrings > 3) return;
            const auto score = low * 3 + (high - low) * 5 + 6 * (6 - sounding) + 5 * gaps - 5 * open;
            if (best.size() == 4 && score >= best.back().score) return;
            if (std::any_of(best.begin(), best.end(), [&](const Choice& other) { return other.frets == frets; })) return;
            const auto position = std::upper_bound(best.begin(), best.end(), score,
                [](int value, const Choice& other) { return value < other.score; });
            best.insert(position, {score, frets});
            if (best.size() > 4) best.pop_back();
        });
    std::vector<GuitarShape> result;
    for (const auto& choice : best) result.push_back(choice.frets);
    return result;
}

inline constexpr int guitarMaximumPosition = guitarLastFret - 3;

inline std::optional<GuitarShape> guitarShapeAtPosition(const GuitarChord& chord, int position, bool easy = false,
                                                        const GuitarTuning& tuning = guitarTuning)
{
    std::optional<GuitarShape> best;
    int bestScore = std::numeric_limits<int>::max();
    const auto last = position == 0 ? 4 : position + 3;
    visitGuitarVoicings(chord, position, last, tuning, [&](const GuitarShape& frets, int bass, int sounding) {
        const auto [low, high] = guitarFretSpan(frets);
        const auto fingers = guitarFingeringCount(frets, low);
        if (fingers > 4) return;
        const auto begins = std::find_if(frets.begin(), frets.end(), [](int fret) { return fret >= 0; });
        const auto ends = std::find_if(frets.rbegin(), frets.rend(), [](int fret) { return fret >= 0; }).base();
        const auto gaps = static_cast<int>(ends - begins) - sounding;
        const auto open = static_cast<int>(std::count(frets.begin(), frets.end(), 0));
        const auto score = 28 * (bass != chord.root) + 10 * gaps + 5 * (high - low) +
                           4 * fingers + 3 * (6 - sounding) + low - 9 * open +
                           (easy ? 8 * fingers + 11 * (high - low) + 9 * gaps - 11 * open : 0);
        if (score >= bestScore) return;
        bestScore = score;
        best = frets;
    });
    return best;
}

class GuitarHarmonyView final : public juce::Component
{
    using Grid = SettingsPanel;
    static constexpr int contentHeight = Grid::heightForRows(4) + Grid::heightForRows(1) + 236 + 2 * Grid::padding;
public:
    GuitarHarmonyView()
    {
        page.addAndMakeVisible(scroll);
        scroll.setViewedComponent(&body, false);
        scroll.setScrollBarsShown(true, false);
        for (auto* section : {&keyPanel, &chordPanel, &fretPanel}) body.addAndMakeVisible(*section);
        page.layout = [this](juce::Rectangle<int> area) {
            layoutSettingsScroll(scroll, body, area, contentHeight);
            auto panels = body.getLocalBounds().removeFromTop(contentHeight);
            keyPanel.setBounds(panels.removeFromTop(Grid::heightForRows(4)));
            auto fields = keyPanel.contentBounds();
            follow.setBounds(Grid::nextRow(fields));
            root.setBounds(Grid::fieldBounds(Grid::nextRow(fields), rootLabel));
            scale.setBounds(Grid::fieldBounds(Grid::nextRow(fields), scaleLabel));
            voicing.setBounds(Grid::fieldBounds(Grid::nextRow(fields), voicingLabel));
            panels.removeFromTop(Grid::padding);
            chordPanel.setBounds(panels.removeFromTop(Grid::heightForRows(1)));
            auto choices = chordPanel.contentBounds();
            for (size_t i = 0; i < chordButtons.size(); ++i)
            {
                const auto remaining = static_cast<int>(chordButtons.size() - i);
                const auto width = (choices.getWidth() - (remaining - 1) * channelButtonGap) / remaining;
                chordButtons[i].setBounds(choices.removeFromLeft(width));
                choices.removeFromLeft(channelButtonGap);
            }
            panels.removeFromTop(Grid::padding);
            fretPanel.setBounds(panels);
            auto fret = fretPanel.contentBounds();
            auto tools = Grid::nextRow(fret);
            next.setBounds(tools.removeFromRight(Grid::rowHeight));
            tools.removeFromRight(channelButtonGap);
            previous.setBounds(tools.removeFromRight(Grid::rowHeight));
            shapeCaption.setBounds(tools.withTrimmedRight(Grid::padding));
            chart.setBounds(fret);
        };
        addAndMakeVisible(page);
        for (auto* label : {&rootLabel, &scaleLabel, &voicingLabel}) keyPanel.addAndMakeVisible(*label);
        for (auto* input : {&root, &scale, &voicing}) keyPanel.addAndMakeVisible(*input);
        Grid::styleLabel(rootLabel, "Root note");
        Grid::styleLabel(scaleLabel, "Scale");
        Grid::styleLabel(voicingLabel, "Chord type");
        Grid::styleChoice(root, "Root note");
        Grid::styleChoice(scale, "Scale");
        Grid::styleChoice(voicing, "Chord type");
        setUiTitle(root, "Root note");
        setUiTitle(scale, "Scale");
        setUiTitle(voicing, "Chord type");
        follow.setColour(juce::ToggleButton::textColourId, text);
        follow.setColour(juce::ToggleButton::tickColourId, accent);
        setUiCaption(follow, "Follow the key at the playhead");
        setUiTooltip(follow, "Use the Override Track key when the current section has one.");
        follow.setToggleState(true, juce::dontSendNotification);
        keyPanel.addAndMakeVisible(follow);
        follow.onClick = [this] { updateKey(); };
        root.onChange = [this] { manual.root = root.getSelectedId() - 1; updateKey(); };
        scale.onChange = [this] { manual.scale = scale.getSelectedId() - 1; updateKey(); };
        voicing.onChange = [this] { updateKey(); };
        for (size_t i = 0; i < chordButtons.size(); ++i)
        {
            auto& button = chordButtons[i];
            styleButton(button);
            button.setWantsKeyboardFocus(true);
            chordPanel.addAndMakeVisible(button);
            button.onClick = [this, i] { degree = i; updateChord(); };
        }
        styleChannelTitle(shapeCaption);
        fretPanel.addAndMakeVisible(shapeCaption);
        for (auto* button : {&previous, &next}) fretPanel.addAndMakeVisible(*button);
        previous.onClick = [this] { if (shape > 0) { --shape; updateChart(); } };
        next.onClick = [this] { if (shape + 1 < shapes.size()) { ++shape; updateChart(); } };
        fretPanel.addAndMakeVisible(chart);
        styleButton(close);
        close.setWantsKeyboardFocus(true);
        close.onClick = [this] {
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->closeButtonPressed();
        };
        addAndMakeVisible(close);
        localize();
        setSize(620, SettingsPage::headerHeight + contentHeight + 4 * Grid::padding + settingsFooterHeight);
    }

    void localize()
    {
        refreshUiTranslations(*this);
        root.clear(juce::dontSendNotification);
        scale.clear(juce::dontSendNotification);
        const auto type = std::max(1, voicing.getSelectedId());
        voicing.clear(juce::dontSendNotification);
        for (size_t i = 0; i < ChordEvent::roots.size(); ++i) root.addItem(ChordEvent::roots[i], static_cast<int>(i) + 1);
        for (size_t i = 0; i < MusicalKey::names.size(); ++i) scale.addItem(tr(MusicalKey::names[i]), static_cast<int>(i) + 1);
        voicing.addItem(tr("Triads"), 1);
        voicing.addItem(tr("Seventh chords"), 2);
        voicing.setSelectedId(type, juce::dontSendNotification);
        updateKey(true);
    }

    void setProjectKey(MusicalKey key)
    {
        if (key == projectKey) return;
        projectKey = key;
        if (follow.getToggleState()) updateKey();
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds();
        auto footer = area.removeFromBottom(settingsFooterHeight + 2 * Grid::padding).reduced(Grid::padding);
        close.setBounds(footer.removeFromRight(settingsButtonWidth));
        page.setBounds(area);
    }

private:
    class Fretboard final : public juce::Component
    {
    public:
        std::optional<GuitarShape> fingering;
        void paint(juce::Graphics& g) override
        {
            if (!fingering)
            {
                g.setColour(secondary);
                g.drawFittedText(tr("No playable shape in this range."), getLocalBounds(), juce::Justification::centred, 1);
                return;
            }
            constexpr std::array tuning {"E", "A", "D", "G", "B", "e"};
            const auto area = getLocalBounds().withSizeKeepingCentre(std::min(300, getWidth()), getHeight()).toFloat();
            const auto least = std::accumulate(fingering->begin(), fingering->end(), 20,
                [](int fret, int nextFret) { return nextFret > 0 ? std::min(nextFret, fret) : fret; });
            const auto highest = *std::max_element(fingering->begin(), fingering->end());
            const auto firstFret = highest <= 4 ? 1 : std::max(1, least);
            const auto y = area.getY() + 28;
            const auto fretHeight = std::max(1.0f, (area.getHeight() - 50) / 4);
            const auto margin = 22.0f;
            const auto x = [&](size_t string) { return area.getX() + margin + string * (area.getWidth() - 2 * margin) / 5; };
            g.setColour(grid.brighter(0.5f));
            for (int fret = 0; fret <= 4; ++fret)
                g.drawLine(x(0), y + fret * fretHeight, x(5), y + fret * fretHeight, fret == 0 && firstFret == 1 ? 3.0f : 1.0f);
            for (size_t string = 0; string < tuning.size(); ++string)
            {
                g.setColour(grid.brighter(0.65f));
                g.drawLine(x(string), y, x(string), y + 4 * fretHeight, 1.35f - static_cast<float>(string) * 0.12f);
                g.setColour(secondary);
                g.setFont(juce::FontOptions(12));
                g.drawText(tuning[string], juce::Rectangle<float>(18, 18).withCentre({x(string), y + 4 * fretHeight + 11}),
                           juce::Justification::centred);
                const auto fret = (*fingering)[string];
                if (fret <= 0)
                {
                    g.setColour(fret == 0 ? accent : secondary);
                    g.drawText(fret == 0 ? "O" : "X", juce::Rectangle<float>(18, 18).withCentre({x(string), y - 12}),
                               juce::Justification::centred);
                }
                else
                {
                    g.setColour(accent);
                    g.fillEllipse(juce::Rectangle<float>(15, 15).withCentre({x(string), y + (fret - firstFret + 0.5f) * fretHeight}));
                }
            }
            if (firstFret > 1)
            {
                g.setColour(secondary);
                g.drawText(juce::String(firstFret), juce::Rectangle<float>(22, 18).withCentre({x(0) - 16, y + fretHeight * 0.5f}),
                           juce::Justification::centred);
            }
        }
    };

    void updateKey(bool preserveShape = false)
    {
        const auto linked = follow.getToggleState() && projectKey.valid() && projectKey.root >= 0;
        const auto key = linked ? projectKey : manual;
        if (!key.valid() || key.root < 0) return;
        root.setSelectedId(key.root + 1, juce::dontSendNotification);
        scale.setSelectedId(key.scale + 1, juce::dontSendNotification);
        root.setEnabled(!linked);
        scale.setEnabled(!linked);
        chords = guitarChordsInKey(key, voicing.getSelectedId() == 2);
        for (size_t i = 0; i < chordButtons.size(); ++i)
            chordButtons[i].setButtonText(chords[i].degree + "  " + chords[i].label);
        updateChord(preserveShape);
    }

    void updateChord(bool preserveShape = false)
    {
        for (size_t i = 0; i < chordButtons.size(); ++i)
            chordButtons[i].setColour(juce::TextButton::buttonColourId, i == degree ? interfaceColours.active : panel);
        shapes = guitarVoicings(chords[degree]);
        shape = preserveShape && shape < shapes.size() ? shape : 0;
        updateChart();
    }

    void updateChart()
    {
        shapeCaption.setText(chords[degree].label + (shapes.empty() ? juce::String{} :
            "    " + juce::String(static_cast<int>(shape + 1)) + " / " + juce::String(static_cast<int>(shapes.size()))),
            juce::dontSendNotification);
        chart.fingering = shapes.empty() ? std::nullopt : std::optional<GuitarShape>{shapes[shape]};
        previous.setEnabled(shape > 0);
        next.setEnabled(shape + 1 < shapes.size());
        chart.repaint();
    }

    SettingsPage page {"Guitar Harmony", "Explore chords and guitar shapes in a key.", TrackBadge::acousticGuitar, 5};
    juce::Component body;
    juce::Viewport scroll;
    SettingsPanel keyPanel {"Key and scale"}, chordPanel {"Chords in key"}, fretPanel {"Guitar fingering"};
    juce::ToggleButton follow;
    juce::Label rootLabel, scaleLabel, voicingLabel, shapeCaption;
    juce::ComboBox root, scale, voicing;
    std::array<juce::TextButton, 7> chordButtons;
    juce::TextButton close {"Close"};
    TrackIcon previous {TrackIcon::Kind::down, "Previous shape", "Show the previous guitar shape."},
        next {TrackIcon::Kind::up, "Next shape", "Show the next guitar shape."};
    Fretboard chart;
    MusicalKey projectKey, manual {0, 0};
    std::array<GuitarChord, 7> chords;
    std::vector<GuitarShape> shapes;
    juce::TooltipWindow tooltips {this, 550};
    size_t degree = 0, shape = 0;
};
}
