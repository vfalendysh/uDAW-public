#include "GuitarTabsView.h"
#include "GuitarTabSheet.h"
#include "GuitarTabSource.h"
#include "GuitarHarmony.h"
#include "Session.h"

namespace studio::guitartab
{
namespace
{
constexpr int gap = SettingsPanel::padding;

class Paper final : public juce::Component
{
public:
    static constexpr int stride = 152;
    Sheet sheet;
    Strings names;
    juce::String message;

    void paint(juce::Graphics& g) override
    {
        g.fillAll(background);
        if (sheet.rows.empty())
        {
            g.setFont(juce::FontOptions(15.f));
            g.setColour(text);
            g.drawFittedText(message, getLocalBounds().reduced(gap), juce::Justification::centred, 3);
            return;
        }
        const auto clip = g.getClipBounds();
        const auto stop = std::min(static_cast<int>(sheet.rows.size()), 1 + clip.getBottom() / stride);
        for (int i = clip.getY() / stride; i < stop; ++i)
            drawStaff(g, sheet.rows[static_cast<size_t>(i)], i * stride);
    }

private:
    void drawStaff(juce::Graphics& g, const Staff& row, int top) const
    {
        constexpr int left = 72, spacing = 19;
        const auto right = getWidth() - gap;
        const int first = top + 34, last = first + 5 * spacing;
        const auto length = right - left;
        const auto line = grid.interpolatedWith(text, .24f);
        g.setColour(secondary);
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        g.drawText(juce::String(row.bar), 0, top + 2, left - gap, 18, juce::Justification::centredRight);
        g.setFont(juce::FontOptions(12.f));
        g.drawText(row.meter.text(), 0, top + 64, 29, 22, juce::Justification::centredLeft);
        g.setColour(line);
        g.fillRect(left, first, 1, last - first + 1);
        g.fillRect(right, first, 1, last - first + 1);
        g.setFont(juce::FontOptions(14.f, juce::Font::bold));
        for (size_t s = 0; s < names.size(); ++s)
        {
            const int y = last - static_cast<int>(s) * spacing;
            g.setColour(text);
            g.drawText(names[s], 30, y - 9, left - 30 - gap, 18, juce::Justification::centredRight);
            g.setColour(line);
            g.fillRect(left, y, length, 1);
        }

        const int count = static_cast<int>(row.columns.size());
        for (int index = 0; index < count; ++index)
        {
            const auto& cell = row.columns[static_cast<size_t>(index)];
            const auto x = left + (2 * index + 1) * length / (2 * count);
            if (cell.beat != 0)
            {
                g.setColour(secondary);
                g.setFont(juce::FontOptions(13.f));
                g.drawText(juce::String(cell.beat), x - 14, top + 2, 28, 18, juce::Justification::centred);
                if (index > 0)
                {
                    g.setColour(grid);
                    g.fillRect(left + index * length / count, first, 1, last - first);
                }
            }
            g.setFont(juce::FontOptions(15.f, juce::Font::bold));
            for (size_t s = 0; s < names.size(); ++s)
            {
                if (cell.fret[s] < 0) continue;
                const int y = last - static_cast<int>(s) * spacing;
                const int width = cell.fret[s] < 10 ? 18 : 24;
                const juce::Rectangle<int> box(x - width / 2, y - 8, width, 17);
                g.setColour(background.interpolatedWith(accent, .20f));
                g.fillRoundedRectangle(box.toFloat(), 4.f);
                g.setColour(text);
                g.drawText(juce::String(cell.fret[s]), box, juce::Justification::centred);
            }
        }
        g.setColour(grid);
        g.fillRect(0, top + stride - 6, getWidth(), 1);
    }
};

class TabsView final : public juce::Component
{
public:
    TabsView(Arrangement snapshot, int track, Options options, std::shared_ptr<const std::vector<Note>> cached)
        : project(std::make_shared<const Arrangement>(std::move(snapshot))), source(track), notes(std::move(cached)),
          page("Guitar Tabs", "Play the top line on the highest string. Frets are relative to the capo.",
               TrackBadge::acousticGuitar, 6)
    {
        setComponentID("guitar-tabs");
        addAndMakeVisible(page);
        page.addAndMakeVisible(frame);
        frame.addAndMakeVisible(scroll);
        scroll.setViewedComponent(&paper, false);
        scroll.setScrollBarsShown(true, false);
        scroll.getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, accent);
        scroll.setWantsKeyboardFocus(true);
        scroll.setTitle(tr("Tablature"));
        scroll.setComponentID("guitar-tab-scroll");

