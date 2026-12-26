#include "SamplerKeyboardView.h"
#include "AudioFileFormats.h"
#include "SamplerZones.h"
#include "SettingsSliderRail.h"

namespace studio
{
namespace
{
constexpr int mapHeight = 61;
constexpr std::array names {"Lowest MIDI note", "Highest MIDI note", "Root MIDI note", "Trim start (s)", "Trim end (s)"};
constexpr std::array ids {"sampler-zone-low", "sampler-zone-high", "sampler-zone-root", "sampler-zone-in", "sampler-zone-out"};

bool canLoad(const juce::StringArray& paths)
{
    return !paths.isEmpty() && paths.size() <= SamplerKeyboardMap::maxZones &&
           std::all_of(paths.begin(), paths.end(), [](const auto& path) { return AudioFileFormats::canImport(juce::File(path)); });
}

juce::String noteName(int note)
{
    return juce::MidiMessage::getMidiNoteName(note, true, true, 4);
}

double noteValue(const juce::String& input, double current)
{
    const auto value = input.trim();
    if (value.isNotEmpty() && value.containsOnly("0123456789"))
        return std::clamp(value.getDoubleValue(), 0.0, 127.0);
    for (int note = 0; note < 128; ++note)
        if (noteName(note).equalsIgnoreCase(value))
            return note;
    return current;
}
}

SamplerKeyboardView::SamplerKeyboardView(const std::optional<SampleInstrument>& sample)
    : SoundToolView("Sampler Keyboard Map", "Drop audio files to replace the map in order. The first matching zone plays.",
                    TrackBadge::sample, "Keyboard zones")
{
    if (sample && sample->keyboard)
        keyboard = *sample->keyboard;
    else if (sample && sample->valid() && sample->slices == 0 && sample->grainMs == 0)
        keyboard.zones.push_back(samplerZone(*sample));

    addRow(zoneLabel, zoneChoice, "Zone priority");
    SettingsPanel::styleChoice(zoneChoice, "Zone priority");
    zoneChoice.setComponentID("sampler-zone-choice");
    zoneChoice.onChange = [this] { refreshZone(); };
    SettingsPanel::styleLabel(media, "");
    media.setComponentID("sampler-zone-source");
    panelContent.addAndMakeVisible(media);
    keyMap.setComponentID("sampler-zone-map");
    setUiTitle(keyMap, "Keyboard ranges");
    setUiTooltip(keyMap, "Drag a selected range edge to resize it. Click a key to hear the map.");
    panelContent.addAndMakeVisible(keyMap);

    for (auto* button : {&load, &relink, &remove, &play})
    {
        setUiTitle(*button, button->getButtonText());
        styleButton(*button);
        button->setWantsKeyboardFocus(true);
        panelContent.addAndMakeVisible(*button);
    }
    load.setComponentID("sampler-zone-load");
    relink.setComponentID("sampler-zone-relink");
    load.onClick = [this] { pickFiles(false); };
    relink.onClick = [this] { pickFiles(true); };
    remove.onClick = [this] {
        const auto index = selectedIndex();
        if (index >= keyboard.zones.size()) return;
        keyboard.zones.erase(keyboard.zones.begin() + static_cast<std::ptrdiff_t>(index));
        updateChoices(juce::jmin(static_cast<int>(index), static_cast<int>(keyboard.zones.size()) - 1));
    };
    play.setComponentID("sampler-zone-preview");
    play.onClick = [this] {
        if (const auto* zone = selectedZone())
            preview(std::clamp(zone->root, zone->low, zone->high));
    };

    for (size_t i = 0; i < fields.size(); ++i)
    {
        configureSlider(fields[i], 0, i < 3 ? 127 : 1, i < 3 ? 1 : 0, 0);
        alignSettingsSliderRail(fields[i]);
        if (i < 3)
        {
            fields[i].textFromValueFunction = [](double value) { return noteName(juce::roundToInt(value)); };
            fields[i].valueFromTextFunction = [this, i](const juce::String& input) {
                return noteValue(input, fields[i].getValue());
            };
            fields[i].updateText();
        }
        fields[i].setComponentID(ids[i]);
        addRow(labels[i], fields[i], names[i]);
        fields[i].onValueChange = [this] { updateZone(); };
    }
    fields[3].setNumDecimalPlacesToDisplay(4);
    fields[4].setNumDecimalPlacesToDisplay(4);
    const auto envelopeRow = [this](size_t index, const char* id, const char* title, int SamplerEnvelope::*member,
                                    int low, int high, int midpoint, const char* tip) {
        auto& slider = envelopeFields[index];
        configureSlider(slider, low, high, 1, keyboard.envelope.*member);
        alignSettingsSliderRail(slider);
        slider.setSkewFactorFromMidPoint(midpoint);
        slider.setComponentID(id);
        addRow(envelopeLabels[index], slider, title);
        setUiTooltip(slider, tip);
        slider.onValueChange = [this, index, member] {
            keyboard.envelope.*member = juce::roundToInt(envelopeFields[index].getValue());
        };
    };
    envelopeRow(0, "sampler-amp-attack", "Amp attack (ms)", &SamplerEnvelope::attackMs, 1, 1000, 50,
                "Fade in each note across the entire keyboard.");
    envelopeRow(1, "sampler-amp-release", "Amp release (ms)", &SamplerEnvelope::releaseMs, 1, 2000, 150,
                "Fade out each note after key release.");
    envelopeRow(2, "sampler-filter-start", "Filter start (Hz)", &SamplerEnvelope::filterStartHz, 40, 20000, 1400,
                "Low-pass cutoff when a note starts. Raise filter decay to enable the filter.");
    envelopeRow(3, "sampler-filter-end", "Filter end (Hz)", &SamplerEnvelope::filterEndHz, 40, 20000, 1400,
                "Low-pass cutoff after decay. Set higher than start for a rising sweep.");
    envelopeRow(4, "sampler-filter-decay", "Filter decay (ms, 0 off)", &SamplerEnvelope::filterDecayMs, 0, 4000, 300,
                "Sweep time for every keyboard zone. Set to zero to bypass the filter.");

    done.setComponentID("sampler-zones-apply");
    cancel.setComponentID("sampler-zones-cancel");
    apply = [this] {
        if (loading || !keyboard.valid()) return false;
        if (commit && commit(snapshot())) return true;
        setStatus("The sampler track changed. Reopen the keyboard map to edit it.");
        return false;
    };

    layout = [this](juce::Rectangle<int> area) {
        area = withScrollGutter(area);
        placeRow(area, zoneLabel, zoneChoice);
        media.setBounds(SettingsPanel::nextRow(area).withLeft(zoneChoice.getX()));
        auto tools = SettingsPanel::nextRow(area).withLeft(zoneChoice.getX());
        load.setBounds(tools.removeFromLeft(106));
        tools.removeFromLeft(SettingsPanel::padding);
        relink.setBounds(tools.removeFromLeft(82));
        tools.removeFromLeft(SettingsPanel::padding);
        remove.setBounds(tools.removeFromLeft(82));
        play.setBounds(tools.removeFromRight(82));
        keyMap.setBounds(area.removeFromTop(mapHeight));
        area.removeFromTop(SettingsPanel::padding);
        for (size_t i = 0; i < fields.size(); ++i)
            placeRow(area, labels[i], fields[i]);
        for (size_t i = 0; i < envelopeFields.size(); ++i)
            placeRow(area, envelopeLabels[i], envelopeFields[i]);
    };
    const auto minimum = mapHeight + SettingsPanel::padding +
        static_cast<int>(fields.size() + envelopeFields.size() + 3) * (SettingsPanel::rowHeight + SettingsPanel::padding);
    setPreferredContentSize(740, minimum, minimum);
    updateChoices(0);
}

bool SamplerKeyboardView::isInterestedInFileDrag(const juce::StringArray& paths) { return canLoad(paths); }

void SamplerKeyboardView::filesDropped(const juce::StringArray& paths, int, int)
{
    if (canLoad(paths)) requestFiles(paths, {});
}

void SamplerKeyboardView::requestFiles(juce::StringArray paths, std::optional<size_t> relinkIndex)
{
    if (!loadFiles || !canLoad(paths)) return;
    setLoading(true);
    setStatus("Loading samples...");
    loadFiles(std::move(paths), relinkIndex);
}

void SamplerKeyboardView::pickFiles(bool relinkSelected)
{
    if (picker || loading || (relinkSelected && !selectedZone())) return;
    const auto target = relinkSelected ? std::optional{selectedIndex()} : std::nullopt;
    picker = std::make_unique<juce::FileChooser>(tr(relinkSelected ? "Relink zone audio" : "Load samples"),
                                                 juce::File{}, AudioFileFormats::fileFilter());
    const auto safe = juce::Component::SafePointer<SamplerKeyboardView>(this);
    const auto mode = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    picker->launchAsync(relinkSelected ? mode : mode | juce::FileBrowserComponent::canSelectMultipleItems,
        [safe, target](const juce::FileChooser& chooser) {
            auto* view = safe.getComponent();
            if (!view) return;
            juce::StringArray paths;
            for (const auto& file : chooser.getResults()) paths.add(file.getFullPathName());
            view->picker.reset();
            if (view->isShowing() && !paths.isEmpty())
                view->requestFiles(std::move(paths), target);
        });
}

void SamplerKeyboardView::setLoadedFiles(std::vector<SampleInstrument> samples, std::optional<size_t> target,
                                         const juce::String& error)
{
    setLoading(false);
    if (error.isNotEmpty()) { setStatus(error); return; }
    if (target)
    {
        if (*target >= keyboard.zones.size() || samples.size() != 1) return;
        if (!relinkSamplerZone(keyboard.zones[*target], samples.front().source))
        {
            setStatus("Choose audio long enough for this zone's trim.");
            return;
        }
        updateChoices(static_cast<int>(*target));
        setStatus("Zone audio replaced.");
        return;
    }
    auto next = orderedSamplerMap(samples);
    if (!next.valid()) { setStatus("Choose valid audio files for the keyboard map."); return; }
    next.envelope = keyboard.envelope;
    keyboard = std::move(next);
    updateChoices(0);
    setStatus({});
}

size_t SamplerKeyboardView::selectedIndex() const
{
    return static_cast<size_t>(zoneChoice.getSelectedId() - 1);
}

const SamplerZone* SamplerKeyboardView::selectedZone() const
{
    const auto index = selectedIndex();
    return index < keyboard.zones.size() ? &keyboard.zones[index] : nullptr;
}

SampleInstrument SamplerKeyboardView::snapshot() const
{
    SampleInstrument sample;
    sample.keyboard = std::make_shared<const SamplerKeyboardMap>(keyboard);
    return sample;
}

void SamplerKeyboardView::setLoading(bool busy)
{
    loading = busy;
    refreshZone();
}

void SamplerKeyboardView::updateChoices(int selected)
{
    zoneChoice.clear(juce::dontSendNotification);
    for (size_t i = 0; i < keyboard.zones.size(); ++i)
    {
        const auto& zone = keyboard.zones[i];
        const auto id = static_cast<int>(i) + 1;
        const auto name = zone.source ? zone.name() : trf("{0} (missing)", {zone.name()});
        zoneChoice.addItem(juce::String(id) + ". " + name, id);
    }
    if (zoneChoice.getNumItems() == 0) zoneChoice.setText(tr("Unassigned"), juce::dontSendNotification);
    else zoneChoice.setSelectedId(selected + 1, juce::dontSendNotification);
    refreshZone();
}

void SamplerKeyboardView::refreshZone()
{
    const auto* zone = selectedZone();
    zoneChoice.setEnabled(!loading && zone != nullptr);
    load.setEnabled(!loading);
    for (auto* button : {&relink, &remove, &play}) button->setEnabled(!loading && zone != nullptr);
    for (auto& field : fields) field.setEnabled(!loading && zone != nullptr);
    for (auto& field : envelopeFields) field.setEnabled(!loading && zone != nullptr);
    done.setEnabled(!loading && keyboard.valid());
    if (zone)
    {
        media.setText(trf("{0} - {1}   /   Root {2}", {noteName(zone->low), noteName(zone->high), noteName(zone->root)}),
                      juce::dontSendNotification);
        for (size_t i = 3; i < fields.size(); ++i)
            fields[i].setRange(0, zone->duration(), 0);
        const std::array<double, 5> values {static_cast<double>(zone->low), static_cast<double>(zone->high),
                                           static_cast<double>(zone->root), zone->in, zone->out};
        for (size_t i = 0; i < values.size(); ++i)
            fields[i].setValue(values[i], juce::dontSendNotification);
    }
    else
        media.setText(tr("Load audio files to start the map."), juce::dontSendNotification);
    keyMap.repaint();
}

void SamplerKeyboardView::updateZone()
{
    const auto index = selectedIndex();
    if (loading || index >= keyboard.zones.size()) return;
    auto& zone = keyboard.zones[index];
    zone.low = std::min(juce::roundToInt(fields[0].getValue()), zone.high);
    zone.high = std::max(juce::roundToInt(fields[1].getValue()), zone.low);
    zone.root = juce::roundToInt(fields[2].getValue());
    zone.in = fields[3].getValue();
    zone.out = fields[4].getValue();
    refreshZone();
    setStatus(zone.valid() ? juce::String{} : "Trim end must be after trim start.");
}

void SamplerKeyboardView::preview(int note)
{
    if (loading || !keyboard.valid()) return;
    const auto* zone = keyboard.zoneForNote(note);
    if (!zone || !zone->source)
    {
        if (audition) audition({}, -1);
        setStatus(zone ? "This key is assigned to a missing sample." : "This key has no zone.");
        return;
    }
    setStatus(trf("{0} / {1}", {noteName(note), zone->name()}));
    if (audition) audition(snapshot(), note);
}

float SamplerKeyboardView::KeyMap::boundary(int note) const
{
    return static_cast<float>(note) * static_cast<float>(getWidth()) / 128.0f;
}

int SamplerKeyboardView::KeyMap::noteAt(float x) const
{
    return std::clamp(static_cast<int>(128 * x / static_cast<float>(std::max(1, getWidth()))), 0, 127);
}

void SamplerKeyboardView::KeyMap::paint(juce::Graphics& g)
{
    g.fillAll(background);
    const auto* selected = view.selectedZone();
    const auto legendY = getHeight() - 17;
    constexpr std::array black {false, true, false, true, false, false, true, false, true, false, true, false};
    for (int key = 0; key < 128; ++key)
    {
        const auto x = boundary(key), next = boundary(key + 1);
        const auto* winner = view.keyboard.zoneForNote(key);
        const auto colour = !winner ? panel : winner == selected ? accent : interfaceColours.active;
        g.setColour(colour.withMultipliedAlpha(winner && !winner->source ? 0.34f : 0.80f));
        g.fillRect(juce::Rectangle<float>{x, static_cast<float>(rangeHeight + 3), next - x, 7.0f});
        g.setColour(black[static_cast<size_t>(key % 12)] ? grid : secondary);
        g.fillRect(juce::Rectangle<float>{x, static_cast<float>(rangeHeight + 13), std::max(1.0f, next - x - 0.6f), 8.0f});
        if (key % 12 == 0)
        {
            g.setColour(secondary);
            g.setFont(10.0f);
            g.drawText(noteName(key), juce::roundToInt(x) + 1, legendY, 30, 16, juce::Justification::centredLeft);
        }
    }
    if (selected)
    {
        const auto left = boundary(selected->low), right = boundary(selected->high + 1);
        g.setColour(accent.withMultipliedAlpha(selected->source ? 0.38f : 0.18f));
        g.fillRect(juce::Rectangle<float>{left, 2, right - left, rangeHeight - 4.0f});
        g.setColour(accent);
        g.drawRect(juce::Rectangle<float>{left, 2, right - left, rangeHeight - 4.0f}, 1.0f);
        g.fillRect(juce::Rectangle<float>{left, 3, std::min(4.0f, right - left), rangeHeight - 6.0f});
        g.fillRect(juce::Rectangle<float>{std::max(left, right - 4.0f), 3, std::min(4.0f, right - left), rangeHeight - 6.0f});
        const auto root = boundary(selected->root) + boundary(1) * 0.5f;
        g.drawVerticalLine(juce::roundToInt(root), 1, static_cast<float>(rangeHeight));
    }
}

void SamplerKeyboardView::KeyMap::mouseDown(const juce::MouseEvent& event)
{
    if (view.loading) return;
    if (const auto* zone = view.selectedZone(); zone && event.position.y < rangeHeight)
    {
        const auto fromLow = std::abs(event.position.x - boundary(zone->low));
        const auto fromHigh = std::abs(event.position.x - boundary(zone->high + 1));
        if (std::min(fromLow, fromHigh) <= 7.0f)
        {
            edge = fromLow <= fromHigh ? Edge::low : Edge::high;
            return;
        }
    }
    view.preview(noteAt(event.position.x));
}

void SamplerKeyboardView::KeyMap::mouseDrag(const juce::MouseEvent& event)
{
    const auto index = view.selectedIndex();
    if (view.loading || edge == Edge::none || index >= view.keyboard.zones.size()) return;
    auto& zone = view.keyboard.zones[index];
    const auto exclusive = std::clamp(juce::roundToInt(128 * event.position.x / static_cast<float>(std::max(1, getWidth()))), 0, 128);
    if (edge == Edge::low)
        zone.low = std::min(zone.high, exclusive);
    else
        zone.high = std::max(zone.low, exclusive - 1);
    view.refreshZone();
    view.setStatus({});
}
}
