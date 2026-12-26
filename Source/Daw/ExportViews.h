#pragma once

#include "ProjectRateChoice.h"
#include "WavDepthChoice.h"
#include "SongMetadataPanel.h"

namespace studio
{
class ExportSettingsView final : public juce::Component
{
    using Grid = SettingsPanel;
    static constexpr int sourceHeight = Grid::heightForRows(1);
    static constexpr int audioHeight = Grid::heightForRows(4);

public:
    struct Options
    {
        ExportFormat format;
        int rate, bits, vorbisQuality;
        bool useRange;
        SongMetadata metadata;
    };

    ExportSettingsView(int defaultRate, SongMetadata projectTags, bool stems = false, bool hasRange = false)
        : original(std::move(projectTags)), metadata(original), wavOnly(stems)
    {
        styleSettingsTabs(tabs);
        tabs.addTab(tr("Format"), panel, &formatPage, false);
        tabs.addTab(tr("Metadata"), panel, &metadataPage, false);
        addAndMakeVisible(tabs);

        Grid::styleChoice(format, "File format");
        const auto addFormat = [this](const char* caption, ExportFormat item) { format.addItem(caption, static_cast<int>(item)); };
        addFormat("WAV", ExportFormat::wav);
        if (!stems)
        {
            addFormat("FLAC", ExportFormat::flac);
           #if JUCE_WINDOWS
            addFormat("MP3", ExportFormat::mp3);
           #endif
            addFormat("AIFF", ExportFormat::aiff);
           #if JUCE_USE_OGGVORBIS
            addFormat("Ogg Vorbis", ExportFormat::vorbis);
           #endif
        }
        format.setSelectedId(static_cast<int>(ExportFormat::wav), juce::dontSendNotification);
        format.setEnabled(!stems);
        format.onChange = [this] { updateFormat(); };
        prepareRateChoice(rate, "Sample rate", defaultRate);
        prepareWavDepthChoice(bits, "Bit depth", 24);
        Grid::styleChoice(quality, "Bit rate");
        quality.addItem(tr("128 kbps"), 5);
        quality.addItem(tr("192 kbps"), 7);
        quality.addItem(tr("256 kbps"), 9);
        quality.addItem(tr("320 kbps"), 10);
        quality.setSelectedId(9, juce::dontSendNotification);
        Grid::styleLabel(formatLabel, "File format");
        Grid::styleLabel(rateLabel, "Sample rate");
        details.setColour(juce::Label::textColourId, secondary);
        details.setBorderSize({0, Grid::checkboxInset, 0, 0});
        fixedRate.setColour(juce::Label::textColourId, text);
        for (auto* child : std::array<juce::Component*, 9>{&format, &rate, &bits, &quality, &formatLabel, &rateLabel, &encodingLabel, &details, &fixedRate})
            audio.addAndMakeVisible(*child);
        formatBody.addAndMakeVisible(audio);
        formatScroll.setViewedComponent(&formatBody, false);
        formatScroll.setScrollBarsShown(true, false);
        formatPage.addAndMakeVisible(formatScroll);
        if (stems)
        {
            styleCheck(range, "Use ruler selection");
            range.setEnabled(hasRange);
            setUiTooltip(range, "Export only the time selected on the ruler. Each stem uses the same start and length.");
            rangePanel.addAndMakeVisible(range);
            formatBody.addAndMakeVisible(rangePanel);
        }
        formatPage.layout = [this](juce::Rectangle<int> bounds) {
            layoutSettingsScroll(formatScroll, formatBody, bounds,
                audioHeight + (wavOnly ? Grid::padding + sourceHeight : 0));
            auto area = formatBody.getLocalBounds();
            audio.setBounds(area.removeFromTop(audioHeight));
            auto rows = audio.contentBounds();
            format.setBounds(Grid::fieldBounds(Grid::nextRow(rows), formatLabel));
            rate.setBounds(Grid::fieldBounds(Grid::nextRow(rows), rateLabel));
            const auto encoding = Grid::fieldBounds(Grid::nextRow(rows), encodingLabel);
            bits.setBounds(encoding);
            quality.setBounds(encoding);
            fixedRate.setBounds(encoding);
            details.setBounds(Grid::nextRow(rows));
            if (wavOnly)
            {
                area.removeFromTop(Grid::padding);
                rangePanel.setBounds(area.removeFromTop(sourceHeight));
                range.setBounds(rangePanel.contentBounds());
            }
        };

        styleCheck(useProject, "Use project metadata");
        useProject.setToggleState(true, juce::dontSendNotification);
        useProject.onClick = [this] {
            const auto locked = useProject.getToggleState();
            if (locked) overrides = metadata.values();
            metadata.setValues(locked ? original : overrides.value_or(original));
            metadata.setReadOnly(locked);
        };
        metadata.setReadOnly(true);
        source.addAndMakeVisible(useProject);
        metadataBody.addAndMakeVisible(source);
        metadataBody.addAndMakeVisible(metadata);
        metadataScroll.setViewedComponent(&metadataBody, false);
        metadataScroll.setScrollBarsShown(true, false);
        metadataPage.addAndMakeVisible(metadataScroll);
        metadataPage.layout = [this](juce::Rectangle<int> bounds) {
            layoutSettingsScroll(metadataScroll, metadataBody, bounds, sourceHeight + Grid::padding + Grid::heightForRows(2));
            auto area = metadataBody.getLocalBounds();
            source.setBounds(area.removeFromTop(sourceHeight));
            useProject.setBounds(source.contentBounds());
            area.removeFromTop(Grid::padding);
            metadata.setBounds(area.removeFromTop(SongMetadataPanel::preferredHeight));
        };
        for (auto* button : {&cancel, &apply})
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        cancel.onClick = [this] { close(); };
        apply.onClick = [this] {
            if (onApply) onApply({selectedFormat(), selectedRate(rate), bits.getSelectedId(),
                                  quality.getSelectedId() - 1, range.getToggleState(), metadata.values()});
            close();
        };
        updateFormat();
        setSize(584, sourceHeight + SongMetadataPanel::preferredHeight + SettingsPage::headerHeight +
                     6 * Grid::padding + settingsFooterHeight + tabs.getTabBarDepth() + 1);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds().reduced(Grid::padding);
        layoutSettingsFooter(area.removeFromBottom(settingsFooterHeight), cancel, apply);
        tabs.setBounds(area.withTrimmedBottom(Grid::padding));
    }

