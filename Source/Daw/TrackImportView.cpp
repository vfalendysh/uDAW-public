#include "TrackImportView.h"

namespace studio
{
TrackImportView::TrackImportView(std::shared_ptr<const TrackImportCatalog> from, std::shared_ptr<const Arrangement> to)
    : SoundToolView("Import selected tracks", "Choose tracks and review dependencies before adding them to this project.",
                    TrackBadge::sample, "Source and dependencies", "Import"), catalog(std::move(from)), destination(std::move(to))
{
    setComponentID("selected-track-import");
    SettingsPanel::styleLabel(heading, trf("From {0} / Select tracks with Shift or Ctrl", {catalog->title}));
    panelContent.addAndMakeVisible(heading);
    tracks.setMultipleSelectionEnabled(true);
    tracks.setRowHeight(26);
    tracks.setColour(juce::ListBox::backgroundColourId, background);
    tracks.setColour(juce::ListBox::outlineColourId, grid);
    tracks.setOutlineThickness(1);
    setUiTitle(tracks, "Source tracks");
    panelContent.addAndMakeVisible(tracks);
    const auto setupToggle = [&](juce::ToggleButton& button, const char* title, bool initial) {
        setUiCaption(button, title);
        setUiTitle(button, title);
        button.setToggleState(initial, juce::dontSendNotification);
        button.onClick = [this] { updatePlan(); };
        panelContent.addAndMakeVisible(button);
    };
    setupToggle(include, "Include dependencies by default", false);
    setupToggle(returns, "Use destination shared returns", false);
    setupToggle(launcher, "Import selected launcher cells", true);
    setupToggle(vca, "Import VCA membership", true);
    SettingsPanel::styleChoice(dependency, "Dependency");
    SettingsPanel::styleChoice(action, "Action");
    SettingsPanel::styleChoice(mapping, "Map to destination");
    addRow(dependencyLabel, dependency, "Dependency");
    addRow(actionLabel, action, "Action");
    addRow(mapLabel, mapping, "Map to destination");
    dependency.onChange = [this] { updateChoices(); };
    action.onChange = mapping.onChange = [this] { changeChoice(); };
    report.setReadOnly(true);
    report.setMultiLine(true);
    report.setScrollbarsShown(true);
    report.setPopupMenuEnabled(false);
    report.setColour(juce::TextEditor::backgroundColourId, background);
    report.setColour(juce::TextEditor::textColourId, text);
    report.setColour(juce::TextEditor::outlineColourId, grid);
    setUiTitle(report, "Import preview and warnings");
    panelContent.addAndMakeVisible(report);
    layout = [this](juce::Rectangle<int> area) { arrangeRows(area); };
    apply = [this] {
        if (completed) return true;
        if (busy || !submit || plan.tracks.empty()) return false;
        busy = true;
        done.setEnabled(false);
        setStatus("Loading selected media and device settings...");
        tracks.setEnabled(false);
        report.setEnabled(false);
        for (auto* toggle : {&include, &returns, &launcher, &vca}) toggle->setEnabled(false);
        for (auto* field : {&dependency, &action, &mapping}) field->setEnabled(false);
        if (!submit(plan)) finished("Could not start the import.");
        return false;
    };
    constexpr int content = 6 * (SettingsPanel::rowHeight + SettingsPanel::padding) + 156 + 130 + 2 * SettingsPanel::padding;
    setPreferredContentSize(780, content, content);
    tracks.updateContent();
    recalculate(false);
}

TrackImportView::~TrackImportView() { tracks.setModel(nullptr); }

int TrackImportView::getNumRows() { return static_cast<int>(catalog->project.tracks.size()); }

void TrackImportView::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (!juce::isPositiveAndBelow(row, getNumRows())) return;
    if (selected) g.fillAll(interfaceColours.active.withAlpha(.62f));
    const auto& track = catalog->project.tracks[static_cast<size_t>(row)];
    const auto included = std::find(plan.tracks.begin(), plan.tracks.end(), track.id) != plan.tracks.end();
    const auto label = track.isGroup ? tr("Bus") : track.isMidi ? tr("Instrument") : tr("Audio");
    g.setColour(text);
    g.setFont(juce::FontOptions(13.f));
    g.drawFittedText(track.name, 10, 0, std::max(0, width - 218), height, juce::Justification::centredLeft, 1);
    g.setColour(selected ? text : secondary);
    g.drawFittedText(label + (!selected && included ? " / " + tr("Included dependency") : juce::String{}),
                     std::max(0, width - 208), 0, 198, height, juce::Justification::centredRight, 1);
}

