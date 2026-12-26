#pragma once

#include "SettingsPanel.h"
#include "BinaryData.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace studio
{
struct PluginAboutInfo
{
    juce::String product, version, vendor, format;
    bool instrument;
    juce::String credits {};
};

class PluginAboutView final : public juce::Component
{
public:
    PluginAboutView(const PluginAboutInfo& info, juce::String summary, std::function<void()> dismiss)
        : page(info.product.toRawUTF8(), info.instrument ? "Instrument" : "Audio effect",
               info.instrument ? TrackBadge::midi : TrackBadge::effects, 5),
          onDismiss(std::move(dismiss))
    {
        setUiTitle(*this, "About");
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        page.setHeaderImage(juce::ImageCache::getFromMemory(BinaryData::uDAW_png, BinaryData::uDAW_pngSize));
        addAndMakeVisible(page);
        page.addAndMakeVisible(details);
        details.addAndMakeVisible(viewport);
        viewport.setViewedComponent(&rows, false);
        viewport.setScrollBarsShown(true, false);

        SettingsPanel::styleLabel(description, {});
        description.setText(std::move(summary), juce::dontSendNotification);
        description.setJustificationType(juce::Justification::centredLeft);
        description.setMinimumHorizontalScale(1.0f);
        rows.addAndMakeVisible(description);
        constexpr std::array names {"Version", "Vendor", "Format", "License"};
        const std::array<juce::String, names.size()> contents {info.version, info.vendor, info.format, "AGPL-3.0-only"};
        for (size_t i = 0; i < captions.size(); ++i)
        {
            SettingsPanel::styleLabel(captions[i], names[i]);
            SettingsPanel::styleLabel(values[i], {});
            values[i].setText(contents[i], juce::dontSendNotification);
            rows.addAndMakeVisible(captions[i]);
            rows.addAndMakeVisible(values[i]);
        }
        if (info.credits.isNotEmpty())
        {
            SettingsPanel::styleLabel(creditsHeading, "Recording credits");
            creditsHeading.setFont(juce::FontOptions(14.f, juce::Font::bold));
            creditsHeading.setBorderSize({});
            rows.addAndMakeVisible(creditsHeading);
            for (const auto& line : juce::StringArray::fromLines(info.credits))
            {
                const auto separator = line.indexOf(" | https://");
                if (separator >= 0)
                {
                    auto link = std::make_unique<juce::HyperlinkButton>(line.substring(0, separator), juce::URL(line.substring(separator + 3)));
                    link->setColour(juce::HyperlinkButton::textColourId, accent);
                    link->setJustificationType(juce::Justification::centredLeft);
                    link->setWantsKeyboardFocus(true);
                    rows.addAndMakeVisible(*link);
                    credits.push_back(std::move(link));
                }
                else
                {
                    auto label = std::make_unique<juce::Label>();
                    SettingsPanel::styleLabel(*label, {});
                    label->setText(line, juce::dontSendNotification);
                    label->setBorderSize({});
                    label->setMinimumHorizontalScale(1.f);
                    rows.addAndMakeVisible(*label);
                    credits.push_back(std::move(label));
                }
            }
        }
        styleButton(close);
        setUiCaption(close, "Close");
        setUiTitle(close, "Close");
        close.setWantsKeyboardFocus(true);
        close.onClick = [this] { onDismiss(); };
        addAndMakeVisible(close);

        page.layout = [this](juce::Rectangle<int> area) {
            details.setBounds(area);
            viewport.setBounds(details.contentBounds());
            const auto needsScroll = !credits.empty() || viewport.getHeight() < metadataHeight;
            const auto scroll = needsScroll ? viewport.getScrollBarThickness() + padding : 0;
            const auto width = std::max(1, viewport.getWidth() - scroll);
            auto height = metadataHeight;
            if (!credits.empty())
            {
                creditsHeading.setBounds(0, height, width, SettingsPanel::rowHeight);
                height += SettingsPanel::rowHeight + padding;
                for (const auto& credit : credits)
                {
                    auto rowHeight = SettingsPanel::rowHeight;
                    if (auto* label = dynamic_cast<juce::Label*>(credit.get()))
                    {
                        juce::AttributedString copy;
                        copy.append(label->getText(), label->getFont(), label->findColour(juce::Label::textColourId));
                        juce::TextLayout layout;
                        layout.createLayout(copy, static_cast<float>(width));
                        rowHeight = label->getText().isEmpty() ? padding / 2 : std::max(rowHeight, juce::roundToInt(layout.getHeight()) + 3);
                    }
                    credit->setBounds(0, height, width, rowHeight);
                    height += rowHeight;
                }
            }
            rows.setSize(width, height);
            auto body = rows.getLocalBounds();
            description.setBounds(body.removeFromTop(descriptionHeight));
            body.removeFromTop(padding);
            for (size_t i = 0; i < captions.size(); ++i)
                values[i].setBounds(SettingsPanel::fieldBounds(SettingsPanel::nextRow(body), captions[i]));
        };
    }

    void focusClose() { close.grabKeyboardFocus(); }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key != juce::KeyPress::escapeKey) return false;
        onDismiss();
        return true;
    }

    void resized() override
    {
        auto area = cardBounds();
        auto footer = area.removeFromBottom(settingsFooterHeight + padding).removeFromTop(settingsFooterHeight).reduced(padding, 0);
        close.setBounds(footer.removeFromRight(settingsButtonWidth));
        page.setBounds(area);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colours::black.withAlpha(0.58f));
        const auto card = cardBounds().toFloat().reduced(0.5f);
        g.setColour(panel);
        g.fillRoundedRectangle(card, 8);
        g.setColour(grid.brighter(0.2f));
        g.drawRoundedRectangle(card, 8, 1);
    }

