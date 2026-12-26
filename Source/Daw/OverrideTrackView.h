#pragma once

#include "TimelineControls.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class OverrideLane final : public juce::Component, public juce::TooltipClient
{
public:
    static constexpr int height = trackLaneBadgeSize + 2 * laneFrameInset;
    std::function<void(int, int)> menu;
    std::function<void(int)> edit, split;
    std::function<double()> playhead;

    OverrideLane()
    {
        setUiTitle(*this, "Override track");
        setWantsKeyboardFocus(true);
    }

    void update(TempoMap map, double scale, int horizontalScroll)
    {
        timing.update(map);
        pixelsPerSecond = scale;
        scroll(horizontalScroll);
    }

    void scroll(int value) { offset = value; repaint(); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(background);
        const auto map = timing.map();
        auto first = 1;
        for (const auto& change : map.changes)
        {
            if (change.bar > first)
                drawBlock(g, map, first, xAt(change.bar));
            first = change.bar;
        }
        drawBlock(g, map, first, getWidth());
        g.setColour(grid);
        g.drawHorizontalLine(0, 0, static_cast<float>(getWidth()));
        g.drawHorizontalLine(getHeight() - 1, 0, static_cast<float>(getWidth()));
    }

    juce::String getTooltip() override
    {
        const auto local = timing.map().atTime(timeAt(getMouseXYRelative().x));
        return caption(local);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        grabKeyboardFocus();
        const auto time = timeAt(event.x);
        const auto map = timing.map();
        const auto section = static_cast<int>(map.atTime(time).bar);
        selectedBar = section;
        repaint();
        if (event.mods.isPopupMenu() && menu)
            menu(section, splitBar(time));
    }

    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        if (event.mods.isLeftButtonDown() && edit)
            edit(static_cast<int>(timing.map().atTime(timeAt(event.x)).bar));
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key.getKeyCode() != 'S' || key.getModifiers().isAnyModifierKeyDown() || !split || !playhead)
            return false;
        split(splitBar(playhead()));
        return true;
    }

private:
    int xAt(int bar) const { return juce::roundToInt(timing.map().timeAtBar(bar) * pixelsPerSecond) - offset; }
    double timeAt(int x) const { return std::max(0.0, (offset + x + 0.5) / pixelsPerSecond); }
    int splitBar(double time) const { return juce::roundToInt(timing.map().barAtTime(time)); }

    static juce::String caption(const TempoMap::Section& section)
    {
        const auto bpm = [](double n) { return juce::String(n, n == std::floor(n) ? 0 : 1); };
        const auto& values = section.overrides;
        auto title = bpm(section.bpm);
        if (values.endBpm != 0)
            title += " > " + bpm(values.endBpm);
        title += " BPM  /  " + section.meter.text();
        if (values.key.root >= 0)
            title += "  /  " + juce::String(ChordEvent::roots[static_cast<size_t>(values.key.root)]) + " " +
                      tr(MusicalKey::names[static_cast<size_t>(values.key.scale)]);
        if (values.swing != 50)
            title += "  /  " + tr("Swing") + " " + juce::String(values.swing) + "%";
        return title;
    }

    void drawBlock(juce::Graphics& g, TempoMap map, int first, int right) const
    {
        const auto x = xAt(first);
        if (right <= 0 || x >= getWidth() || right - x < 2) return;
        const auto bounds = juce::Rectangle<int>(x + 1, 2, right - x - 2, height - 4);
        g.setColour(panel.interpolatedWith(juce::Colour(0xff5b62a9), 0.47f));
        g.fillRoundedRectangle(bounds.toFloat(), 5.0f);
        g.setColour(juce::Colour(0xff808bd2).withAlpha(first == selectedBar && hasKeyboardFocus(false) ? 1.0f : 0.68f));
        g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), 5.0f, 1.0f);
        g.setColour(text);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        const auto visible = bounds.getIntersection(getLocalBounds());
        g.drawText(caption(map.atBar(first)), visible.reduced(8, 0), juce::Justification::centredLeft, true);
    }

    TempoDisplay timing;
    double pixelsPerSecond = 100;
    int offset = 0, selectedBar = 1;
};

