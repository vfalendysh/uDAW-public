#pragma once

#include "TimelineControls.h"

namespace studio
{
class ProjectHistoryView final : public juce::Component, private juce::ListBoxModel
{
public:
    ProjectHistoryView()
    {
        setUiCaption(title, "Project History");
        styleChannelTitle(title);
        addAndMakeVisible(title);
        addAndMakeVisible(close);
        close.onClick = [this] { if (dismiss) dismiss(); };
        for (auto* button : {&save, &restore, &milestoneTab, &editTab})
        {
            styleButton(*button);
            setUiCaption(*button, button->getButtonText());
            addAndMakeVisible(*button);
        }
        save.onClick = [this] { if (saveMilestone) saveMilestone(); };
        restore.onClick = [this] {
            if (showingEdits())
            {
                jumpToRow(list.getSelectedRow());
                return;
            }
            if (const auto* milestone = entry(list.getSelectedRow()); milestone && restoreMilestone)
                restoreMilestone(*milestone);
        };
        milestoneTab.onClick = [this] { showEdits(false); };
        editTab.onClick = [this] { showEdits(true); };
        milestoneTab.setToggleState(true, juce::dontSendNotification);
        list.setModel(this);
        list.setRowHeight(40);
        list.setColour(juce::ListBox::backgroundColourId, background);
        setUiTitle(list, "Milestones");
        addAndMakeVisible(list);
        details.setFont(juce::FontOptions(12.0f));
        details.setColour(juce::Label::textColourId, secondary);
        details.setJustificationType(juce::Justification::topLeft);
        addAndMakeVisible(details);
        updateActions();
    }

    ~ProjectHistoryView() override { list.setModel(nullptr); }

    void setMilestones(std::vector<ProjectMilestone> entries, const juce::Uuid& base, bool hasProject)
    {
        const auto* selected = showingEdits() ? nullptr : entry(list.getSelectedRow());
        const auto wanted = selected && base == workingBase ? selected->id : base;
        milestones = std::move(entries);
        workingBase = base;
        projectAvailable = hasProject;
        if (showingEdits()) return;
        list.updateContent();
        const auto restored = std::find_if(milestones.begin(), milestones.end(), [&](const auto& item) { return item.id == wanted; });
        if (restored != milestones.end()) list.selectRow(static_cast<int>(restored - milestones.begin()));
        else if (!milestones.empty()) list.selectRow(0);
        else list.deselectAllRows();
        list.repaint();
        updateActions();
    }

    bool showingEdits() const { return editTab.getToggleState(); }
    uint64_t editRevision() const { return edits.revision; }
    uint64_t editSettingsRevision() const { return edits.settingsRevision; }

    void setEdits(Session::EditHistory history)
    {
        edits = std::move(history);
        if (!showingEdits()) return;
        list.updateContent();
        list.selectRow(edits.current);
        list.repaint();
        updateActions();
    }

    void setTaking(bool active)
    {
        if (taking == active) return;
        taking = active;
        updateActions();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(panel);
        g.setColour(grid);
        g.fillRect(0, 0, 1, getHeight());
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(12);
        auto heading = area.removeFromTop(26);
        close.setBounds(heading.removeFromRight(channelButtonSize).removeFromTop(channelButtonSize));
        title.setBounds(heading);
        area.removeFromTop(8);
        auto tabs = area.removeFromTop(26);
        milestoneTab.setBounds(tabs.removeFromLeft(tabs.getWidth() / 2).withTrimmedRight(3));
        editTab.setBounds(tabs.withTrimmedLeft(3));
        area.removeFromTop(6);
        auto actions = area.removeFromBottom(29);
        restore.setBounds(actions.removeFromRight(110));
        save.setBounds(actions.removeFromLeft(135));
        area.removeFromBottom(8);
        details.setBounds(area.removeFromBottom(std::min(94, area.getHeight() / 3)));
        list.setBounds(area.withTrimmedBottom(6));
    }

    std::function<void()> saveMilestone, dismiss;
    std::function<void(ProjectMilestone)> restoreMilestone;
    std::function<void(ProjectMilestone)> copyMilestone;
    std::function<void()> refreshEdits;
    std::function<void(int, uint64_t, uint64_t)> jumpToEdit;
    std::function<void(int, uint64_t, uint64_t)> copyEdit;

private:
    void showEdits(bool show)
    {
        if (show == showingEdits()) return;
        list.deselectAllRows();
        editTab.setToggleState(show, juce::dontSendNotification);
        milestoneTab.setToggleState(!show, juce::dontSendNotification);
        setUiCaption(restore, show ? "Jump to Edit" : "Restore");
        list.setTitle(tr(show ? "Edit History" : "Milestones"));
        save.setVisible(!show);
        list.updateContent();
        if (show)
        {
            if (refreshEdits) refreshEdits();
            list.selectRow(edits.current);
        }
        else if (!milestones.empty())
            list.selectRow(0);
        list.repaint();
        updateActions();
    }

    void jumpToRow(int row)
    {
        if (jumpToEdit && !taking && row != edits.current && editEntry(row))
            jumpToEdit(row, edits.revision, edits.settingsRevision);
    }

    const Session::EditHistory::Entry* editEntry(int row) const
    {
        return juce::isPositiveAndBelow(row, static_cast<int>(edits.entries.size()))
            ? &edits.entries[static_cast<size_t>(row)] : nullptr;
    }

    static juce::String editSummary(const Session::EditHistory::Entry& edit)
    {
        auto summary = tr(edit.label);
        if (edit.target.isNotEmpty()) summary += "  /  " + edit.target;
        return summary;
    }

