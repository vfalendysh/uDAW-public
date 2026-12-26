#pragma once

#include "SoundToolViews.h"
#include "TrackImport.h"

namespace studio
{
class TrackImportView final : public SoundToolView, private juce::ListBoxModel
{
public:
    TrackImportView(std::shared_ptr<const TrackImportCatalog>, std::shared_ptr<const Arrangement> destination);
    ~TrackImportView() override;
    std::function<bool(TrackImportPlan)> submit;
    void finished(const juce::String& error, const juce::StringArray& warnings = {});

private:
    int getNumRows() override;
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override;
    void selectedRowsChanged(int) override;
    void updatePlan();
    void updateChoices();
    void changeChoice();
    void recalculate(bool preserveDependency = true);
    void arrangeRows(juce::Rectangle<int>);

    std::shared_ptr<const TrackImportCatalog> catalog;
    std::shared_ptr<const Arrangement> destination;
    TrackImportOptions options;
    TrackImportPlan plan;
    std::vector<juce::Uuid> maps;
    juce::ListBox tracks{"Source tracks", this};
    juce::Label heading, dependencyLabel, actionLabel, mapLabel;
    juce::ComboBox dependency, action, mapping;
    juce::ToggleButton include, returns, launcher, vca;
    juce::TextEditor report;
    bool busy = false, completed = false;
};
}