class OverrideSectionForm final : public juce::Component
{
    using Grid = SettingsPanel;
    static constexpr int panelHeight = Grid::heightForRows(4);
    static constexpr int contentHeight = panelHeight + Grid::heightForRows(5) + Grid::padding;

public:
    OverrideSectionForm(TempoChange initial, TimeSignature defaultMeter, double defaultTempo, int endBar)
        : draft(initial), projectMeter(defaultMeter), hasEnd(endBar > initial.bar)
    {
        constexpr auto one = juce::dontSendNotification;
        choice(tempoMode, tempoLabel, "Tempo", timing);
        tempoMode.addItem(tr("Project default"), 1);
        tempoMode.addItem(tr("Fixed tempo"), 2);
        tempoMode.addItem(tr("Tempo ramp"), 3);
        if (!hasEnd)
            tempoMode.setItemEnabled(3, false);
        tempoMode.setSelectedId(draft.overrides.endBpm != 0 ? 3 : draft.overrides.inheritTempo ? 1 : 2, one);
        setUiTooltip(tempoMode, hasEnd ? "Choose how the tempo changes in this section."
                                     : "Split at the end of the section to enable a tempo ramp.");
        field(startBpm, startLabel, "Start tempo (BPM)", timing, 10, "0123456789.");
        field(endBpm, endLabel, "End tempo (BPM)", timing, 10, "0123456789.");
        const auto from = draft.overrides.inheritTempo ? defaultTempo : draft.bpm;
        startBpm.setText(juce::String(from, 3), false);
        endBpm.setText(juce::String(draft.overrides.endBpm != 0 ? draft.overrides.endBpm : from, 3), false);
        choice(meter, meterLabel, "Time signature", timing);
        meter.addItem(tr("Project default") + " (" + projectMeter.text() + ")", 1);
        for (const auto denominator : {4, 8})
            for (int numerator = 1; numerator <= 12; ++numerator)
                meter.addItem(TimeSignature{numerator, denominator}.text(), numerator + (denominator == 8 ? 13 : 1));
        meter.setSelectedId(draft.overrides.inheritMeter ? 1 : draft.meter.numerator + (draft.meter.denominator == 8 ? 13 : 1), one);

        choice(key, keyLabel, "Key and scale", feel);
        key.addItem(tr("Chromatic"), 1);
        for (size_t i = 0; i < ChordEvent::roots.size(); ++i)
            key.addItem(ChordEvent::roots[i], static_cast<int>(i) + 2);
        for (size_t i = 0; i < MusicalKey::names.size(); ++i)
            scale.addItem(tr(MusicalKey::names[i]), static_cast<int>(i) + 1);
        Grid::styleChoice(scale, "Scale");
        feel.addAndMakeVisible(scale);
        key.setSelectedId(draft.overrides.key.root + 2, one);
        scale.setSelectedId(draft.overrides.key.scale + 1, one);
        key.onChange = [this] { scale.setEnabled(key.getSelectedId() > 1); };
        key.onChange();
        choice(swing, swingLabel, "Eighth-note swing", feel);
        swing.addItem(tr("Straight (50%)"), 50);
        for (int percent = 51; percent <= 75; ++percent)
            swing.addItem(juce::String(percent) + "%", percent);
        swing.setSelectedId(draft.overrides.swing, one);
        choice(transpose, transposeLabel, "MIDI transposition", feel);
        for (int semitones = -24; semitones <= 24; ++semitones)
            transpose.addItem((semitones > 0 ? "+" : "") + juce::String(semitones), semitones + 25);
        transpose.setSelectedId(draft.overrides.transpose + 25, one);

        choice(subdivision, subdivisionLabel, "Click subdivision", feel);
        subdivision.addItem(tr("One click per beat"), 1);
        subdivision.addItem(tr("Two clicks per beat"), 2);
        subdivision.addItem(tr("Three clicks per beat"), 3);
        subdivision.addItem(tr("Four clicks per beat"), 4);
        subdivision.setSelectedId(draft.overrides.clickSubdivision, one);
        field(accents, accentsLabel, "Click accent groups", feel, 31, "0123456789+ ");
        accents.setText(groups(draft.overrides.clickAccents, currentMeter().numerator), false);
        setUiTooltip(accents, "Enter groups such as 2+2+3 for 7/8. Leave blank to accent only beat one.");
        meter.onChange = [this] { accents.clear(); };
        tempoMode.onChange = [this] {
            startBpm.setEnabled(tempoMode.getSelectedId() > 1);
            endBpm.setEnabled(tempoMode.getSelectedId() == 3);
        };
        tempoMode.onChange();

        sections.setViewedComponent(&panels, false);
        sections.setScrollBarsShown(true, false);
        page.addAndMakeVisible(sections);
        panels.addAndMakeVisible(timing);
        panels.addAndMakeVisible(feel);
        page.layout = [this](juce::Rectangle<int> bounds) { layoutPanels(bounds); };
        addAndMakeVisible(page);
        message.setFont(juce::FontOptions(12.0f));
        message.setColour(juce::Label::textColourId, secondary);
        message.setText(tr("Bar") + " " + juce::String(initial.bar) + (hasEnd ? " - " + juce::String(endBar - 1) : juce::String{}), one);
        addAndMakeVisible(message);
        for (auto* button : {&cancel, &apply})
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        apply.onClick = [this] { commit(); };
        cancel.onClick = [this] { close(); };
        const auto preferredHeight = contentHeight + SettingsPage::headerHeight + settingsFooterHeight + 3 * Grid::padding;
        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForPoint(juce::Desktop::getMousePosition());
        setSize(565, display ? std::min(preferredHeight, display->userArea.getHeight() - 40) : preferredHeight);
    }

