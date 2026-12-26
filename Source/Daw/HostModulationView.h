#pragma once

#include "HostModulation.h"
#include "SoundToolViews.h"

namespace studio
{
class HostModulationView final : public SoundToolView
{
public:
    struct Target { AutomationTargetId id; juce::String label; };
    struct Channel { juce::Uuid id; juce::String name; std::vector<Target> targets; };

    HostModulationView(HostModulationGraph, std::vector<Channel>);
    void refreshStatus() { refillAssignments(targets.getSelectedItemIndex()); }
    std::function<bool(HostModulationGraph)> submit;
    std::function<bool(const HostModulationSource&, const AutomationTargetId&)> available;

private:
    class Shape final : public juce::Component
    {
    public:
        explicit Shape(HostModulationView& owner) : owner(owner) {}
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override;
    private:
        juce::Rectangle<float> plot() const;
        void draw(juce::Point<float>);
        HostModulationView& owner;
        int prior = -1;
    };

    HostModulationSource* selected();
    HostModulationAssignment* assignment();
    void refillSources(int selectedIndex);
    void showSource();
    void refillTargets();
    void refillAssignments(int selectedIndex);
    void addAssignment();
    void layoutRows(juce::Rectangle<int>);

    HostModulationGraph draft;
    std::vector<Channel> channels;
    Shape shape{*this};
    juce::ComboBox source, kind, period, trigger, follower, owner, target, targets;
    juce::Label sourceLabel, nameLabel, kindLabel, periodLabel, triggerLabel, followerLabel, attackLabel, releaseLabel,
        ownerLabel, targetLabel, targetsLabel, depthLabel;
    SettingsTextEditor name;
    juce::ToggleButton bypass;
    juce::Slider attack, release, depth;
    juce::TextButton addSource{"Add source"}, removeSource{"Remove source"}, resetShape{"Reset shape"},
        addTarget{"Add target"}, removeTarget{"Remove target"};
    bool showingFollower = false;
};
}
