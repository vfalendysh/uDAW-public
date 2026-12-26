#include "OpticalLevel.h"
#include "../../Shared/Ui/AdvancedSettingsButton.h"

namespace studio
{
void OpticalLevel::drawMeter(const PluginGraph::Plot& plot) const
{
    using reverbLab::amber;
    using reverbLab::mint;
    auto& g = plot.graphics;
    auto area = plot.area.reduced(0, 5);
    const auto start = next.load(std::memory_order_acquire);
    const auto latest = trace[(start + trace.size() - 1) % trace.size()].load(std::memory_order_relaxed);
    auto heading = area.removeFromTop(32);
    const auto legend = [&](const juce::String& title, float value, juce::Colour colour, juce::Rectangle<float> cell) {
        g.setColour(colour);
        g.fillRoundedRectangle(cell.getX(), cell.getCentreY() - 2, 14, 4, 2);
        cell.removeFromLeft(22);
        g.setFont(juce::FontOptions(14.f, juce::Font::bold));
        g.drawFittedText(title, cell.removeFromLeft(105).toNearestInt(), juce::Justification::centredLeft, 1);
        g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 20.f, juce::Font::bold));
        g.drawText(juce::String(value, 1) + " dB", cell, juce::Justification::centredLeft);
    };
    legend(tr("Reduction"), latest.reduction, mint, heading.removeFromLeft(heading.getWidth() * .5f));
    legend(tr("Memory"), latest.memory, amber, heading);
    area.removeFromTop(10);
    auto labels = area.removeFromBottom(20);
    area.removeFromLeft(28);
    area.removeFromRight(12);
    g.setFont(juce::FontOptions(12.f));
    for (int tick = 0; tick <= 4; ++tick)
    {
        const float x = area.getX() + tick * area.getWidth() * .25f;
        const float y = area.getY() + tick * area.getHeight() * .25f;
        g.setColour(mint.withAlpha(.18f));
        g.drawHorizontalLine(juce::roundToInt(y), area.getX(), area.getRight());
        g.drawVerticalLine(juce::roundToInt(x), area.getY(), area.getBottom());
        g.setColour(mint.withAlpha(.8f));
        g.drawText(juce::String(tick * 6), juce::Rectangle<float>{plot.area.getX(), y - 9, 22, 18}, juce::Justification::centredLeft);
        g.drawText(juce::String(tick - 4) + " s", juce::Rectangle<float>(40, 18).withCentre({x, labels.getCentreY()}),
                   juce::Justification::centred);
    }

    juce::Path reduction, memory;
    for (size_t i = 0; i < trace.size(); ++i)
    {
        const auto point = trace[(start + i) % trace.size()].load(std::memory_order_relaxed);
        const float x = area.getX() + area.getWidth() * static_cast<float>(i) / (trace.size() - 1);
        const auto append = [&](juce::Path& path, float db) {
            const float y = area.getY() + area.getHeight() * std::clamp(db / 24.f, 0.f, 1.f);
            if (i == 0) path.startNewSubPath(x, y);
            else path.lineTo(x, y);
        };
        append(reduction, point.reduction);
        append(memory, point.memory);
    }
    g.setColour(amber);
    g.strokePath(memory, juce::PathStrokeType(1.5f));
    g.setColour(mint);
    g.strokePath(reduction, juce::PathStrokeType(2.f));
    reduction.lineTo(area.getRight(), area.getY());
    reduction.lineTo(area.getX(), area.getY());
    reduction.closeSubPath();
    g.setColour(mint.withAlpha(.09f));
    g.fillPath(reduction);
}

class OpticalLevel::MemoryPanel final : public juce::Component
{
    using Layout = instrumentPanel::SpaceControls;

public:
    using Draft = PluginParameterDraft<std::array<float, controlCount>>;

    MemoryPanel(OpticalLevel& processor, std::shared_ptr<Draft> sound)
        : draft(std::move(sound)), recoveryControl(draft->parameter(*processor.recovery)),
          meter("Advanced settings", [this, &processor](const auto& plot) {
              auto history = plot.area;
              auto values = history.removeFromBottom(30.f);
              processor.drawMeter({plot.graphics, history});
              const auto multiplier = dials[2].getValue();
              const auto recoveryMs = recoveryControl.convertFrom0to1(recoveryControl.getValue());
              const std::array readouts {
                  juce::String(juce::roundToInt(dials[0].getValue())) + "%",
                  juce::String(juce::roundToInt(dials[1].getValue())) + " ms",
                  juce::String(multiplier, 1) + "x / " + juce::String(juce::roundToInt(multiplier * recoveryMs)) + " ms"
              };
              plot.graphics.setColour(reverbLab::amber);
              plot.graphics.setFont(juce::FontOptions(17.f, juce::Font::bold));
              for (size_t i = 0; i < readouts.size(); ++i)
              {
                  const auto centre = static_cast<float>(dials[i].getBounds().getCentreX());
                  plot.graphics.drawText(readouts[i], values.withWidth(static_cast<float>(Layout::dialPitch(3)))
                      .withCentre({centre, values.getCentreY()}), juce::Justification::centred);
              }
          })
    {
        setComponentID("optical-advanced");
        meter.setComponentID("optical-memory-response");
        meter.useInstrumentScreen(true);
        meter.setGridVisible(false);
        meter.setShowsPresetName(true);
        addAndMakeVisible(meter);
        for (size_t i = 0; i < dials.size(); ++i)
        {
            auto& host = static_cast<juce::RangedAudioParameter&>(*processor.getParameters()[quickCount + static_cast<int>(i)]);
            auto& local = draft->parameter(host);
            auto& dial = dials[i];
            instrumentPanel::styleHardwareDial(dial, labels[i], look, local);
            dial.setComponentID(host.paramID + "-dial");
            dial.setWantsKeyboardFocus(true);
            dial.setScrollWheelEnabled(false);
            addAndMakeVisible(dial);
            addAndMakeVisible(labels[i]);
            bindings[i] = std::make_unique<juce::SliderParameterAttachment>(local, dial, nullptr);
        }
    }

