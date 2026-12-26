#pragma once

#include "FaderControls.h"
#include "TrackBadges.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace studio
{
class SettingsPanel final : public juce::Component, public SettingsGrid
{
public:
    static constexpr int titleHeight = 18;
    static constexpr int frameTop = titleHeight / 2;
    static constexpr float instrumentFrameRadius = 7.f;

    static constexpr int heightForRows(int count)
    {
        return titleHeight + count * rowHeight + (count + 1) * padding;
    }

    explicit SettingsPanel(const char* name)
    {
        setTitle(tr(name));
        styleLabel(heading, name);
        heading.setBorderSize({});
        heading.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        addAndMakeVisible(heading);
    }

    void useInstrumentColours()
    {
        instrument = true;
        titleInset = padding;
        resized();
        heading.setColour(juce::Label::textColourId, juce::Colour(0xffb2dfc4));
    }

    void useFaceplateFrame()
    {
        faceplate = true;
        titleInset = padding;
        resized();
        heading.setColour(juce::Label::textColourId, juce::Colour(0xff29271f));
    }

    static void styleChoice(juce::ComboBox& choice, const juce::String& caption)
    {
        choice.setTitle(tr(caption));
        choice.setColour(juce::ComboBox::backgroundColourId, background);
        choice.setColour(juce::ComboBox::textColourId, text);
        choice.setColour(juce::ComboBox::outlineColourId, grid.brighter(0.15f));
    }

    static void styleParameterSlider(ValueHintSlider& slider, juce::LookAndFeel& look, const juce::String& caption, bool rotary = false)
    {
        setUiTitle(slider, caption);
        setUiTooltip(slider, caption);
        slider.setLookAndFeel(&look);
        slider.setSliderStyle(rotary ? juce::Slider::RotaryHorizontalVerticalDrag : juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(rotary ? juce::Slider::NoTextBox : juce::Slider::TextBoxRight, false, 76, rowHeight);
        slider.setColour(juce::Slider::textBoxBackgroundColourId, background);
        slider.setColour(juce::Slider::textBoxOutlineColourId, grid);
        slider.setColour(juce::Slider::textBoxTextColourId, text);
        slider.setPopupDisplayEnabled(true, true, nullptr);
    }

    static juce::Rectangle<int> nextColumn(juce::Rectangle<int>& row, int remaining)
    {
        auto column = row.removeFromLeft((row.getWidth() - (remaining - 1) * padding) / remaining);
        row.removeFromLeft(padding);
        return column;
    }

    static void layoutKnob(juce::Rectangle<int> area, juce::Slider& knob, juce::Label& label, int captionHeight = rowHeight)
    {
        label.setJustificationType(juce::Justification::centred);
        label.setBorderSize({});
        label.setBounds(area.removeFromBottom(captionHeight));
        area.removeFromBottom(padding);
        const auto size = std::min(area.getWidth(), area.getHeight());
        knob.setBounds(area.withSizeKeepingCentre(size, size).withBottomY(area.getBottom()));
    }

    void resized() override
    {
        auto title = getLocalBounds().reduced(padding, 0).withTrimmedTop(titleInset).removeFromTop(titleHeight);
        const auto width = juce::GlyphArrangement::getStringWidthInt(heading.getFont(), heading.getText());
        heading.setBounds(title.withWidth(std::min(title.getWidth(), width + 1)));
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().withTrimmedTop(frameTop).reduced(0.5f);
        if (faceplate)
        {
            const auto frame = getLocalBounds().toFloat();
            g.setColour(juce::Colour(0x13756b50));
            g.fillRoundedRectangle(frame, instrumentFrameRadius);
            g.setColour(juce::Colour(0x50756b50));
            g.drawRoundedRectangle(frame.reduced(0.5f), instrumentFrameRadius, 1.f);
            return;
        }
        if (instrument)
        {
            g.setColour(juce::Colour(0xff25352c));
            g.fillRoundedRectangle(getLocalBounds().toFloat(), instrumentFrameRadius);
            return;
        }
        g.setColour(background);
        g.fillRoundedRectangle(bounds, 6.0f);
        const auto gap = heading.getBounds().expanded(4, 0);
        g.setColour(panel);
        g.fillRect(gap);
        g.excludeClipRegion(gap);
        g.setColour(grid);
        g.drawRoundedRectangle(bounds, 6.0f, 1.0f);
    }

    juce::Rectangle<int> contentBounds() const
    {
        return getLocalBounds().reduced(padding).withTrimmedTop(titleHeight + titleInset);
    }

private:
    bool instrument = false, faceplate = false;
    int titleInset = 0;
    juce::Label heading;
};

inline constexpr int settingsFooterHeight = 32, settingsButtonWidth = 75, settingsTabOutline = 1;

// Dialog actions participate in keyboard navigation independently of the
// compact transport and track controls that share their base colours.
class SettingsActionButton final : public juce::TextButton
{
public:
    explicit SettingsActionButton(const juce::String& caption) : juce::TextButton(caption)
    {
        styleButton(*this);
        setTitle(getButtonText());
        setWantsKeyboardFocus(true);
    }

    void paintButton(juce::Graphics& g, bool hovered, bool pressed) override
    {
        juce::TextButton::paintButton(g, hovered, pressed);
        if (!isEnabled() || !hasKeyboardFocus(false)) return;
        g.setColour(findColour(juce::TextButton::textColourOffId));
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(2), 3, 1.5f);
    }
};

class PluginHeaderLook final : public juce::LookAndFeel_V4
{
public:
    bool instrument = false;

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool down) override
    {
        if (!instrument) juce::LookAndFeel_V4::drawButtonBackground(g, b, c, over, down);
        const auto bounds = b.getLocalBounds().toFloat();
        const auto ink = instrument ? juce::Colour(0xff29271f) : text;
        if (instrument && (b.getToggleState() || over || down))
        {
            const auto alpha = down ? 0.34f : (b.getToggleState() ? (over ? 0.26f : 0.20f) : 0.11f);
            g.setColour(ink.withAlpha(b.isEnabled() ? alpha : 0.07f));
            g.fillRoundedRectangle(bounds, 4);
        }
        if (b.isEnabled() && b.hasKeyboardFocus(false))
        {
            g.setColour(ink);
            g.drawRoundedRectangle(bounds.reduced(1.5f), 3, 1.5f);
        }
    }
    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool hovered, bool pressed) override
    {
        const auto centre = button.getLocalBounds().toFloat().getCentre();
        const auto ink = instrument ? juce::Colour(0xff29271f)
                                    : (button.getToggleState() ? accent : (hovered || pressed ? text : secondary));
        g.setColour(ink.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.42f));
        if (button.getComponentID() == "plugin-about")
        {
            g.drawEllipse(juce::Rectangle<float>(17, 17).withCentre(centre), 1.6f);
            g.fillEllipse(centre.x - 1.1f, centre.y - 4.8f, 2.2f, 2.2f);
            g.fillRoundedRectangle(centre.x - 0.9f, centre.y - 1.3f, 1.8f, 6.3f, 0.9f);
        }
        else
        {
            for (const auto offset : {-5.f, 0.f, 5.f})
            {
                const auto y = centre.y + offset;
                g.fillEllipse(centre.x - 8, y - 1.2f, 2.4f, 2.4f);
                g.drawLine(centre.x - 3, y, centre.x + 8, y, 1.7f);
            }
        }
    }
};

