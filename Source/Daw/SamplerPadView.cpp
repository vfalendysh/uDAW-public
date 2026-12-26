#include "SamplerPadView.h"
#include "AudioFileFormats.h"
#include "SamplerZones.h"
#include "SettingsSliderRail.h"

namespace studio
{
namespace
{
constexpr auto padDrag = "udaw-sampler-clip";
constexpr int gap = SettingsPanel::padding;
constexpr int padWidth = 85, padHeight = 45;
constexpr int gridWidth = 4 * padWidth + 3 * gap;
constexpr int waveformHeight = 48;
constexpr int bodyHeight = waveformHeight + gap + 6 * (SettingsPanel::rowHeight + gap);
constexpr std::array fields {"Gain (dB)", "Pan (%)", "Tune (semitones)", "Velocity response (%)"};
constexpr std::array ids {"sampler-pad-gain", "sampler-pad-pan", "sampler-pad-tune", "sampler-pad-velocity"};

void place(juce::Rectangle<int>& row, juce::Component& component, int width)
{
    component.setBounds(row.removeFromLeft(width));
    row.removeFromLeft(gap);
}
}

class SamplerPadView::PadButton final : public juce::TextButton, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget
{
public:
    explicit PadButton(SamplerPadView& view) : owner(view)
    {
        styleButton(*this);
        setWantsKeyboardFocus(true);
        onClick = [this] { owner.select(slot); };
    }
    void show(size_t index, const SamplerPad& pad, bool active)
    {
        slot = index;
        padId = padName(index);
        padDetail = !pad.media ? tr("Empty") : pad.media->source ? pad.media->name() : tr("Missing");
        const auto caption = padId + "  " + padDetail;
        setButtonText(caption);
        setTitle(caption);
        setTooltip(trf("{0}, MIDI {1}", {caption, juce::String(SamplerPadBank::firstNote + static_cast<int>(slot))}));
        setColour(juce::TextButton::buttonColourId, active ? interfaceColours.active : background.brighter(0.12f));
        setColour(juce::TextButton::textColourOffId, active || (pad.media && pad.media->source) ? studio::text : secondary);
    }
    void paintButton(juce::Graphics& g, bool hovered, bool down) override
    {
        getLookAndFeel().drawButtonBackground(g, *this, findColour(buttonColourId), hovered, down);
        auto rows = getLocalBounds().reduced(SettingsPanel::padding / 2, 4);
        g.setColour(findColour(textColourOffId).withMultipliedAlpha(isEnabled() ? 1.0f : 0.55f));
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(padId, rows.removeFromTop(18), juce::Justification::centred, false);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText(padDetail, rows, juce::Justification::centred, true);
        if (isEnabled() && hasKeyboardFocus(false))
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(2), 3, 1.5f);
    }
    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        return !owner.loading && !owner.replacement && files.size() == 1 && AudioFileFormats::canImport(juce::File(files[0]));
    }
    void filesDropped(const juce::StringArray& files, int, int) override
    {
        if (isInterestedInFileDrag(files)) owner.requestFile(slot, false, juce::File(files[0]));
    }
    bool isInterestedInDragSource(const SourceDetails& details) override
    {
        return !owner.loading && !owner.replacement && details.description.toString() == padDrag;
    }
    void itemDropped(const SourceDetails& details) override
    {
        if (isInterestedInDragSource(details) && owner.readDrag)
            if (auto sample = owner.readDrag(details)) owner.loaded(slot, false, std::move(*sample));
    }
    void mouseDoubleClick(const juce::MouseEvent&) override
    {
        owner.select(slot);
        owner.preview();
    }

private:
    SamplerPadView& owner;
    size_t slot = 0;
    juce::String padId, padDetail;
};

class SamplerPadView::Waveform final : public juce::Component
{
public:
    explicit Waveform(const SamplerPadView& view) : owner(view) {}
    void paint(juce::Graphics& g) override
    {
        g.fillAll(background);
        const auto middle = static_cast<float>(getHeight()) * 0.5f;
        g.setColour(grid);
        g.drawHorizontalLine(getHeight() / 2, 0, static_cast<float>(getWidth()));
        const auto& pad = owner.draft.pads[owner.selected];
        if (!pad.media || !pad.media->source || getWidth() <= 0) return;
        const auto& media = *pad.media;
        const auto& source = *media.source;
        const auto begin = std::clamp(static_cast<int>(std::floor(media.in * source.rate)), 0, source.frameCount() - 1);
        const auto end = std::clamp(static_cast<int>(std::ceil(media.out * source.rate)), begin + 1, source.frameCount());
        const auto* left = source.samples.getReadPointer(0);
        const auto* right = source.samples.getReadPointer(source.channels() - 1);
        g.setColour(accent);
        for (int x = 0; x < getWidth(); ++x)
        {
            const auto column = pad.reverse ? getWidth() - 1 - x : x;
            const auto offset = static_cast<int>((end - begin) * static_cast<int64_t>(column) / getWidth());
            const auto next = static_cast<int>((end - begin) * static_cast<int64_t>(column + 1) / getWidth());
            const auto stride = std::max(1, (next - offset) / 8);
            float magnitude = 0;
            for (int sampleIndex = offset; sampleIndex < std::max(offset + 1, next); sampleIndex += stride)
                magnitude = std::max({magnitude, std::abs(left[begin + sampleIndex]), std::abs(right[begin + sampleIndex])});
            const auto height = middle * std::min(1.0f, magnitude);
            g.drawVerticalLine(x, middle - height, middle + height);
        }
    }
private:
    const SamplerPadView& owner;
};

