#include "ExchangeReviewView.h"

namespace studio
{
ExchangeReviewView::ExchangeReviewView(const juce::File& file, projectExchange::Format format, const PreparedProject& prepared)
    : SoundToolView("Review project exchange", "Review the imported tracks and losses before opening a new session.",
                    TrackBadge::sample, "Import report", "Continue")
{
    setComponentID("exchange-review");
    auto name = juce::String(projectExchange::name(format)) + " / " + file.getFileName();
    if (prepared.info.title.isNotEmpty() && prepared.info.title != file.getFileNameWithoutExtension())
        name += " / " + prepared.info.title;
    SettingsPanel::styleLabel(source, name);
    const auto& project = prepared.arrangement;
    SettingsPanel::styleLabel(summary, trf("Tracks: {0}   Audio clips: {1}   MIDI clips: {2}   Working rate: {3} Hz",
        {juce::String(static_cast<int>(project.tracks.size())), juce::String(static_cast<int>(project.clips.size())),
         juce::String(static_cast<int>(project.midiClips.size())), juce::String(prepared.rates.working)}));
    source.setTooltip(file.getFullPathName());
    panelContent.addAndMakeVisible(source);
    panelContent.addAndMakeVisible(summary);

    juce::StringArray lines;
    for (const auto& warning : prepared.info.exchangeWarnings) lines.add(tr(warning));
    if (lines.isEmpty()) lines.add(tr("No additional conversions or omissions were detected in this file."));
    lines.add(juce::String{});
    if (format == projectExchange::Format::dawproject)
    {
        lines.add(tr("Only supported routing, automation, and edits present in this exchange can be restored."));
        juce::StringArray devices;
        const auto collect = [&](const Track& track)
        {
            if (track.instrument) devices.add(track.name + " / " + track.instrument->name);
            for (const auto& plugin : track.plugins) devices.add(track.name + " / " + plugin.name);
        };
        collect(project.master);
        for (const auto& track : project.tracks) collect(track);
        if (!devices.isEmpty())
        {
            lines.add(tr("Device slots will open unloaded. Install and load the matching VST3 devices, or use printed audio."));
            lines.addArray(devices);
        }
    }
    else lines.add(tr("This path imports the audio timeline. MIDI, tempo and meter, mixer routing, automation, and devices must be reconstructed separately."));
    lines.add(juce::String{});
    lines.add(tr("Compare this report with the source session. Settings omitted by the source exporter cannot be detected here."));
    report.setReadOnly(true);
    report.setMultiLine(true);
    report.setScrollbarsShown(true);
    report.setPopupMenuEnabled(false);
    setUiTitle(report, "Conversions and omissions");
    report.setComponentID("exchange-review-report");
    report.setText(lines.joinIntoString("\n"), false);
    panelContent.addAndMakeVisible(report);
    report.setExplicitFocusOrder(1);
    cancel.setExplicitFocusOrder(2);
    done.setExplicitFocusOrder(3);
    cancel.setComponentID("exchange-review-cancel");
    done.setComponentID("exchange-review-continue");
    done.onClick = [this] {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState(1);
    };
    layout = [this](juce::Rectangle<int> area) {
        source.setBounds(SettingsPanel::nextRow(area));
        summary.setBounds(SettingsPanel::nextRow(area));
        report.setBounds(area);
    };
    constexpr auto headings = 2 * (SettingsPanel::rowHeight + SettingsPanel::padding);
    setPreferredContentSize(680, headings + 246, headings + 126);
}

void ExchangeReviewView::focusCancel() { cancel.grabKeyboardFocus(); }
}