        styleChannelTitle(trackName);
        trackName.setTitle(tr("Source track"));
        trackName.setTooltip(channel().name);
        trackName.setText(channel().name, juce::dontSendNotification);
        frame.addAndMakeVisible(trackName);
        auto addField = [&](juce::Label& label, juce::ComboBox& field, const char* name) {
            SettingsPanel::styleLabel(label, name);
            SettingsPanel::styleChoice(field, name);
            field.setColour(juce::ComboBox::arrowColourId, text);
            label.setJustificationType(juce::Justification::centredRight);
            frame.addAndMakeVisible(label);
            frame.addAndMakeVisible(field);
        };
        if (!channel().isMidi)
        {
            addField(modeLabel, mode, "Detection mode");
            mode.addItem(tr("Single notes"), 1);
            mode.addItem(tr("Chords"), 2);
            mode.setSelectedId(options.chords ? 2 : 1, juce::dontSendNotification);
            mode.onChange = [this] {
                notes.reset();
                generate();
            };
        }
        addField(tuningLabel, tuning, "Tuning");
        addField(positionLabel, positionChoice, "Position");
        positionChoice.setComponentID("guitar-tab-position");
        addField(capoLabel, capo, "Capo");
        for (const auto& option : museTunings) tuning.addItem(tr(option.name), tuning.getNumItems() + 1);
        for (int fret = 0; fret <= 12; ++fret) capo.addItem(juce::String(fret), fret + 1);
        tuning.setSelectedId(options.tuning + 1, juce::dontSendNotification);
        capo.setSelectedId(options.capo + 1, juce::dontSendNotification);
        updatePositions(options.position);
        tuning.onChange = positionChoice.onChange = [this] { generate(); };
        capo.onChange = [this] {
            updatePositions(positionChoice.getSelectedItemIndex());
            generate();
        };

        for (auto* button : {&copy, &save, &close})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            button->setWantsKeyboardFocus(true);
            addAndMakeVisible(*button);
        }
        copy.setComponentID("guitar-tab-copy");
        save.setComponentID("guitar-tab-save");
        close.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        close.onClick = [this] {
            if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->exitModalState(0);
        };
        copy.onClick = [this] {
            juce::SystemClipboard::copyTextToClipboard(exportText);
            showStatus(juce::SystemClipboard::getTextFromClipboard() == exportText
                       ? tr("Tabs copied.") : tr("Could not copy the tabs."));
        };
        save.onClick = [this] { saveText(); };
        status.setColour(juce::Label::textColourId, secondary);
        status.setBorderSize({});
        status.setComponentID("guitar-tab-status");
        addAndMakeVisible(status);
        page.layout = [this](juce::Rectangle<int> area) {
            // The top of the group frame is inset half a title in SettingsPanel.
            frame.setBounds(area);
            auto content = frame.contentBounds().reduced(1);
            auto controls = SettingsPanel::nextRow(content);
            auto take = [&](juce::Component& item, int width) {
                item.setBounds(controls.removeFromRight(width));
                controls.removeFromRight(gap);
            };
            const auto width = [](const juce::Label& label) {
                return 6 + juce::GlyphArrangement::getStringWidthInt(label.getFont(), label.getText());
            };
            if (!channel().isMidi)
            {
                take(mode, 148);
                take(modeLabel, width(modeLabel));
                trackName.setBounds(controls);
                controls = SettingsPanel::nextRow(content);
            }
            take(capo, 64);
            take(capoLabel, width(capoLabel));
            take(positionChoice, 84);
            take(positionLabel, width(positionLabel));
            take(tuning, 152);
            take(tuningLabel, width(tuningLabel));
            if (channel().isMidi) trackName.setBounds(controls);
            scroll.setBounds(content);
            fitPaper();
        };
        setSize(864, 654);
        generate();
    }

