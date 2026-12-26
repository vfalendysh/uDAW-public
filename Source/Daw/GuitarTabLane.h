#pragma once

#include "GuitarTabHeader.h"
#include "AutoScore.h"
#include "GuitarTabsView.h"
#include "TempoMap.h"

namespace studio::guitartab
{
// View state, like the piano roll. Keep audio analysis and layout out of
// Session so opening a lane never creates an undo entry or edits a project.
class Lane final : public std::enable_shared_from_this<Lane>, private juce::Timer
{
public:
    explicit Lane(juce::ThreadPool&);
    ~Lane() override;

    Header header, scoreHeader {true};
    bool tabsShown = true, scoreShown = false;
    void setTabsShown(bool);
    bool scoreReady() const { return !staff.empty(); }
    void paintScore(juce::Graphics&, juce::Rectangle<int>, TempoMap, double, juce::Rectangle<int>) const;
    std::function<void()> repaintRow;
    void sync(const Arrangement&, int row, juce::Colour);
    void showSheet(juce::Component& owner, const juce::String& trackName);
    void paint(juce::Graphics&, juce::Rectangle<int>, TempoMap, double pixelsPerSecond, juce::Rectangle<int> view) const;
    bool ready() const { return hasEvents; }

private:
    struct Event
    {
        double start, end; // Seconds on the ruler, after tempo and swing.
        int string, fret;
    };
    struct Output
    {
        std::shared_ptr<const std::vector<Note>> notes;
        AutoScore staff;
        std::vector<Event> events;
        juce::String message;
    };

    void schedule(bool readSource, bool immediate);
    void timerCallback() override;
    void apply(Output);
    void updateHeader();

    juce::ThreadPool& workers;
    std::shared_ptr<const Arrangement> source;
    std::shared_ptr<const std::vector<Note>> notes;
    std::shared_ptr<std::atomic<bool>> stop;
    std::array<std::vector<Event>, 6> strings;
    AutoScore staff;
    bool hasEvents = false, mapped = false;
    juce::String message;
    juce::Colour tint;
    uint64_t revision = 0;
    Options options;
};
}
