#include "Editor.h"
#include "ConsoleHost.h"
#include "ConsoleNavigation.h"
#if defined(UDAW_ENABLE_TESTS)
 #include "../Tests/Window/ConsoleStress.h"
#endif

namespace studio::app
{
namespace
{
class ConsoleDivider final : public juce::Component
{
public:
    explicit ConsoleDivider(bool fromRight = false) : reverse(fromRight)
    {
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        setRepaintsOnMouseActivity(true);
    }
    void paint(juce::Graphics& g) override
    {
        if (!isMouseOverOrDragging()) return;
        g.setColour(accent);
        g.fillRoundedRectangle(getLocalBounds().withSizeKeepingCentre(2, getHeight() - 4).toFloat(), 1.0f);
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        start = current;
        origin = e.getScreenX();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (e.mods.isLeftButtonDown()) resizeTo(start + (reverse ? -1 : 1) * (e.getScreenX() - origin));
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { resizeTo(defaultWidth); }
    void resizeTo(int requested)
    {
        current = std::clamp(requested, ConsoleChannel::minimumWidth, ConsoleChannel::maximumWidth);
        changed();
    }
    int current = ConsoleChannel::width, defaultWidth = ConsoleChannel::width;
    std::function<void()> changed;

private:
    const bool reverse;
    int start = 0, origin = 0;
};

class ExtendedControlsButton final : public juce::Button
{
public:
    ExtendedControlsButton() : juce::Button("Extended controls")
    {
        setComponentID("console-extended");
        setUiTitle(*this, "Extended controls");
        setUiTooltip(*this, "Extended controls");
        setClickingTogglesState(true);
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
    }

    void paintButton(juce::Graphics& g, bool hovered, bool pressed) override
    {
        const auto bounds = getLocalBounds();
        drawChannelButtonFace(g, bounds, getToggleState(), isEnabled(), hovered, pressed, interfaceColours.active);
        g.setColour(studio::text);
        drawBadgeGlyph(g, bounds, TrackBadge::effects, {});
        if (hasKeyboardFocus(false))
        {
            g.setColour(accent);
            g.drawRoundedRectangle(bounds.toFloat().reduced(0.75f), 4, 1.5f);
        }
    }
};

class Desk final : public juce::Component
{
public:
    ~Desk() override { viewport.changed = nullptr; }
    explicit Desk(MixerView& source) : mixer(source)
    {
        setOpaque(true);
        masterDividerGrip.setComponentID("master-width");
        masterDividerGrip.changed = [this] { resized(); };
        addAndMakeVisible(masterDividerGrip);
        addAndMakeVisible(viewport);
        viewport.setViewedComponent(&bank, false);
        viewport.setScrollBarsShown(false, true);
        viewport.changed = [this](juce::Rectangle<int> visible) { updateRange(visible); };
        for (auto* button : {&normal, &narrow, &overview})
        {
            addAndMakeVisible(*button);
            button->onClick = [this, button] { chooseMode(button->mode); };
        }
        normal.setToggleState(true, juce::dontSendNotification);
        styleChannelTitle(title);
        title.setText(tr("Mixing Console"), juce::dontSendNotification);
        addAndMakeVisible(title);
        addAndMakeVisible(dock);
        addChildComponent(detach);
        addChildComponent(close);
        addAndMakeVisible(inlineInserts);
        inlineInserts.setClickingTogglesState(true);
        inlineInserts.setToggleState(true, juce::dontSendNotification);
        addAndMakeVisible(extended);
        inlineInserts.onClick = extended.onClick = [this] {
            for (auto& channel : channels) applySections(*channel);
            if (master) applySections(*master);
        };
        addAndMakeVisible(matrix);
        matrix.onClick = [this] { command(viewRoutingMatrix); };
        addAndMakeVisible(output);
        output.onClick = [this] { command(viewOutputControl); };
        addAndMakeVisible(cues);
        cues.onClick = [this] { command(viewCueMixes); };
        directions.setJustificationType(juce::Justification::centredRight);
        directions.setFont(juce::FontOptions(13.0f));
        addAndMakeVisible(directions);
    }

    void resized() override
    {
        constexpr auto gap = leftPanelPadding;
        auto area = getLocalBounds().reduced(gap);
        auto line = area.removeFromTop(channelButtonSize);
        title.setBounds(line.removeFromLeft(std::min(202, std::max(84, line.getWidth() - 264))));
        for (auto* button : {&normal, &narrow, &overview})
        {
            button->setBounds(line.removeFromLeft(channelButtonSize));
            line.removeFromLeft(channelButtonGap);
        }
        line.removeFromLeft(gap - channelButtonGap);
        if (close.isVisible())
        {
            close.setBounds(line.removeFromRight(channelButtonSize));
            line.removeFromRight(channelButtonGap);
        }
        (dock.isVisible() ? dock : detach).setBounds(line.removeFromRight(channelButtonSize));
        line.removeFromRight(gap);
        for (auto* button : {&output, &cues, &matrix, &inlineInserts})
        {
            button->setBounds(line.removeFromRight(channelButtonSize));
            line.removeFromRight(channelButtonGap);
        }
        extended.setBounds(line.removeFromRight(channelButtonSize));
        line.removeFromRight(channelButtonGap);
        line.removeFromRight(gap - channelButtonGap);
        directions.setBounds(line.removeFromRight(std::min(180, line.getWidth())));
        const int count = static_cast<int>(jumps.size());
        const int span = count * ConsoleLayout::buttonPitch - channelButtonGap
                       + ((count - 1) / 8) * (gap - channelButtonGap);
        const bool fits = span <= line.getWidth() - gap;
        auto jumpArea = line.withSizeKeepingCentre(span, channelButtonSize);
        for (int i = 0; i < count; ++i)
        {
            auto& jump = jumps[static_cast<size_t>(i)];
            jump->setVisible(fits);
            if (!fits) continue;
            jump->setBounds(jumpArea.removeFromLeft(channelButtonSize));
            jumpArea.removeFromLeft((i + 1) % 8 == 0 ? gap : channelButtonGap);
        }
        area.removeFromTop(gap);
        const int available = area.getWidth() - gap - ConsoleChannel::minimumWidth -
                              (eq ? EqualizerView::minimumWidth + gap : 0);
        const auto masterColumn = area.removeFromRight(std::min(masterDividerGrip.current,
            std::max(ConsoleChannel::minimumWidth, available)));
        masterDividerGrip.setBounds(area.removeFromRight(gap));
        if (eq)
        {
            eq->setBounds(area.removeFromRight(std::min(EqualizerView::preferredWidth,
                std::max(EqualizerView::minimumWidth, area.getWidth() - ConsoleChannel::minimumWidth - gap))));
            area.removeFromRight(gap);
        }
        viewport.setBounds(area);
        const bool slim = mode != ConsoleMode::normal;
        constexpr int pitch = ConsoleLayout::narrowWidth + gap;
        const bool wrap = mode == ConsoleMode::overview && count * pitch - gap > area.getWidth()
                       && area.getHeight() >= 2 * 294 + gap + viewport.getScrollBarThickness();
        const auto columns = wrap ? (count + 1) / 2 : count;
        int fullWidth = 0;
        if (slim) fullWidth = std::max(0, columns * pitch - gap);
        else for (const auto& grip : dividers) fullWidth += grip->current + gap;
        const auto height = area.getHeight() - (fullWidth > area.getWidth() ? viewport.getScrollBarThickness() : 0);
        bank.setSize(fullWidth, height);
        const int rowHeight = wrap ? (height - gap) / 2 : height;
        int x = 0;
        for (size_t i = 0; i < channels.size(); ++i)
        {
            auto& grip = *dividers[i];
            const bool lower = static_cast<int>(i) >= columns;
            if (static_cast<int>(i) == columns) x = 0;
            const int channelWidth = slim ? ConsoleLayout::narrowWidth : grip.current;
            channels[i]->setBounds(x, lower ? rowHeight + gap : 0, channelWidth,
                                   lower ? height - rowHeight - gap : rowHeight);
            x += channelWidth;
            grip.setVisible(!slim);
            grip.setBounds(x, 0, gap, height);
            x += gap;
        }
        if (master) master->setBounds(masterColumn.withHeight(height));
        updateRange(viewport.getViewArea());
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(mixerBackgroundColour());
        if (!channels.empty()) return;
        g.setColour(secondary);
        g.setFont(juce::FontOptions(15.0f));
        g.drawFittedText(tr("Add a track from the Track menu or drop an audio file here."),
                         viewport.getBounds().reduced(leftPanelPadding), juce::Justification::centred, 2);
    }

