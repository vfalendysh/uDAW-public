#pragma once

#include "TimelineControls.h"
#include "DeviceDockEditor.h"

namespace studio
{
class EffectsRack final : public juce::Component, public juce::DragAndDropTarget, private juce::Timer
{
    class Card final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Card(EffectsRack& rack, const PluginSlot& slot, int index, bool editable)
            : rack(rack), slot(slot.id), channel(rack.displayedTrack()), index(index), editable(editable),
              dockable(slot.live && slot.live->canEmbedEditor()), runtime(slot.live)
        {
            setComponentID("rack-device-" + juce::String(index));
            bypass.setComponentID("rack-device-bypass");
            open.setComponentID("rack-device-open");
            name.setComponentID("rack-device-title");
            name.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            name.setColour(juce::Label::textColourId, text);
            name.setText(insertDisplayName(slot), juce::dontSendNotification);
            name.setInterceptsMouseClicks(false, false);
            const auto guidance = tr("Drag the insert title to move. Hold Ctrl to copy. Drop on a card center to swap.");
            setTooltip(slot.live ? guidance : tr("Insert is not loaded.") + " " + guidance);
            addAndMakeVisible(name);
            addAndMakeVisible(bypass);
            addAndMakeVisible(open);
            bypass.setToggleState(slot.bypassed, juce::dontSendNotification);
            bypass.setEnabled(editable);
            bypass.onClick = [this] { if (this->rack.requested) this->rack.requested(this->index, InsertAction::bypass); };
            open.setEnabled(editable && insertAvailable(slot));
            open.onClick = [this] { if (this->rack.requested) this->rack.requested(this->index, InsertAction::edit); };
            const auto parameters = slot.live && insertAvailable(slot) ? slot.live->describeParameters(knobs.size())
                                                                       : std::vector<PluginRuntime::ParameterDetails>{};
            for (size_t i = 0; i < parameters.size(); ++i)
            {
                auto& knob = knobs[i];
                const auto& parameter = parameters[i];
                knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
                knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
                const auto step = parameter.steps > 1 ? 1.0 / (parameter.steps - 1) : 0.0;
                knob.setRange(0, 1, step);
                knob.setValue(parameter.value, juce::dontSendNotification);
                knob.setDoubleClickReturnValue(true, parameter.defaultValue);
                knob.setEnabled(editable && !slot.bypassed);
                setUiTitle(knob, parameter.name);
                knob.setTooltip(parameter.displayValue);
                parameterIds[i] = parameter.id;
                knob.setComponentID("rack-parameter-" + juce::String(static_cast<int>(i)));
                knob.onDragStart = [this, i] {
                    starts[i] = runtime->captureState();
                    runtime->patchParameterGesture(parameterIds[i], true);
                };
                knob.onValueChange = [this, i, &knob] { setParameter(i, static_cast<float>(knob.getValue())); };
                knob.onDragEnd = [this, i, &knob] {
                    if (!starts[i]) return;
                    runtime->patchParameterGesture(parameterIds[i], false);
                    if (this->rack.changeParameter)
                        this->rack.changeParameter(this->index, runtime, parameterIds[i], static_cast<float>(knob.getValue()), &*starts[i]);
                    starts[i].reset();
                };
                if (parameter.steps == 2)
                {
                    auto toggle = std::make_unique<juce::ToggleButton>(parameter.name);
                    toggle->setButtonText({});
                    toggle->setColour(juce::ToggleButton::tickColourId, accent);
                    toggle->setColour(juce::ToggleButton::tickDisabledColourId, secondary);
                    toggle->setTitle(parameter.name);
                    toggle->setWantsKeyboardFocus(true);
                    toggle->setComponentID("rack-parameter-toggle-" + juce::String(static_cast<int>(i)));
                    toggle->onClick = [this, i] { setParameter(i, toggles[i]->getToggleState() ? 1.0f : 0.0f); };
                    addChildComponent(*toggle);
                    toggles[i] = std::move(toggle);
                }
                labels[i].setFont(juce::FontOptions(10.0f));
                values[i].setComponentID("rack-parameter-value-" + juce::String(static_cast<int>(i)));
                values[i].setFont(juce::FontOptions(12.0f));
                values[i].setColour(juce::Label::textColourId, secondary);
                values[i].setJustificationType(juce::Justification::centred);
                values[i].setInterceptsMouseClicks(false, false);
                addChildComponent(values[i]);
                updateParameter(i, parameter);
                labels[i].setColour(juce::Label::textColourId, secondary);
                labels[i].setJustificationType(juce::Justification::centred);
                labels[i].setText(parameter.name, juce::dontSendNotification);
                addAndMakeVisible(knob);
                addAndMakeVisible(labels[i]);
            }
        }

