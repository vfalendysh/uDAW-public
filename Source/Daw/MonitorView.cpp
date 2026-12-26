#include "MonitorView.h"

namespace studio
{
MonitorView::MonitorView()
{
    using Grid = SettingsPanel;
    Grid::styleLabel(sourceLabel, "Listen to");
    Grid::styleLabel(outputLabel, "Monitor output");
    Grid::styleLabel(controlLabel, "Monitor listening");
    Grid::styleLabel(status, {});
    Grid::styleLabel(cueNote, "Monitor changes are live. Apply saves Cue A and Cue B edits.");
    status.setColour(juce::Label::textColourId, secondary);
    cueNote.setColour(juce::Label::textColourId, secondary);
    setUiTitle(status, "Monitor route status");
    Grid::styleChoice(source, "Monitor source");
    Grid::styleChoice(output, "Monitor output pair");
    styleButton(configure);
    setUiTitle(configure, configure.getButtonText());
    source.addItem(tr("Main"), 1);
    source.addItem(tr("Reference"), 2);
    for (auto* item : std::array<juce::Component*, 11>{
            &sourceLabel, &outputLabel, &controlLabel, &status, &cueNote, &source, &output, &configure, &mute, &dim, &mono})
        listening.addAndMakeVisible(*item);
    for (auto* button : {&mute, &dim, &mono})
    {
        setUiTitle(*button, button->getButtonText());
        button->onClick = [this] {
            if (setControls) setControls({mute.getToggleState(), dim.getToggleState(), mono.getToggleState()});
        };
    }
    setUiTooltip(dim, "Lower the monitor level by 20 dB");
    source.onChange = [this] {
        if (selectReference) selectReference(source.getSelectedId() == 2);
        refresh();
    };
    output.onChange = [this] {
        const auto choice = output.getSelectedId();
        if (!selectOutput || choice == unavailableId) return;
        selectOutput(choice == defaultId ? MonitorDestinationChoice{} :
                                           MonitorDestinationChoice{device, choice - firstOutputId});
        refresh();
    };
    configure.onClick = [this] { if (setupReference) setupReference(); };
    page.addAndMakeVisible(listening);
    page.layout = [this](juce::Rectangle<int> area) {
        listening.setBounds(area.removeFromTop(Grid::heightForRows(5)));
        auto rows = listening.contentBounds();
        auto sourceRow = Grid::fieldBounds(Grid::nextRow(rows), sourceLabel);
        configure.setBounds(sourceRow.removeFromRight(136));
        sourceRow.removeFromRight(Grid::padding);
        source.setBounds(sourceRow);
        output.setBounds(Grid::fieldBounds(Grid::nextRow(rows), outputLabel));
        auto controls = Grid::fieldBounds(Grid::nextRow(rows), controlLabel);
        mute.setBounds(Grid::nextColumn(controls, 3));
        dim.setBounds(Grid::nextColumn(controls, 2));
        mono.setBounds(controls);
        status.setBounds(Grid::nextRow(rows));
        cueNote.setBounds(Grid::nextRow(rows));
    };
    startTimer(250);
}

void MonitorView::timerCallback()
{
    if (page.isShowing()) refresh();
}

juce::String MonitorView::pairLabel(const juce::StringArray& channels, int first)
{
    auto label = tr("Outputs") + " " + juce::String(first + 1) + " / " + juce::String(first + 2);
    if (first >= 0 && first + 1 < channels.size())
        label += "  (" + channels[first] + " / " + channels[first + 1] + ")";
    return label;
}

void MonitorView::refresh()
{
    if (!read) return;
    const auto view = read();
    auto channels = channelNames ? channelNames() : juce::StringArray{};
    const auto unavailableText = view.fallback ? tr("Unavailable output pair") + " " +
        juce::String(view.requested.firstChannel + 1) + " / " + juce::String(view.requested.firstChannel + 2) : juce::String{};
    if (output.getNumItems() == 0 || device != view.device || pairs != view.pairs || names != channels ||
        routeMissingText != unavailableText || showUnavailable != view.fallback)
    {
        device = view.device;
        pairs = view.pairs;
        names = std::move(channels);
        routeMissingText = unavailableText;
        showUnavailable = view.fallback;
        output.clear(juce::dontSendNotification);
        output.addItem(tr("Follow Main output"), defaultId);
        for (const auto first : pairs)
            output.addItem(pairLabel(names, first), first + firstOutputId);
        if (showUnavailable)
        {
            output.addItem(routeMissingText, unavailableId);
            output.setItemEnabled(unavailableId, false);
        }
    }
    output.setEnabled(view.fallback || !pairs.empty());
    const auto selected = view.requested.firstChannel < 0 ? defaultId : view.requested.firstChannel + firstOutputId;
    output.setSelectedId(view.fallback ? unavailableId : selected, juce::dontSendNotification);
    source.setSelectedId(view.reference.value_or(false) ? 2 : 1, juce::dontSendNotification);
    source.setItemEnabled(2, view.reference.has_value() && view.stereo && !view.fallback);
    mute.setToggleState(view.controls.mute, juce::dontSendNotification);
    dim.setToggleState(view.controls.dim, juce::dontSendNotification);
    mono.setToggleState(view.controls.mono, juce::dontSendNotification);
    mono.setEnabled(view.stereo);

    juce::String caption;
    if (view.device.isEmpty()) caption = tr("No active playback device.");
    else if (!view.available) caption = view.advanced ? tr("No dedicated Main pair. Check Output Control.") :
                                                       tr("No active playback output.");
    else if (!view.stereo) caption = view.fallback ? tr("Selected pair unavailable. Listening to Main in mono.") :
                                                     tr("Listening on the Main output in mono.");
    else if (view.effectivePair < 0) caption = view.fallback ? tr("Selected pair unavailable. Listening to Main.") :
                                                              tr("Listening on the Main output.");
    else
    {
        const auto pair = pairLabel({}, view.effectivePair);
        caption = view.fallback ? tr("Selected pair unavailable. Listening to Main on") + " " + pair + "." :
                                  tr("Listening on") + " " + pair + ".";
    }
    status.setText(caption, juce::dontSendNotification);
    status.setTooltip(caption);
}
}