SamplerPadView::SamplerPadView(const std::optional<SampleInstrument>& initial)
    : SoundToolView("Drum Pads", "Drop a file or Shift+Alt-drag an audio clip onto a pad.", TrackBadge::drumMachine, "Pad bank"),
      draft(initial && initial->padBank ? *initial->padBank : SamplerPadBank{})
{
    waveform = std::make_unique<Waveform>(*this);
    waveform->setComponentID("sampler-pad-waveform");
    panelContent.addAndMakeVisible(*waveform);
    SettingsPanel::styleLabel(selectedName, "");
    SettingsPanel::styleLabel(conflict, "");
    selectedName.setComponentID("sampler-pad-selected");
    conflict.setComponentID("sampler-pad-conflict");
    panelContent.addAndMakeVisible(selectedName);
    panelContent.addChildComponent(conflict);

    for (size_t i = 0; i < banks.size(); ++i)
    {
        auto& bank = banks[i];
        bank.setButtonText(trf("Bank {0}", {juce::String::charToString(static_cast<juce::juce_wchar>('A' + i))}));
        bank.setComponentID("sampler-pad-bank-" + juce::String(static_cast<int>(i)));
        styleButton(bank);
        setUiTitle(bank, bank.getButtonText());
        bank.setWantsKeyboardFocus(true);
        panelContent.addAndMakeVisible(bank);
        bank.onClick = [this, i] { select(i * SamplerPadBank::bankSize); };
    }
    for (size_t i = 0; i < pads.size(); ++i)
    {
        pads[i] = std::make_unique<PadButton>(*this);
        pads[i]->setComponentID("sampler-pad-cell-" + juce::String(static_cast<int>(i)));
        panelContent.addAndMakeVisible(*pads[i]);
    }

    constexpr std::array minima {-60.0, -100.0, -24.0, 0.0};
    constexpr std::array maxima {12.0, 100.0, 24.0, 100.0};
    for (size_t i = 0; i < controls.size(); ++i)
    {
        configureSlider(controls[i], minima[i], maxima[i], i == 0 || i == 2 ? 0.1 : 1, 0);
        alignSettingsSliderRail(controls[i]);
        addRow(labels[i], controls[i], fields[i]);
        controls[i].setComponentID(ids[i]);
        controls[i].onValueChange = [this] { updateSettings(); };
    }
    SettingsPanel::styleChoice(choke, "Choke group");
    choke.addItem(tr("No choke group"), 1);
    for (int i = 1; i <= SamplerPad::chokeGroups; ++i) choke.addItem(juce::String(i), i + 1);
    choke.setComponentID("sampler-pad-choke");
    addRow(chokeLabel, choke, "Choke group");
    choke.onChange = [this] { updateSettings(); };
    setUiCaption(reverse, "Reverse");
    setUiTitle(reverse, "Reverse");
    reverse.setComponentID("sampler-pad-reverse");
    panelContent.addAndMakeVisible(reverse);
    reverse.onClick = [this] { updateSettings(); };

    for (auto* button : {&load, &useClip, &play, &clear, &replace, &keep})
    {
        const auto caption = button->getButtonText();
        setUiCaption(*button, caption);
        setUiTitle(*button, caption);
        styleButton(*button);
        button->setWantsKeyboardFocus(true);
        panelContent.addAndMakeVisible(*button);
    }
    load.setComponentID("sampler-pad-load");
    useClip.setComponentID("sampler-pad-use-clip");
    play.setComponentID("sampler-pad-preview");
    clear.setComponentID("sampler-pad-clear");
    replace.setComponentID("sampler-pad-replace");
    keep.setComponentID("sampler-pad-keep");
    load.onClick = [this] { chooseFile(); };
    useClip.onClick = [this] {
        if (!loadSelectedClip || loading) return;
        loading = true;
        setStatus("Rendering the selected clip...");
        refresh();
        loadSelectedClip(selected);
    };
    play.onClick = [this] { preview(); };
    clear.onClick = [this] { draft.pads[selected] = {}; refresh(); };
    replace.onClick = [this] {
        if (!replacement) return;
        draft.pads[replacement->slot].media = std::move(replacement->media);
        replacement.reset();
        refresh();
    };
    keep.onClick = [this] { replacement.reset(); refresh(); };
    done.setComponentID("sampler-pads-apply");
    cancel.setComponentID("sampler-pads-cancel");
    apply = [this] {
        if (loading || replacement || !draft.valid()) return false;
        if (!commit || !commit(snapshot()))
        {
            setStatus("The sampler track changed. Reopen Drum pads to edit it.");
            return false;
        }
        return true;
    };
    cancel.onClick = [this] { if (audition) audition({}, -1); close(); };

    layout = [this](juce::Rectangle<int> area) {
        area = withScrollGutter(area);
        auto header = SettingsPanel::nextRow(area);
        auto tabs = header.removeFromLeft(gridWidth);
        for (auto& bank : banks) place(tabs, bank, padWidth);
        header.removeFromLeft(gap);
        selectedName.setBounds(header);
        auto body = area.removeFromTop(bodyHeight);
        auto cells = body.removeFromLeft(gridWidth);
        for (int y = 0; y < 4; ++y)
        {
            auto row = cells.removeFromTop(padHeight);
            for (int x = 0; x < 4; ++x)
                place(row, *pads[static_cast<size_t>(4 * y + x)], padWidth);
            cells.removeFromTop(gap);
        }
        body.removeFromLeft(gap);
        waveform->setBounds(body.removeFromTop(waveformHeight));
        body.removeFromTop(gap);
        for (size_t i = 0; i < controls.size(); ++i)
            placeRow(body, labels[i], controls[i]);
        placeRow(body, chokeLabel, choke);
        reverse.setBounds(SettingsPanel::nextRow(body).withTrimmedLeft(SettingsPanel::labelWidth + gap));

        const auto actions = SettingsPanel::nextRow(area).withLeft(choke.getX());
        const auto preview = SettingsPanel::nextRow(area).withLeft(choke.getX());
        const auto firstWidth = (actions.getWidth() - gap) * 45 / 100;
        const auto left = [&](juce::Rectangle<int> row) { return row.withWidth(firstWidth); };
        const auto right = [&](juce::Rectangle<int> row) { return row.withTrimmedLeft(firstWidth + gap); };
        load.setBounds(left(actions));
        useClip.setBounds(right(actions));
        play.setBounds(left(preview));
        clear.setBounds(right(preview));
        conflict.setBounds(actions.withLeft(gridWidth + gap));
        replace.setBounds(left(preview));
        keep.setBounds(right(preview));
    };
    const auto height = bodyHeight + 3 * SettingsPanel::rowHeight + 2 * gap;
    setPreferredContentSize(899, height, height);
    refresh();
}

