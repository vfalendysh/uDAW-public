#pragma once

#include "DawMenu.h"
#include "DawMenuLayout.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class CommandPalette final : public juce::Component, private juce::ListBoxModel, private juce::KeyListener
{
public:
    using Availability = std::function<juce::String(int)>;

    struct Choice { int id; juce::String name, group; };

    CommandPalette(const shortcuts::Profile& bindings, Availability commandUnavailable, std::function<void(int)> runCommand,
                   std::function<juce::String(int)> caption = {})
        : unavailable(std::move(commandUnavailable)), run(std::move(runCommand))
    {
        collectCommands(bindings, caption);
        configure(tr("Command palette"));
    }

    CommandPalette(const std::vector<Choice>& choices, std::function<void(int)> choose)
        : unavailable([](int) { return juce::String{}; }), run(std::move(choose))
    {
        for (const auto& choice : choices)
            commands.push_back({choice.id, choice.name, choice.group, {}, normalize(choice.name),
                                normalize(choice.name + " " + choice.group), {}});
        configure(tr("Find automation lane"));
    }

private:
    void configure(const juce::String& title)
    {
        setTitle(title);
        setUiTitle(search, "Search commands");
        search.setTextToShowWhenEmpty(tr("Type a command…"), secondary);
        search.addKeyListener(this);
        search.onTextChange = [this] { refreshResults(); };
        addAndMakeVisible(search);

        setUiTitle(results, "Commands");
        results.setRowHeight(40);
        results.setColour(juce::ListBox::backgroundColourId, background);
        results.setModel(this);
        addAndMakeVisible(results);

        status.setFont(juce::FontOptions(12.f));
        status.setColour(juce::Label::textColourId, secondary);
        status.setBorderSize({});
        addAndMakeVisible(status);
        setSize(600, 440);
        refreshResults();
    }

public:
    ~CommandPalette() override
    {
        search.removeKeyListener(this);
        results.setModel(nullptr);
    }

    void focusSearch() { search.grabKeyboardFocus(); }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        constexpr auto padding = SettingsPanel::padding;
        auto area = getLocalBounds().reduced(padding);
        search.setBounds(area.removeFromTop(32));
        area.removeFromTop(padding);
        status.setBounds(area.removeFromBottom(18));
        area.removeFromBottom(padding);
        results.setBounds(area);
    }