    std::function<bool(TempoChange)> onApply;
    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds();
        const auto footer = area.removeFromBottom(settingsFooterHeight + Grid::padding)
                                .withTrimmedBottom(Grid::padding).reduced(Grid::padding, 0);
        message.setBounds(layoutSettingsFooter(footer, cancel, apply));
        page.setBounds(area);
    }

private:
    static void choice(juce::ComboBox& control, juce::Label& label, const char* name, SettingsPanel& owner)
    {
        Grid::styleLabel(label, name);
        Grid::styleChoice(control, name);
        owner.addAndMakeVisible(label);
        owner.addAndMakeVisible(control);
    }

    static void field(SettingsTextEditor& control, juce::Label& label, const char* name, SettingsPanel& owner,
                      int maximum, const char* allowed)
    {
        Grid::styleLabel(label, name);
        setUiTitle(control, name);
        control.setInputRestrictions(maximum, allowed);
        owner.addAndMakeVisible(label);
        owner.addAndMakeVisible(control);
    }

    TimeSignature currentMeter() const
    {
        const auto id = meter.getSelectedId();
        return id == 1 ? projectMeter : TimeSignature {(id - 2) % 12 + 1, id >= 14 ? 8 : 4};
    }

    static juce::String groups(int mask, int beats)
    {
        if ((mask & ((1 << beats) - 1)) == 1) return {};
        juce::StringArray sizes;
        int start = 0;
        for (int at = 1; at <= beats; ++at)
            if (at == beats || (mask & (1 << at)) != 0)
            {
                sizes.add(juce::String(at - start));
                start = at;
            }
        return sizes.joinIntoString("+");
    }

    static int accentMask(juce::String caption, int beats)
    {
        caption = caption.removeCharacters(" ");
        if (caption.isEmpty()) return 1;
        if (caption.startsWithChar('+') || caption.endsWithChar('+') || caption.contains("++")) return 0;
        int offset = 0, mask = 0;
        for (const auto& item : juce::StringArray::fromTokens(caption, "+", ""))
        {
            const auto n = item.getIntValue();
            if (n < 1 || n > beats - offset) return 0;
            mask |= 1 << offset;
            offset += n;
        }
        return offset == beats ? mask : 0;
    }

    static double bpm(const SettingsTextEditor& box)
    {
        const auto input = box.getText();
        const auto value = input.getDoubleValue();
        return input.indexOfChar('.') == input.lastIndexOfChar('.') && value >= 30 && value <= 300 ? value : 0;
    }

    void commit()
    {
        auto next = draft;
        auto& values = next.overrides;
        values.inheritTempo = tempoMode.getSelectedId() == 1;
        const auto ramp = tempoMode.getSelectedId() == 3;
        if (!values.inheritTempo)
            next.bpm = bpm(startBpm);
        values.endBpm = ramp ? bpm(endBpm) : 0;
        if (next.bpm == 0 || (ramp && (!hasEnd || values.endBpm == 0)))
            return error("Enter a tempo between 30 and 300 BPM.");
        values.inheritMeter = meter.getSelectedId() == 1;
        next.meter = currentMeter();
        values.key = {key.getSelectedId() - 2, key.getSelectedId() == 1 ? 0 : scale.getSelectedId() - 1};
        values.swing = swing.getSelectedId();
        values.transpose = transpose.getSelectedId() - 25;
        values.clickSubdivision = subdivision.getSelectedId();
        values.clickAccents = accentMask(accents.getText(), next.meter.numerator);
        if (values.clickAccents == 0)
            return error("Accent groups must add up to the beats in the bar.");
        if (!onApply || !onApply(next))
            return error("The section could not be changed. Check the project timeline.");
        close();
    }

    void error(const char* caption) { message.setText(tr(caption), juce::dontSendNotification); }
    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->exitModalState(0);
    }

    void layoutPanels(juce::Rectangle<int> bounds)
    {
        sections.setBounds(bounds);
        const auto scrollbar = bounds.getHeight() < contentHeight ? sections.getScrollBarThickness() : 0;
        panels.setSize(std::max(0, bounds.getWidth() - scrollbar), contentHeight);
        auto area = panels.getLocalBounds();
        timing.setBounds(area.removeFromTop(panelHeight));
        feel.setBounds(area.withTrimmedTop(Grid::padding));
        auto row = timing.contentBounds();
        const auto place = [](juce::Rectangle<int>& rows, juce::Label& label, juce::Component& control) {
            control.setBounds(Grid::fieldBounds(Grid::nextRow(rows), label));
        };
        place(row, tempoLabel, tempoMode);
        place(row, startLabel, startBpm);
        place(row, endLabel, endBpm);
        place(row, meterLabel, meter);
        row = feel.contentBounds();
        auto keyRow = Grid::fieldBounds(Grid::nextRow(row), keyLabel);
        scale.setBounds(keyRow.removeFromRight(keyRow.getWidth() / 2));
        key.setBounds(keyRow.withTrimmedRight(Grid::padding));
        place(row, swingLabel, swing);
        place(row, transposeLabel, transpose);
        place(row, subdivisionLabel, subdivision);
        place(row, accentsLabel, accents);
    }

    TempoChange draft;
    TimeSignature projectMeter;
    bool hasEnd;
    SettingsPage page {"Section overrides", "Changes apply within this section.", TrackBadge::effects, 5};
    SettingsPanel timing {"Timing"}, feel {"Key, swing and click"};
    juce::Component panels;
    juce::Viewport sections;
    juce::Label tempoLabel, startLabel, endLabel, meterLabel, keyLabel, swingLabel, transposeLabel, subdivisionLabel, accentsLabel, message;
    juce::ComboBox tempoMode, meter, key, scale, swing, transpose, subdivision;
    SettingsTextEditor startBpm, endBpm, accents;
    juce::TextButton cancel {"Cancel"}, apply {"Apply"};
};
}