class SettingsPage final : public juce::Component
{
public:
    static constexpr int headerHeight = trackBadgeSize + SettingsPanel::padding;
    SettingsPage(const char* name, const char* description, TrackBadge icon, int tint, const char* initial = "")
    {
        badge.update(icon, initial, paletteColour(tint));
        badge.setTitle({});
        badge.setTooltip({});
        badge.setAccessible(false);
        badge.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(badge);
        styleChannelTitle(title);
        title.setFont(juce::FontOptions(16.0f, juce::Font::bold));
        setUiCaption(title, name);
        addAndMakeVisible(title);
        setUiCaption(summary, description);
        summary.setFont(juce::FontOptions(12.0f));
        summary.setColour(juce::Label::textColourId, secondary);
        summary.setBorderSize({});
        addAndMakeVisible(summary);
    }

    void useTitleCase() { useUiCaptionTitleCase(title); }

    void hideEmbeddedHeader()
    {
        embeddedHeaderHidden = true;
        badge.setVisible(false);
        title.setVisible(false);
        summary.setVisible(false);
        resized();
    }

    void parentHierarchyChanged() override
    {
        if (dynamic_cast<juce::AudioProcessorEditor*>(getParentComponent()) != nullptr)
            useTitleCase();
    }

    void setBadgeGlyph(juce::Path glyph) { badge.setGlyph(std::move(glyph)); }
    void setHeaderImage(juce::Image image)
    {
        headerImage = std::move(image);
        badge.setVisible(!headerImage.isValid());
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        if (pluginLook && pluginLook->instrument)
        {
            g.setColour(juce::Colour(0xff28271f));
            drawHeading(g, brandOutline, brandBounds.getPosition().toFloat());
        }
        else if (headerImage.isValid())
            g.drawImage(headerImage, badge.getBounds().toFloat(), juce::RectanglePlacement::centred);
    }

