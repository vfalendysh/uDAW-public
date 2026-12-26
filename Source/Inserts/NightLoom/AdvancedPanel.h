#pragma once

#include "../../Shared/Ui/AdvancedSettingsButton.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio::nightLoom
{
inline constexpr size_t quickCount = 8;
enum Detail : size_t { attack, release, cutoff, roomSize, wetMix, damping, driftRate, pitchDepth, panDepth, detailCount };
inline constexpr size_t controlCount = quickCount + detailCount;
inline constexpr float automatic = -1.f;
using Details = std::array<float, detailCount>;
using Draft = PluginParameterDraft<std::array<float, controlCount>>;

// Auto follows the original macros continuously, including host automation.
// Explicit times are milliseconds. The DSP keeps the original seconds and
// unit-interval calculations on the Auto path to preserve old renders.
inline Details resolve(float bloom, float tone, float space, float drift, Details values)
{
    const auto use = [&](Detail index, float fallback, float scale) {
        return values[index] < 0 ? fallback : values[index] * scale;
    };
    return {
        std::max(.001f, use(attack, .045f + 2.3f * bloom * bloom, .001f)),
        std::max(.001f, use(release, .15f + 1.4f * bloom, .001f)),
        std::max(20.f, use(cutoff, 290.f + 6500.f * tone * tone, 1.f)),
        use(roomSize, .42f + .44f * space, .01f), use(wetMix, space, .01f),
        use(damping, .72f - .34f * tone, .01f),
        use(driftRate, drift, .01f), use(pitchDepth, drift, .01f), use(panDepth, drift, .01f)
    };
}

class AdvancedPanel final : public juce::Component, private juce::Timer
{
    using Layout = instrumentPanel::SpaceControls;
    static constexpr int gap = Layout::padding;
    static constexpr int readoutHeight = 18;

public:
    AdvancedPanel(juce::AudioProcessor& processor, std::shared_ptr<Draft> sound) : draft(std::move(sound))
    {
        setComponentID("night-loom-advanced");
        for (size_t i = 0; i < controls.size(); ++i)
        {
            auto& host = static_cast<juce::RangedAudioParameter&>(*processor.getParameters()[static_cast<int>(i)]);
            controls[i] = &draft->parameter(host);
            if (i < quickCount) continue;
            const auto index = i - quickCount;
            auto& dial = dials[index];
            instrumentPanel::styleHardwareDial(dial, labels[index], look, *controls[i]);
            dial.setComponentID(host.paramID + "-dial");
            dial.setScrollWheelEnabled(false);
            dial.setWantsKeyboardFocus(true);
            addAndMakeVisible(dial);
            addAndMakeVisible(labels[index]);
            attachments[index] = std::make_unique<juce::SliderParameterAttachment>(*controls[i], dial, nullptr);
            dial.onValueChange = [this] { repaint(); };
        }
        startTimerHz(12);
    }

    ~AdvancedPanel() override
    {
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }

    static void install(EffectEditor& editor, PluginGraph& graph, std::shared_ptr<Draft> draft)
    {
        // The layout callback receives the body after the drawer has reserved
        // its space. Keep both pages bound to the same draft and footer.
        auto* page = graph.findParentComponentOfClass<SettingsPage>();
        if (!page) return;
        auto* preset = dynamic_cast<instrumentPanel::PresetName*>(page->findChildWithID("effect-current-preset"));
        juce::Viewport* strip = nullptr;
        for (auto* child : page->getChildren())
            if (auto* view = dynamic_cast<juce::Viewport*>(child)) strip = view;
        jassert(strip && preset);
        if (!strip || !preset) return;
        auto body = std::make_shared<AdvancedPanel>(*editor.getAudioProcessor(), std::move(draft));
        page->addChildComponent(*body);
        preset->toFront(false);
        page->layout = [quick = std::move(page->layout), body, preset](juce::Rectangle<int> area) {
            if (!body->isVisible()) return quick(area);
            body->setBounds(area);
            preset->placeOnScreen(area.toFloat());
            preset->setSize(body->screenWidth() - 2 * (reverbLab::screenGlassInset + gap), preset->getHeight());
        };
        auto button = std::make_unique<AdvancedSettingsButton>();
        button->onPageChange = [page, panel = body.get(), &graph, strip](bool advanced) {
            graph.setVisible(!advanced);
            strip->setVisible(!advanced);
            panel->setVisible(advanced);
            page->resized();
        };
        editor.addHeaderAction(std::move(button));
    }

    void resized() override
    {
        for (size_t index = 0; index < dials.size(); ++index)
        {
            auto row = section(static_cast<int>(index / 3)).withTrimmedLeft(screenWidth() + gap);
            const auto width = row.getWidth() / 3;
            auto column = row.withX(row.getX() + static_cast<int>(index % 3) * width).withWidth(width);
            constexpr auto height = Layout::dialSize + Layout::labelHeight + readoutHeight;
            column = column.withSizeKeepingCentre(width, height);
            dials[index].setBounds(column.removeFromTop(Layout::dialSize).withSizeKeepingCentre(Layout::dialSize, Layout::dialSize));
            labels[index].setBounds(column.removeFromTop(Layout::labelHeight));
            readouts[index] = column;
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto value = [this](size_t i) { return controls[i]->convertFrom0to1(controls[i]->getValue()); };
        Details settings {};
        for (size_t i = 0; i < settings.size(); ++i) settings[i] = value(i + quickCount);
        const auto sound = resolve(value(3) * .01f, value(5) * .01f, value(6) * .01f, value(4) * .01f, settings);
        reverbLab::screen(g, getLocalBounds().withWidth(screenWidth()).toFloat());
        for (int group = 0; group < 3; ++group)
        {
            auto area = section(group).withWidth(screenWidth()).reduced(gap + reverbLab::screenGlassInset, gap);
            g.setColour(reverbLab::mint);
            g.setFont(juce::FontOptions(13.f, juce::Font::bold));
            g.drawFittedText(tr(group == 0 ? "Envelope" : group == 1 ? "Reverb" : "Motion"),
                             area.removeFromTop(20), juce::Justification::centredLeft, 1);
            const PluginGraph::Plot plot{g, area.reduced(1, 4).toFloat()};
            plot.drawGrid(reverbLab::mint.withAlpha(.16f));
            if (group == 0)
            {
                const auto peak = 1.f - std::exp(-1.5f / sound[attack]);
                plot.curve([&](float x) {
                    return x < .5f ? 1.f - std::exp(-3.f * x / sound[attack])
                                    : peak * std::exp(-3.f * (x - .5f) / sound[release]);
                }, reverbLab::mint);
                plot.marker(.5f, peak, reverbLab::amber);
            }
            else if (group == 1)
            {
                for (int i = 0; i < 30; ++i)
                {
                    const auto x = (i + .5f) / 30.f;
                    const auto level = sound[wetMix] * std::exp(-x * (5.f - 4.f * sound[roomSize]));
                    plot.bar(x, level, reverbLab::mint.withAlpha(.6f));
                    plot.bar(x, level * (1.f - x * sound[damping]), reverbLab::amber, 2.f);
                }
            }
            else
            {
                const auto phase = (1.f + sound[driftRate] * 2.f) * juce::MathConstants<float>::twoPi;
                plot.curve([&](float x) { return .5f + .45f * sound[pitchDepth] * std::sin(x * phase); }, reverbLab::mint);
                plot.curve([&](float x) { return .5f + .45f * sound[panDepth] * std::sin(.54f * x * phase); }, reverbLab::amber);
            }
        }
        g.setFont(juce::FontOptions(12.f));
        g.setColour(reverbLab::ink);
        for (size_t i = 0; i < settings.size(); ++i)
        {
            const auto scale = i < cutoff ? 1000.f : i == cutoff ? 1.f : 100.f;
            const auto unit = i < cutoff ? " ms" : i == cutoff ? " Hz" : "%";
            const auto prefix = settings[i] < 0 ? tr("Auto") + " " : juce::String{};
            g.drawFittedText(prefix + juce::String(juce::roundToInt(scale * sound[i])) + unit,
                             readouts[i], juce::Justification::centred, 1);
        }
    }

private:
    int screenWidth() const { return getWidth() - gap - 3 * Layout::dialPitch(5); }
    juce::Rectangle<int> section(int index) const
    {
        auto bounds = getLocalBounds().withTrimmedTop(3 * gap).withTrimmedBottom(gap);
        const auto height = bounds.getHeight() / 3;
        return bounds.withY(bounds.getY() + index * height).withHeight(height);
    }
    void timerCallback() override { if (isShowing()) repaint(); }

    std::shared_ptr<Draft> draft;
    reverbLab::HardwareLook look;
    std::array<juce::RangedAudioParameter*, controlCount> controls {};
    std::array<ValueHintSlider, detailCount> dials;
    std::array<juce::Label, detailCount> labels;
    std::array<juce::Rectangle<int>, detailCount> readouts;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, detailCount> attachments;
};
}