    void toggleEq(int index)
    {
        const auto next = index < 0 ? juce::Uuid::null() : trackIds[static_cast<size_t>(index)];
        if (eq && eqId == next) return closeEq();
        mixer.channelSelected(index);
        eqId = next;
        eq = std::make_unique<EqualizerView>(index < 0);
        eq->setCloseAction([this] { closeEq(); });
        eq->changed = [this](const GraphicEq& value, bool first) {
            mixer.equalizerChanged(eqId.isNull() ? std::optional<juce::Uuid>{} : eqId, value, first);
        };
        addAndMakeVisible(*eq);
        resized();
        refresh();
        reveal(index);
    }

    void clearChannels()
    {
        eq.reset();
        jumps.clear();
        dividers.clear();
        channels.clear();
        trackIds.clear();
        selection.reset();
        master.reset();
    }

    void closeEq()
    {
        eq.reset();
        if (master) master->showEq(false);
        for (auto& channel : channels) channel->showEq(false);
        resized();
    }

    void reveal(int index)
    {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(channels.size()))) return;
        const auto bounds = channels[static_cast<size_t>(index)]->getBounds();
        const auto visible = viewport.getViewArea();
        if (bounds.getX() < visible.getX()) viewport.setViewPosition(bounds.getX(), 0);
        else if (bounds.getRight() > visible.getRight()) viewport.setViewPosition(bounds.getRight() - visible.getWidth(), 0);
    }

    void update(const Arrangement& project, bool taking, std::optional<int> selected, bool writing)
    {
        const auto count = project.tracks.size();
        const bool rebuild = !master || channels.size() != count;
        if (!master)
        {
            master = makeChannel(-1);
            addAndMakeVisible(*master);
        }
        while (channels.size() > count)
        {
            jumps.pop_back();
            dividers.pop_back();
            channels.pop_back();
        }
        while (channels.size() < count)
        {
            channels.push_back(makeChannel(static_cast<int>(channels.size())));
            bank.addAndMakeVisible(*channels.back());
            auto grip = std::make_unique<ConsoleDivider>();
            grip->changed = [this, slot = channels.size() - 1] {
                customWidths[trackIds[slot]] = dividers[slot]->current;
                resized();
            };
            grip->setComponentID("console-divider-" + juce::String(static_cast<int>(channels.size() - 1)));
            bank.addAndMakeVisible(*grip);
            dividers.push_back(std::move(grip));
            const auto index = static_cast<int>(channels.size()) - 1;
            auto jump = std::make_unique<ConsoleJump>(index);
            jump->onClick = [this, index] {
                reveal(index);
                mixer.channelSelected(index);
            };
            addChildComponent(*jump);
            jumps.push_back(std::move(jump));
        }
        trackIds.resize(count, juce::Uuid::null());
        bool layoutChanged = rebuild;
        directions.setColour(juce::Label::textColourId, secondary);
        title.setColour(juce::Label::textColourId, text);
        for (auto* button : {&matrix, &cues, &output}) button->setEnabled(!taking);
        bool found = false;
        const auto sync = [&](ConsoleChannel& channel, const Track& track, int index) {
            const bool active = selected == index;
            channel.update(track, project, taking, active, writing);
            const auto id = index < 0 ? juce::Uuid::null() : track.id;
            if (active) directions.setText(index < 0 ? tr("Master") : track.name, juce::dontSendNotification);
            channel.showEq(eq && id == eqId);
            if (eq && id == eqId)
            {
                found = true;
                eq->update(track.name + " EQ", track.mix, !taking && !track.frozen);
                eq->setSelected(active);
            }
        };
        if (!selected) directions.setText({}, juce::dontSendNotification);
        for (size_t i = 0; i < count; ++i)
        {
            if (trackIds[i] != project.tracks[i].id)
            {
                trackIds[i] = project.tracks[i].id;
                const auto saved = customWidths.find(trackIds[i]);
                dividers[i]->current = saved != customWidths.end() ? saved->second : ConsoleChannel::width;
                layoutChanged = true;
            }
            jumps[i]->sync(project.tracks[i], selected == static_cast<int>(i));
            sync(*channels[i], project.tracks[i], static_cast<int>(i));
        }
        if (layoutChanged) resized();
        sync(*master, project.master, -1);
        if (eq && !found) closeEq();
        if ((selection != selected || rebuild) && selected) reveal(*selected);
        selection = selected;
        if (rebuild) repaint();
    }

    void showFaders(int index, const MixSettings& mix)
    {
        if (index == -1 && master) master->showFaders(mix);
        else if (juce::isPositiveAndBelow(index, static_cast<int>(channels.size())))
            channels[static_cast<size_t>(index)]->showFaders(mix);
    }

    void meters(const Meters& values)
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (!master || values.tracks.size() != channels.size()) return;
        master->updateMeters(values.master, now);
        const auto visible = viewport.getViewArea();
        for (size_t i = 0; i < channels.size(); ++i)
            if (visible.intersects(channels[i]->getBounds())) channels[i]->updateMeters(values.tracks[i], now);
    }