    std::function<void(Options)> onApply;

private:
    static void styleCheck(juce::ToggleButton& check, const char* caption)
    {
        check.setColour(juce::ToggleButton::textColourId, text);
        check.setColour(juce::ToggleButton::tickColourId, accent);
        setUiCaption(check, caption);
    }

    ExportFormat selectedFormat() const { return static_cast<ExportFormat>(format.getSelectedId()); }

    void updateFormat()
    {
        const auto item = selectedFormat();
        const auto mp3 = item == ExportFormat::mp3, ogg = item == ExportFormat::vorbis;
        for (const auto value : ProjectAudioRates::choices) rate.setItemEnabled(value, !mp3 || value <= 48000);
        if (mp3 && selectedRate(rate) > 48000) rate.setSelectedId(48000, juce::dontSendNotification);
        bits.setItemEnabled(32, item == ExportFormat::wav);
        if (item != ExportFormat::wav && bits.getSelectedId() == 32) bits.setSelectedId(24, juce::dontSendNotification);
        Grid::styleLabel(encodingLabel, mp3 || ogg ? "Bit rate" : "Bit depth");
        bits.setVisible(!mp3 && !ogg);
        quality.setVisible(ogg);
        fixedRate.setVisible(mp3);
        const auto* description = mp3 ? "Lossy compression at a fixed bit rate." : ogg ? "Ogg Vorbis uses a variable bit rate." :
            item == ExportFormat::flac ? "Lossless compression preserves the original audio samples." : "Uncompressed PCM audio.";
        details.setText(tr(description), juce::dontSendNotification);
    }

    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->exitModalState(0);
    }

    const SongMetadata original;
    std::optional<SongMetadata> overrides;
    SettingsPage formatPage {"Audio export", "Choose the file format and audio encoding.", TrackBadge::waveform, 4};
    SettingsPage metadataPage {"Export metadata", "Review the tags written to the exported audio.", TrackBadge::sample, 7};
    SettingsPanel audio {"Audio format"}, rangePanel {"Export range"}, source {"Tag source"};
    SongMetadataPanel metadata;
    juce::Component formatBody, metadataBody;
    juce::Viewport formatScroll, metadataScroll;
    const bool wavOnly;
    juce::Label formatLabel, rateLabel, encodingLabel, details, fixedRate {{}, "320 kbps"};
    juce::ComboBox format, rate, bits, quality;
    juce::ToggleButton range, useProject;
    juce::TextButton cancel {tr("Cancel")}, apply {tr("Export")};
    juce::TabbedComponent tabs {juce::TabbedButtonBar::TabsAtTop};
};

class ExportProgressView final : public juce::Component
{
public:
    ExportProgressView()
    {
        message.setColour(juce::Label::textColourId, text);
        message.setJustificationType(juce::Justification::centred);
        progress.setColour(juce::ProgressBar::backgroundColourId, background);
        progress.setColour(juce::ProgressBar::foregroundColourId, interfaceColours.active);
        progress.setTitle(tr("Export progress"));
        styleButton(cancel);
        cancel.onClick = [this] {
            cancel.setEnabled(false);
            if (onCancel) onCancel();
        };
        addAndMakeVisible(message);
        addAndMakeVisible(progress);
        addAndMakeVisible(cancel);
    }

    void begin(ExportPhase phase = ExportPhase::rendering)
    {
        cancel.setEnabled(true);
        update(phase == ExportPhase::collecting ? -1 : 0, phase);
        setVisible(true);
        toFront(false);
    }

    void update(double fraction, ExportPhase phase)
    {
        value = fraction;
        const auto caption = !cancel.isEnabled() ? "Cancelling export..." :
            phase == ExportPhase::collecting ? "Preparing project files..." :
            phase == ExportPhase::archiving ? "Creating portable project ZIP..." :
            phase == ExportPhase::encoding ? "Encoding audio..." :
            phase == ExportPhase::finishing ? "Finishing export..." : "Rendering audio...";
        message.setText(tr(caption), juce::dontSendNotification);
    }