    static juce::String editDetails(const Session::EditHistory::Entry& edit)
    {
        juce::StringArray fields;
        for (const auto& field : edit.fields)
        {
            auto text = tr(field.name);
            if (field.value.isNotEmpty()) text += "  " + field.value;
            fields.addIfNotAlreadyThere(text);
        }
        return fields.joinIntoString("  ·  ");
    }

    const ProjectMilestone* entry(int row) const
    {
        return juce::isPositiveAndBelow(row, static_cast<int>(milestones.size()))
            ? &milestones[static_cast<size_t>(row)] : nullptr;
    }

    int getNumRows() override { return static_cast<int>(showingEdits() ? edits.entries.size() : milestones.size()); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (selected) g.fillAll(panel.brighter(0.16f));
        else if ((row & 1) != 0) g.fillAll(panel.darker(0.2f));
        if (showingEdits())
        {
            const auto* edit = editEntry(row);
            if (!edit) return;
            if (row == edits.current)
            {
                g.setColour(accent);
                g.fillRect(0, 0, 2, height);
            }
            g.setColour(row > edits.current ? secondary : text);
            g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            g.drawText(editSummary(*edit), 9, 3, width - 18, 19, juce::Justification::centredLeft);
            g.setColour(secondary);
            g.setFont(juce::FontOptions(11.0f));
            auto info = tr(row == edits.current ? "Current state" : row > edits.current ? "Redo" : "Undo");
            if (const auto fields = editDetails(*edit); fields.isNotEmpty()) info += "  /  " + fields;
            g.drawText(info,
                       9, 22, width - 18, 15, juce::Justification::centredLeft);
            return;
        }
        const auto* milestone = entry(row);
        if (!milestone) return;
        if (milestone->id == workingBase)
        {
            g.setColour(accent);
            g.fillRect(0, 0, 2, height);
        }
        g.setColour(text);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(milestone->name, 9, 3, width - 18, 19, juce::Justification::centredLeft);
        g.setColour(secondary);
        g.setFont(juce::FontOptions(11.0f));
        const auto date = juce::Time(milestone->createdAt).toString(true, true, false, true);
        g.drawText(milestone->id == workingBase ? date + "  /  " + tr("Working base") : date,
                   9, 22, width - 18, 15, juce::Justification::centredLeft);
    }

    juce::String getTooltipForRow(int row) override
    {
        if (showingEdits())
        {
            const auto* edit = editEntry(row);
            if (!edit) return {};
            const auto fields = editDetails(*edit);
            return editSummary(*edit) + (fields.isEmpty() ? juce::String{} : "\n" + fields);
        }
        if (const auto* milestone = entry(row)) return milestone->name;
        return {};
    }

    void selectedRowsChanged(int) override { updateActions(); }
    void listBoxItemClicked(int row, const juce::MouseEvent& event) override
    {
        if (!event.mods.isPopupMenu()) return;
        const auto isEdit = showingEdits();
        const auto* milestone = isEdit ? nullptr : entry(row);
        if (isEdit ? editEntry(row) == nullptr : milestone == nullptr) return;
        const auto saved = milestone ? std::optional{*milestone} : std::nullopt;
        juce::PopupMenu menu;
        menu.addItem(1, tr("Save copy from here..."), !taking && (isEdit ? !!copyEdit : !!copyMilestone));
        menu.showMenuAsync({}, [safe = juce::Component::SafePointer<ProjectHistoryView>(this), row, saved,
                                revision = edits.revision, settings = edits.settingsRevision](int action) {
            auto* view = safe.getComponent();
            if (!view || action != 1 || view->taking) return;
            if (saved && view->copyMilestone) view->copyMilestone(*saved);
            else if (!saved && view->copyEdit) view->copyEdit(row, revision, settings);
        });
    }

    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override
    {
        if (showingEdits()) jumpToRow(row);
    }

    void updateActions()
    {
        if (showingEdits())
        {
            const auto row = list.getSelectedRow();
            restore.setEnabled(!taking && row != edits.current && editEntry(row));
            details.setText(editEntry(row) ? getTooltipForRow(row) : tr("Recent undo and redo steps"), juce::dontSendNotification);
            return;
        }
        const auto* milestone = entry(list.getSelectedRow());
        save.setEnabled(projectAvailable && !taking);
        restore.setEnabled(milestone != nullptr && !taking);
        juce::String information;
        if (milestone)
        {
            information = tr("Tracks") + "  " + juce::String(milestone->tracks) + "   /   " +
                          tr("Clips") + "  " + juce::String(milestone->audioClips + milestone->midiClips);
            const auto parent = std::find_if(milestones.begin(), milestones.end(), [&](const auto& item) { return item.id == milestone->parent; });
            if (parent != milestones.end()) information += "\n" + tr("Based on") + "  " + parent->name;
            if (milestone->note.isNotEmpty()) information += "\n" + milestone->note;
        }
        else
            information = tr(projectAvailable ? "Save a milestone to mark a version you want to return to."
                                              : "Save the project before creating a milestone.");
        details.setText(information, juce::dontSendNotification);
    }

    std::vector<ProjectMilestone> milestones;
    Session::EditHistory edits {{}, 0, std::numeric_limits<uint64_t>::max(), std::numeric_limits<uint64_t>::max()};
    juce::Uuid workingBase = juce::Uuid::null();
    bool projectAvailable = false, taking = false;
    juce::Label title, details;
    TrackIcon close {TrackIcon::Kind::remove, "Close Project History", "Close Project History"};
    juce::TextButton save {"Save Milestone..."}, restore {"Restore"}, milestoneTab {"Milestones"}, editTab {"Edit History"};
    juce::ListBox list;
};
}