SamplerPadView::~SamplerPadView() = default;

juce::String SamplerPadView::padName(size_t index)
{
    const auto number = static_cast<int>(index % SamplerPadBank::bankSize + 1);
    return juce::String::charToString(static_cast<juce::juce_wchar>('A' + index / SamplerPadBank::bankSize)) +
           (number < 10 ? "0" : "") + juce::String(number);
}

void SamplerPadView::select(size_t slot)
{
    if (slot >= draft.pads.size() || replacement) return;
    selected = slot;
    refresh();
}

void SamplerPadView::refresh()
{
    const auto& pad = draft.pads[selected];
    const auto available = !loading && !replacement;
    const auto bank = selected / SamplerPadBank::bankSize;
    for (size_t i = 0; i < banks.size(); ++i)
    {
        banks[i].setColour(juce::TextButton::buttonColourId, i == bank ? interfaceColours.active : panel);
        banks[i].setEnabled(available);
    }
    for (size_t i = 0; i < pads.size(); ++i)
    {
        const auto slot = bank * SamplerPadBank::bankSize + i;
        pads[i]->show(slot, draft.pads[slot], slot == selected);
        pads[i]->setEnabled(available);
    }
    auto title = trf("{0} / MIDI {1}", {padName(selected),
        juce::String(SamplerPadBank::firstNote + static_cast<int>(selected))});
    if (pad.media)
        title += " / " + (pad.media->source ? pad.media->name() : trf("{0} (missing)", {pad.media->name()}));
    selectedName.setText(title, juce::dontSendNotification);
    const auto editable = available && pad.media.has_value();
    const std::array<double, 4> values {pad.gainDb, pad.pan * 100.0, pad.tune, pad.velocity * 100.0};
    for (size_t i = 0; i < controls.size(); ++i)
    {
        controls[i].setEnabled(editable);
        controls[i].setValue(values[i], juce::dontSendNotification);
    }
    reverse.setEnabled(editable);
    reverse.setToggleState(pad.reverse, juce::dontSendNotification);
    choke.setEnabled(editable);
    choke.setSelectedId(pad.choke + 1, juce::dontSendNotification);
    const auto loadText = pad.media && !pad.media->source ? "Relink..." : "Load file...";
    setUiCaption(load, loadText);
    setUiTitle(load, loadText);
    load.setEnabled(available);
    useClip.setEnabled(available);
    play.setEnabled(editable && pad.media->source);
    clear.setEnabled(editable);
    done.setEnabled(available);
    for (auto* action : {&load, &useClip, &play, &clear})
        action->setVisible(!replacement);
    conflict.setVisible(replacement.has_value());
    replace.setVisible(replacement.has_value());
    keep.setVisible(replacement.has_value());
    if (replacement)
    {
        const auto& old = draft.pads[replacement->slot].media;
        conflict.setText(trf("Replace {0} on {1} with {2}?", {old->name(), padName(replacement->slot), replacement->media.name()}),
                         juce::dontSendNotification);
    }
    waveform->repaint();
}

