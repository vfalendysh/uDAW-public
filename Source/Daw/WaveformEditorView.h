#pragma once

#include "SoundToolViews.h"
#include "TransportControls.h"
#include "WaveformCanvas.h"

namespace studio
{
class WaveformEditorView final : public SoundToolView, private juce::ScrollBar::Listener, private juce::Timer
{
    using Symbol = WaveformGlyph::Symbol;
    struct Revision { WaveDraft audio; juce::Range<int> selection; };
public:
    using Preview = std::function<void(WaveDraft, juce::Range<int>, int64_t)>;
    std::function<int64_t()> availableMemory;
    std::function<void(WaveDraft, int64_t)> commit;
    std::function<void()> stopPreview;
    std::function<bool()> isPreviewPlaying;
    Preview preview;

    void setPitchEnvelopeAction(std::function<void()> action)
    {
        openPitchEnvelope = std::move(action);
        refresh();
    }

    static constexpr int width = 906, overviewHeight = 490;

    explicit WaveformEditorView(const Clip& opening, juce::Range<int> initial, int64_t uncommittedBytes)
        : SoundToolView("Waveform Editor", "", TrackBadge::waveform, "Clip audio"),
          firstSource(opening.source.get()), openingBytes(uncommittedBytes)
    {
        setComponentID("waveform-editor");
        setWantsKeyboardFocus(true);
        history.push_back({WaveDraft(opening), initial});
        selection = initial.getIntersectionWith({0, audio().frames()});
        cursor = selection.getStart();
        shown = audio().frames();
        clipName.setText(opening.displayName(), juce::dontSendNotification);
        clipName.setColour(juce::Label::textColourId, text);
        clipName.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        overview.setColour(juce::Label::textColourId, secondary);
        overview.setFont(juce::FontOptions(12.0f));
        for (auto* label : {&clipName, &overview})
        {
            label->setBorderSize({});
            panelContent.addAndMakeVisible(*label);
        }

        for (size_t i = 0; i < tools.size(); ++i)
        {
            auto& button = tools[i];
            button.configure(static_cast<Symbol>(i), toolNames[i], toolIds[i]);
            button.setToggleable(true);
            button.onClick = [this, i] { chooseTool(static_cast<WaveTool>(i)); };
            panelContent.addAndMakeVisible(button);
        }
        setup(undo, Symbol::undo, "Undo edit (Ctrl+Z)", "wave-editor-undo", [this] { step(false); });
        setup(redo, Symbol::redo, "Redo edit (Ctrl+Y or Ctrl+R)", "wave-editor-redo", [this] { step(true); });
        setup(compare, Symbol::compare, "Before / After", "wave-editor-compare", [this] {
            const auto replay = previewPending || (isPreviewPlaying && isPreviewPlaying());
            before = !before;
            refresh();
            if (replay) playSelection();
        });
        compare.setToggleable(true);
        setup(playButton, "wave-editor-play", [this] { togglePreview(); });
        setup(stop, "wave-editor-stop", [this] { stopSelectionPreview(); });
        stop.setEnabled(false);
        setup(zoomIn, "wave-editor-zoom-in", [this] { zoom(cursor, 1); });
        setup(zoomOut, "wave-editor-zoom-out", [this] { zoom(cursor, -1); });
        setup(fit, Symbol::fit, "Fit whole clip", "wave-editor-fit", [this] {
            first = 0;
            shown = visibleAudio().frames();
            refresh();
        });
        setup(zoomSelection, Symbol::zoomSelection, "Zoom to selection", "wave-editor-zoom-selection", [this] {
            if (selection.isEmpty()) return;
            first = selection.getStart();
            shown = selection.getLength();
            refresh();
        });
        setup(selectAll, Symbol::selectAll, "Select entire clip (Ctrl+A)", "wave-editor-select-all", [this] { selectWholeClip(); });
        setup(stage, Symbol::add, "Add edit to draft (Enter)", "wave-editor-stage", [this] { stageEdit(); });
        stage.setToggleable(true);
        stage.setToggleState(true, juce::dontSendNotification);
        cancel.setComponentID("wave-editor-cancel");
        cancel.onClick = [this] {
            if (stopPreview) stopPreview();
            if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->closeButtonPressed();
        };
        done.setComponentID("wave-editor-apply");
        apply = [this] {
            if (busy || at == 0 || !commit) return false;
            const auto budget = remaining();
            if (budget <= 0) { setStatus("There is not enough audio memory to apply the edit."); return false; }
            busy = true;
            stopSelectionPreview();
            setStatus("Preparing the edited clip...");
            refresh();
            commit(audio(), budget);
            return false;
        };

        styleButton(pitchEnvelope);
        setUiTitle(pitchEnvelope, "Transposition envelope");
        setUiTooltip(pitchEnvelope, "Edit a pitch curve for the clip. Apply or discard any waveform draft first.");
        pitchEnvelope.setComponentID("wave-editor-pitch-envelope");
        pitchEnvelope.onClick = [this] {
            if (openPitchEnvelope && at == 0 && !busy)
            {
                stopSelectionPreview();
                openPitchEnvelope();
            }
        };
        panelContent.addAndMakeVisible(pitchEnvelope);

        SettingsPanel::styleChoice(channels, "Channels");
        configureChoice(channels, std::array{"Linked", "Left", "Right"}, 0);
        channels.setComponentID("wave-editor-channels");
        addRow(channelLabel, channels, "Channels");
        setupSlider(amount, "Gain", -36, 24, 0.1, -3);
        amount.setComponentID("wave-editor-amount");
        addRow(amountLabel, amount, "Gain");
        setupSlider(ratio, "Ratio", 1.2, 12, 0.1, 3);
        ratio.setTextValueSuffix(":1");
        addRow(ratioLabel, ratio, "Ratio");
        setupSlider(feather, "Edge blend", 0, 50, 0.5, 3);
        feather.setTextValueSuffix(" ms");
        addRow(featherLabel, feather, "Edge blend");
        setUiTooltip(feather, "Blend the edited audio into the bordering samples.");
        setUiTooltip(ratio, "Compression ratio with 5 ms attack and 80 ms release.");
        setUiTooltip(channels, "Apply an edit to both channels or just the left or right channel.");
        panelContent.addAndMakeVisible(canvas);
        panelContent.addAndMakeVisible(scroll);
        scroll.setColour(juce::ScrollBar::thumbColourId, interfaceColours.active.brighter(0.45f));
        scroll.addListener(this);
        canvas.selected = [this](juce::Range<int> range, int frame) {
            selection = range;
            cursor = frame;
            refresh();
        };
        canvas.zoomAt = [this](int frame, int direction) { zoom(frame, direction); };
        canvas.scrollBy = [this](int frames) { first += frames; refresh(); };
        canvas.drawSamples = [this](std::map<int, float> values, int channel) {
            if (before) return;
            auto edit = configuration();
            edit.stroke = std::move(values);
            edit.channels = channel == 0 ? WaveChannels::left : WaveChannels::right;
            stageEdit(std::move(edit));
        };
        layout = [this](juce::Rectangle<int> area) { arrange(area); };
        chooseTool(WaveTool::gain);
        setPreferredContentSize(width, overviewHeight, 402);
    }