    void paint(juce::Graphics& g) override
    {
        const auto card = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(panel);
        g.fillRoundedRectangle(card, 8.0f);
        g.setColour(grid.brighter(0.20f));
        g.drawRoundedRectangle(card, 8.0f, 1.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(14, 8);
        message.setBounds(area.removeFromTop(26));
        auto row = area.removeFromTop(28);
        cancel.setBounds(row.removeFromRight(82).reduced(0, 2));
        progress.setBounds(row.withTrimmedRight(8).reduced(0, 5));
    }

    std::function<void()> onCancel;

private:
    double value = 0;
    juce::ProgressBar progress {value};
    juce::Label message;
    juce::TextButton cancel {tr("Cancel")};
};

class StatusToast final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit StatusToast(bool fileConfirmation = false) : actionable(fileConfirmation)
    {
        setInterceptsMouseClicks(false, actionable);
        if (!actionable) return;
        for (auto* button : {&reveal, &open, &close})
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        setUiCaption(reveal, "Show in folder");
        setUiTitle(reveal, "Show in folder");
        setUiCaption(open, "Open");
        setUiTitle(open, "Open");
        setUiTooltip(close, "Close");
        setUiTitle(close, "Close");
        open.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        close.onClick = [this] { hide(); };
    }

    void show(juce::String value, bool visible = true)
    {
        message = std::move(value);
        setTitle(message);
        if (!visible)
        {
            hide();
            return;
        }
        setVisible(true);
        repaint();
        startTimer(actionable ? 12000 : 5000);
    }

    void showFile(juce::String value, const juce::File& file, std::function<void()> revealFile,
                  std::function<void()> openFile)
    {
        reveal.onClick = std::move(revealFile);
        open.onClick = std::move(openFile);
        setTooltip(file.getFullPathName());
        show(std::move(value));
    }

    std::function<void()> onHide;

    void hide()
    {
        stopTimer();
        if (!isVisible()) return;
        setVisible(false);
        if (onHide) onHide();
    }

    const juce::String& lastMessage() const { return message; }
    static constexpr int height = 40;

    juce::Point<int> fitMessage(int maxWidth) const
    {
        const auto textWidth = juce::GlyphArrangement::getStringWidthInt(font, oneLine());
        const auto contentWidth = textWidth + (actionable ? actionWidth() + 44 : 2 * horizontalPadding);
        return {std::min(maxWidth, std::max(minimumWidth, contentWidth)), height};
    }

    void resized() override
    {
        if (!actionable) return;
        auto row = getLocalBounds().reduced(8, 7);
        close.setBounds(row.removeFromRight(26));
        row.removeFromRight(6);
        open.setBounds(row.removeFromRight(buttonWidth(open)));
        row.removeFromRight(6);
        reveal.setBounds(row.removeFromRight(buttonWidth(reveal)));
    }

    void paint(juce::Graphics& g) override
    {
        const auto card = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(panel);
        g.fillRoundedRectangle(card, cornerRadius);
        g.setColour(accent);
        g.drawRoundedRectangle(card, cornerRadius, 1.0f);
        auto text = getLocalBounds().reduced(horizontalPadding, 0);
        if (actionable)
        {
            const auto icon = text.removeFromLeft(16).withSizeKeepingCentre(14, 14).toFloat();
            g.setColour(juce::Colour(isLightScheme() ? 0xff126038 : 0xff8ce1b1));
            g.drawEllipse(icon, 1.2f);
            const auto centre = icon.getCentre();
            juce::Path tick;
            tick.startNewSubPath(centre.x - 3.0f, centre.y);
            tick.lineTo(centre.x - 0.8f, centre.y + 2.3f);
            tick.lineTo(centre.x + 3.5f, centre.y - 2.5f);
            g.strokePath(tick, juce::PathStrokeType(1.3f));
            text.removeFromLeft(8);
            text.setRight(std::max(text.getX(), reveal.getX() - 8));
        }
        g.setColour(studio::text);
        g.setFont(font);
        g.drawFittedText(oneLine(), text, actionable ? juce::Justification::centredLeft : juce::Justification::centred, 1, 0.9f);
    }

private:
    void timerCallback() override { hide(); }
    juce::String oneLine() const { return message.replaceCharacters("\r\n", "  "); }
    int buttonWidth(const juce::TextButton& button) const
    {
        return std::max(52, juce::GlyphArrangement::getStringWidthInt(font, button.getButtonText()) + 18);
    }
    int actionWidth() const { return buttonWidth(open) + buttonWidth(reveal) + 46; }

    static constexpr int minimumWidth = 352, horizontalPadding = 13;
    static constexpr float cornerRadius = 16.0f;
    const bool actionable;
    const juce::Font font {juce::FontOptions(13.0f, juce::Font::bold)};
    juce::String message;
    juce::TextButton reveal, open, close {juce::String::charToString(0xd7)};
};
}
