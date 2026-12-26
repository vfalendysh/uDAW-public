#pragma once

#include "LibraryHandoff.h"
#include "SoundToolViews.h"

namespace studio
{
class SoundLibraryView final : public SoundToolView, private juce::ListBoxModel, private juce::Timer
{
public:
    SoundLibraryView(LibraryPreferences initial, double tempo)
        : SoundToolView("Sound and loop library", "Browse factory loops and folders, then preview or place a sound at the playhead.",
                        TrackBadge::sample, "Library", "Insert"),
          preferences(std::move(initial)), list("Library", this)
    {
        addRow(searchLabel, search, "Search");
        search.setTextToShowWhenEmpty(tr("Find a loop or sound"), secondary);
        search.onTextChange = [this] { rebuild(); };
        list.setRowHeight(28);
        list.setColour(juce::ListBox::backgroundColourId, background);
        list.setColour(juce::ListBox::outlineColourId, grid);
        list.setOutlineThickness(1);
        panelContent.addAndMakeVisible(list);
        for (auto* button : {&preview, &stop, &favorite, &folder})
        {
            styleButton(*button);
            panelContent.addAndMakeVisible(*button);
        }
        setUiCaption(onlyFav, "Favourites only");
        panelContent.addAndMakeVisible(onlyFav);
        onlyFav.onClick = [this] { rebuild(); };
        SettingsPanel::styleChoice(kind, "Format");
        SettingsPanel::styleChoice(key, "Key");
        SettingsPanel::styleChoice(bars, "Length");
        addRow(labels[0], kind, "Format");
        addRow(labels[1], bpm, "Tempo filter (BPM)");
        addRow(labels[2], key, "Key");
        addRow(labels[3], bars, "Length");
        configureChoice(kind, std::array{"All formats", "Audio", "MIDI"}, 0);
        key.addItem(tr("Any key"), 1);
        key.setSelectedId(1, juce::dontSendNotification);
        bars.addItem(tr("1 bar"), 1);
        bars.addItem(tr("2 bars"), 2);
        bars.addItem(tr("4 bars"), 4);
        bars.setSelectedId(2, juce::dontSendNotification);
        bpm.setInputRestrictions(3, "0123456789");
        bpm.setTextToShowWhenEmpty(juce::String(juce::roundToInt(tempo)) + " BPM", secondary);
        setUiTooltip(bpm, "Show sounds within 8 BPM of the tempo entered.");
        kind.onChange = key.onChange = [this] { rebuild(); };
        bpm.onTextChange = [this] { rebuild(); };
        setUiCaption(sync, "Match project tempo");
        setUiTitle(sync, "Match project tempo");
        setUiTitle(preview, "Preview");
        sync.setToggleState(true, juce::dontSendNotification);
        panelContent.addAndMakeVisible(sync);
        setUiCaption(matchKey, "Match section key");
        setUiTitle(matchKey, "Match section key");
        panelContent.addAndMakeVisible(matchKey);
        SettingsPanel::styleChoice(pitch, "Semitone override");
        addRow(pitchLabel, pitch, "Semitone override");
        pitch.addItem(tr("Automatic"), 1);
        for (int shift = -24; shift <= 24; ++shift)
            pitch.addItem(shift > 0 ? "+" + juce::String(shift) : juce::String(shift), shift + 26);
        pitch.setSelectedId(1, juce::dontSendNotification);
        SettingsPanel::styleLabel(handoffLabel, "");
        handoffLabel.setColour(juce::Label::textColourId, secondary);
        setUiTitle(handoffLabel, "Loop handoff");
        panelContent.addAndMakeVisible(handoffLabel);
        const auto optionsChanged = [this] {
            if (stopped) stopped();
            refreshHandoff();
        };
        matchKey.onClick = pitch.onChange = optionsChanged;
        sync.onClick = [this, optionsChanged] {
            tempoOverride = sync.getToggleState();
            optionsChanged();
        };
        folder.onClick = [this] { if (manage) manage(); };
        favorite.onClick = [this] {
            if (const auto* sound = selected())
            {
                const auto id = sound->identity();
                if (preferences.favourites.contains(id)) preferences.favourites.removeString(id);
                else if (preferences.favourites.size() < 4096) preferences.favourites.add(id);
                if (save) save(preferences);
                rebuild();
            }
        };
        preview.onClick = [this] {
            refreshHandoff();
            if (const auto* sound = selected(); sound && audition)
                audition(*sound, handoffOptions(), bars.getSelectedId());
        };
        stop.onClick = [this] { if (stopped) stopped(); };
        apply = [this] {
            refreshHandoff();
            if (const auto* sound = selected(); sound && insert)
                return insert(*sound, handoffOptions(), bars.getSelectedId());
            return false;
        };
        layout = [this](juce::Rectangle<int> area) {
            placeRow(area, searchLabel, search);
            placeRow(area, labels[0], kind);
            placeRow(area, labels[1], bpm);
            placeRow(area, labels[2], key);
            placeRow(area, labels[3], bars);
            auto options = SettingsPanel::nextRow(area);
            sync.setBounds(options.removeFromLeft(210));
            matchKey.setBounds(options.withTrimmedLeft(SettingsPanel::padding));
            placeRow(area, pitchLabel, pitch);
            handoffLabel.setBounds(SettingsPanel::nextRow(area));
            auto buttons = area.removeFromBottom(SettingsPanel::rowHeight);
            folder.setBounds(buttons.removeFromLeft(105));
            buttons.removeFromLeft(SettingsPanel::padding);
            favorite.setBounds(buttons.removeFromLeft(100));
            buttons.removeFromLeft(SettingsPanel::padding);
            stop.setBounds(buttons.removeFromRight(76));
            buttons.removeFromRight(SettingsPanel::padding);
            preview.setBounds(buttons.removeFromRight(82));
            onlyFav.setBounds(buttons.withTrimmedRight(SettingsPanel::padding));
            list.setBounds(area.withTrimmedBottom(SettingsPanel::padding));
        };
        setPreferredSize(660, 670);
        selectedRowsChanged(-1);
        startTimerHz(4);
    }