    ~WaveformEditorView() override
    {
        stopTimer();
        scroll.removeListener(this);
        if (stopPreview) stopPreview();
    }

    void finished(const juce::String& error)
    {
        busy = false;
        if (error.isEmpty()) { close(); return; }
        setStatus(error);
        refresh();
    }

    void previewFinished(bool playing)
    {
        previewPending = false;
        playButton.setActive(playing);
        stop.setEnabled(playing);
        if (playing) startTimerHz(25);
        else stopTimer();
    }

    int undoDepth() const { return static_cast<int>(at); }
    juce::Range<int> selectionRange() const { return selection; }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto ctrl = juce::ModifierKeys::ctrlModifier;
        const auto shift = juce::ModifierKeys::shiftModifier;
        if (key == juce::KeyPress('Z', ctrl, 0)) { step(false); return true; }
        if (key == juce::KeyPress('Y', ctrl, 0) || key == juce::KeyPress('R', ctrl, 0) ||
            key == juce::KeyPress('Z', ctrl | shift, 0)) { step(true); return true; }
        if (key == juce::KeyPress('A', ctrl, 0)) { selectWholeClip(); return true; }
        if (key == juce::KeyPress::spaceKey)
        {
            togglePreview();
            return true;
        }
        if (key == juce::KeyPress::returnKey) { stageEdit(); return true; }
        return false;
    }

private:
    static constexpr std::array toolNames {
        "Gain", "Normalize peak", "Fade in", "Fade out", "Silence", "Compress", "Smooth a click", "Draw samples",
        "Reverse", "Time stretch", "Shift pitch", "Remove and close gap", "Nudge audio", "Repeat selection", "Crossfade a join"
    };
    static constexpr std::array toolIds {
        "wave-editor-gain", "wave-editor-normalise", "wave-editor-fade-in", "wave-editor-fade-out", "wave-editor-silence",
        "wave-editor-compress", "wave-editor-smooth", "wave-editor-pencil", "wave-editor-reverse", "wave-editor-stretch",
        "wave-editor-pitch", "wave-editor-cut", "wave-editor-nudge", "wave-editor-repeat", "wave-editor-crossfade"
    };