    ConsoleModeButton normal {ConsoleMode::normal, "Normal channels"},
                      narrow {ConsoleMode::narrow, "Narrow channels"},
                      overview {ConsoleMode::overview, "Mixer overview"};
    ExtendedControlsButton extended;
    TrackIcon inlineInserts {TrackIcon::Kind::showRows, "Inserts", "VST3 inserts"},
              dock {TrackIcon::Kind::compactRows, "Dock console in main window", "Dock console in main window"},
              detach {TrackIcon::Kind::expandRows, "Open console in separate window", "Open console in separate window"},
              close {TrackIcon::Kind::remove, "Close", "Close"};
   #if defined(UDAW_ENABLE_TESTS)
    bool testInsertRows(int expected) const
    {
        if (master->visibleInsertRows() != expected) return false;
        const auto y = master->findChildWithID("console-reverb")->getY();
        for (const auto& channel : channels)
            if (channel->visibleInsertRows() != expected || channel->findChildWithID("console-reverb")->getY() != y)
                return false;
        return true;
    }
    bool testScrollSecondChannel()
    {
        if (channels.size() < 2) return false;
        auto& target = *channels[1];
        auto* bar = dynamic_cast<juce::ScrollBar*>(target.findChildWithID("console-slot-scroll"));
        auto* first = target.findChildWithID("console-slot-0");
        auto* neighbour = channels[0]->findChildWithID("console-slot-0");
        if (!bar || !bar->isVisible() || !first || !neighbour || !first->isVisible()) return false;
        const auto now = juce::Time::getCurrentTime();
        const auto point = first->getLocalBounds().getCentre().toFloat();
        juce::MouseWheelDetails wheel {};
        wheel.deltaY = -1.0f;
        first->mouseWheelMove(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, {},
            0, 0, 0, 0, 0, first, first, now, point, now, 1, false), wheel);
        bar->handleUpdateNowIfNeeded();
        auto* last = target.findChildWithID("console-slot-5");
        return last && last->isVisible() && !first->isVisible() && neighbour->isVisible();
    }

    bool testShortInsertDrag()
    {
        if (channels.size() < 2) return false;
        auto& channel = *channels[1];
        auto* bar = dynamic_cast<juce::ScrollBar*>(channel.findChildWithID("console-slot-scroll"));
        if (!bar || !bar->isVisible() || bar->getBoundsInParent().getHeight() != channelButtonSize) return false;
        bar->setCurrentRangeStart(0, juce::sendNotificationSync);
        const auto bounds = bar->getBoundsInParent();
        const auto start = juce::Point<int>(bounds.getCentreX(), bounds.getY() + 2);
        const auto event = [&](int dy) {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
                start.translated(0, dy).toFloat(), juce::ModifierKeys::leftButtonModifier,
                0, 0, 0, 0, 0, &channel, &channel, now, start.toFloat(), now, 1, dy != 0).getEventRelativeTo(bar);
        };
        bar->mouseDown(event(0));
        bar->mouseDrag(event(16));
        bar->mouseUp(event(16));
        bar->handleUpdateNowIfNeeded();
        auto* finalRow = channel.findChildWithID("console-slot-6");
        return finalRow && finalRow->isVisible() && channels.front()->findChildWithID("console-slot-0")->isVisible();
    }

    bool testBank(ConsoleMode expected, int rows)
    {
        if (channels.size() != 64 || mode != expected || !master || master->slim() ||
            master->getRight() != getWidth() - leftPanelPadding || !jumps.back()->isVisible()) return false;
        const auto columns = 64 / rows;
        const auto visible = viewport.getViewArea();
        if (selection && *selection == 63 && !visible.contains(channels.back()->getBounds())) return false;
        if (mode == ConsoleMode::overview && master->getX() - viewport.getX() -
            channels.back()->getRight() != leftPanelPadding) return false;
        for (int i = 0; i < 64; ++i)
        {
            auto& channel = *channels[static_cast<size_t>(i)];
            auto* strip = channel.findChildWithID("console-strip");
            auto* fader = strip ? strip->findChildWithID("console-gain") : nullptr;
            auto* pan = strip ? strip->findChildWithID("console-pan") : nullptr;
            if (!pan || pan->getHeight() != 36 || !fader || fader->getHeight() < 60 ||
                channel.slim() != (mode != ConsoleMode::normal)) return false;
            if (mode == ConsoleMode::overview &&
                (!visible.contains(channel.getBounds()) || channel.visibleInsertRows() ||
                 channel.hasExtendedControls() || channel.findChildWithID("console-delay")->isVisible())) return false;
            if (i % columns && channel.getX() - channels[static_cast<size_t>(i - 1)]->getRight() != leftPanelPadding) return false;
            if (i >= columns && channel.getY() - channels[static_cast<size_t>(i - columns)]->getBottom() != leftPanelPadding) return false;
        }
        return true;
    }

    bool testShortBank()
    {
        if (channels.empty() || !channels.front()->slim()) return false;
        auto& channel = *channels.front();
        auto* strip = channel.findChildWithID("console-strip");
        auto* fader = strip ? strip->findChildWithID("console-gain") : nullptr;
        auto* rack = channel.findChildWithID("console-inserts");
        if (!fader || fader->getHeight() < 56 || !rack || !rack->isVisible() ||
            channel.visibleInsertRows() != 0 || viewport.getViewArea().contains(channels.back()->getBounds()))
            return false;
        reveal(static_cast<int>(channels.size()) - 1);
        return viewport.getViewArea().contains(channels.back()->getBounds());
    }

    bool testChannelWidths()
    {
        if (channels.empty()) return false;
        auto& grip = *dividers.front();
        const auto check = [&](int target) {
            return channels.front()->getWidth() == target && grip.getX() == target &&
                (channels.size() < 2 || channels[1]->getX() == target + leftPanelPadding);
        };
        grip.resizeTo(10);
        if (!check(ConsoleChannel::minimumWidth)) return false;
        grip.resizeTo(400);
        if (!check(ConsoleChannel::maximumWidth)) return false;
        grip.resizeTo(grip.defaultWidth);
        return check(ConsoleChannel::width);
    }
   #endif
    std::function<void(int)> command;
    std::function<void()> refresh;
    std::function<void(ConsoleChannel&, int)> connect;
    std::unique_ptr<EqualizerView> eq;
    juce::Uuid eqId = juce::Uuid::null();

private:
    void updateRange(juce::Rectangle<int> visible)
    {
        for (size_t i = 0; i < jumps.size(); ++i)
            jumps[i]->showRange(visible.intersects(channels[i]->getBounds()));
    }

    void chooseMode(ConsoleMode next)
    {
        if (mode == next) return;
        // Normal and slim layouts remember independent Master widths.
        if ((mode == ConsoleMode::normal) != (next == ConsoleMode::normal))
        {
            std::swap(otherMasterWidth, masterDividerGrip.current);
            masterDividerGrip.defaultWidth = next == ConsoleMode::normal ? ConsoleChannel::width : narrowMasterWidth;
        }
        mode = next;
        for (auto* button : {&normal, &narrow, &overview})
            button->setToggleState(button->mode == mode, juce::dontSendNotification);
        for (auto& channel : channels) applySections(*channel);
        resized();
        if (selection) reveal(*selection);
    }

    void applySections(ConsoleChannel& channel) const
    {
        channel.setSections(inlineInserts.getToggleState(), extended.getToggleState(), mode);
    }

    std::unique_ptr<ConsoleChannel> makeChannel(int index)
    {
        auto channel = std::make_unique<ConsoleChannel>(index, mixer);
        applySections(*channel);
        channel->expand = [this](int i) { chooseMode(ConsoleMode::normal); reveal(i); };
        channel->openEq = [this](int i) { toggleEq(i); };
        connect(*channel, index);
        return channel;
    }
    ConsoleMode mode = ConsoleMode::normal;
    std::vector<std::unique_ptr<ConsoleJump>> jumps;
    MixerView& mixer;
    juce::Label title, directions;
    TrackIcon matrix {TrackIcon::Kind::drumView, "Routing matrix", "Routing matrix"},
              cues {TrackIcon::Kind::monitor, "Monitor and cue mixes...", "Monitor and cue mixes..."},
              output {TrackIcon::Kind::settings, "Output control...", "Output control..."};
    juce::Component bank;
    ScrollView viewport;
    std::vector<std::unique_ptr<ConsoleChannel>> channels;
    std::vector<juce::Uuid> trackIds;
    std::map<juce::Uuid, int> customWidths;
    std::vector<std::unique_ptr<ConsoleDivider>> dividers;
    ConsoleDivider masterDividerGrip {true};
    static constexpr int narrowMasterWidth = 104;
    int otherMasterWidth = narrowMasterWidth;
    std::unique_ptr<ConsoleChannel> master;
    std::optional<int> selection;
};

