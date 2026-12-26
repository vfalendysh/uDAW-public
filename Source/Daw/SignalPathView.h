#pragma once

#include "TimelineControls.h"
#include "../Shared/Ui/SettingsPanel.h"
#include "SignalPath.h"

namespace studio
{
class SignalPathView final : public juce::Component
{
    using Grid = SettingsPanel;
    static constexpr int gap = Grid::padding * 2, headingHeight = Grid::rowHeight;

    class Card final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Card(const SignalPath::Stage& stage, juce::Colour colour)
            : title(stage.title), lines(stage.lines), tint(colour)
        {
            juce::StringArray description;
            for (const auto& line : lines) description.add(line.text);
            setTitle(title);
            setDescription(description.joinIntoString("\n"));
            description.addArray(stage.filePaths);
            setTooltip(description.joinIntoString("\n"));
        }

        int neededHeight() const
        {
            return headingHeight + 2 * Grid::padding + rowHeight * static_cast<int>(lines.size());
        }

        void paint(juce::Graphics& g) override
        {
            const auto shape = getLocalBounds().toFloat().reduced(0.5f);
            g.setColour(panel.interpolatedWith(tint, 0.05f));
            g.fillRoundedRectangle(shape, 6);
            g.setColour(tint.withAlpha(0.5f));
            g.drawRoundedRectangle(shape, 6, 1);
            auto area = getLocalBounds().reduced(Grid::padding);
            g.setColour(tint.interpolatedWith(text, 0.45f));
            g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            g.drawFittedText(title, area.removeFromTop(headingHeight), juce::Justification::centredLeft, 1);
            for (const auto& line : lines)
            {
                auto row = area.removeFromTop(rowHeight);
                g.setColour(line.dim ? secondary : text);
                g.setFont(juce::FontOptions(12.0f));
                g.drawFittedText(line.text, row, juce::Justification::centredLeft, 1, 0.88f);
            }
        }

        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::label);
        }

    private:
        static constexpr int rowHeight = 18;
        juce::String title;
        std::vector<SignalPath::Line> lines;
        juce::Colour tint;
    };

    class Diagram final : public juce::Component
    {
        static constexpr int columns = 4;
        struct Row
        {
            juce::String name;
            int top = 0, height = 0;
            bool audible = true;
        };

    public:
        void show(const std::vector<SignalPath::Strip>& strips, bool connected)
        {
            cards.clear();
            rows.clear();
            joined = connected;
            for (const auto& strip : strips)
            {
                Row row {strip.name, 0, 0, strip.audible};
                const std::array colours {accent, juce::Colour(0xffa79ad7), juce::Colour(0xff83a9d5), juce::Colour(0xffd9ad74)};
                for (size_t i = 0; i < strip.stages.size(); ++i)
                {
                    auto* card = cards.add(new Card(strip.stages[i], colours[i]));
                    addAndMakeVisible(card);
                    row.height = std::max(row.height, card->neededHeight());
                }
                rows.push_back(std::move(row));
            }
            resized();
            repaint();
        }

        int neededHeight() const
        {
            int height = 0;
            for (const auto& row : rows) height += headingHeight + Grid::padding + row.height + gap;
            return std::max(0, height - gap);
        }

        void resized() override
        {
            int y = 0;
            int item = 0;
            const auto available = std::max(0, getWidth() - (columns - 1) * gap);
            for (auto& row : rows)
            {
                row.top = y;
                int x = 0;
                for (int column = 0; column < columns; ++column)
                {
                    const auto width = (column + 1) * available / columns - column * available / columns;
                    cards[item++]->setBounds(x, y + headingHeight + Grid::padding, width, row.height);
                    x += width + gap;
                }
                y += headingHeight + Grid::padding + row.height + gap;
            }
        }

        void paint(juce::Graphics& g) override
        {
            const auto arrow = [&](juce::Point<float> tip) {
                juce::Path head;
                head.startNewSubPath(tip.translated(-4, -3));
                head.lineTo(tip);
                head.lineTo(tip.translated(-4, 3));
                g.strokePath(head, juce::PathStrokeType(1.4f));
            };
            for (size_t index = 0; index < rows.size(); ++index)
            {
                const auto& row = rows[index];
                const auto item = static_cast<int>(index) * columns;
                const auto headerInset = joined && index != 0 ? gap : 0;
                g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
                g.setColour(text);
                g.drawFittedText(row.name, headerInset, row.top, std::max(0, getWidth() - headerInset), headingHeight,
                                 juce::Justification::centredLeft, 1);
                for (int column = 0; column < columns - 1; ++column)
                {
                    const auto from = cards[item + column]->getBounds().toFloat();
                    const auto to = cards[item + column + 1]->getBounds().toFloat();
                    g.setColour(column == 2 && !row.audible ? secondary.withAlpha(0.6f) : accent);
                    const auto y = from.getY() + Grid::padding + headingHeight * 0.5f;
                    const juce::Point<float> tip(to.getX() - 3, y);
                    g.drawLine(from.getRight() + 3, y, tip.x, y, 1.4f);
                    arrow(tip);
                }
                if (!joined || index + 1 == rows.size()) continue;
                const auto from = cards[item + columns - 1]->getBounds().toFloat();
                const auto to = cards[item + columns]->getBounds().toFloat();
                const auto rail = from.getBottom() + gap * 0.5f;
                const auto x = to.getX() + Grid::padding;
                const auto tip = juce::Point<float>(x, to.getY() - 3);
                g.setColour(row.audible ? accent : secondary.withAlpha(0.6f));
                juce::Path connection;
                connection.startNewSubPath(from.getCentreX(), from.getBottom() + 3);
                connection.lineTo(from.getCentreX(), rail);
                connection.lineTo(x, rail);
                connection.lineTo(tip);
                connection.startNewSubPath(tip.translated(-3, -4));
                connection.lineTo(tip);
                connection.lineTo(tip.translated(3, -4));
                g.strokePath(connection, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved));
            }
        }

    private:
        std::vector<Row> rows;
        juce::OwnedArray<Card> cards;
        bool joined = false;
    };