    juce::TextButton pitchEnvelope{"Transposition envelope"};
    std::function<void()> openPitchEnvelope;

    const WaveDraft& audio() const { return history[at].audio; }
    const WaveDraft& visibleAudio() const { return before ? history.front().audio : audio(); }

    void setup(WaveformGlyph& button, Symbol symbol, const char* name, const char* id, std::function<void()> clicked)
    {
        button.configure(symbol, name, id);
        setup(button, id, std::move(clicked));
    }

    void setup(juce::Button& button, const char* id, std::function<void()> clicked)
    {
        button.setComponentID(id);
        button.onClick = std::move(clicked);
        panelContent.addAndMakeVisible(button);
    }

    void setupSlider(ValueHintSlider& slider, const char* title, double low, double high, double interval, double value)
    {
        SettingsPanel::styleParameterSlider(slider, sliderLook, title);
        slider.setRange(low, high, interval);
        slider.setValue(value, juce::dontSendNotification);
    }

    void arrange(juce::Rectangle<int> area)
    {
        constexpr auto gap = SettingsPanel::padding;
        constexpr auto rowHeight = SettingsPanel::rowHeight;
        auto heading = area.removeFromTop(rowHeight);
        pitchEnvelope.setBounds(heading.removeFromRight(160));
        heading.removeFromRight(gap);
        clipName.setBounds(heading.removeFromLeft(heading.getWidth() * 5 / 9));
        overview.setBounds(heading);
        area.removeFromTop(gap);
        constexpr auto buttonHeight = TransportLayout::buttonHeight;
        constexpr auto buttonGap = TransportLayout::buttonGap;
        auto nav = area.removeFromTop(buttonHeight);
        const auto put = [](juce::Rectangle<int>& row, juce::Button& button, int buttonWidth) {
            button.setBounds(row.removeFromLeft(buttonWidth));
            row.removeFromLeft(buttonGap);
        };
        for (auto* button : {&undo, &redo}) put(nav, *button, trackBadgeSize);
        nav.removeFromLeft(gap - buttonGap);
        for (auto* button : {&playButton, &stop}) put(nav, *button, trackBadgeSize);
        put(nav, compare, trackBadgeSize);
        nav.removeFromLeft(gap - buttonGap);
        for (auto* button : {&zoomIn, &zoomOut}) put(nav, *button, trackBadgeSize);
        for (auto* button : {&fit, &zoomSelection, &selectAll}) put(nav, *button, trackBadgeSize);
        if (channels.isVisible())
        {
            auto channelRow = nav.removeFromRight(194).withSizeKeepingCentre(194, rowHeight);
            channelLabel.setBounds(channelRow.removeFromLeft(78));
            channels.setBounds(channelRow.withTrimmedLeft(gap));
        }
        area.removeFromTop(gap);

        constexpr auto toolCount = static_cast<int>(toolNames.size()) + 1;
        constexpr auto toolWidth = buttonHeight;
        constexpr auto oneRowWidth = toolCount * toolWidth + (toolCount - 1) * buttonGap + 3 * (gap - buttonGap);
        const auto wraps = area.getWidth() < oneRowWidth;
        auto bottom = area.removeFromBottom(rowHeight + buttonHeight + 2 * gap + (wraps ? buttonHeight + buttonGap : 0));
        auto row = bottom.removeFromTop(buttonHeight);
        for (size_t i = 0; i < tools.size(); ++i)
        {
            if (wraps && i == 8)
            {
                bottom.removeFromTop(buttonGap);
                row = bottom.removeFromTop(buttonHeight);
            }
            else if (i == 5 || i == 8) row.removeFromLeft(gap - buttonGap);
            put(row, tools[i], toolWidth);
        }
        row.removeFromLeft(gap - buttonGap);
        put(row, stage, toolWidth);
        bottom.removeFromTop(gap);
        auto parameters = bottom.removeFromTop(rowHeight);
        const auto place = [&](juce::Rectangle<int> group, juce::Label& label, juce::Component& control) {
            control.setBounds(SettingsPanel::fieldBounds(group, label));
        };
        const auto cell = (parameters.getWidth() - gap) / 2;
        auto left = parameters.removeFromLeft(cell);
        parameters.removeFromLeft(gap);
        place(left, amountLabel, amount);
        if (ratio.isVisible()) place(parameters, ratioLabel, ratio);
        else if (feather.isVisible()) place(parameters, featherLabel, feather);

        auto scrollRow = area.removeFromBottom(10);
        scroll.setBounds(scrollRow);
        area.removeFromBottom(4);
        area.removeFromBottom(gap);
        canvas.setBounds(area);
    }

