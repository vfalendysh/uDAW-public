#pragma once

#include "TimelineControls.h"
#include "AiCommand.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class AiChatWindow final : public juce::DocumentWindow
{
public:
    explicit AiChatWindow(const char* title = "AI Commands") : DocumentWindow(tr(title), panel, closeButton, true)
    {
        setUsingNativeTitleBar(true);
        setResizable(true, false);
        setResizeLimits(320, 320, 1600, 1600);
    }

    std::function<void()> onClose;
    void closeButtonPressed() override { setVisible(false); if (onClose) onClose(); }
};

class AiApiInspector final : public juce::Component
{
public:
    explicit AiApiInspector(const ai::ApiTrace& trace)
    {
        styleSettingsTabs(tabs);
        addAndMakeVisible(tabs);
        auto responseSummary = trace.httpStatus > 0 ? "HTTP " + juce::String(trace.httpStatus) : tr("No HTTP status");
        tabs.addTab(tr("Request"), panel, new Payload("Request JSON", "The payload sent to the AI provider.", trace.request), true);
        tabs.addTab(tr("Response"), panel, new Payload("Response JSON", responseSummary,
            trace.response.isNotEmpty() ? trace.response : tr("No response body was received.")), true);
        styleButton(close);
        setUiTitle(close, "Close");
        setUiCaption(close, "Close");
        close.onClick = [this] {
            if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
                window->closeButtonPressed();
        };
        addAndMakeVisible(close);
        setSize(760, 540);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        constexpr auto padding = SettingsPanel::padding;
        auto area = getLocalBounds().reduced(padding);
        close.setBounds(area.removeFromBottom(settingsFooterHeight).removeFromRight(settingsButtonWidth));
        tabs.setBounds(area.withTrimmedBottom(padding));
    }

private:
    class Payload final : public juce::Component
    {
    public:
        Payload(const char* heading, const juce::String& summary, const juce::String& body)
            : page(heading, summary.toRawUTF8(), TrackBadge::initial, 3)
        {
            juce::Path braces;
            braces.startNewSubPath(10, 3);
            braces.cubicTo(4, 3, 8, 9, 4, 12);
            braces.cubicTo(8, 15, 4, 21, 10, 21);
            braces.startNewSubPath(14, 3);
            braces.cubicTo(20, 3, 16, 9, 20, 12);
            braces.cubicTo(16, 15, 20, 21, 14, 21);
            juce::Path glyph;
            juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)
                .createStrokedPath(glyph, braces);
            page.setBadgeGlyph(std::move(glyph));
            addAndMakeVisible(page);
            page.addAndMakeVisible(section);
            section.addAndMakeVisible(editor);
            editor.setTitle(tr(heading));
            editor.setReadOnly(true);
            editor.setMultiLine(true, true);
            editor.setScrollbarsShown(true);
            editor.setIndents(SettingsPanel::padding, SettingsPanel::padding);
            editor.setColour(juce::TextEditor::backgroundColourId, background);
            editor.setColour(juce::TextEditor::textColourId, text);
            editor.setColour(juce::TextEditor::outlineColourId, grid);
            editor.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 14.0f, juce::Font::plain));
            const auto parsed = juce::JSON::parse(body);
            editor.setText(parsed.isObject() || parsed.isArray() ? juce::JSON::toString(parsed, false) : body, false);
            editor.setCaretPosition(0);
            page.layout = [this](juce::Rectangle<int> area) {
                section.setBounds(area);
                editor.setBounds(section.contentBounds());
            };
        }

        void resized() override { page.setBounds(getLocalBounds()); }

    private:
        SettingsPage page;
        SettingsPanel section{"Payload"};
        juce::TextEditor editor;
    };

    juce::TabbedComponent tabs{juce::TabbedButtonBar::TabsAtTop};
    juce::TextButton close{"Close"};
};

class AiChatDivider final : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int width = 8;

    AiChatDivider()
    {
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        setUiTitle(*this, "AI chat divider");
        setUiTooltip(*this, "Drag to resize chat. Double-click to reset.");
    }

    std::function<void(int)> resizeChat;
    std::function<void()> resetWidth;

    void mouseDown(const juce::MouseEvent&) override { start = getX(); repaint(); }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (resizeChat) resizeChat(start + event.getDistanceFromDragStartX());
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { if (resetWidth) resetWidth(); }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseUp(const juce::MouseEvent&) override { repaint(); }
    void paint(juce::Graphics& g) override
    {
        g.setColour(isMouseOverOrDragging() ? accent : grid.interpolatedWith(secondary, .32f));
        g.fillRect(getWidth() / 2 - 1, 0, 2, getHeight());
    }

