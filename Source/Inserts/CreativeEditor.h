#pragma once

#include "../Shared/Ui/EffectPresets.h"
#include "../Shared/Ui/InstrumentPanel.h"

namespace studio
{
// The display and the dials edit one draft. The processor owns the audition
// so a visual gesture cannot leak into an offline render before Apply.
template <class Effect, class Visual>
class CreativeEditor final : public juce::AudioProcessorEditor
{
    using Sound = typename Effect::Sound;
    static constexpr auto count = Effect::controlCount;
    static constexpr int gap = SettingsPanel::padding;

    class Readout final : public juce::Component
    {
    public:
        explicit Readout(CreativeEditor& parent) : owner(parent) { addAndMakeVisible(name); }
        void resized() override { name.placeOnScreen(getLocalBounds().toFloat()); }
        void paint(juce::Graphics& g) override
        {
            reverbLab::screen(g, getLocalBounds().toFloat());
            auto area = getLocalBounds().reduced(18, gap);
            auto values = area.removeFromRight(area.getWidth() / 2);
            const auto cellWidth = values.getWidth() / 2;
            g.setFont(juce::FontOptions(14.f, juce::Font::bold));
            for (auto i : {Visual::xControl, Visual::yControl})
            {
                auto& p = owner.draft.parameter(owner.effect.control(i));
                const auto label = owner.effect.control(i).getName(48);
                g.setColour(reverbLab::amber);
                g.drawFittedText(label + "  " + p.getText(p.getValue(), 24), values.removeFromLeft(cellWidth),
                                 juce::Justification::centredRight, 1);
            }
        }
        instrumentPanel::PresetName name {"creative-preset-name"};
    private:
        CreativeEditor& owner;
    };

public:
    template<class Bank, class Groups>
    CreativeEditor(Effect& processor, const char* name, const char* subtitle, const char* libraryName,
                   const Bank& bank, const Groups& groups)
        : AudioProcessorEditor(processor), effect(processor), player(processor.presetAudition()), draft(processor),
          page(name, subtitle, TrackBadge::effects, 0), readout(*this), visual(processor, draft)
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(readout);
        visual.setComponentID("creative-visual");
        page.addAndMakeVisible(visual);
        for (size_t i = 0; i < count; ++i)
        {
            auto& parameter = effect.control(i);
            auto& dial = dials[i];
            instrumentPanel::styleHardwareDial(dial, labels[i], hardware, parameter);
            dial.setComponentID(parameter.paramID + "-dial");
            dial.setScrollWheelEnabled(false);
            dial.setPopupDisplayEnabled(true, false, nullptr);
            dial.setTooltip(parameter.getName(64));
            page.addAndMakeVisible(dial);
            page.addAndMakeVisible(labels[i]);
            bindings[i] = std::make_unique<juce::SliderParameterAttachment>(draft.parameter(parameter), dial);
            dial.onValueChange = [this] {
                readout.repaint();
                visual.repaint();
            };
        }
        page.layout = [this](juce::Rectangle<int> area) {
            readout.setBounds(area.removeFromTop(54));
            area.removeFromTop(gap);
            visual.setBounds(area.removeFromTop(300));
            area.removeFromTop(gap);
            const auto left = area.getX(), w = area.getWidth();
            for (int i = 0; i < static_cast<int>(count); ++i)
            {
                auto cell = area.withLeft(left + i * w / static_cast<int>(count))
                                .withRight(left + (i + 1) * w / static_cast<int>(count));
                instrumentPanel::placeCompactKnob(cell, dials[i], labels[i]);
            }
        };
        draft.onPreview = [this](const Sound&) { player.preview(draft.denormalizedEdits()); };
        auto [browser, names] = makeEffectPresetBrowser(player.browserState, libraryName, bank, groups);
        readout.name.names = std::move(names);
        readout.name.current = [this, &bank]() -> std::optional<size_t> {
            const auto current = draft.values();
            for (size_t i = 0; i < bank.size(); ++i)
            {
                const auto preset = effect.normalized(bank[i].values);
                if (std::equal(current.begin(), current.end(), preset.begin(),
                               [](float a, float b) { return std::abs(a - b) < .00001f; })) return i;
            }
            return {};
        };
        readout.name.refresh();
        browser->onPreview = [this, &bank](const SoundPresetBrowser::Patch& patch) {
            draft.select(effect.normalized(bank[patch.preset].values));
            readout.name.refresh();
            return juce::String{};
        };
        setSize(928, 534);
        presets = std::make_unique<PluginPresetPanel>(*this, page, player.panelOpen, std::move(browser),
                                                     "effect-factory-presets", "effect-presets-browser");
        presets->current = readout.name.current;
        presets->usePresetFooter("effect-presets", [this] { finish(false); }, [this] { finish(true); });
    }

    ~CreativeEditor() override
    {
        player.stop();
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }
    void resized() override { if (presets) presets->layoutFooter(); }
    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }

private:
    void finish(bool keep)
    {
        draft.finish(keep);
        player.stop();
        readout.name.refresh();
        readout.repaint();
        visual.repaint();
    }

    Effect& effect;
    typename Effect::Audition& player;
    PluginParameterDraft<Sound> draft;
    SettingsPage page;
    Readout readout;
    Visual visual;
    reverbLab::HardwareLook hardware;
    std::array<ValueHintSlider, count> dials;
    std::array<juce::Label, count> labels;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, count> bindings;
    std::unique_ptr<PluginPresetPanel> presets;
    juce::TooltipWindow tips {this, 550};
};
}