    void chooseTool(WaveTool newTool)
    {
        if (busy) return;
        tool = newTool;
        for (size_t i = 0; i < tools.size(); ++i)
            tools[i].setToggleState(i == static_cast<size_t>(tool), juce::dontSendNotification);
        switch (tool)
        {
            case WaveTool::gain: parameter("Gain", " dB", -36, 24, 0.1, -3); break;
            case WaveTool::normalise: parameter("Peak target", " dB", -36, 0, 0.1, -1); break;
            case WaveTool::compress: parameter("Threshold", " dB", -60, 0, 0.1, -18); break;
            case WaveTool::stretch: parameter("Length", " %", 50, 200, 1, 110); break;
            case WaveTool::pitch: parameter("Pitch shift", " st", -24, 24, 0.1, 1); break;
            case WaveTool::nudge: parameter("Offset", " ms", -500, 500, 0.1, 10); break;
            case WaveTool::repeat: parameter("Total plays", "", 2, 8, 1, 2); break;
            default: break;
        }
        const auto parameterVisible = tool == WaveTool::gain || tool == WaveTool::normalise || tool == WaveTool::compress ||
            tool == WaveTool::stretch || tool == WaveTool::pitch || tool == WaveTool::nudge || tool == WaveTool::repeat;
        const auto featherVisible = tool == WaveTool::gain || tool == WaveTool::normalise || tool == WaveTool::fadeIn ||
            tool == WaveTool::fadeOut || tool == WaveTool::silence || tool == WaveTool::reverse || tool == WaveTool::pitch;
        amount.setVisible(parameterVisible);
        amountLabel.setVisible(parameterVisible);
        ratio.setVisible(tool == WaveTool::compress);
        ratioLabel.setVisible(ratio.isVisible());
        feather.setVisible(featherVisible);
        featherLabel.setVisible(featherVisible);
        channels.setVisible(audio().channels == 2 && !changesWaveLength(tool) && tool != WaveTool::pencil);
        channelLabel.setVisible(channels.isVisible());
        if (tool == WaveTool::pencil)
        {
            before = false;
            zoom(cursor, 0);
            setStatus("Drag across individual samples to draw.");
        }
        else if (tool == WaveTool::crossfade) setStatus("Select across a join. The two halves overlap to make the crossfade.");
        else if (tool == WaveTool::smooth) setStatus("Select up to 50 ms with a sample on either side.");
        else setStatus({});
        arrange(panelContent.getLocalBounds());
        refresh();
    }