private:
    int start = 0;
};

class AiChatView final : public juce::Component, private juce::Timer
{
public:
    AiChatView()
    {
        title.setFont(juce::FontOptions(16.0f, juce::Font::bold));
        for (auto* label : {&title, &selection, &previewTitle})
        {
            label->setBorderSize(juce::BorderSize<int>(0));
            label->setColour(juce::Label::textColourId, label == &title ? text : secondary);
            addAndMakeVisible(*label);
        }
        setUiCaption(title, "AI Commands");
        setUiCaption(previewTitle, "Review proposed edits");
        for (auto* editor : {&prompt, &preview})
        {
            editor->setColour(juce::TextEditor::backgroundColourId, background);
            editor->setColour(juce::TextEditor::textColourId, text);
            editor->setColour(juce::TextEditor::outlineColourId, grid);
            addAndMakeVisible(*editor);
        }
        preview.setMultiLine(true, true);
        preview.setReadOnly(true);
        preview.setScrollbarsShown(true);
        viewport.setViewedComponent(&messages, false);
        viewport.setScrollBarsShown(true, false);
        addAndMakeVisible(viewport);
        setUiTitle(prompt, "AI edit request");
        prompt.setInputRestrictions(1000);
        prompt.onReturnKey = [this] { submit(); };
        prompt.onTextChange = [this] { syncButtons(); };
        for (auto* button : {&apply, &cancel, &dock, &arrange})
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        addAndMakeVisible(send);
        setUiTitle(arrange, "Arrange");
        setUiTooltip(arrange, "Arrange the song with sections and track levels. Optionally type a direction first.");
        arrange.onClick = [this] { submit(true); };
        setUiCaption(autoApply, "Auto apply changes");
        setUiTitle(autoApply, "Auto apply changes");
        setUiTooltip(autoApply, "Apply new AI requests without asking for confirmation.");
        autoApply.setColour(juce::ToggleButton::textColourId, text);
        autoApply.setColour(juce::ToggleButton::tickColourId, accent);
        addAndMakeVisible(autoApply);
        dock.onClick = [this] { if (toggleDock) toggleDock(); };
        setFloating(false);
        send.onClick = [this] { submit(); };
        apply.onClick = [this] { if (applyEdit) applyEdit(); };
        cancel.onClick = [this] { if (cancelEdit) cancelEdit(); };
        localize();
        syncButtons();
    }

    void localize()
    {
        refreshUiTranslations(*this);
        prompt.setTextToShowWhenEmpty(tr("Ask uDAW to edit, e.g. 'Mute the guitars'"), secondary);
        redrawChat();
    }

    std::function<bool(const juce::String&, bool)> requestEdit;
    std::function<void()> applyEdit, cancelEdit, setup, toggleDock;

    bool autoApplyEnabled() const { return autoApply.getToggleState(); }
    juce::DocumentWindow* apiInspector() const { return traceWindow && traceWindow->isVisible() ? traceWindow.get() : nullptr; }

    void setDebugMode(bool enabled)
    {
        if (debugMode == enabled) return;
        debugMode = enabled;
        if (!enabled)
        {
            for (auto& turn : turns) turn.trace.reset();
            if (traceWindow) traceWindow->closeButtonPressed();
        }
        redrawChat();
    }

    void recordApiTrace(uint64_t id, std::optional<ai::ApiTrace> trace)
    {
        if (!debugMode || !trace) return;
        for (auto& turn : turns)
            if (turn.id == id)
            {
                turn.trace = std::move(trace);
                return;
            }
    }

    void setFloating(bool floating)
    {
        setUiCaption(dock, floating ? "Dock" : "Detach");
        setUiTooltip(dock, floating ? "Dock the chat in the project window." : "Open chat in a floating window.");
    }

    void setContext(const juce::String& selected, bool ready, bool recording, bool full, bool namingProject)
    {
        selection.setText(tr(selected), juce::dontSendNotification);
        configured = ready;
        taking = recording;
        queueFull = full;
        arrange.setEnabled(!recording && !full && !namingProject);
        syncButtons();
    }

