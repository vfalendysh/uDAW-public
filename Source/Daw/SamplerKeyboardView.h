#pragma once

#include "SoundToolViews.h"

namespace studio
{
class SamplerKeyboardView final : public SoundToolView, public juce::FileDragAndDropTarget
{
public:
    explicit SamplerKeyboardView(const std::optional<SampleInstrument>&);
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int, int) override;
    void setLoadedFiles(std::vector<SampleInstrument>, std::optional<size_t> relink, const juce::String& error);

    std::function<void(juce::StringArray, std::optional<size_t>)> loadFiles;
    std::function<bool(SampleInstrument)> commit;
    std::function<void(SampleInstrument, int)> audition;
    uint64_t mediaRequest = 0;

private:
    class KeyMap final : public juce::Component
    {
    public:
        explicit KeyMap(SamplerKeyboardView& owner) : view(owner) {}
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override;
        void mouseUp(const juce::MouseEvent&) override { edge = Edge::none; }

    private:
        enum class Edge { none, low, high };
        float boundary(int note) const;
        int noteAt(float x) const;
        SamplerKeyboardView& view;
        Edge edge = Edge::none;
        static constexpr int rangeHeight = 23;
    };

    const SamplerZone* selectedZone() const;
    size_t selectedIndex() const;
    SampleInstrument snapshot() const;
    void updateChoices(int selected);
    void refreshZone();
    void updateZone();
    void preview(int note);
    void pickFiles(bool relinkSelected);
    void requestFiles(juce::StringArray, std::optional<size_t>);
    void setLoading(bool);

    SamplerKeyboardMap keyboard;
    KeyMap keyMap{*this};
    juce::ComboBox zoneChoice;
    juce::TextButton load{"Load files..."}, relink{"Relink..."}, remove{"Remove"}, play{"Preview"};
    juce::Label zoneLabel, media;
    std::array<juce::Label, 5> labels;
    std::array<juce::Slider, 5> fields;
    std::array<juce::Label, 5> envelopeLabels;
    std::array<juce::Slider, 5> envelopeFields;
    std::unique_ptr<juce::FileChooser> picker;
    bool loading = false;
};
}