    void parameter(const char* title, const char* unit, double low, double high, double stepSize, double value)
    {
        setUiCaption(amountLabel, title);
        setUiTitle(amount, title);
        setUiTooltip(amount, title);
        amount.setRange(low, high, stepSize);
        amount.setTextValueSuffix(unit);
        amount.setValue(value, juce::dontSendNotification);
    }

    WaveEdit configuration() const
    {
        return {tool, selection, channels.isVisible() ? static_cast<WaveChannels>(channels.getSelectedId() - 1) : WaveChannels::linked,
                amount.getValue(), ratio.getValue(), feather.getValue(), {}};
    }

    void stageEdit() { if (tool != WaveTool::pencil) stageEdit(configuration()); }

    void stageEdit(WaveEdit edit)
    {
        if (busy || before || (edit.range.isEmpty() && edit.stroke.empty())) return;
        const auto budget = remaining();
        if (budget <= 0) { setStatus("There is not enough audio memory for this edit."); return; }
        stopSelectionPreview();
        const auto safe = juce::Component::SafePointer<WaveformEditorView>(this);
        auto draft = audio();
        busy = true;
        setStatus("Processing the selection...");
        refresh();
        if (!juce::Thread::launch([safe, draft = std::move(draft), edit = std::move(edit), budget]() mutable {
            juce::Range<int> changed;
            const auto error = runWaveEdit(draft, edit, budget, changed);
            juce::MessageManager::callAsync([safe, draft = std::move(draft), error, changed]() mutable {
                if (!safe || !safe->isShowing()) return;
                safe->busy = false;
                if (error.isNotEmpty()) safe->setStatus(error);
                else
                {
                    auto& revisions = safe->history;
                    revisions.erase(revisions.begin() + static_cast<std::ptrdiff_t>(safe->at + 1), revisions.end());
                    revisions.push_back({std::move(draft), changed});
                    ++safe->at;
                    safe->selection = changed;
                    safe->cursor = changed.getStart();
                    safe->setStatus("Edit added to the draft.");
                }
                safe->refresh();
            });
        }))
        {
            busy = false;
            setStatus("Could not start the audio edit.");
            refresh();
        }
    }

    int64_t remaining() const
    {
        std::set<const AudioSource*> sources{firstSource};
        int64_t retained = openingBytes;
        for (const auto& revision : history) retained += revision.audio.extraMemory(sources);
        return (availableMemory ? availableMemory() : waveFileLimit) - retained;
    }

    void step(bool forward)
    {
        if (busy || (forward ? at + 1 == history.size() : at == 0)) return;
        stopSelectionPreview();
        if (forward) ++at; else --at;
        before = false;
        selection = history[at].selection;
        cursor = selection.getStart();
        setStatus(forward ? "Edit redone." : "Edit undone.");
        refresh();
    }

    void selectWholeClip()
    {
        selection = {0, visibleAudio().frames()};
        cursor = 0;
        refresh();
    }

    void zoom(int anchor, int direction)
    {
        const auto frames = visibleAudio().frames();
        if (frames <= 0) return;
        const auto widthAt = direction == 0 ? std::min(64, frames) :
            std::clamp(juce::roundToInt(shown * (direction > 0 ? 0.5 : 2.0)), std::min(8, frames), frames);
        const auto fraction = direction == 0 ? 0.5 : std::clamp((anchor - first) / static_cast<double>(std::max(1, shown)), 0.0, 1.0);
        first = anchor - juce::roundToInt(widthAt * fraction);
        shown = widthAt;
        refresh();
    }

    void togglePreview()
    {
        if (previewPending || (isPreviewPlaying && isPreviewPlaying())) stopSelectionPreview();
        else playSelection();
    }