        ~Card() override;
        void update(const PluginSlot&, int index, bool canEdit);
        bool matches(const PluginSlot& candidate) const { return candidate.id == slot && candidate.live == runtime; }
        int layoutWidth(int cardHeight);
        bool needsDockLayout(int cardHeight) const;
        bool releaseEditor(const PluginRuntime* which = nullptr);
        void flushEditor();
        void focusOfChildComponentChanged(FocusChangeType) override;

        void paint(juce::Graphics& g) override
        {
            const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
            g.setColour(background);
            g.fillRoundedRectangle(bounds, 4);
            g.setColour(grid);
            g.drawRoundedRectangle(bounds, 4, 1);
        }
        void resized() override;
        void refreshValues();
        void mouseDrag(const juce::MouseEvent&) override;

    private:
        struct ResponsePlot final : juce::Component
        {
            void paint(juce::Graphics&) override;
            std::shared_ptr<const PluginRuntime::CabinetResponse> preview;
        };
        std::unique_ptr<ResponsePlot> response;
        void refreshResponse();
        void setParameter(size_t, float);
        void updateParameter(size_t, const PluginRuntime::ParameterDetails&);

        EffectsRack& rack;
        const juce::Uuid slot, channel;
        int index = -1, rejectedBodyHeight = 0;
        bool editable = false;
        const bool dockable;
        const std::shared_ptr<PluginRuntime> runtime;
        std::unique_ptr<DeviceDockEditor> dockEditor;
        std::array<juce::String, 3> parameterIds;
        std::array<std::optional<juce::MemoryBlock>, 3> starts;
        juce::Label name;
        TrackIcon bypass {TrackIcon::Kind::bypass, "Bypass", "Bypass"};
        TrackIcon open {TrackIcon::Kind::settings, "Open plug-in", "Open plug-in"};
        FaderLook dockKnobLook {FaderLook::RotaryScale::valueArc};
        std::array<juce::Slider, 3> knobs;
        std::array<std::unique_ptr<juce::ToggleButton>, 3> toggles;
        std::array<juce::Label, 3> labels, values;
    };
public:
    static constexpr int height = 125, preferredDockHeight = 308;
    static constexpr int dockHeaderHeight = 42;

    bool docked() const { return dockMode; }
    void setDockMode(bool);
    bool setDeviceEditorsSuspended(bool);
    void refreshDeviceEditors();
    void releaseDeviceEditor(const PluginRuntime&);
    void flushDeviceEditors();
    void clearDisplayedDevices();
    juce::Uuid displayedSlot(int index) const;

    EffectsRack()
    {
        viewport.setViewedComponent(&cards, false);
        viewport.setScrollBarsShown(false, true);
        viewport.setScrollBarThickness(8);
        addAndMakeVisible(viewport);
        addAndMakeVisible(add);
        styleButton(macros);
        setUiTitle(macros, "Host Macros");
        addAndMakeVisible(macros);
        styleButton(modulation);
        setUiTitle(modulation, "Host Modulation");
        addAndMakeVisible(modulation);
        addAndMakeVisible(title);
        addChildComponent(closeDock);
        closeDock.setComponentID("device-dock-close");
        viewport.setComponentID("device-dock-viewport");
        addAndMakeVisible(empty);
        setUiCaption(empty, "No inserts");
        empty.setColour(juce::Label::textColourId, secondary);
        styleChannelTitle(title);
        title.setComponentID("device-dock-context");
        setUiTitle(*this, "Effects rack");
    }