    ~TabsView() override
    {
        if (stop) stop->store(true);
        scroll.setViewedComponent(nullptr, false);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto bounds = getLocalBounds();
        auto row = bounds.removeFromBottom(settingsFooterHeight + gap).withTrimmedBottom(gap).reduced(gap, 0);
        for (auto* button : {&close, &save, &copy})
        {
            const auto width = button == &close ? settingsButtonWidth : button == &save ? 160 : 124;
            button->setBounds(row.removeFromRight(width));
            row.removeFromRight(gap);
        }
        status.setBounds(row);
        page.setBounds(bounds);
    }

private:
    const Track& channel() const { return project->tracks[static_cast<size_t>(source)]; }
    void fitPaper()
    {
        const auto height = sheetHeight();
        const auto gutter = height > scroll.getHeight() ? scroll.getScrollBarThickness() : 0;
        paper.setSize(scroll.getWidth() - gutter, std::max(height, scroll.getHeight()));
    }

    int sheetHeight() const { return static_cast<int>(paper.sheet.rows.size()) * Paper::stride; }

    void showStatus(const juce::String& message)
    {
        status.setText(message, juce::dontSendNotification);
        status.setTooltip(message);
    }

    void updatePositions(int requested)
    {
        const auto last = std::min(guitarMaximumPosition, guitarLastFret - capo.getSelectedItemIndex());
        positionChoice.clear(juce::dontSendNotification);
        positionChoice.addItem(tr("Auto"), 1);
        for (int first = 1; first <= last; ++first) positionChoice.addItem(juce::String(first), first + 1);
        positionChoice.setSelectedId(std::clamp(requested, 0, last) + 1, juce::dontSendNotification);
    }

    void generate()
    {
        const int index = tuning.getSelectedItemIndex(), fret = capo.getSelectedItemIndex();
        const int position = positionChoice.getSelectedItemIndex();
        if (index < 0 || fret < 0 || position < 0) return;
        if (stop) stop->store(true);
        stop = std::make_shared<std::atomic<bool>>(false);
        const auto strings = museTunings[static_cast<size_t>(index)].strings;
        for (size_t i = 0; i < strings.size(); ++i)
            paper.names[i] = juce::MidiMessage::getMidiNoteName(strings[i] + fret, true, true, 4);
        paper.sheet = {};
        paper.message = tr(!channel().isMidi && !notes ? "Analyzing audio..." : "Mapping notes...");
        showStatus({});
        exportText.clear();
        copy.setEnabled(false);
        save.setEnabled(false);
        tuning.setEnabled(notes != nullptr);
        capo.setEnabled(notes != nullptr);
        positionChoice.setEnabled(notes != nullptr);
        scroll.setViewPosition(0, 0);
        fitPaper();
        paper.repaint();

        const auto weak = juce::Component::SafePointer<TabsView>(this);
        if (!juce::Thread::launch([weak, token = stop, snapshot = project, track = source,
                                   cached = notes, strings, fret, position, names = paper.names,
                                   chords = mode.getSelectedId() == 2, bar = tr("Bar")]() mutable {
            juce::String error;
            if (!cached)
            {
                auto pitches = std::make_shared<std::vector<Note>>();
                error = collect(*snapshot, track, *token, *pitches, chords);
                if (error.isEmpty()) cached = std::move(pitches);
            }
            if (token->load()) return;
            auto result = std::make_shared<Sheet>();
            if (cached)
                *result = makeSheet(assign(*cached, strings, fret, token.get(), position), snapshot->timing(), *token);
            if (token->load()) return;
            const auto body = plainText(*result, names, bar, token.get());
            if (token->load()) return;
            juce::MessageManager::callAsync([weak, token, cached, result, error, body] {
                if (token->load() || !weak) return;
                weak->notes = cached;
                weak->display(std::move(*result), error, body);
            });
        }))
            display({}, "Could not start guitar transcription.");
    }