    void stopSelectionPreview()
    {
        if (stopPreview) stopPreview();
        previewFinished(false);
    }

    void timerCallback() override
    {
        if (!isPreviewPlaying || !isPreviewPlaying()) previewFinished(false);
    }

    void playSelection()
    {
        if (!preview || busy) return;
        const auto& source = visibleAudio();
        const auto context = juce::roundToInt(source.rate * 0.18);
        const auto maxFrames = juce::roundToInt(source.rate * 30.0);
        const auto sampleRange = selection.isEmpty() ?
            juce::Range<int>{cursor, std::min(source.frames(), cursor + maxFrames)} :
            juce::Range<int>{std::max(0, selection.getStart() - context), std::min(source.frames(), selection.getEnd() + context)};
        const auto end = std::min(sampleRange.getEnd(), sampleRange.getStart() + maxFrames);
        if (end > sampleRange.getStart())
        {
            previewPending = true;
            stop.setEnabled(true);
            stopTimer();
            preview(source, {sampleRange.getStart(), end}, remaining());
        }
    }

    void scrollBarMoved(juce::ScrollBar*, double atFrame) override
    {
        first = juce::roundToInt(atFrame);
        refresh();
    }

    void refresh()
    {
        pitchEnvelope.setEnabled(static_cast<bool>(openPitchEnvelope) && at == 0 && !busy);
        const auto& source = visibleAudio();
        shown = std::clamp(shown, 0, source.frames());
        first = std::clamp(first, 0, source.frames() - shown);
        if (shown == 0) shown = source.frames();
        selection = selection.getIntersectionWith({0, source.frames()});
        cursor = std::clamp(cursor, 0, std::max(0, source.frames() - 1));
        canvas.update(source, {first, first + shown}, selection, cursor, before, tool == WaveTool::pencil && !busy);
        scroll.setRangeLimits(0, source.frames(), juce::dontSendNotification);
        scroll.setCurrentRange(first, shown, juce::dontSendNotification);
        compare.setToggleState(before, juce::dontSendNotification);
        undo.setEnabled(at > 0 && !busy);
        redo.setEnabled(at + 1 < history.size() && !busy);
        zoomSelection.setEnabled(!selection.isEmpty());
        playButton.setEnabled(!busy && source.frames() > 0);
        stage.setEnabled(!busy && !before && tool != WaveTool::pencil && !selection.isEmpty());
        done.setEnabled(!busy && at > 0);
        for (auto& button : tools) button.setEnabled(!busy);
        const auto mode = before ? tr("Before") : tr("After");
        const auto information = !selection.isEmpty()
            ? trf("{0} s selected", {juce::String(selection.getLength() / source.rate, 3)})
            : trf("Sample {0}", {juce::String(cursor)});
        overview.setText(mode + "  |  " + juce::String(juce::roundToInt(source.rate)) + " Hz  |  " + information,
                         juce::dontSendNotification);
    }

    std::vector<Revision> history;
    size_t at = 0;
    const AudioSource* firstSource;
    int64_t openingBytes = 0;
    WaveTool tool = WaveTool::gain;
    std::array<WaveformGlyph, static_cast<size_t>(WaveTool::count)> tools;
    WaveformGlyph undo, redo, compare, fit, zoomSelection, selectAll, stage;
    using Action = TransportButton::Action;
    TransportButton playButton {Action::play, "Play", "Play selection with context (Space)"},
        stop {Action::stop, "Stop", "Stop preview"},
        zoomIn {Action::zoomIn, "Zoom in", "Zoom in"}, zoomOut {Action::zoomOut, "Zoom out", "Zoom out"};
    juce::Label clipName, overview, channelLabel, amountLabel, ratioLabel, featherLabel;
    juce::ComboBox channels;
    FaderLook sliderLook;
    ValueHintSlider amount, ratio, feather;
    WaveformCanvas canvas;
    juce::ScrollBar scroll {false};
    juce::Range<int> selection;
    int cursor = 0, first = 0, shown = 0;
    bool before = false, busy = false, previewPending = false;
};
}