    ~SoundLibraryView() override
    {
        list.setModel(nullptr);
        stopTimer();
        if (stopped) stopped();
    }

    void replace(std::vector<LibrarySound> sounds)
    {
        entries = std::move(sounds);
        visible.clear();
        const auto previous = key.getText();
        juce::StringArray keys;
        for (const auto& entry : entries)
            if (entry.key.isNotEmpty()) keys.addIfNotAlreadyThere(entry.key);
        keys.sort(true);
        key.clear(juce::dontSendNotification);
        key.addItem(tr("Any key"), 1);
        for (int i = 0; i < keys.size(); ++i) key.addItem(keys[i], i + 2);
        const auto restored = keys.indexOf(previous);
        key.setSelectedId(restored >= 0 ? restored + 2 : 1, juce::dontSendNotification);
        rebuild();
    }
    LibraryPreferences preferences;
    uint64_t scanRequest = 0;
    uint64_t previewRequest = 0;
    std::function<void(const LibraryPreferences&)> save;
    std::function<void(const LibrarySound&, LibraryHandoffOptions, int bars)> audition;
    std::function<bool(const LibrarySound&, LibraryHandoffOptions, int bars)> insert;
    std::function<LibraryDestination()> destination;
    std::function<void()> manage, stopped;

private:
    LibraryHandoffOptions handoffOptions() const
    {
        const auto choice = pitch.getSelectedId();
        return {sync.getToggleState(), matchKey.getToggleState(),
                choice >= 2 ? std::optional{choice - 26} : std::nullopt};
    }

    void refreshHandoff()
    {
        const auto* sound = selected();
        if (!sound)
        {
            sync.setEnabled(false);
            matchKey.setEnabled(false);
            pitch.setEnabled(false);
            handoffLabel.setText({}, juce::dontSendNotification);
            return;
        }
        const auto context = destination ? destination() : LibraryDestination{};
        const auto externalAudio = !sound->builtIn() && sound->kind == LibrarySound::Kind::audio;
        const auto canMatchTempo = !externalAudio || sound->bpm > 0;
        const auto hasKey = context.key.valid() && context.key.root >= 0;
        sync.setEnabled(canMatchTempo);
        sync.setToggleState(canMatchTempo && tempoOverride.value_or(!externalAudio || (sound->taggedKey && hasKey)),
                            juce::dontSendNotification);
        const auto handoff = resolveLibraryHandoff(*sound, context, handoffOptions());
        matchKey.setEnabled(handoff.canMatchKey);
        pitch.setEnabled(handoff.canMatchKey && matchKey.getToggleState());

        juce::String caption;
        if (sound->builtIn() || sound->kind == LibrarySound::Kind::midi)
            caption = tr("Key matching is available for tagged audio loops.");
        else if (sound->bpm == 0 || !sound->taggedKey)
            caption = sound->bpm > 0 && sync.getToggleState() ? tr("Tempo only. No trusted key tag.") :
                tr("Plain audio. Trusted tempo or key tag missing.");
        else if (!handoff.canMatchKey)
            caption = sync.getToggleState() ? tr("Tempo only. Set a section key to match pitch.") :
                tr("Plain audio. Set a section key to match pitch.");
        else
        {
            const auto offsetText = [](int offset) { return (offset > 0 ? "+" : "") + juce::String(offset); };
            const auto summary = trf("Section {0} / {1} BPM", {libraryKeyName(context.key), juce::String(context.tempo, 1)});
            if (pitch.isEnabled() && pitch.getSelectedId() >= 2)
                caption = summary + " / " + trf("Manual {0} semitones", {offsetText(handoff.semitones)});
            else if (handoff.suggestedSemitones)
                caption = summary + " / " + trf("Proposed {0} semitones", {offsetText(*handoff.suggestedSemitones)});
            else caption = tr("Different scales. Choose a manual offset to transpose the root.");
        }
        if (handoffLabel.getText() != caption)
        {
            handoffLabel.setText(caption, juce::dontSendNotification);
        }
    }