void TrackImportView::selectedRowsChanged(int) { updatePlan(); }

void TrackImportView::updatePlan()
{
    if (busy || completed) return;
    options.selected.clear();
    const auto chosen = tracks.getSelectedRows();
    for (int i = 0; i < chosen.size(); ++i) options.selected.push_back(catalog->project.tracks[static_cast<size_t>(chosen[i])].id);
    options.includeDependencies = include.getToggleState();
    options.sharedReturns = returns.getToggleState();
    options.launcher = launcher.getToggleState();
    options.vca = vca.getToggleState();
    recalculate();
}

void TrackImportView::recalculate(bool preserveDependency)
{
    const auto previous = dependency.getSelectedItemIndex();
    const auto wanted = preserveDependency && juce::isPositiveAndBelow(previous, static_cast<int>(plan.dependencies.size())) ?
        plan.dependencies[static_cast<size_t>(previous)].id : juce::Uuid::null();
    plan = planTrackImport(catalog->project, *destination, options);
    dependency.clear(juce::dontSendNotification);
    int i = 0, selected = 0;
    for (const auto& row : plan.dependencies)
    {
        const auto mode = row.choice.action == ImportReference::include ? "Include" : row.choice.action == ImportReference::map ? "Map" : "Skip";
        dependency.addItem(row.name + " / " + tr(mode), ++i);
        if (row.id == wanted) selected = i;
    }
    if (i > 0) dependency.setSelectedId(selected ? selected : 1, juce::dontSendNotification);
    dependency.setEnabled(i > 0);
    updateChoices();
    tracks.repaint();
    done.setEnabled(!plan.tracks.empty() && destination->tracks.size() + plan.tracks.size() <= 64);
    juce::StringArray lines;
    if (plan.tracks.empty()) lines.add(tr("Select one or more tracks above."));
    else
    {
        lines.add(trf("Tracks to add: {0}", {juce::String(static_cast<int>(plan.tracks.size()))}));
        for (size_t index = 0; index < catalog->project.tracks.size(); ++index)
        {
            const auto& track = catalog->project.tracks[index];
            if (std::find(plan.tracks.begin(), plan.tracks.end(), track.id) == plan.tracks.end()) continue;
            const auto& files = catalog->media[index];
            if (!files.isEmpty()) lines.add(track.name + " / " + files.joinIntoString(", "));
            if (catalog->launcherCells[index] && options.launcher)
                lines.add(track.name + " / " + trf("Launcher clips: {0}", {juce::String(catalog->launcherCells[index])}));
            if (std::any_of(track.automation.begin(), track.automation.end(), [](const auto& lane) { return !lane.empty(); }) ||
                (track.instrument && !track.instrument->automation.empty()) ||
                std::any_of(track.plugins.begin(), track.plugins.end(), [](const auto& slot) { return !slot.automation.empty(); }))
                lines.add(track.name + " / " + tr("Includes saved automation"));
        }
        if (!done.isEnabled()) lines.add(tr("The destination cannot hold this many tracks."));
        if (!plan.warnings.isEmpty()) { lines.add(juce::String{}); lines.addArray(plan.warnings); }
    }
    report.setText(lines.joinIntoString("\n"), juce::dontSendNotification);
}