// A shared vertical viewport keeps the Master aligned with the bank on short
// displays. Horizontal scrolling remains confined to the track channels.
class ConsolePane final : public juce::Viewport
{
public:
    explicit ConsolePane(MixerView& mixer) : desk(mixer)
    {
        setScrollBarsShown(true, false);
        setViewedComponent(&desk, false);
    }

    void resized() override
    {
        constexpr int minHeight = ConsoleChannel::minimumHeight + 4 * leftPanelPadding + channelButtonSize;
        const int scroll = getHeight() < minHeight ? getScrollBarThickness() : 0;
        desk.setSize(std::max(0, getWidth() - scroll), std::max(minHeight, getHeight()));
        juce::Viewport::resized();
    }

    Desk desk;
};

class ConsoleWindow final : public juce::DocumentWindow
{
public:
    ConsoleWindow(Editor& editor, MixerView& mixer)
        : DocumentWindow(tr("Mixing Console"), panel, allButtons, true), pane(mixer), owner(editor)
    {
        setUsingNativeTitleBar(true);
        setResizable(true, false);
        setResizeLimits(560, 420, 8192, 8192);
        const auto space = editor.getParentMonitorArea().reduced(24);
        centreAroundComponent(&editor, std::min(1440, space.getWidth()), std::min(860, space.getHeight()));
        pane.desk.dock.onClick = [this] { show(true); };
        pane.desk.detach.onClick = [this] { show(false); };
        pane.desk.close.onClick = [this] { closeButtonPressed(); };
    }

    ~ConsoleWindow() override { clearContentComponent(); }

    void show(bool integrate)
    {
        integrated = integrate;
        pane.desk.dock.setVisible(!integrated);
        pane.desk.detach.setVisible(integrated);
        pane.desk.close.setVisible(integrated);
        pane.desk.resized();
        if (integrated)
        {
            clearContentComponent();
            setVisible(false);
            pane.setAlwaysOnTop(true);
            owner.addAndMakeVisible(pane);
            owner.resized();
            owner.grabKeyboardFocus();
        }
        else
        {
            owner.removeChildComponent(&pane);
            pane.setAlwaysOnTop(false);
            setContentNonOwned(&pane, false);
            setVisible(true);
            toFront(true);
        }
        onViewChanged();
    }

    std::function<void()> onViewChanged;
    bool inMainWindow() const { return pane.getParentComponent() == &owner; }

    void closeButtonPressed() override
    {
        if (inMainWindow()) owner.removeChildComponent(&pane);
        setVisible(false);
        pane.desk.clearChannels();
        onViewChanged();
        owner.grabKeyboardFocus();
    }

    ConsolePane pane;
    bool integrated = false;

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey) { closeButtonPressed(); return true; }
        if (key == juce::KeyPress::spaceKey || key.getModifiers().isCommandDown())
            return owner.keyPressed(key);
        return juce::DocumentWindow::keyPressed(key);
    }
private:
    Editor& owner;
};

Desk& surface(juce::DocumentWindow& window)
{
    return static_cast<ConsoleWindow&>(window).pane.desk;
}
}

bool consoleIsOpen(const std::unique_ptr<juce::DocumentWindow>& window)
{
    return window && (window->isVisible() || static_cast<ConsoleWindow&>(*window).inMainWindow());
}

void layoutIntegratedConsole(const std::unique_ptr<juce::DocumentWindow>& window, juce::Rectangle<int> area)
{
    if (window && static_cast<ConsoleWindow&>(*window).inMainWindow())
        static_cast<ConsoleWindow&>(*window).pane.setBounds(area);
}

void Editor::updateConsoleButtons()
{
    const bool docked = consoleWindow && static_cast<ConsoleWindow&>(*consoleWindow).inMainWindow();
    consoleButton.setToggleState(consoleIsOpen(consoleWindow), juce::dontSendNotification);
    mixerButton.setEnabled(!docked);
    museButton.setEnabled(!docked);
}

void Editor::toggleMixingConsole()
{
    if (consoleIsOpen(consoleWindow)) return consoleWindow->closeButtonPressed();
    if (!consoleWindow)
    {
        auto window = std::make_unique<ConsoleWindow>(*this, mixerView);
        window->onViewChanged = [this] { updateConsoleButtons(); };
        auto* desk = &window->pane.desk;
        desk->command = [this](int command) { if (enabledCommand(command)) runCommand(command); };
        desk->refresh = [this] { updateMixer(session.arrangement(), session.hasRecording()); };
        desk->connect = [this](ConsoleChannel& channel, int index) {
            connectInsertRack(channel.inserts, index);
            channel.addInsert = [this](int slot, juce::Button& anchor) { chooseTrackInsert(slot, anchor); };
            channel.openSettings = [this](int slot) { selectMixerChannel(slot); showTrackSettings(slot); };
            channel.sendLevel = [this](int slot, bool echo, float value, bool first) {
                const auto project = session.arrangement();
                if (session.hasRecording() || (slot >= 0 && !juce::isPositiveAndBelow(slot, project.tracks.size()))) return;
                const auto& track = slot < 0 ? project.master : project.tracks[static_cast<size_t>(slot)];
                if (track.frozen) return;
                auto mix = track.mix;
                if (slot < 0) (echo ? mix.sharedDelayReturn : mix.sharedReverbReturn) = value;
                else (echo ? mix.sharedDelaySend : mix.sharedReverbSend) = value;
                mixerView.changed(slot, mix, first);
            };
            channel.chooseOutput = [this](int slot, juce::Button& anchor) {
                if (session.hasRecording()) return;
                if (slot < 0) { runCommand(viewOutputControl); return; }
                const auto project = session.arrangement();
                if (!juce::isPositiveAndBelow(slot, project.tracks.size())) return;
                const auto& track = project.tracks[static_cast<size_t>(slot)];
                juce::PopupMenu menu;
                std::vector<juce::Uuid> ids {juce::Uuid::null()};
                menu.addItem(1, tr("Master"), true, track.outputGroup.isNull());
                for (const auto& group : project.tracks)
                    if (group.isGroup)
                    {
                        ids.push_back(group.id);
                        menu.addItem(static_cast<int>(ids.size()), group.name, true, group.id == track.outputGroup);
                    }
                menu.addSeparator();
                menu.addItem(10000, tr("Routing matrix"));
                menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
                    [safe = juce::Component::SafePointer<Editor>(this), source = track.id, ids = std::move(ids)](int choice) {
                        auto* editor = safe.getComponent();
                        if (!editor || !choice || editor->session.hasRecording()) return;
                        if (choice == 10000) { editor->runCommand(viewRoutingMatrix); return; }
                        if (juce::isPositiveAndBelow(choice - 1, ids.size()) &&
                            editor->session.setTrackOutput(source, ids[static_cast<size_t>(choice - 1)]))
                            editor->midiEdited();
                    });
            };
        };
        consoleWindow = std::move(window);
    }
    auto& host = static_cast<ConsoleWindow&>(*consoleWindow);
    host.show(host.integrated);
    toast.toFront(false);
    fileToast.toFront(false);
    updateMixer(session.arrangement(), session.hasRecording());
}