void SamplerPadView::updateSettings()
{
    auto& pad = draft.pads[selected];
    if (loading || replacement || !pad.media) return;
    pad.gainDb = static_cast<float>(controls[0].getValue());
    pad.pan = static_cast<float>(controls[1].getValue() / 100);
    pad.tune = static_cast<float>(controls[2].getValue());
    pad.velocity = static_cast<float>(controls[3].getValue() / 100);
    pad.choke = choke.getSelectedId() - 1;
    pad.reverse = reverse.getToggleState();
    waveform->repaint();
}

SampleInstrument SamplerPadView::snapshot() const
{
    SampleInstrument sample;
    sample.padBank = std::make_shared<const SamplerPadBank>(draft);
    return sample;
}

void SamplerPadView::preview()
{
    if (loading || replacement) return;
    const auto& pad = draft.pads[selected];
    if (audition && pad.media && pad.media->source)
        audition(snapshot(), SamplerPadBank::firstNote + static_cast<int>(selected));
}

void SamplerPadView::chooseFile()
{
    if (loading || replacement || chooser) return;
    const auto slot = selected;
    const auto& pad = draft.pads[slot];
    const auto relink = pad.media && !pad.media->source;
    chooser = std::make_unique<juce::FileChooser>(tr(relink ? "Relink pad audio" : "Load pad audio"),
                                                   juce::File{}, AudioFileFormats::fileFilter());
    const juce::Component::SafePointer<SamplerPadView> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe, slot, relink](const juce::FileChooser& picker) {
            auto* view = safe.getComponent();
            if (!view) return;
            const auto file = picker.getResult();
            view->chooser.reset();
            if (view->isShowing() && file != juce::File{}) view->requestFile(slot, relink, file);
        });
}

void SamplerPadView::loadInitialFile(const juce::File& file)
{
    if (file != juce::File{}) requestFile(selected, false, file);
}

void SamplerPadView::requestFile(size_t slot, bool relink, const juce::File& file)
{
    if (loading || replacement || !loadFile) return;
    select(slot);
    loading = true;
    setStatus("Loading sample...");
    refresh();
    loadFile(slot, relink, file);
}

void SamplerPadView::loaded(size_t slot, bool relink, SampleInstrument sample, const juce::String& error)
{
    loading = false;
    if (slot >= draft.pads.size() || error.isNotEmpty() || !sample.source)
    {
        setStatus(error.isNotEmpty() ? error : "Could not load the pad sample.");
        refresh();
        return;
    }
    auto media = samplerMedia(sample);
    if (relink)
    {
        auto& pad = draft.pads[slot];
        if (!pad.media || !relinkSamplerMedia(*pad.media, media.source))
            setStatus("Choose audio long enough for this pad's saved trim.");
        else
            setStatus("Pad audio restored.");
    }
    else
        assign(slot, std::move(media));
    refresh();
}

void SamplerPadView::assign(size_t slot, SamplerMedia media)
{
    if (!media.valid()) { setStatus("The sample trim is invalid."); return; }
    selected = slot;
    auto& pad = draft.pads[slot];
    if (pad.media)
        replacement = Replacement{slot, std::move(media)};
    else
        pad.media = std::move(media);
    setStatus({});
}
}