    void queue(uint64_t id, const juce::String& command)
    {
        turns.push_back({id, command, "Queued"});
        if (turns.size() > ai::ConversationHistory::maxTurns)
            turns.erase(turns.begin());
        redrawChat();
    }

    void waiting(uint64_t id)
    {
        waitingId = id;
        waitingSince = juce::Time::getMillisecondCounter();
        updateTurn(id, waitMessages[nextWaitMessage]);
        startTimerHz(12);
    }

    void showPreview(uint64_t id, const juce::String& changes)
    {
        stopWaiting(id);
        updateTurn(id, "Ready for review");
        previewId = id;
        preview.setText(changes, false);
        preview.setCaretPosition(0);
        syncButtons();
        resized();
    }

    void finish(uint64_t id, const juce::String& response)
    {
        stopWaiting(id);
        if (previewId == id)
        {
            previewId.reset();
            preview.clear();
        }
        updateTurn(id, response);
        syncButtons();
        resized();
    }

    void reset(const ai::ConversationHistory& history = {})
    {
        if (waitingId) stopWaiting(*waitingId);
        turns.clear();
        for (const auto& turn : history.messages())
            turns.push_back({0, turn.request, turn.response});
        if (traceWindow) traceWindow->closeButtonPressed();
        autoApply.setToggleState(false, juce::dontSendNotification);
        previewId.reset();
        prompt.clear();
        preview.clear();
        redrawChat();
        syncButtons();
        resized();
    }

    void focusPrompt() { if (prompt.isEnabled()) prompt.grabKeyboardFocus(); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(panel);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(12, 10);
        auto heading = area.removeFromTop(28);
        dock.setBounds(heading.removeFromRight(72));
        title.setBounds(heading);
        selection.setBounds(area.removeFromTop(25));
        auto checkbox = area.removeFromBottom(SettingsGrid::rowHeight);
        arrange.setBounds(checkbox.removeFromRight(84));
        autoApply.setBounds(checkbox.withTrimmedRight(SettingsGrid::padding));
        area.removeFromBottom(SettingsGrid::padding);
        auto input = area.removeFromBottom(trackBadgeSize);
        send.setBounds(input.removeFromRight(trackBadgeSize));
        input.removeFromRight(SettingsPanel::padding);
        prompt.setBounds(input);
        area.removeFromBottom(8);
        if (previewId)
        {
            auto actions = area.removeFromBottom(28);
            cancel.setBounds(actions.removeFromRight(96));
            actions.removeFromRight(6);
            apply.setBounds(actions.removeFromRight(96));
            area.removeFromBottom(5);
            preview.setBounds(area.removeFromBottom(std::min(155, area.getHeight() / 2)));
            previewTitle.setBounds(area.removeFromBottom(25));
            area.removeFromBottom(6);
        }
        viewport.setBounds(area);
        layoutMessages(false);
    }

#if defined(UDAW_ENABLE_TESTS)
    bool testSubmit()
    {
        prompt.setText("Mute guitar", false);
        submit();
        return prompt.getText().isEmpty() && !turns.empty() && turns.back().command == "Mute guitar";
    }
#endif

private:
    struct Turn { uint64_t id; juce::String command, response; std::optional<ai::ApiTrace> trace; };

    void showApiTrace(uint64_t id)
    {
        if (!debugMode) return;
        const auto turn = std::find_if(turns.begin(), turns.end(), [id](const auto& item) { return item.id == id; });
        if (turn == turns.end() || !turn->trace) return;
        if (traceWindow) traceWindow->closeButtonPressed();
        auto* owner = getTopLevelComponent();
        if (!traceWindow)
            traceWindow = std::make_unique<AiChatWindow>("AI request and response");
        traceWindow->setContentOwned(new AiApiInspector(*turn->trace), true);
        traceWindow->setResizeLimits(420, 300, 1600, 1200);
        traceWindow->centreAroundComponent(owner, traceWindow->getWidth(), traceWindow->getHeight());
        traceWindow->setVisible(true);
        traceWindow->toFront(true);
    }

