#pragma once

#include "TimelineControls.h"
#include "../Shared/Ui/SettingsPanel.h"
#include "BinaryData.h"
#include "StartupData.h"
#include <cmath>

namespace studio
{
class ProjectLoadingView final : public juce::Component
{
public:
    static constexpr int width = 448, height = 164, splashHeight = 188;

    explicit ProjectLoadingView(bool startup) : splash(startup)
    {
        logo.setImage(juce::ImageCache::getFromMemory(BinaryData::uDAW_png, BinaryData::uDAW_pngSize),
                      juce::RectanglePlacement::centred);
        heading.setFont(juce::FontOptions(24.0f, juce::Font::bold));
        caption.setFont(juce::FontOptions(14.0f));
        for (auto* label : {&heading, &caption})
        {
            label->setColour(juce::Label::textColourId, label == &heading ? text : secondary);
            label->setBorderSize({});
            addAndMakeVisible(*label);
        }
        progress.setColour(juce::ProgressBar::backgroundColourId, background);
        progress.setColour(juce::ProgressBar::foregroundColourId, interfaceColours.active);
        setUiTitle(progress, "Project loading progress");
        progress.setPercentageDisplay(false);
        addAndMakeVisible(logo);
        addAndMakeVisible(progress);
        if (splash)
        {
            setOpaque(true);
            setName("uDAW");
            tryzub = juce::Drawable::createFromImageData(StartupData::Tryzub_svg, StartupData::Tryzub_svgSize);
            heading.setText("uDAW " + juce::JUCEApplication::getInstance()->getApplicationVersion(), juce::dontSendNotification);
            caption.setText(tr("Starting uDAW..."), juce::dontSendNotification);
            dedication.setText("For those who fight for freedom", juce::dontSendNotification);
            dedication.setFont(juce::FontOptions(17.0f, juce::Font::italic));
            dedication.setColour(juce::Label::textColourId, text);
            dedication.setJustificationType(juce::Justification::centred);
            dedication.setBorderSize({});
            addAndMakeVisible(dedication);
        }
        setSize(width, splash ? splashHeight : height);
    }

    void startMinimumDisplayTime() { shownAt = juce::Time::getMillisecondCounterHiRes(); }

    int remainingDisplayTime() const
    {
        if (shownAt == 0) return 0;
        return static_cast<int>(std::ceil(std::max(0.0, 5000.0 - (juce::Time::getMillisecondCounterHiRes() - shownAt))));
    }

    void begin(const juce::String& project)
    {
        if (!splash) heading.setText(project, juce::dontSendNotification);
        update(ProjectLoadPhase::manifest, -1);
        setVisible(true);
        toFront(false);
    }

    void update(ProjectLoadPhase phase, double fraction)
    {
        constexpr std::array captions {"Reading project...", "Loading project audio...", "Restoring edit history...",
                                       "Loading project plug-ins...", "Restoring workspace..."};
        if ((value >= 0) != (fraction >= 0)) progress.setPercentageDisplay(fraction >= 0);
        value = fraction;
        caption.setText(tr(captions[static_cast<size_t>(phase)]), juce::dontSendNotification);
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        if (splash) g.fillAll(background);
        const auto tint = juce::Colour(0xff297d69);
        g.setGradientFill({panel.brighter(0.11f), bounds.getTopLeft(), background.interpolatedWith(tint, 0.23f),
                           bounds.getBottomRight(), false});
        g.fillRoundedRectangle(bounds, 10.0f);
        g.setColour(grid.interpolatedWith(tint, 0.52f));
        g.drawRoundedRectangle(bounds, 10.0f, 1.0f);
        if (tryzub)
        {
            // Paint behind the gold so even the narrow tips keep their original thickness.
            g.setColour(juce::Colour(0xff123560));
            g.strokePath(crestOutline, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved));
            tryzub->draw(g, 1.0f, crestTransform);
        }
    }

    void resized() override
    {
        auto inner = getLocalBounds().reduced(2 * SettingsPanel::padding);
        auto top = inner.removeFromTop(56);
        logo.setBounds(top.removeFromLeft(56));
        top.removeFromLeft(SettingsPanel::padding);
        if (tryzub)
        {
            const auto crest = top.removeFromRight(40).toFloat().reduced(1, 3);
            top.removeFromRight(SettingsPanel::padding);
            const juce::RectanglePlacement placement(juce::RectanglePlacement::centred);
            crestTransform = placement.getTransformToFit(tryzub->getDrawableBounds(), crest);
            crestOutline = tryzub->getOutlineAsPath();
            crestOutline.applyTransform(crestTransform);
        }
        heading.setBounds(top.removeFromTop(32));
        caption.setBounds(top.removeFromTop(24));
        progress.setBounds(inner.removeFromBottom(14));
        if (splash)
        {
            inner.removeFromBottom(SettingsPanel::padding);
            dedication.setBounds(inner.removeFromBottom(32));
        }
    }

private:
    const bool splash;
    juce::ImageComponent logo;
    std::unique_ptr<juce::Drawable> tryzub;
    juce::Path crestOutline;
    juce::AffineTransform crestTransform;
    juce::Label heading, caption, dedication;
    double shownAt = 0;
    double value = -1;
    juce::ProgressBar progress {value};
};
}