    void display(Sheet result, const juce::String& error, const juce::String& body = {})
    {
        tuning.setEnabled(notes != nullptr);
        capo.setEnabled(notes != nullptr);
        positionChoice.setEnabled(notes != nullptr);
        const auto summary = tr("Notes placed") + " " + juce::String(result.placed) +
                             "   /   " + tr("Out of range") + " " + juce::String(result.outside) +
                             "   /   " + tr("String conflicts") + " " + juce::String(result.conflicts);
        if (error.isEmpty()) showStatus(summary);
        paper.sheet = std::move(result);
        if (paper.sheet.rows.empty())
            paper.message = error.isNotEmpty() ? tr(error) : tr("No playable notes. Try another tuning or a lower capo.");
        else
        {
            paper.message.clear();
            const auto header = channel().name + "   /   " + tr("Guitar Tabs") + "\r\n" +
                tr("Tuning") + "  " + tuning.getText() + "    " + tr("Position") + "  " + positionChoice.getText() +
                "    " + tr("Capo") + "  " + capo.getText() +
                "\r\n" + summary;
            exportText = header + body;
            copy.setEnabled(true);
            save.setEnabled(true);
        }
        fitPaper();
        paper.repaint();
    }

    void saveText()
    {
        using Browser = juce::FileBrowserComponent;
        const auto file = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
            .getChildFile(juce::File::createLegalFileName(channel().name + " - " + tr("Guitar Tabs")) + ".txt");
        picker = std::make_unique<juce::FileChooser>(tr("Save as text..."), file, "*.txt", true, false, this);
        picker->launchAsync(Browser::saveMode | Browser::canSelectFiles | Browser::warnAboutOverwriting,
            [weak = juce::Component::SafePointer<TabsView>(this), content = exportText](const juce::FileChooser& chooser) {
                const auto path = chooser.getResult();
                if (!weak || path == juce::File{}) return;
                weak->showStatus(saveTabs(path, content) ? tr("Tabs saved.") : tr("Could not save the tablature."));
            });
    }

    std::shared_ptr<const Arrangement> project;
    int source;
    std::shared_ptr<const std::vector<Note>> notes;
    std::shared_ptr<std::atomic<bool>> stop;
    juce::String exportText;
    SettingsPage page;
    SettingsPanel frame {"Tablature"};
    juce::Label trackName, modeLabel, tuningLabel, positionLabel, capoLabel, status;
    juce::ComboBox mode, tuning, positionChoice, capo;
    Paper paper;
    juce::Viewport scroll;
    juce::TextButton copy {"Copy tabs"}, save {"Save as text..."}, close {"Close"};
    std::unique_ptr<juce::FileChooser> picker;
};
}

std::unique_ptr<juce::Component> makeView(Arrangement project, int track, Options options,
                                         std::shared_ptr<const std::vector<Note>> cached)
{
    if (!available(project, track)) return {};
    return std::make_unique<TabsView>(std::move(project), track, options, std::move(cached));
}

void open(juce::Component& owner, Arrangement project, int track, Options options,
          std::shared_ptr<const std::vector<Note>> cached)
{
    if (auto view = makeView(std::move(project), track, options, std::move(cached)))
        launchSettingsDialog(std::move(view), owner, tr("Guitar Tabs"));
}
}