void TrackImportView::updateChoices()
{
    action.clear(juce::dontSendNotification);
    mapping.clear(juce::dontSendNotification);
    maps.clear();
    const auto index = dependency.getSelectedItemIndex();
    const auto* row = juce::isPositiveAndBelow(index, static_cast<int>(plan.dependencies.size())) ?
        &plan.dependencies[static_cast<size_t>(index)] : nullptr;
    action.setEnabled(row != nullptr);
    mapping.setEnabled(false);
    if (!row) { setStatus({}); return; }
    action.addItem(tr("Skip"), 1);
    if (!row->missing) action.addItem(tr("Include source track"), 2);
    for (const auto& candidate : destination->tracks)
        if (trackImportCompatible(*row, candidate))
        {
            maps.push_back(candidate.id);
            mapping.addItem(candidate.name, static_cast<int>(maps.size()));
        }
    if (!maps.empty()) action.addItem(tr("Map to existing track"), 3);
    const auto selected = std::find(maps.begin(), maps.end(), row->choice.mapped);
    if (!maps.empty()) mapping.setSelectedId(selected == maps.end() ? 1 : static_cast<int>(selected - maps.begin()) + 1, juce::dontSendNotification);
    const auto mode = static_cast<int>(row->choice.action) + 1;
    action.setSelectedId(mode, juce::dontSendNotification);
    mapping.setEnabled(mode == 3 && !maps.empty());
    setStatus(row->uses.joinIntoString(", "));
}

void TrackImportView::changeChoice()
{
    if (busy || completed) return;
    const auto index = dependency.getSelectedItemIndex();
    if (!juce::isPositiveAndBelow(index, static_cast<int>(plan.dependencies.size())) || !action.getSelectedId()) return;
    auto& choice = options.choices[plan.dependencies[static_cast<size_t>(index)].id];
    choice.action = static_cast<ImportReference>(action.getSelectedId() - 1);
    const auto map = mapping.getSelectedItemIndex();
    choice.mapped = juce::isPositiveAndBelow(map, static_cast<int>(maps.size())) ? maps[static_cast<size_t>(map)] : juce::Uuid::null();
    recalculate();
}

void TrackImportView::finished(const juce::String& error, const juce::StringArray& warnings)
{
    busy = false;
    report.setEnabled(true);
    if (error.isNotEmpty())
    {
        tracks.setEnabled(true);
        for (auto* toggle : {&include, &returns, &launcher, &vca}) toggle->setEnabled(true);
        recalculate();
        setStatus(error);
        return;
    }
    completed = true;
    cancel.setEnabled(false);
    setUiCaption(done, "Close");
    setUiTitle(done, "Close");
    done.setEnabled(true);
    const auto heading = tr("Tracks imported. Save or make a portable copy to collect their audio.");
    report.setText(heading + (warnings.isEmpty() ? juce::String{} : "\n\n" + warnings.joinIntoString("\n")), juce::dontSendNotification);
    setStatus("Import completed in one Undo step.");
}

void TrackImportView::arrangeRows(juce::Rectangle<int> area)
{
    heading.setBounds(SettingsPanel::nextRow(area));
    tracks.setBounds(area.removeFromTop(156));
    area.removeFromTop(SettingsPanel::padding);
    auto row = SettingsPanel::nextRow(area);
    include.setBounds(row.removeFromLeft(row.getWidth() / 2));
    returns.setBounds(row.withTrimmedLeft(SettingsPanel::padding));
    row = SettingsPanel::nextRow(area);
    launcher.setBounds(row.removeFromLeft(row.getWidth() / 2));
    vca.setBounds(row.withTrimmedLeft(SettingsPanel::padding));
    placeRow(area, dependencyLabel, dependency);
    placeRow(area, actionLabel, action);
    placeRow(area, mapLabel, mapping);
    report.setBounds(area);
}
}
