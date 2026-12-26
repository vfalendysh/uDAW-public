#include "AboutView.h"
#include "../../Shared/Ui/SettingsPanel.h"
#include "BinaryData.h"
#if defined(UDAW_PREVIEW)
#include "PreviewRevision.h"
#endif

namespace studio::app
{
AboutView::AboutView()
{
    const auto version = juce::JUCEApplication::getInstance()->getApplicationVersion();
   #if defined(UDAW_PREVIEW)
    versionLabel.setText("uDAW " + version + "  /  Preview " UDAW_PREVIEW_REVISION, juce::dontSendNotification);
   #else
    versionLabel.setText("uDAW " + version, juce::dontSendNotification);
   #endif
    versionLabel.setFont(juce::FontOptions(20.0f, juce::Font::bold));
    for (auto* label : {&versionLabel, &vision, &coding})
    {
        label->setJustificationType(juce::Justification::centred);
        label->setColour(juce::Label::textColourId, text);
        addAndMakeVisible(*label);
    }
    logo.setImage(juce::ImageCache::getFromMemory(BinaryData::uDAW_png, BinaryData::uDAW_pngSize),
                  juce::RectanglePlacement::centred);
    addAndMakeVisible(logo);
    styleButton(close);
    setUiCaption(close, "Close");
    close.onClick = [this] {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState(0);
    };
    addAndMakeVisible(close);
    styleButton(github);
    setUiCaption(github, "GitHub");
    setUiTitle(github, "GitHub");
    setUiTooltip(github, "Open the uDAW repository on GitHub.");
    github.onClick = [] { juce::URL("https://github.com/vfalendysh/uDAW-public").launchInDefaultBrowser(); };
    addAndMakeVisible(github);
    setSize(374, 279);
}

void AboutView::paint(juce::Graphics& g) { g.fillAll(panel); }

void AboutView::resized()
{
    constexpr auto padding = SettingsPanel::padding;
    auto area = getLocalBounds().reduced(padding);
    auto footer = area.removeFromBottom(32);
    close.setBounds(footer.removeFromRight(75));
    footer.removeFromRight(padding);
    github.setBounds(footer.removeFromRight(75));
    logo.setBounds(area.removeFromTop(128).withSizeKeepingCentre(128, 128));
    area.removeFromTop(padding);
    versionLabel.setBounds(area.removeFromTop(27));
    vision.setBounds(area.removeFromTop(22));
    coding.setBounds(area.removeFromTop(22));
}
}