public:
    explicit SignalPathView(int width)
    {
        page.addAndMakeVisible(graph);
        page.addAndMakeVisible(scopeLabel);
        page.addAndMakeVisible(scope);
        addAndMakeVisible(page);
        Grid::styleLabel(scopeLabel, "Channel");
        Grid::styleChoice(scope, "Channel");
        setUiTooltip(scope, "Choose a channel or show the whole project.");
        scope.onChange = [this] {
            const auto index = scope.getSelectedId() - 2;
            selected = juce::isPositiveAndBelow(index, static_cast<int>(path.strips.size()))
                ? path.strips[static_cast<size_t>(index)].id : juce::Uuid::null();
            showSelection(true);
        };
        styleButton(close);
        setUiCaption(close, "Close");
        setUiTitle(close, "Close");
        close.onClick = [this] {
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->closeButtonPressed();
        };
        addAndMakeVisible(close);
        viewport.setScrollBarsShown(true, false);
        viewport.setViewedComponent(&diagram, false);
        graph.addAndMakeVisible(viewport);
        page.layout = [this](juce::Rectangle<int> area) {
            scope.setBounds(Grid::fieldBounds(Grid::nextRow(area), scopeLabel));
            graph.setBounds(area);
            layoutSettingsScroll(viewport, diagram, graph.contentBounds(), diagram.neededHeight());
        };
        setSize(width, 780);
    }

    void focusTrack(const juce::Uuid& id)
    {
        selected = id;
        if (path.strips.empty()) return;
        refreshChoices();
        showSelection(true);
    }

    void localize()
    {
        refreshUiTranslations(*this);
        setUiTitle(scope, "Channel");
        refreshChoices();
        page.resized();
    }

    void update(SignalPath updated)
    {
        if (path == updated) return;
        const auto sameChoices = std::ranges::equal(path.strips, updated.strips, [](const auto& a, const auto& b) {
            return a.id == b.id && a.name == b.name;
        });
        path = std::move(updated);
        if (!sameChoices || scope.getNumItems() == 0) refreshChoices();
        showSelection(false);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto bounds = getLocalBounds().reduced(Grid::padding);
        close.setBounds(bounds.removeFromBottom(settingsFooterHeight).removeFromRight(settingsButtonWidth));
        bounds.removeFromBottom(Grid::padding);
        // SettingsPage already supplies the content gutter.
        page.setBounds(bounds.expanded(Grid::padding, Grid::padding));
    }

private:
    void refreshChoices()
    {
        scope.clear(juce::dontSendNotification);
        scope.addItem(tr("Whole project"), 1);
        int current = 1, id = 2;
        for (const auto& strip : path.strips)
        {
            if (strip.id == selected) current = id;
            scope.addItem(strip.name, id++);
        }
        if (current == 1) selected = juce::Uuid::null();
        scope.setSelectedId(current, juce::dontSendNotification);
    }

    void showSelection(bool resetScroll)
    {
        if (selected.isNull())
            diagram.show(path.strips, false);
        else
        {
            std::vector<SignalPath::Strip> strips;
            const auto picked = std::find_if(path.strips.begin(), path.strips.end(), [&](const auto& strip) { return strip.id == selected; });
            if (picked != path.strips.end())
            {
                strips.push_back(*picked);
                if (!picked->group.isNull())
                    for (const auto& strip : path.strips)
                        if (strip.id == picked->group) strips.push_back(strip);
                if (!picked->master) strips.push_back(path.strips.back());
            }
            diagram.show(strips, true);
        }
        page.resized();
        if (resetScroll) viewport.setViewPosition(0, 0);
    }

    SettingsPage page {"Signal Path", "Trace sources through transformers, mixers, and the playback device.", TrackBadge::effects, 4};
    SettingsPanel graph {"Routing diagram"};
    juce::Label scopeLabel;
    juce::ComboBox scope;
    Diagram diagram;
    juce::Viewport viewport;
    juce::TextButton close;
    juce::TooltipWindow hints {this, 550};
    SignalPath path;
    juce::Uuid selected = juce::Uuid::null();
};
}