    void useInstrumentHeader()
    {
        usePluginHeader();
        pluginLook->instrument = true;
        title.inkAlignment = HeaderLabel::InkAlignment::top;
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(brandFont, "uDAW", 0, 0);
        brandOutline.clear();
        glyphs.createPath(brandOutline);
        if (subtitle.getText().isEmpty()) setInstrumentSubtitle(summary.getText());
        badge.setVisible(false);
        summary.setVisible(false);
        title.setColour(juce::Label::textColourId, juce::Colour(0xff28271f));
        title.setFont(juce::FontOptions(23.f, juce::Font::bold));
        resized();
    }

    void setInstrumentSubtitle(const juce::String& caption)
    {
        subtitle.setComponentID("instrument-subtitle");
        subtitle.setFont(juce::FontOptions(12.f));
        subtitle.setColour(juce::Label::textColourId, juce::Colour(0xff625f50));
        subtitle.inkAlignment = HeaderLabel::InkAlignment::bottom;
        setUiCaption(subtitle, caption);
        addAndMakeVisible(subtitle);
        resized();
    }

    juce::String headerSummary() const { return summary.getText(); }

    void setHeaderAction(std::unique_ptr<juce::Button> action)
    {
        headerAction = std::move(action);
        if (headerAction)
        {
            if (headerLook)
            {
                styleHeaderAction(*headerAction);
                headerAction->setToggleable(true);
            }
            addAndMakeVisible(*headerAction);
        }
        resized();
    }

    void usePluginHeader()
    {
        // The look belongs to the page and outlives both header buttons.
        if (!pluginLook) pluginLook = std::make_unique<PluginHeaderLook>();
        headerLook = pluginLook.get();
        primaryLeftGap = SettingsPanel::padding;
        if (headerAction) styleHeaderAction(*headerAction);
        for (auto& action : extraHeaderActions) styleHeaderAction(*action);
        resized();
    }

    void addHeaderAction(std::unique_ptr<juce::Button> action)
    {
        if (headerLook) styleHeaderAction(*action);
        addAndMakeVisible(*action);
        extraHeaderActions.push_back(std::move(action));
        resized();
    }