private:
    juce::Rectangle<int> cardBounds() const
    {
        const auto area = getLocalBounds().reduced(padding);
        const auto height = credits.empty() ? std::min(preferredHeight, area.getHeight()) : area.getHeight();
        return area.withSizeKeepingCentre(std::min(482, area.getWidth()), height);
    }

    static constexpr int padding = SettingsPanel::padding;
    static constexpr int descriptionHeight = 42;
    static constexpr int metadataHeight = descriptionHeight + 4 * (SettingsPanel::rowHeight + padding);
    static constexpr int preferredHeight = SettingsPage::headerHeight + SettingsPanel::titleHeight + metadataHeight
        + settingsFooterHeight + 5 * padding;
    SettingsPage page;
    SettingsPanel details {"Plug-in details"};
    juce::Component rows;
    juce::Viewport viewport;
    juce::Label description, creditsHeading;
    std::vector<std::unique_ptr<juce::Component>> credits;
    std::array<juce::Label, 4> captions, values;
    juce::TextButton close;
    std::function<void()> onDismiss;
};

class PluginAboutButton final : public juce::TextButton, private juce::ComponentListener
{
public:
    PluginAboutButton(juce::Component& owner, juce::String description, PluginAboutInfo metadata)
        : editor(owner), summary(std::move(description)), info(std::move(metadata))
    {
        styleButton(*this);
        setComponentID("plugin-about");
        setUiCaption(*this, "About");
        setUiTitle(*this, "About");
        setUiTooltip(*this, "Show plug-in details.");
        setWantsKeyboardFocus(true);
        editor.addComponentListener(this);
        onClick = [this] {
            if (!about)
            {
                about = std::make_unique<PluginAboutView>(info, summary, [this] {
                        about->setVisible(false);
                        if (isToggleable()) setToggleState(false, juce::dontSendNotification);
                        grabKeyboardFocus();
                    });
            }
            if (isToggleable()) setToggleState(true, juce::dontSendNotification);
            editor.addAndMakeVisible(*about);
            about->setBounds(editor.getLocalBounds());
            about->toFront(true);
            about->focusClose();
        };
    }

    ~PluginAboutButton() override { editor.removeComponentListener(this); }

private:
    void componentMovedOrResized(juce::Component&, bool, bool resized) override
    {
        if (resized && about) about->setBounds(editor.getLocalBounds());
    }

    juce::Component& editor;
    juce::String summary;
    PluginAboutInfo info;
    std::unique_ptr<PluginAboutView> about;
};

inline void addPluginAbout(juce::Component& editor, PluginAboutInfo info)
{
    for (auto* child : editor.getChildren())
        if (auto* page = dynamic_cast<SettingsPage*>(child))
        {
            page->usePluginHeader();
            page->setHeaderAction(std::make_unique<PluginAboutButton>(editor, page->headerSummary(), std::move(info)));
            break;
        }
}

#if defined(JucePlugin_Name)
template<class Processor, juce::String (*credits)() = nullptr>
class ExternalPlugin final : public Processor
{
public:
    using Processor::Processor;

    juce::AudioProcessorEditor* createEditor() override
    {
        auto editor = std::unique_ptr<juce::AudioProcessorEditor>(Processor::createEditor());
        if (editor)
        {
            juce::String creditText;
            if constexpr (credits != nullptr) creditText = credits();
            addPluginAbout(*editor, {JucePlugin_Name, JucePlugin_VersionString, JucePlugin_Manufacturer,
                                     "VST3", JucePlugin_IsSynth != 0, std::move(creditText)});
        }
        return editor.release();
    }
};
#endif
}