void Editor::refreshConsole(const Arrangement& project, bool taking, std::optional<int> selection)
{
    consoleWindow->setName(tr("Mixing Console"));
    surface(*consoleWindow).update(project, taking, selection, session.faderWriteEnabled());
}

void Editor::syncConsoleFaders(int index, const MixSettings& mix)
{
    if (consoleIsOpen(consoleWindow)) surface(*consoleWindow).showFaders(index, mix);
}

void Editor::updateConsoleMeters(const Meters& levels)
{
    surface(*consoleWindow).meters(levels);
}

EqualizerView* Editor::consoleSpectrum(juce::Uuid& id) const
{
    if (!consoleIsOpen(consoleWindow)) return nullptr;
    auto& desk = surface(*consoleWindow);
    id = desk.eqId;
    return desk.eq && desk.eq->wantsSpectrum() ? desk.eq.get() : nullptr;
}

#if defined(UDAW_ENABLE_TESTS)
bool testConsoleStress()
{
    return consoleStress::run<Desk>();
}

// Exercise the new shortcuts without opening a real editor or changing a project.
static bool testNarrowConsoleSlots(const juce::String& path)
{
    constexpr auto scheme = static_cast<size_t>(AppPreferences::ColourScheme::studioSand);
    const juce::ScopedValueSetter palette(interfaceColours, colourPalettes[scheme]);
    MixerView mixer;
    int selected = -2, target = -2;
    mixer.channelSelected = [&](int channel) { selected = channel; };
    juce::Component bank;
    ConsoleChannel channel(0, mixer), master(-1, mixer);
    constexpr int width = ConsoleChannel::minimumWidth;
    bank.setSize(2 * width + 3 * leftPanelPadding, ConsoleChannel::minimumHeight + 2 * leftPanelPadding);
    bank.addAndMakeVisible(channel);
    bank.addAndMakeVisible(master);
    channel.setBounds(leftPanelPadding, leftPanelPadding, width, ConsoleChannel::minimumHeight);
    master.setBounds(channel.getRight() + leftPanelPadding, leftPanelPadding, width, channel.getHeight());
    Arrangement example;
    auto& track = example.tracks.emplace_back();
    track.name = "Bass";
    track.plugins.emplace_back().name = "uDAW Compressor";
    track.mix.sharedReverbSend = 0.4f;
    example.master.plugins.emplace_back().name = "Limiter";
    example.master.plugins.front().bypassed = true;
    channel.update(track, example, false, true, false);
    master.update(example.master, example, false, false, false);
    auto* first = dynamic_cast<juce::Button*>(channel.findChildWithID("console-slot-0"));
    auto* add = dynamic_cast<juce::Button*>(channel.findChildWithID("console-slot-1"));
    auto* power = dynamic_cast<juce::Button*>(channel.findChildWithID("console-bypass-0"));
    auto* send = dynamic_cast<juce::Slider*>(channel.findChildWithID("console-reverb"));
    if (!first || !add || !power || !send || first->getWidth() != 41 || add->getWidth() != 62 ||
        first->getTitle() != "uDAW Compressor" || send->getValue() != 40) return false;
    channel.addInsert = [&](int owner, juce::Button& anchor) { if (&anchor == add) target = owner; };
    add->onClick();
    if (selected != 0 || target != 0) return false;
    InsertAction action {};
    channel.inserts.list.requested = [&](int slot, InsertAction request) { target = slot; action = request; };
    first->onClick();
    if (target != 0 || action != InsertAction::load) return false;
    power->onClick();
    if (target != 0 || action != InsertAction::bypass) return false;
    if (juce::File::isAbsolutePath(path))
    {
        auto stream = juce::File(path).getSiblingFile("Console-narrow-light.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(bank.createComponentSnapshot(bank.getLocalBounds()), *stream))
            return false;
    }
    channel.setSections(true, true);
    master.setSections(true, true);
    auto* controls = channel.findChildWithID("console-strip");
    if (!controls) return false;
    const auto dial = [&](const char* id) { return dynamic_cast<juce::Slider*>(controls->findChildWithID(id)); };
    auto* tone = dial("console-tone");
    auto* compression = dial("console-compression");
    auto* room = dial("console-room");
    if (!tone || !compression || !room || !tone->isVisible() || !compression->isVisible() || !room->isVisible())
        return false;
    MixSettings edited;
    mixer.changed = [&](int owner, const MixSettings& settings, bool firstChange) {
        if (owner == 0 && firstChange) edited = settings;
    };
    tone->setValue(3.0, juce::sendNotificationSync);
    compression->setValue(50.0, juce::sendNotificationSync);
    room->setValue(25.0, juce::sendNotificationSync);
    if (edited.eq != 3.0f || edited.compression != 0.5f || edited.reverb != 0.25f ||
        edited.sharedReverbSend != track.mix.sharedReverbSend) return false;
    if (juce::File::isAbsolutePath(path))
    {
        auto stream = juce::File(path).getSiblingFile("Extended-light.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(bank.createComponentSnapshot(bank.getLocalBounds()), *stream))
            return false;
    }
    channel.setBounds(leftPanelPadding, leftPanelPadding, ConsoleLayout::narrowWidth, 600);
    channel.setSections(true, true, ConsoleMode::narrow);
    if (power->isVisible() || !first->isVisible() || !send->isVisible()) return false;
    channel.setSections(true, true, ConsoleMode::overview);
    if (first->isVisible() || tone->isVisible() || send->isVisible()) return false;
    if (juce::File::isAbsolutePath(path))
    {
        auto stream = juce::File(path).getSiblingFile("Overview-light.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(channel.createComponentSnapshot(channel.getLocalBounds()), *stream))
            return false;
    }
    int expandedIndex = -1;
    channel.expand = [&](int owner) { expandedIndex = owner; };
    const auto now = juce::Time::getCurrentTime();
    controls->mouseDoubleClick(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
        {32.0f, 24.0f}, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0,
        controls, controls, now, {32.0f, 24.0f}, now, 2, false));
    if (expandedIndex != 0) return false;
    channel.setSize(width, ConsoleChannel::minimumHeight);
    channel.setSections(true, true);
    if (!power->isVisible() || !tone->isVisible() || !send->isVisible()) return false;
    bool changed = false;
    channel.sendLevel = [&](int owner, bool echo, float level, bool start) {
        changed = owner == 0 && !echo && level == 0.75f && start;
    };
    send->setValue(75, juce::sendNotificationSync);
    track.frozen = true;
    channel.update(track, example, false, true, false);
    return changed && !tone->isEnabled() && !compression->isEnabled() && !room->isEnabled() && !add->isEnabled() && !first->isEnabled() && !power->isEnabled() && !send->isEnabled();
}

bool Editor::testMixingConsole()
{
    const auto wasOpen = mixerOpen;
    const auto museWasOpen = museButton.getToggleState();
    const auto controlsMatch = [&](bool open, bool docked) {
        return consoleButton.isEnabled() && consoleButton.getToggleState() == open &&
               mixerButton.isEnabled() == !docked && museButton.isEnabled() == !docked &&
               mixerButton.getToggleState() == wasOpen && museButton.getToggleState() == museWasOpen;
    };
    const auto captureButtons = [&](const char* name) {
        const auto target = juce::SystemStats::getEnvironmentVariable("UDAW_CONSOLE_SCREENSHOT", {});
        if (target.isEmpty()) return true;
        const auto folder = juce::File(target).getSiblingFile("transport");
        if (folder.createDirectory().failed()) return false;
        auto file = folder.getChildFile(name).createOutputStream();
        const auto bounds = saveButton.getBounds().getUnion(autoLooperButton.getBounds()).expanded(leftPanelPadding);
        return file && file->setPosition(0) && file->truncate().wasOk() &&
               juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(bounds), *file);
    };
    if (!controlsMatch(false, false) || !captureButtons("closed.png")) return false;
    consoleButton.onClick();
    const juce::ScopeGuard cleanup{[this] { consoleWindow.reset(); updateConsoleButtons(); }};
    if (!controlsMatch(true, false) || !captureButtons("floating.png")) return false;
    if (!checkedCommand(viewMixingConsole) || !consoleWindow || consoleWindow->isCurrentlyModal()) return false;
    const auto selectedMaster = masterSelected;
    const auto oldTrack = timeline.selectedTrack;
    auto& desk = surface(*consoleWindow);
    auto* master = dynamic_cast<ConsoleChannel*>(desk.findChildWithID("console-channel--1"));
    if (!master || master->getRight() != desk.getWidth() - leftPanelPadding || master->inserts.add.getWidth() != 20) return false;
    const auto slider = [&](const char* id) {
        return dynamic_cast<juce::Slider*>(master->findChildWithID(id));
    };
    auto* delay = slider("console-delay");
    auto* send = slider("console-reverb");
    auto* strip = master->findChildWithID("console-strip");
    auto* knob = strip ? dynamic_cast<juce::Slider*>(strip->findChildWithID("console-pan")) : nullptr;
    auto* gain = strip ? strip->findChildWithID("console-gain") : nullptr;
    auto* first = master->findChildWithID("console-slot-0");
    auto* second = master->findChildWithID("console-slot-1");
    if (!knob || !gain || !send || !delay || !first || !second ||
        knob->getWidth() != 36 || knob->getHeight() != 36 ||
        first->getHeight() != 20 ||
        send->getY() - first->getY() != master->visibleInsertRows() * 21 + 11 || delay->getY() - send->getBottom() != 1 ||
        delay->getHeight() != 20 || knob->getY() - delay->getBottom() != 12) return false;
    int dials = 0;
    bool labelled = false;
    for (auto* child : strip->getChildren())
    {
        if (auto* dial = dynamic_cast<juce::Slider*>(child); dial && dial->isVisible() && dial->isRotary()) ++dials;
        if (dynamic_cast<juce::Label*>(child) && child->isVisible() && child->getY() == knob->getBottom() &&
            child->getHeight() == 12 && child->getBounds().getCentreX() == knob->getBounds().getCentreX())
            labelled = true;
    }
    if (!labelled || dials != 1) return false;
    const auto expanded = gain->getBounds();
    const int insertSpace = master->visibleInsertRows() * 21 + 11;
    const bool secondVisible = second->isVisible();
    desk.inlineInserts.setToggleState(false, juce::sendNotificationSync);
    if (first->isVisible() || second->isVisible() || gain->getHeight() != expanded.getHeight() + insertSpace) return false;
    desk.inlineInserts.setToggleState(true, juce::sendNotificationSync);
    if (!first->isVisible() || second->isVisible() != secondVisible || gain->getBounds() != expanded) return false;
    const auto originalClock = clock.getBounds();
    const auto originalTimeline = timeline.getBounds();
    auto& host = static_cast<ConsoleWindow&>(*consoleWindow);
    const auto fits = [&] {
        auto bounds = getLocalBounds();
        bounds = appPreferences.transportAtBottom ? bounds.withBottom(transportEdge) : bounds.withY(transportEdge).withBottom(getHeight());
        return host.inMainWindow() && !host.isVisible() && checkedCommand(viewMixingConsole) &&
               host.pane.getBounds() == bounds && clock.getBounds() == originalClock && mixerOpen == wasOpen;
    };
    desk.dock.onClick();
    if (!controlsMatch(true, true) || !captureButtons("docked.png")) return false;
    if (!fits() || master->getBottom() > desk.getHeight() || host.pane.getVerticalScrollBar().isVisible())
    {
        std::fprintf(stderr, "Console dock layout failed at %d x %d (desk height %d)\n",
                     host.pane.getWidth(), host.pane.getHeight(), desk.getHeight());
        return false;
    }
    // The initial session may have no tracks. Exercise both sides of a divider
    // without inserting tracks into the user's project or its undo history.
    auto widthFixture = session.arrangement();
    widthFixture.tracks.resize(2);
    widthFixture.master.plugins.resize(3);
    widthFixture.master.plugins[0].name = "uDAW Gain";
    widthFixture.master.plugins[1].name = "Long display name";
    widthFixture.master.plugins[1].bypassed = true;
    desk.update(widthFixture, false, 0, false);
    auto* power = dynamic_cast<juce::Button*>(master->findChildWithID("console-bypass-1"));
    auto* slot = dynamic_cast<juce::Button*>(first);
    auto* rack = dynamic_cast<juce::Button*>(master->findChildWithID("console-inserts"));
    if (!slot || !power || !rack || rack->getButtonText() != "..." || slot->getButtonText() != "Gain" ||
        !power->isVisible() || !power->getToggleState() || power->getWidth() != 20 ||
        power->getX() - second->getRight() != 1 || power->getRight() != master->getWidth() - 13) return false;
    desk.update(widthFixture, true, 0, false);
    if (slot->isEnabled() || power->isEnabled() || send->isEnabled()) return false;
    desk.update(widthFixture, false, 0, false);
    if (!slot->isEnabled() || !power->isEnabled() || !send->isEnabled()) return false;
    // Scrolling the insert section must not shift any fader, send or other channel.
    const int capacity = master->visibleInsertRows();
    auto* scroll = dynamic_cast<juce::ScrollBar*>(master->findChildWithID("console-slot-scroll"));
    const auto fixedGain = gain->getBounds();
    const auto fixedSend = send->getBounds();
    const int startY = first->getY();
    if (!scroll || capacity != 4 || fixedGain.getHeight() != 179) return false;
    for (int count : {5, 6, PluginRuntime::maxSlots, 1})
    {
        widthFixture.master.plugins.resize(static_cast<size_t>(count));
        desk.update(widthFixture, false, 0, false);
        const int total = std::min(count + 1, PluginRuntime::maxSlots);
        if (!desk.testInsertRows(capacity) || scroll->isVisible() != (total > capacity)) return false;
        for (int offset = 0; offset <= std::max(0, total - capacity); ++offset)
        {
            if (scroll->isVisible()) scroll->setCurrentRangeStart(offset, juce::sendNotificationSync);
            for (int i = 0; i < PluginRuntime::maxSlots; ++i)
            {
                auto* item = master->findChildWithID("console-slot-" + juce::String(i));
                auto* bypass = master->findChildWithID("console-bypass-" + juce::String(i));
                const bool visible = i >= offset && i < offset + capacity && i < total;
                if ((item && item->isVisible()) != visible || (bypass && bypass->isVisible()) != (visible && i < count))
                    return false;
                if (visible && (item->getY() != startY + (i - offset) * 21 || item->getHeight() != 20)) return false;
            }
            if (gain->getBounds() != fixedGain || send->getBounds() != fixedSend) return false;
        }
    }
    widthFixture.tracks.front().plugins.resize(6);
    desk.update(widthFixture, false, 0, false);
    if (!desk.testInsertRows(capacity)) return false;
    desk.inlineInserts.setToggleState(false, juce::sendNotificationSync);
    if (!desk.testInsertRows(0)) return false;
    desk.inlineInserts.setToggleState(true, juce::sendNotificationSync);
    if (!desk.testInsertRows(capacity)) return false;
    if (!desk.testChannelWidths())
    {
        std::fprintf(stderr, "Console channel width limits or spacing failed\n");
        return false;
    }
    desk.refresh();
    auto* masterGrip = dynamic_cast<ConsoleDivider*>(desk.findChildWithID("master-width"));
    if (!masterGrip) return false;
    masterGrip->resizeTo(12);
    if (master->getWidth() != ConsoleChannel::minimumWidth || knob->getBounds().getCentreX() != master->getWidth() / 2)
        return false;
    masterGrip->resizeTo(masterGrip->defaultWidth);
    auto* rackButton = dynamic_cast<juce::Button*>(master->findChildWithID("console-inserts"));
    if (!rackButton || rackButton->getWidth() != channelButtonSize) return false;
    rackButton->onClick();
    auto* rackBox = master->inserts.findParentComponentOfClass<juce::CallOutBox>();
    if (!rackBox || !rackBox->isVisible() || !master->inserts.add.isShowing()) return false;
    rackBox->exitModalState(0);
    rackBox->setVisible(false);
    const auto before = session.arrangement().master.mix;
    if (desk.extended.getToggleState() || desk.extended.getWidth() != 20 || desk.extended.getHeight() != 20 ||
        desk.inlineInserts.getX() - desk.extended.getRight() != 1) return false;
    auto* room = dynamic_cast<juce::Slider*>(strip->findChildWithID("console-room"));
    if (!room || room->isVisible()) return false;
    desk.extended.setToggleState(true, juce::sendNotificationSync);
    if (!room->isVisible() || !master->hasExtendedControls() || session.arrangement().master.mix != before)
        return false;
    room->setValue(before.reverb > 0.5f ? 25 : 75, juce::sendNotificationSync);
    if (session.arrangement().master.mix.reverb == before.reverb ||
        !session.undo() || session.arrangement().master.mix != before) return false;
    updateControls();
    desk.extended.setToggleState(false, juce::sendNotificationSync);
    if (room->isVisible() || gain->getBounds() != fixedGain) return false;
    delay->setValue(before.sharedDelayReturn > 0.5f ? 30 : 90, juce::sendNotificationSync);
    if (session.arrangement().master.mix.sharedDelayReturn == before.sharedDelayReturn ||
        !session.undo() || session.arrangement().master.mix != before) return false;
    updateControls();
    desk.toggleEq(-1);
    if (!desk.eq || desk.eq->getRight() + leftPanelPadding != master->getX()) return false;
    desk.closeEq();
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_CONSOLE_SCREENSHOT", {});
    if (!testNarrowConsoleSlots(path))
    {
        std::fprintf(stderr, "Narrow console slot actions or send controls failed\n");
        return false;
    }
    if (juce::File::isAbsolutePath(path))
    {
        Arrangement fixture;
        fixture.master = session.arrangement().master;
        Meters levels;
        for (const auto* name : {"Kick", "Snare", "Drums", "Bass", "Rhythm", "Lead", "Keys", "Vocal", "Harmony", "Strings"})
        {
            auto& lane = fixture.tracks.emplace_back();
            lane.name = name;
            lane.isGroup = lane.name == "Drums";
            const auto i = static_cast<int>(fixture.tracks.size());
            lane.colourIndex = i;
            if (i % 4 != 0)
            {
                lane.plugins.emplace_back().name = i % 2 ? "uDAW EQ 32" : "Gate";
                if (i % 3 != 0) lane.plugins.emplace_back().name = i % 2 ? "Drive" : "Limiter";
                if (i == 2) lane.plugins.back().bypassed = true;
                if (i == 5) lane.plugins.emplace_back().name = "Gain";
            }
            lane.mix.pan = (i % 5 - 2) * 0.2f;
            lane.mix.gain = 0.92f - 0.09f * (i % 7);
            lane.mix.sharedDelaySend = (i % 4) * 0.11f;
            lane.mix.sharedReverbSend = (i % 3) * 0.18f;
            levels.tracks.push_back({{0.74f - 0.07f * (i % 7), 0.6f - 0.05f * (i % 6)}, true});
        }
        const auto effects = PluginRuntime::stockEffects();
        for (int count : {5, 6})
        {
            auto& channel = fixture.tracks[static_cast<size_t>(count - 5)];
            channel.plugins.clear();
            for (const auto effect : {5, 0, 4, 1, 2, 3})
            {
                const auto& description = effects[effect];
                PluginSlot plugin {description.name, description.createXml()->toString()};
                juce::String error;
                plugin.live = PluginRuntime::load(plugin, 48000, false, error);
                if (!plugin.live) return false;
                channel.plugins.push_back(std::move(plugin));
                if (static_cast<int>(channel.plugins.size()) == count) break;
            }
        }
        for (int i : {0, 1}) fixture.tracks[static_cast<size_t>(i)].outputGroup = fixture.tracks[2].id;
        levels.master = {{0.8f, 0.73f}, true};
        desk.update(fixture, false, 3, false);
        desk.meters(levels);
        const auto captureExtended = [&](const char* name, int rowCount, int faderHeight) {
            desk.extended.setToggleState(true, juce::sendNotificationSync);
            if (!desk.testInsertRows(rowCount) || gain->getHeight() != faderHeight) return false;
            int top = delay->getBottom() + leftPanelPadding;
            for (const auto* id : {"console-pan", "console-tone", "console-room", "console-compression"})
            {
                auto* control = strip->findChildWithID(id);
                if (!control || !control->isVisible() || control->getY() != top ||
                    control->getWidth() != 36 || control->getHeight() != 36 ||
                    control->getBounds().getCentreX() != master->getWidth() / 2) return false;
                top += 52;
            }
            auto stream = juce::File(path).getSiblingFile(name).createOutputStream();
            return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
                   juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), *stream);
        };
        auto pair = juce::File(path).getSiblingFile("Console-five-six.png").createOutputStream();
        const auto pairBounds = juce::Rectangle<int>(0, 0, 2 * ConsoleChannel::width + 3 * leftPanelPadding, desk.getHeight());
        if (!pair || !pair->setPosition(0) || pair->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(desk.createComponentSnapshot(pairBounds), *pair)) return false;
        auto integratedShot = juce::File(path).getSiblingFile("Console-integrated.png").createOutputStream();
        if (!integratedShot || !integratedShot->setPosition(0) || integratedShot->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), *integratedShot)) return false;
        if (!desk.testScrollSecondChannel()) return false;
        auto scrolled = juce::File(path).getSiblingFile("Console-scrolled.png").createOutputStream();
        if (!scrolled || !scrolled->setPosition(0) || scrolled->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(desk.createComponentSnapshot(pairBounds), *scrolled)) return false;
        if (!captureExtended("Extended-720p.png", 1, 86) || !desk.testShortInsertDrag())
        {
            std::fprintf(stderr, "Extended console short insert scroll failed\n");
            return false;
        }
        desk.extended.setToggleState(false, juce::sendNotificationSync);
        const auto oldBounds = getBounds();
        setSize(1920, 1080);
        desk.update(fixture, false, 3, false);
        desk.meters(levels);
        if (!desk.testInsertRows(10)) return false;
        auto wideShot = juce::File(path).getSiblingFile("Console-wide.png").createOutputStream();
        if (!wideShot || !wideShot->setPosition(0) || wideShot->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), *wideShot)) return false;
        if (!captureExtended("Extended-1080p.png", 7, 332)) return false;
        desk.extended.setToggleState(false, juce::sendNotificationSync);
        setSize(2560, 1440);
        for (const auto& plugin : fixture.tracks[0].plugins)
            fixture.tracks[1].plugins.push_back(plugin);
        fixture.tracks[1].plugins.push_back(fixture.tracks[0].plugins.front());
        desk.update(fixture, false, 3, false);
        desk.meters(levels);
        if (!desk.testInsertRows(PluginRuntime::maxSlots)) return false;
        auto tallShot = juce::File(path).getSiblingFile("Console-1440p.png").createOutputStream();
        if (!tallShot || !tallShot->setPosition(0) || tallShot->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), *tallShot)) return false;
        if (!captureExtended("Extended-1440p.png", 12, 587)) return false;
        {
            auto full = fixture;
            auto allLevels = levels;
            for (int i = 10; i < 64; ++i)
            {
                auto& channel = full.tracks.emplace_back();
                channel.name = juce::String("Track ") + juce::String(i + 1);
                channel.colourIndex = i / 8;
                channel.mix.pan = (i % 5 - 2) * 0.2f;
                channel.mix.gain = 1.0f - 0.05f * ((i * 7) % 17);
                if (i % 3) channel.plugins.emplace_back().name = "uDAW Gain";
                allLevels.tracks.push_back({{0.84f - (i % 7) * 0.12f, 0.80f - (i % 7) * 0.12f}, true});
            }
            desk.update(full, false, 3, false);
            const auto captureMode = [&](ConsoleMode mode, int rows, const char* filename) {
                desk.meters(allLevels);
                if (!desk.testBank(mode, rows)) return false;
                auto stream = juce::File(path).getSiblingFile(filename).createOutputStream();
                return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
                       juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), *stream);
            };
            if (!captureMode(ConsoleMode::normal, 1, "Normal-64.png")) return false;
            desk.narrow.onClick();
            if (!captureMode(ConsoleMode::narrow, 1, "Narrow-64.png")) return false;
            desk.overview.onClick();
            if (!captureMode(ConsoleMode::overview, 2, "Overview-64.png")) return false;
            desk.update(full, false, 63, false);
            desk.normal.onClick();
            if (!desk.testBank(ConsoleMode::normal, 1)) return false;
            desk.update(fixture, false, 3, false);
            desk.reveal(0);
        }
        desk.inlineInserts.setToggleState(false, juce::sendNotificationSync);
        if (!master->hasExtendedControls() || !desk.testInsertRows(0) || gain->getHeight() != 850) return false;
        desk.inlineInserts.setToggleState(true, juce::sendNotificationSync);
        if (gain->getHeight() != 587) return false;
        fixture.tracks[1].plugins.resize(6);
        setBounds(oldBounds);
        desk.detach.onClick();
        desk.update(fixture, false, 3, false);
        desk.meters(levels);
        if (!master->hasExtendedControls() || !room->isVisible()) return false;
        auto floating = juce::File(path).getSiblingFile("Extended-floating.png").createOutputStream();
        if (!floating || !floating->setPosition(0) || floating->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(desk.createComponentSnapshot(desk.getLocalBounds()), *floating))
            return false;
        const auto normalSize = host.getBounds();
        host.setSize(560, 420);
        if (!host.pane.getVerticalScrollBar().isVisible() || master->getRight() > desk.getWidth()) return false;
        host.pane.setViewPosition(0, desk.getHeight());
        if (host.pane.getViewArea().getBottom() < master->getBottom()) return false;
        if (gain->getHeight() < 60 || master->visibleInsertRows() < 1) return false;
        desk.narrow.onClick();
        auto* smallBank = desk.findChildWithID("console-jump-0");
        if (!smallBank || smallBank->isVisible() || !desk.testShortBank()) return false;
        desk.normal.onClick();
        desk.extended.setToggleState(false, juce::sendNotificationSync);
        host.setBounds(normalSize);
        host.pane.setViewPosition(0, 0);
        auto file = juce::File(path).createOutputStream();
        if (!file || !file->setPosition(0) || file->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(desk.createComponentSnapshot(desk.getLocalBounds()), *file)) return false;
    }
    if (host.inMainWindow()) desk.detach.onClick();
    if (host.inMainWindow() || !host.isVisible() || !checkedCommand(viewMixingConsole) || !controlsMatch(true, false)) return false;
    desk.dock.onClick();
    desk.close.onClick();
    if (timeline.getBounds() != originalTimeline || clock.getBounds() != originalClock) return false;
    if (!selectedMaster && oldTrack >= 0) selectMixerChannel(oldTrack);
    if (checkedCommand(viewMixingConsole) || !controlsMatch(false, false)) return false;
    runCommand(viewMixingConsole);
    if (!fits() || !controlsMatch(true, true)) return false;
    consoleButton.onClick();
    return !checkedCommand(viewMixingConsole) && controlsMatch(false, false);
}
#endif
}