    static constexpr std::array<const char*, 50> waitMessages {
        "Tuning the guitar...", "Writing an arpeggio...", "Shifting notes...", "Counting in the drummer...",
        "Polishing the cymbals...", "Detangling patch cables...", "Warming up the tubes...", "Stacking harmonies...",
        "Chasing the groove...", "Feeding the tape machine...", "Dusting off the drum machine...", "Checking the backbeat...",
        "Tapping in the tempo...", "Finding the pocket...", "Coaxing out an overtone...", "Stretching a note...",
        "Teaching the metronome to swing...", "Counting the rests...", "Waking up the bass player...", "Riding the faders...",
        "Giving the kick some room...", "Herding triplets...", "Voicing a chord...", "Chasing a resonance...",
        "Untangling the pedalboard...", "Giving the chorus a little shimmer...", "Listening for the downbeat...",
        "Making room for the reverb...", "Flipping the record...", "Picking a guitar pick...",
        "Breaking in a fresh set of strings...", "Putting the cowbell on standby...", "Widening the stereo field...",
        "Checking the mic...", "Moving the mic an inch...", "Finding the missing shaker...", "Clapping on two and four...",
        "Trying one more take...", "Negotiating with the click track...", "Checking the tuning again...",
        "Counting in the band...", "Clearing space for the bass...", "Letting the delay ring out...",
        "Cueing the keyboard player...", "Giving the snare a soundcheck...", "Brushing up on brushes...",
        "Looking for the one...", "Finding a place for the triangle...", "Turning down the tambourine...",
        "Saving the good take..."
    };

    void stopWaiting(uint64_t id)
    {
        if (waitingId != id) return;
        waitingId.reset();
        waitingBubble = nullptr;
        stopTimer();
        nextWaitMessage = (nextWaitMessage + 1) % waitMessages.size();
    }

    void timerCallback() override
    {
        if (!waitingBubble) return;
        const auto now = juce::Time::getMillisecondCounter();
        if (now - waitingSince >= 2400)
        {
            waitingSince = now;
            nextWaitMessage = (nextWaitMessage + 1) % waitMessages.size();
            waitingBubble->setMessage(tr(waitMessages[nextWaitMessage]));
            layoutMessages(false);
        }
        waitingBubble->repaint();
    }

    struct SendButton final : juce::Button
    {
        SendButton() : Button("Send") {}

        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            const auto face = getLocalBounds().toFloat().reduced(0.5f);
            g.setColour((isEnabled() ? interfaceColours.transportActive : panel).brighter(down ? .28f : over ? .16f : 0.f));
            g.fillRoundedRectangle(face, transportCornerRadius);
            g.setColour(hasKeyboardFocus(false) ? accent : grid.brighter(.25f));
            g.drawRoundedRectangle(face, transportCornerRadius, 1.f);
            g.setColour(studio::text.withMultipliedAlpha(isEnabled() ? 1.f : .4f));
            const auto centre = face.getCentre();
            juce::Path glyph;
            glyph.startNewSubPath(centre.x, centre.y + 7);
            glyph.lineTo(centre.x, centre.y - 7);
            glyph.startNewSubPath(centre.x - 6, centre.y - 1);
            glyph.lineTo(centre.x, centre.y - 7);
            glyph.lineTo(centre.x + 6, centre.y - 1);
            g.strokePath(glyph, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    };

    struct Bubble final : juce::Button
    {
        static constexpr int spinnerSpace = 22;
        Bubble(const juce::String& value, bool outgoing, bool pending = false)
            : juce::Button(value), sent(outgoing), spinning(pending)
        {
            setMessage(value);
        }

        void setMessage(const juce::String& value)
        {
            setTitle(value);
            content.clear();
            content.append(value, juce::FontOptions(14.f), studio::text);
            content.setWordWrap(juce::AttributedString::byWord);
        }

        void measure(float width) { layout.createLayout(content, width); }
        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            const auto colour = sent ? interfaceColours.transportActive.interpolatedWith(panel, .25f) : panel.brighter(.20f);
            g.setColour(onClick && (over || down) ? colour.brighter(.15f) : colour);
            g.fillRoundedRectangle(getLocalBounds().toFloat(), 12);
            auto body = getLocalBounds().reduced(12, 8);
            if (spinning)
            {
                const auto space = body.removeFromLeft(spinnerSpace);
                getLookAndFeel().drawSpinningWaitAnimation(g, accent, space.getX(), space.getCentreY() - 7, 14, 14);
            }
            layout.draw(g, body.toFloat());
        }