    void timerCallback() override
    {
        const auto showing = isShowing();
        if (!showing && wasShowing && stopped) stopped();
        wasShowing = showing;
        if (showing) refreshHandoff();
    }
    int getNumRows() override { return static_cast<int>(visible.size()); }
    const LibrarySound* selected() const
    {
        const auto row = list.getSelectedRow();
        return juce::isPositiveAndBelow(row, static_cast<int>(visible.size()))
            ? &entries[visible[static_cast<size_t>(row)]] : nullptr;
    }
    void selectedRowsChanged(int) override
    {
        const auto* sound = selected();
        const auto identity = sound ? sound->identity() : juce::String{};
        if (identity != currentSound)
        {
            if (stopped) stopped();
            currentSound = identity;
            tempoOverride.reset();
            matchKey.setToggleState(false, juce::dontSendNotification);
            pitch.setSelectedId(1, juce::dontSendNotification);
        }
        refreshHandoff();
        for (auto* button : {&favorite, &preview, &done}) button->setEnabled(sound != nullptr);
        setUiCaption(favorite, sound && preferences.favourites.contains(sound->identity()) ? "Unfavourite" : "Favourite");
    }
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { if (done.isEnabled()) done.triggerClick(); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool highlighted) override
    {
        if (!juce::isPositiveAndBelow(row, static_cast<int>(visible.size()))) return;
        const auto& item = entries[visible[static_cast<size_t>(row)]];
        const auto star = preferences.favourites.contains(item.identity());
        if (highlighted) g.fillAll(interfaceColours.active.withAlpha(0.60f));
        else if (row % 2 != 0) g.fillAll(panel.withAlpha(0.5f));
        auto area = juce::Rectangle<int>(0, 0, width, height).reduced(8, 0);
        g.setColour(star ? juce::Colour(0xffd6b775) : text);
        g.setFont(juce::FontOptions(13.0f));
        g.drawFittedText((star ? juce::String::fromUTF8("★ ") : juce::String{}) + item.name,
                         area.removeFromLeft(area.getWidth() * 55 / 100), juce::Justification::centredLeft, 1);
        auto description = tr(item.pack);
        const auto separator = juce::String::fromUTF8(" · ");
        description += separator + tr(item.kind == LibrarySound::Kind::audio ? "Audio" : "MIDI");
        if (item.bpm > 0) description += separator + juce::String(item.bpm) + " BPM";
        if (item.key.isNotEmpty()) description += separator + item.key;
        g.setColour(secondary);
        g.setFont(juce::FontOptions(11.0f));
        g.drawFittedText(description, area, juce::Justification::centredRight, 1);
    }
    void rebuild()
    {
        const auto previous = selected() ? selected()->identity() : juce::String{};
        const auto searchText = search.getText().trim();
        const auto tempo = bpm.getText().getIntValue();
        visible.clear();
        int restore = -1;
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const auto& item = entries[i];
            if ((onlyFav.getToggleState() && !preferences.favourites.contains(item.identity())) ||
                (searchText.isNotEmpty() && !item.name.containsIgnoreCase(searchText) && !item.pack.containsIgnoreCase(searchText)) ||
                ((kind.getSelectedId() == 2 && item.kind != LibrarySound::Kind::audio) ||
                    (kind.getSelectedId() == 3 && item.kind != LibrarySound::Kind::midi) ||
                    (key.getSelectedId() > 1 && item.key != key.getText()) ||
                    (tempo > 0 && (item.bpm == 0 || std::abs(item.bpm - tempo) > 8))))
                continue;
            if (previous == item.identity()) restore = static_cast<int>(visible.size());
            visible.push_back(i);
        }
        list.updateContent();
        list.selectRow(restore >= 0 ? restore : visible.empty() ? -1 : 0);
        selectedRowsChanged(list.getSelectedRow());
        list.repaint();
        setStatus(visible.empty() ? tr("No matching sounds") : visible.size() == 1 ? tr("1 sound")
            : juce::String(static_cast<int>(visible.size())) + " " + tr("sounds"));
    }

    std::vector<LibrarySound> entries;
    std::vector<size_t> visible;
    SettingsTextEditor search, bpm;
    juce::Label searchLabel, pitchLabel, handoffLabel;
    juce::String currentSound;
    std::optional<bool> tempoOverride;
    std::array<juce::Label, 4> labels;
    juce::ComboBox kind, key, bars, pitch;
    bool wasShowing = false;
    juce::TextButton preview {"Preview"}, stop {"Stop"}, favorite {"Favourite"}, folder {"Add folder..."};
    juce::ToggleButton onlyFav, sync, matchKey;
    juce::ListBox list;
};
}
