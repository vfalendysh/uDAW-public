#pragma once

#include "SoundToolViews.h"

namespace studio
{
class SamplerPadView final : public SoundToolView
{
public:
    explicit SamplerPadView(const std::optional<SampleInstrument>&);
    ~SamplerPadView() override;
    void loadInitialFile(const juce::File&);
    void loaded(size_t slot, bool relink, SampleInstrument, const juce::String& error = {});

    std::function<void(size_t, bool, juce::File)> loadFile;
    std::function<void(size_t)> loadSelectedClip;
    std::function<std::optional<SampleInstrument>(const juce::DragAndDropTarget::SourceDetails&)> readDrag;
    std::function<void(SampleInstrument, int)> audition;
    std::function<bool(SampleInstrument)> commit;
    uint64_t loadRequest = 0;

private:
    class PadButton;
    class Waveform;
    struct Replacement { size_t slot; SamplerMedia media; };

    void select(size_t slot);
    void refresh();
    void updateSettings();
    void preview();
    void chooseFile();
    void requestFile(size_t, bool relink, const juce::File&);
    void assign(size_t, SamplerMedia);
    SampleInstrument snapshot() const;
    static juce::String padName(size_t);

    SamplerPadBank draft;
    size_t selected = 0;
    std::optional<Replacement> replacement;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Label selectedName, conflict, chokeLabel;
    std::array<juce::TextButton, SamplerPadBank::banks> banks;
    std::array<std::unique_ptr<PadButton>, SamplerPadBank::bankSize> pads;
    std::array<juce::Label, 4> labels;
    std::array<juce::Slider, 4> controls;
    juce::ComboBox choke;
    juce::ToggleButton reverse {"Reverse"};
    juce::TextButton load {"Load file..."}, useClip {"Use selected clip"}, play {"Preview"}, clear {"Clear pad"};
    juce::TextButton replace {"Replace"}, keep {"Keep pad"};
    std::unique_ptr<Waveform> waveform;
    bool loading = false;
};
}