    void resized() override
    {
        constexpr auto padding = SettingsPanel::padding;
        auto area = getLocalBounds().reduced(padding);
        if (embeddedHeaderHidden)
        {
            if (layout) layout(area);
            return;
        }
        const bool instrumentHeader = pluginLook && pluginLook->instrument;
        auto heading = area.removeFromTop(instrumentHeader ? settingsFooterHeight : trackBadgeSize);
        if (instrumentHeader)
        {
            const auto wordmarkWidth = static_cast<int>(brandOutline.getBounds().getWidth());
            brandBounds = heading.removeFromLeft(wordmarkWidth).translated(0, 2);
            // Keep the title anchored independently of the wordmark offset.
            heading.removeFromLeft(padding / 2 - 1);
        }
        else
        {
            badge.setBounds(heading.removeFromLeft(trackBadgeSize));
            heading.removeFromLeft(padding);
        }
        const auto actionHeight = pluginLook ? pluginActionSize : settingsFooterHeight;
        const auto actionGap = pluginLook ? padding : primaryLeftGap.value_or(headerLook ? channelButtonGap : padding);
        const auto placeAction = [&](juce::Button& action) {
            const auto width = headerLook ? actionHeight : settingsButtonWidth;
            action.setBounds(heading.removeFromRight(width).withSizeKeepingCentre(width, actionHeight));
            heading.removeFromRight(actionGap);
        };
        if (headerAction && !primaryLeftGap) placeAction(*headerAction);
        for (auto& action : extraHeaderActions) placeAction(*action);
        if (headerAction && primaryLeftGap) placeAction(*headerAction);
        if (instrumentHeader)
        {
            title.setBounds(heading);
            subtitle.setBounds(heading.withTrimmedTop(channelTitleHeight));
        }
        else
            title.setBounds(heading.removeFromTop(channelTitleHeight));
        summary.setBounds(heading);
        area.removeFromTop(padding);
        if (layoutPresetControls) layoutPresetControls(area);
        if (layout) layout(area);
    }

    std::function<void(juce::Rectangle<int>&)> layoutPresetControls;
    std::function<void(juce::Rectangle<int>)> layout;

private:
    bool embeddedHeaderHidden = false;

    void styleHeaderAction(juce::Button& action)
    {
        action.setLookAndFeel(headerLook);
        action.setWantsKeyboardFocus(true);
        if (action.getTitle().isEmpty()) action.setTitle(action.getButtonText());
        if (action.getTooltip().isEmpty()) action.setTooltip(action.getTitle());
    }

    static void drawHeading(juce::Graphics& g, const juce::Path& outline, juce::Point<float> position)
    {
        const auto offset = position - outline.getBounds().getPosition();
        g.fillPath(outline, juce::AffineTransform::translation(offset.x, offset.y));
    }

    class HeaderLabel final : public juce::Label
    {
    public:
        enum class InkAlignment { normal, top, bottom };

        void paint(juce::Graphics& g) override
        {
            if (inkAlignment == InkAlignment::normal) { juce::Label::paint(g); return; }
            const auto area = getLocalBounds().toFloat();
            if (area.isEmpty()) return;
            juce::GlyphArrangement glyphs;
            glyphs.addFittedText(getFont(), getText(), area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                                 juce::Justification::centredLeft, 1);
            juce::Path outline;
            glyphs.createPath(outline);
            g.setColour(findColour(juce::Label::textColourId));
            auto position = area.getPosition();
            if (inkAlignment == InkAlignment::bottom)
                position.y = area.getBottom() - outline.getBounds().getHeight();
            drawHeading(g, outline, position);
        }

        InkAlignment inkAlignment = InkAlignment::normal;
    };

    static inline const juce::Font brandFont {juce::FontOptions(15.f, juce::Font::bold)};
    juce::Path brandOutline;
    juce::Rectangle<int> brandBounds;
    TrackBadgeButton badge;
    juce::Image headerImage;
    HeaderLabel title, subtitle;
    juce::Label summary;
    std::unique_ptr<PluginHeaderLook> pluginLook;
    juce::LookAndFeel* headerLook = nullptr;
    std::optional<int> primaryLeftGap;
    std::unique_ptr<juce::Button> headerAction;
    std::vector<std::unique_ptr<juce::Button>> extraHeaderActions;
};

inline void styleSettingsTabs(juce::TabbedComponent& tabs)
{
    tabs.setColour(juce::TabbedButtonBar::tabTextColourId, secondary);
    tabs.setColour(juce::TabbedButtonBar::frontTextColourId, text);
    tabs.setColour(juce::TabbedComponent::outlineColourId, grid);
    tabs.setOutline(settingsTabOutline);
}

inline int settingsDialogHeight(const juce::TabbedComponent& tabs, int panelsHeight)
{
    constexpr auto dialogPadding = 3 * SettingsPanel::padding;
    constexpr auto pagePadding = 2 * SettingsPanel::padding;
    return tabs.getTabBarDepth() + settingsTabOutline + SettingsPage::headerHeight + panelsHeight +
           pagePadding + dialogPadding + settingsFooterHeight;
}