        juce::AttributedString content;
        juce::TextLayout layout;
        const bool sent, spinning;
    };

    void submit(bool arranging = false)
    {
        if (taking || queueFull)
            return;
        if (!configured)
        {
            if (setup) setup();
            return;
        }
        const auto command = prompt.getText().trim();
        if ((arranging || command.isNotEmpty()) && requestEdit && requestEdit(command, arranging))
        {
            prompt.clear();
            focusPrompt();
        }
    }

    void updateTurn(uint64_t id, const juce::String& response)
    {
        for (auto& turn : turns)
            if (turn.id == id)
            {
                turn.response = response;
                break;
            }
        redrawChat();
    }

    void redrawChat()
    {
        waitingBubble = nullptr;
        bubbles.clear();
        for (const auto& turn : turns)
        {
            bubbles.push_back(std::make_unique<Bubble>(turn.command, true));
            bubbles.back()->setWantsKeyboardFocus(false);
            bubbles.back()->setInterceptsMouseClicks(false, false);
            messages.addAndMakeVisible(*bubbles.back());
            if (turn.response.isEmpty()) continue;
            const auto pending = waitingId == turn.id;
            bubbles.push_back(std::make_unique<Bubble>(tr(turn.response), false, pending));
            auto& bubble = *bubbles.back();
            if (pending) waitingBubble = &bubble;
            const auto inspect = debugMode && turn.trace.has_value();
            bubble.setWantsKeyboardFocus(inspect);
            bubble.setInterceptsMouseClicks(inspect, false);
            if (inspect)
            {
                bubble.setMouseCursor(juce::MouseCursor::PointingHandCursor);
                bubble.setTooltip(tr("Inspect this AI request and response"));
                bubble.onClick = [this, id = turn.id] { showApiTrace(id); };
            }
            messages.addAndMakeVisible(bubble);
        }
        layoutMessages(true);
    }

    void layoutMessages(bool revealLatest)
    {
        const auto width = viewport.getWidth() - viewport.getScrollBarThickness();
        if (width <= 32) return;
        const auto wasAtEnd = viewport.getViewPositionY() + viewport.getHeight() >= messages.getHeight() - 4;
        int y = 4;
        for (auto& bubble : bubbles)
        {
            const auto horizontalPadding = 24 + (bubble->spinning ? Bubble::spinnerSpace : 0);
            bubble->measure(std::max(1, width * 4 / 5 - horizontalPadding));
            const auto bubbleWidth = juce::roundToInt(std::ceil(bubble->layout.getWidth())) + horizontalPadding;
            const auto height = juce::roundToInt(std::ceil(bubble->layout.getHeight())) + 16;
            bubble->setBounds(bubble->sent ? width - bubbleWidth - 4 : 4, y, bubbleWidth, height);
            y += height + 8;
        }
        messages.setSize(width, y);
        if (revealLatest || wasAtEnd) viewport.setViewPosition(0, std::max(0, y - viewport.getHeight()));
    }

    void syncButtons()
    {
        setUiTitle(send, configured ? "Send" : "Set up AI");
        setUiTooltip(send, !configured ? "Set up AI" : queueFull ? "The AI queue is full." : "Send message");
        send.setEnabled(!taking && !queueFull && (!configured || prompt.getText().trim().isNotEmpty()));
        previewTitle.setVisible(previewId.has_value());
        preview.setVisible(previewId.has_value());
        apply.setVisible(previewId.has_value());
        apply.setEnabled(!taking);
        cancel.setVisible(previewId.has_value());
    }

    juce::Label title, selection, previewTitle;
    juce::TextEditor prompt, preview;
    juce::Component messages;
    juce::Viewport viewport;
    SendButton send;
    juce::ToggleButton autoApply;
    juce::TextButton apply {"Apply"}, cancel {"Cancel"}, dock, arrange {"Arrange"};
    std::vector<std::unique_ptr<Bubble>> bubbles;
    std::vector<Turn> turns;
    std::optional<uint64_t> previewId, waitingId;
    Bubble* waitingBubble = nullptr;
    uint32_t waitingSince = 0;
    size_t nextWaitMessage = 0;
    std::unique_ptr<AiChatWindow> traceWindow;
    bool configured = false, taking = false, queueFull = false, debugMode = false;
};
}
