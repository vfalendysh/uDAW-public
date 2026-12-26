#pragma once

#include "SoundToolViews.h"

namespace studio
{
class SamplerView final : public SoundToolView, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget
{
public:
    SamplerView(const std::optional<SampleInstrument>& initial, std::optional<int> detectedRoot, bool analysedClip)
        : SoundToolView("Sampler", "Drop an audio file, or Shift+Alt-drag a timeline clip here.",
                        TrackBadge::sample, "Sample instrument"), sample(initial.value_or(SampleInstrument{}))
    {
        addRow(sourceLabel, sourceName, "Source");
        sourceName.setBorderSize({});
        sourceName.setMinimumHorizontalScale(0.75f);
        styleButton(load);
        panelContent.addAndMakeVisible(load);
        load.onClick = [this] { if (choose) choose(); };
        styleButton(keyboardMap);
        setUiTitle(keyboardMap, "Keyboard map");
        keyboardMap.setComponentID("sampler-open-keyboard");
        panelContent.addAndMakeVisible(keyboardMap);
        keyboardMap.onClick = [this] { if (openKeyboard) openKeyboard(read(), {}); };
        const std::array names {"Trim start (s)", "Trim end (s)", "Root MIDI note", "Slices",
                                "Grain size (ms)", "Grain scan speed (%)", "Grain start (%)"};
        const std::array maxima {1, 1, 127, 16, 240, 200, 100};
        for (size_t i = 0; i < fields.size(); ++i)
        {
            configureSlider(fields[i], 0, maxima[i], i < 2 ? 0.001 : i == 4 ? 10 : 1, 0);
            addRow(labels[i], fields[i], names[i]);
            fields[i].onValueChange = [this] { refreshPads(); };
        }
        fields[2].setComponentID("sampler-root");
        done.setComponentID("sampler-apply");
        cancel.setComponentID("sampler-cancel");
        SettingsPanel::styleLabel(rootFeedback, "");
        rootFeedback.setComponentID("sampler-root-estimate");
        rootFeedback.setColour(juce::Label::textColourId, secondary);
        panelContent.addChildComponent(rootFeedback);
        pads.front().setComponentID("sampler-preview-root");
        for (int i = 0; i < static_cast<int>(pads.size()); ++i)
        {
            styleButton(pads[static_cast<size_t>(i)]);
            panelContent.addAndMakeVisible(pads[static_cast<size_t>(i)]);
            pads[static_cast<size_t>(i)].onClick = [this, i] {
                const auto value = read();
                if (!value.valid() || !audition) return;
                audition(value, value.slices > 0 ? 36 + i : std::min(127, value.root + i));
            };
        }
        apply = [this] {
            const auto result = read();
            if (!result.valid()) { setStatus("Choose a sample and a valid trim range."); return false; }
            return commit && commit(result);
        };
        layout = [this](juce::Rectangle<int> area) {
            auto row = SettingsPanel::fieldBounds(SettingsPanel::nextRow(area), sourceLabel);
            keyboardMap.setBounds(row.removeFromRight(112));
            row.removeFromRight(SettingsPanel::padding);
            load.setBounds(row.removeFromRight(80));
            sourceName.setBounds(row.withTrimmedRight(SettingsPanel::padding));
            for (size_t i = 0; i < fields.size(); ++i)
            {
                auto field = SettingsPanel::fieldBounds(SettingsPanel::nextRow(area), labels[i]);
                if (i == 2 && rootFeedback.isVisible())
                {
                    rootFeedback.setBounds(field.removeFromRight(158));
                    field.removeFromRight(SettingsPanel::padding);
                }
                fields[i].setBounds(field);
            }
            for (int group = 0; group < 2; ++group)
            {
                auto strip = SettingsPanel::nextRow(area);
                for (int i = 0; i < 8; ++i)
                    pads[static_cast<size_t>(8 * group + i)].setBounds(strip.removeFromLeft(area.getWidth() / 8).withTrimmedRight(4));
            }
        };
        setSample(sample);
        if (analysedClip)
        {
            rootFeedback.setText(detectedRoot
                ? trf("Detected {0}", {juce::MidiMessage::getMidiNoteName(*detectedRoot, true, true, 4)})
                : tr("No stable pitch (C4)"), juce::dontSendNotification);
            rootFeedback.setVisible(true);
        }
        setPreferredSize(550, 3 * SettingsPanel::padding + SettingsPage::headerHeight +
                     SettingsPanel::heightForRows(10) + settingsFooterHeight);
    }