    void update(const Track& channel, bool editable)
    {
        const auto differentTrack = !owner || *owner != channel.id;
        title.setText(tr(dockMode ? "Device dock" : "Effects rack") + juce::String::fromUTF8(" \xc2\xb7 ") + channel.name, juce::dontSendNotification);
        if (!differentTrack && slots == channel.plugins && editable == canEdit) return;
        replaceCards(channel, editable, differentTrack);
        add.setEnabled(editable && slots.size() < PluginRuntime::maxSlots);
        empty.setVisible(slots.empty());
        resized();
    }

    void setSmallTrackIcon(bool enabled)
    {
        if (std::exchange(smallTrackIcon, enabled) == enabled) return;
        resized();
        repaint();
    }

    void resized() override
    {
        constexpr int gap = 6;
        auto area = getLocalBounds().reduced(gap);
        auto top = area.removeFromTop(22);
        if (dockMode)
        {
            closeDock.setBounds(top.removeFromRight(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
            top.removeFromRight(channelButtonGap);
        }
        add.setBounds(top.removeFromRight(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
        top.removeFromRight(gap);
        macros.setBounds(top.removeFromRight(104));
        top.removeFromRight(gap);
        modulation.setBounds(top.removeFromRight(120));
        title.setBounds(smallTrackIcon
            ? top.withLeft(trackLaneTitleX(true)).withY(trackLaneHeadingCentre - channelTitleHeight / 2).withHeight(channelTitleHeight)
            : top);
        area.setTop(smallTrackIcon ? trackLaneHeadingHeight : area.getY() + gap);
        viewport.setBounds(area);
        empty.setBounds(area.withHeight(24));
        layoutCards(area, dockMode ? leftPanelPadding : gap);
    }

    void refreshValues()
    {
        for (const auto& card : displays) card->refreshValues();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(panel);
        if (smallTrackIcon)
        {
            g.setColour(grid);
            g.drawRect(getLocalBounds(), smallTrackFrameWidth);
            const auto badge = trackLaneBadgeBounds(trackLaneHeadingCentre, true);
            drawBadgeFrame(g, badge, interfaceColours.active);
            drawBadgeGlyph(g, badge, TrackBadge::effects, {});
        }
    }
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragMove(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;
    void paintOverChildren(juce::Graphics&) override;
    #if defined(UDAW_ENABLE_TESTS)
    bool testDeviceEdgeScroll()
    {
        const auto opening = viewport.getViewPositionX();
        timerCallback();
        return viewport.getViewPositionX() > opening && marker.getHeight() > 0;
    }
    #endif

    std::function<juce::var(const juce::Uuid&, const juce::Uuid&)> deviceDrag;
    std::function<juce::String(const DeviceDrag&, const DeviceDrop&, bool)> deviceDrop;
    std::function<void(int, InsertAction)> requested;
    std::function<void(juce::Uuid, const PluginHistoryEdit&)> commitDeviceEdit;
    TrackIcon closeDock {TrackIcon::Kind::remove, "Close device dock", "Close device dock"};
    juce::Uuid displayedTrack() const { return owner.value_or(juce::Uuid::null()); }
    std::function<void(int, const std::shared_ptr<PluginRuntime>&, const juce::String&, float, const juce::MemoryBlock*)> changeParameter;
    TrackIcon add {TrackIcon::Kind::add, "Add insert", "Add VST3 insert"};
    juce::TextButton macros {"Host Macros"}, modulation {"Host Modulation"};
private:
    void replaceCards(const Track&, bool editable, bool differentTrack);
    void layoutCards(juce::Rectangle<int>, int gap);
    void revealCard(const Card&);
    DeviceDrop targetFor(const DeviceDrag&, bool copy, juce::Point<int>) const;
    void refreshDropHint();
    void clearDropHint();
    void timerCallback() override;

    std::optional<DeviceDrag> activeDrag;
    juce::Point<int> dragPoint;
    juce::Rectangle<int> marker;
    juce::String dropHint;
    bool dropAllowed = false;
    juce::Component cards;
    juce::Viewport viewport;
    juce::Label title, empty;
    std::vector<std::unique_ptr<Card>> displays;
    std::vector<PluginSlot> slots;
    std::optional<juce::Uuid> owner;
    bool canEdit = false, smallTrackIcon = false, dockMode = false, dockEditorsSuspended = false;
};
}