    ~MemoryPanel() override
    {
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        auto rack = area.removeFromBottom(Layout::dialSize + Layout::labelHeight);
        meter.setBounds(area.withTrimmedBottom(Layout::padding));
        const auto pitch = Layout::dialPitch(3);
        rack = rack.withSizeKeepingCentre(3 * pitch, rack.getHeight());
        for (size_t i = 0; i < dials.size(); ++i)
        {
            auto cell = rack.removeFromLeft(pitch);
            dials[i].setBounds(cell.removeFromTop(Layout::dialSize).withSizeKeepingCentre(Layout::dialSize, Layout::dialSize));
            labels[i].setBounds(cell);
        }
    }

private:
    std::shared_ptr<Draft> draft;
    juce::RangedAudioParameter& recoveryControl;
    reverbLab::HardwareLook look;
    std::array<ValueHintSlider, 3> dials;
    std::array<juce::Label, 3> labels;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 3> bindings;
    PluginGraph meter;
};

juce::AudioProcessorEditor* OpticalLevel::createEditor()
{
    static constexpr std::array groups {"Vocals", "Instruments", "Buses"};
    static constexpr std::array quickPresets {
        FactoryEffectPreset<controlCount>{"Even Lead", 0, {-18, 3, 10, 120, 100, 0}},
        FactoryEffectPreset<controlCount>{"Breath Detail", 0, {-23, 2, 22, 95, 85, 1}},
        FactoryEffectPreset<controlCount>{"Steady Speech", 0, {-21, 4, 6, 170, 100, 2}},
        FactoryEffectPreset<controlCount>{"Harmony Bed", 0, {-19, 2, 14, 240, 90, 1}},
        FactoryEffectPreset<controlCount>{"Round Bass", 1, {-20, 4, 18, 150, 100, 2}},
        FactoryEffectPreset<controlCount>{"Soft Strings", 1, {-16, 2, 32, 280, 85, 0}},
        FactoryEffectPreset<controlCount>{"Picked Detail", 1, {-17, 3, 26, 85, 75, 1}},
        FactoryEffectPreset<controlCount>{"Piano Bloom", 1, {-21, 2.5f, 36, 210, 80, 1}},
        FactoryEffectPreset<controlCount>{"Light Touch", 2, {-12, 1.5f, 30, 200, 100, 0}},
        FactoryEffectPreset<controlCount>{"Parallel Body", 2, {-24, 5, 9, 70, 45, 1}}
    };
    static constexpr auto factory = [] {
        auto presets = quickPresets;
        for (auto& patch : presets)
            std::copy(memoryDefaults.begin(), memoryDefaults.end(), patch.values.begin() + quickCount);
        return presets;
    }();
    auto display = std::make_unique<PluginGraph>("Optical response", [this](const auto& plot) { drawMeter(plot); });
    display->setGridVisible(false);
    display->setComponentID("optical-response");
    auto& graph = *display;
    auto* editor = new EffectEditor(*this, "Optical Level",
        "Longer peaks build memory and recover more slowly. Set the initial return with Recovery.",
        nullptr, {}, std::move(display), 112, 525,
        [](const auto& parameter) { return parameter.getParameterIndex() < quickCount; });
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::controlRow);
    auto draft = std::make_shared<MemoryPanel::Draft>(*this);
    addEffectPresets(editor, *this, "Optical Level presets", factory, groups, audition, draft);
    auto button = std::make_unique<AdvancedSettingsButton>();
    auto& settings = *button;
    editor->addHeaderAction(std::move(button));

    // Both pages share the same parameter draft, preset readout, drawer and footer.
    auto* page = graph.findParentComponentOfClass<SettingsPage>();
    if (!page) return editor;
    auto* preset = dynamic_cast<instrumentPanel::PresetName*>(page->findChildWithID("effect-current-preset"));
    juce::Viewport* strip = nullptr;
    for (auto* child : page->getChildren())
        if (auto* view = dynamic_cast<juce::Viewport*>(child)) strip = view;
    jassert(strip && preset);
    if (!strip || !preset) return editor;
    auto memory = std::make_shared<MemoryPanel>(*this, std::move(draft));
    page->addChildComponent(*memory);
    preset->toFront(false);
    page->layout = [quick = std::move(page->layout), memory, preset](juce::Rectangle<int> area) {
        if (!memory->isVisible()) return quick(area);
        memory->setBounds(area);
        preset->placeOnScreen(area.toFloat());
    };
    settings.onPageChange = [page, body = memory.get(), &graph, strip](bool advanced) {
        graph.setVisible(!advanced);
        strip->setVisible(!advanced);
        body->setVisible(advanced);
        page->resized();
    };
    return editor;
}
}