    void setSample(SampleInstrument loaded)
    {
        sample = std::move(loaded);
        const auto hadFeedback = rootFeedback.isVisible();
        rootFeedback.setVisible(false);
        if (hadFeedback) layout(panelContent.getLocalBounds());
        const auto duration = sample.source ? sample.source->duration() : 1;
        for (int i = 0; i < 2; ++i)
            fields[static_cast<size_t>(i)].setRange(0, std::max(0.0001, duration), 0);
        fields[0].setValue(sample.in, juce::dontSendNotification);
        fields[1].setValue(sample.out, juce::dontSendNotification);
        fields[2].setValue(sample.root, juce::dontSendNotification);
        fields[3].setValue(sample.slices, juce::dontSendNotification);
        fields[4].setValue(sample.grainMs, juce::dontSendNotification);
        fields[5].setValue(sample.grainSpeed, juce::dontSendNotification);
        fields[6].setValue(sample.grainPosition, juce::dontSendNotification);
        sourceName.setText(sample.source ? sample.source->name : tr("No audio source"), juce::dontSendNotification);
        sourceName.setTooltip(sourceName.getText());
        done.setEnabled(sample.source != nullptr);
        refreshPads();
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override { return !files.isEmpty(); }
    void filesDropped(const juce::StringArray& files, int, int) override
    {
        if (files.size() == 1 && loadFile) loadFile(juce::File(files[0]));
        else if (files.size() > 1 && openKeyboard) openKeyboard(read(), files);
    }
    bool isInterestedInDragSource(const SourceDetails& details) override
    {
        return details.description.toString() == "udaw-sampler-clip";
    }
    void itemDropped(const SourceDetails& details) override
    {
        if (acceptClip)
            if (auto accepted = acceptClip(details))
            {
                ++loadRequest;
                setSample(std::move(*accepted));
            }
    }
    std::function<std::optional<SampleInstrument>(const SourceDetails&)> acceptClip;
    std::function<void()> choose;
    std::function<void(SampleInstrument, juce::StringArray)> openKeyboard;
    std::function<void(juce::File)> loadFile;
    uint64_t loadRequest = 0;
    std::function<bool(SampleInstrument)> commit;
    std::function<void(SampleInstrument, int)> audition;

private:
    SampleInstrument read() const
    {
        auto result = sample;
        result.in = fields[0].getValue();
        result.out = fields[1].getValue();
        result.root = juce::roundToInt(fields[2].getValue());
        const auto slices = juce::roundToInt(fields[3].getValue());
        result.grainMs = juce::roundToInt(fields[4].getValue());
        result.grainSpeed = juce::roundToInt(fields[5].getValue());
        result.grainPosition = juce::roundToInt(fields[6].getValue());
        result.slices = result.grainMs == 0 && slices > 1 ? slices : 0;
        return result;
    }
    void refreshPads()
    {
        const auto value = read();
        for (int i = 0; i < static_cast<int>(pads.size()); ++i)
        {
            auto& pad = pads[static_cast<size_t>(i)];
            const auto count = value.slices > 0 ? value.slices : std::min(8, 128 - value.root);
            pad.setEnabled(value.valid() && i < count);
            pad.setButtonText(value.slices > 0 ? juce::String(i + 1)
                : i < count ? juce::MidiMessage::getMidiNoteName(value.root + i, true, true, 4) : juce::String{});
        }
    }
    SampleInstrument sample;
    juce::Label sourceLabel, sourceName, rootFeedback;
    juce::TextButton load {"Load..."}, keyboardMap {"Keyboard map"};
    std::array<juce::Label, 7> labels;
    std::array<juce::Slider, 7> fields;
    std::array<juce::TextButton, 16> pads;
};
}