private:
    struct Command
    {
        int id;
        juce::String title, group, hint, primary, index;
        std::unique_ptr<juce::Drawable> icon;
    };

    struct Match
    {
        size_t item;
        int score;
    };

    static juce::String normalize(const juce::String& value)
    {
        juce::StringArray words;
        words.addTokens(value.toLowerCase(), " \t-_/.:>…", {});
        words.removeEmptyStrings();
        return words.joinIntoString(" ");
    }

    static juce::String aliases(int id)
    {
        switch (id)
        {
            case fileExport: return "mp3 wav flac aiff ogg vorbis render bounce mixdown";
            case fileExportStems: return "multitrack export separate audio files";
            case appSettings: return "preferences options configuration keyboard shortcuts hotkeys key bindings remap keymap";
            case viewOutputControl: return "audio output interface speakers headphones routing";
            case editSplit: return "cut slice divide region";
            case editBatchFades: return "fade in fade out";
            case editTrackToMidi: return "convert audio track transcription transcribe notes";
            case editAudioToMidi: return "convert audio clip transcription transcribe notes";
            case trackGuitarTabs: return "audio midi track tablature fretboard strings";
            case trackMusicScore: return "audio midi track sheet music notation staff notes";
            case editBounceProcessedRange: return "bounce render selected paths range";
            case trackToggleRoll: return "open close piano roll midi editor";
            case trackPin: return "pin unpin tracks";
            case trackAddMidi: return "new midi track";
            case trackAdd: return "new audio track";
            default: return {};
        }
    }

    void collectCommands(const shortcuts::Profile& bindings, const std::function<juce::String(int)>& caption)
    {
        struct MenuPath { juce::String title, english, caption; int depth; };
        std::vector<MenuPath> paths(1);
        const auto join = [](const juce::String& parent, const juce::String& title) {
            return parent.isEmpty() ? title : parent + "  ›  " + title;
        };
        const auto append = [&](size_t menu, DawMenuEntries entries) {
            for (const auto& [id, name] : entries)
            {
                if (id == 0 || id == viewCommandPalette) continue;
                const auto raw = juce::String(name).removeCharacters("&");
                const auto* action = shortcuts::find(id);
                auto label = caption ? caption(id) : juce::String{};
                if (label.isEmpty()) label = action ? menuCaption(action->label) : menuCaption(raw);
                const auto& path = paths[menu];
                // Items inside a submenu name it ("Import: MIDI...") because labels such as MIDI... repeat across menus.
                // Shortcut labels are already descriptive. The match text keeps the bare label so ranking and search still work.
                const auto title = path.depth >= 2 && !action ? path.caption + ": " + label : label;
                const auto primary = normalize(label);
                const auto index = normalize(label + " " + raw + " " + path.title + " " + path.english + " " +
                                             (action ? action->label : "") + " " + aliases(id));
                commands.push_back({id, title, path.title, shortcuts::menuHint(bindings, id), primary, index,
                                    menuDrawable(dawMenuGlyph(id))});
            }
        };
        const auto add = [&](const wchar_t* name, DawMenuEntries entries, size_t parent = 0) {
            const auto raw = juce::String(name).removeCharacters("&");
            paths.push_back({join(paths[parent].title, menuCaption(raw)), join(paths[parent].english, raw), menuCaption(raw),
                             paths[parent].depth + 1});
            const auto index = paths.size() - 1;
            append(index, entries);
            return index;
        };
        buildDawMenu(add, append, [&](size_t file) {
            add(L"Open &recent", {{fileProjectBrowser, L"Project browser..."}, {fileRecover, L"Recover autosave..."}}, file);
        });
    }

    static bool fuzzyContains(const juce::String& text, const juce::String& token)
    {
        auto next = token.getCharPointer();
        for (auto character = text.getCharPointer(); !character.isEmpty() && !next.isEmpty();)
            if (character.getAndAdvance() == *next) ++next;
        return next.isEmpty();
    }

    static int score(const Command& command, const juce::String& query, const juce::StringArray& words)
    {
        if (query.isEmpty()) return 0;
        if (command.primary == query) return 10000;
        auto result = command.primary.startsWith(query) ? 1000 : 0;
        const auto paddedTitle = " " + command.primary;
        for (const auto& word : words)
        {
            if (paddedTitle.contains(" " + word)) result += 50;
            else if (command.primary.contains(word)) result += 30;
            else if (command.index.contains(word)) result += 15;
            else if (word.length() >= 2 && fuzzyContains(command.primary, word)) result += 5;
            else return -1;
        }
        return result;
    }

    void refreshResults()
    {
        const auto query = normalize(search.getText());
        auto words = juce::StringArray::fromTokens(query, false);
        if (words.size() > 1)
            for (const auto* filler : {"a", "an", "the", "to"}) words.removeString(filler);
        matches.clear();
        for (size_t i = 0; i < commands.size(); ++i)
            if (const auto rank = score(commands[i], query, words); rank >= 0)
                matches.push_back({i, rank});
        std::stable_sort(matches.begin(), matches.end(), [](const Match& a, const Match& b) { return a.score > b.score; });
        results.updateContent();
        results.deselectAllRows();
        results.getViewport()->setViewPosition(0, 0);
        if (!matches.empty()) results.selectRow(0);
        updateStatus();
    }

    const Command* commandAt(int row) const
    {
        return juce::isPositiveAndBelow(row, static_cast<int>(matches.size()))
            ? &commands[matches[static_cast<size_t>(row)].item] : nullptr;
    }

    void updateStatus()
    {
        const auto* item = commandAt(results.getSelectedRow());
        const auto reason = item ? unavailable(item->id) : juce::String{};
        const auto message = reason.isNotEmpty() ? reason : matches.empty() ? tr("No matching commands.")
            : tr("Up / Down to navigate, Enter to run, Esc to close");
        status.setText(message, juce::dontSendNotification);
    }

    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
        {
            dialog->exitModalState(0);
            dialog->setVisible(false);
        }
    }

    void activate(int row)
    {
        if (const auto* item = commandAt(row); item && unavailable(item->id).isEmpty())
        {
            const auto id = item->id;
            const auto execute = run;
            close();
            execute(id);
        }
        else updateStatus();
    }

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override
    {
        if (key == juce::KeyPress::escapeKey) { close(); return true; }
        if (key == juce::KeyPress::returnKey) { activate(results.getSelectedRow()); return true; }
        const auto direction = key == juce::KeyPress::downKey ? 1 : key == juce::KeyPress::upKey ? -1 : 0;
        if (direction == 0) return false;
        if (!matches.empty()) results.selectRow(juce::jlimit(0, getNumRows() - 1, results.getSelectedRow() + direction));
        return true;
    }

    int getNumRows() override { return static_cast<int>(matches.size()); }
    juce::String getNameForRow(int row) override
    {
        if (const auto* item = commandAt(row)) return item->title;
        return {};
    }
    void selectedRowsChanged(int) override { updateStatus(); }
    void returnKeyPressed(int row) override { activate(row); }
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override { activate(row); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        const auto* item = commandAt(row);
        if (!item) return;
        g.fillAll(selected ? interfaceColours.active : row % 2 == 0 ? background : panel);
        const auto enabled = unavailable(item->id).isEmpty();
        auto area = juce::Rectangle<int>(width, height).reduced(SettingsPanel::padding, 3);
        const auto glyph = area.removeFromLeft(16).withSizeKeepingCentre(16, 16);
        area.removeFromLeft(SettingsPanel::padding);
        if (item->icon) item->icon->drawWithin(g, glyph.toFloat(), juce::RectanglePlacement::centred, enabled ? 1.f : 0.55f);
        if (item->hint.isNotEmpty())
        {
            g.setColour(secondary);
            g.setFont(juce::FontOptions(12.f));
            const auto hintWidth = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), item->hint);
            g.drawText(item->hint, area.removeFromRight(hintWidth), juce::Justification::centredRight, false);
            area.removeFromRight(SettingsPanel::padding);
        }
        g.setColour(enabled ? text : secondary);
        g.setFont(juce::FontOptions(14.f));
        g.drawText(item->title, area.removeFromTop(20), juce::Justification::centredLeft, true);
        g.setColour(secondary);
        g.setFont(juce::FontOptions(11.f));
        g.drawText(item->group, area, juce::Justification::centredLeft, true);
    }

    Availability unavailable;
    std::function<void(int)> run;
    std::vector<Command> commands;
    std::vector<Match> matches;
    SettingsTextEditor search;
    juce::ListBox results;
    juce::Label status;
};
}