inline juce::Rectangle<int> layoutSettingsFooter(juce::Rectangle<int> footer, juce::Button& cancel, juce::Button& apply)
{
    apply.setBounds(footer.removeFromRight(settingsButtonWidth));
    footer.removeFromRight(SettingsPanel::padding);
    cancel.setBounds(footer.removeFromRight(settingsButtonWidth));
    return footer.withTrimmedRight(SettingsPanel::padding);
}

inline juce::DialogWindow* createSettingsDialog(std::unique_ptr<juce::Component> content, juce::Component& owner,
                                               const juce::String& title)
{
    const auto preferred = content->getLocalBounds();
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = title;
    options.dialogBackgroundColour = panel;
    options.content.setOwned(content.release());
    options.componentToCentreAround = &owner;
    options.useNativeTitleBar = true;
    options.escapeKeyTriggersCloseButton = true;
    options.resizable = false;
    auto* dialog = options.create();

    // Restore the intended client size once the native title bar and frame exist.
    const auto scale = juce::Component::getApproximateScaleFactorForComponent(&owner);
    auto usable = (owner.getParentMonitorArea() / scale).reduced(SettingsPanel::padding);
    if (auto* peer = dialog->getPeer())
        usable = peer->getFrameSize().subtractedFrom(usable);
    const auto height = usable.getHeight() > 0 ? std::min(preferred.getHeight(), usable.getHeight()) : preferred.getHeight();
    dialog->setContentComponentSize(preferred.getWidth(), height);
    dialog->centreAroundComponent(&owner, dialog->getWidth(), dialog->getHeight());
    if (!usable.isEmpty())
        dialog->setBounds(dialog->getBounds().constrainedWithin(usable));
    return dialog;
}

inline juce::DialogWindow* launchSettingsDialog(std::unique_ptr<juce::Component> content, juce::Component& owner,
                                               const juce::String& title)
{
    auto* dialog = createSettingsDialog(std::move(content), owner, title);
    dialog->enterModalState(true, nullptr, true);
    return dialog;
}

inline void layoutSettingsScroll(juce::Viewport& scroll, juce::Component& content,
                                 juce::Rectangle<int> area, int minHeight)
{
    scroll.setBounds(area);
    const auto height = std::max(minHeight, area.getHeight());
    const auto scrollbar = height > area.getHeight() ? scroll.getScrollBarThickness() : 0;
    content.setSize(std::max(0, area.getWidth() - scrollbar), height);
}

class SettingsTextEditor final : public juce::TextEditor
{
public:
    SettingsTextEditor()
    {
        setLookAndFeel(&look);
        setColour(backgroundColourId, background);
        setColour(textColourId, text);
        setColour(outlineColourId, grid.brighter(0.15f));
        setColour(focusedOutlineColourId, accent);
    }

    ~SettingsTextEditor() override { setLookAndFeel(nullptr); }

private:
    class FieldLook final : public juce::LookAndFeel_V4
    {
        void fillTextEditorBackground(juce::Graphics& g, int, int, juce::TextEditor& editor) override
        {
            g.setColour(editor.findColour(juce::TextEditor::backgroundColourId));
            g.fillRoundedRectangle(editor.getLocalBounds().toFloat().reduced(0.5f), 4.0f);
        }

        void drawTextEditorOutline(juce::Graphics& g, int, int, juce::TextEditor& editor) override
        {
            const auto focused = editor.isEnabled() && editor.hasKeyboardFocus(true);
            const auto colour = editor.findColour(focused ? juce::TextEditor::focusedOutlineColourId
                                                          : juce::TextEditor::outlineColourId);
            g.setColour(colour.withMultipliedAlpha(editor.isEnabled() ? 1.0f : 0.65f));
            g.drawRoundedRectangle(editor.getLocalBounds().toFloat().reduced(0.5f), 4.0f, 1.0f);
        }
    };

    FieldLook look;
};
}
