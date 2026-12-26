#include "VocalSlicer.h"
#include <future>
#include "../../Shared/Ui/NoteIcon.h"
#include "../../Shared/Ui/PluginPresetPanel.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace studio::vocalSlicer
{
namespace
{
class Waveform final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit Waveform(Processor& processor) : effect(processor)
    {
        setName(tr("Waveform and slice boundaries"));
        setTitle(getName());
        setTooltip(tr("Use Left and Right to select a slice. Hold Shift to move its start."));
        setDescription(getTooltip());
        setComponentID("vocal-slicer-waveform");
        setWantsKeyboardFocus(true);
        refresh();
        startTimerHz(20);
    }

    int selectedSlice() const { return selected; }

    void refresh()
    {
        auto current = effect.getSample();
        if (current == sample) return;
        sample = std::move(current);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        reverbLab::screen(g, bounds);
        auto area = bounds.reduced(SettingsPanel::padding);
        g.setFont(juce::FontOptions(15.f, juce::Font::bold));
        g.setColour(reverbLab::mint);
        g.drawFittedText(sample ? (sample->factory >= 0 ? tr(sample->name) : sample->name) : tr("Drop an audio file here."),
                         area.removeFromTop(22.f).toNearestInt(), juce::Justification::centredLeft, 1);
        if (sample)
        {
            g.setFont(juce::FontOptions(13.f));
            g.setColour(reverbLab::mint);
            const auto note = juce::MidiMessage::getMidiNoteName(Processor::firstSliceNote + selected, true, true, 4);
            g.drawFittedText(trf(juce::String::fromUTF8("Selected slice {0} \xc2\xb7 MIDI {1}"), {juce::String(selected + 1), note}),
                             area.removeFromBottom(20.f).toNearestInt(), juce::Justification::centredLeft, 1);
            paintSignal(g);
        }
        if (hasKeyboardFocus(false))
        {
            g.setColour(reverbLab::amber);
            g.drawRoundedRectangle(bounds.reduced(2.f), 5.f, 1.f);
        }
    }

    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

    void mouseDown(const juce::MouseEvent& event) override
    {
        grabKeyboardFocus();
        refresh();
        grabbed = -1;
        if (!sample || !plot().expanded(4.f).contains(event.position)) return;

        auto closest = 8.f;
        for (int i = 1; i < Processor::sliceCount; ++i)
        {
            const auto distance = std::abs(event.position.x - markerX(i));
            if (distance < closest)
            {
                grabbed = i;
                closest = distance;
            }
        }
        if (grabbed >= 0)
        {
            selected = grabbed;
            grabOffset = event.position.x - markerX(grabbed);
        }
        else
        {
            selected = 0;
            while (selected + 1 < Processor::sliceCount && event.position.x >= markerX(selected + 1))
                ++selected;
            if (event.getNumberOfClicks() >= 2) effect.auditionSlice(selected);
        }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (!sample || grabbed < 0 || !event.mouseWasDraggedSinceMouseDown()) return;
        const auto area = plot();
        const auto fraction = juce::jlimit(0.f, 1.f, (event.position.x - grabOffset - area.getX()) / area.getWidth());
        const auto frame = juce::roundToInt(fraction * sample->audio.getNumSamples());
        if (frame != sample->boundaries[static_cast<size_t>(grabbed)])
            effect.setBoundary(grabbed, frame);
        refresh();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        refresh();
        if (!sample) return false;
        if (key.isKeyCode(juce::KeyPress::returnKey) || key.isKeyCode(juce::KeyPress::spaceKey))
        {
            effect.auditionSlice(selected);
            return true;
        }
        const auto step = key.isKeyCode(juce::KeyPress::leftKey) ? -1
                        : key.isKeyCode(juce::KeyPress::rightKey) ? 1 : 0;
        if (step == 0) return false;
        if (key.getModifiers().isShiftDown())
        {
            if (selected > 0)
                effect.setBoundary(selected, sample->boundaries[static_cast<size_t>(selected)]
                                             + step * juce::jmax(1, juce::roundToInt(sample->sampleRate * .005)));
            refresh();
        }
        else
        {
            selected = juce::jlimit(0, Processor::sliceCount - 1, selected + step);
            repaint();
        }
        return true;
    }

private:
    juce::Rectangle<float> plot() const
    {
        return getLocalBounds().toFloat().reduced(SettingsPanel::padding).withTrimmedTop(28.f).withTrimmedBottom(26.f);
    }

    float markerX(int index) const
    {
        const auto area = plot();
        return area.getX() + area.getWidth() * static_cast<float>(sample->boundaries[static_cast<size_t>(index)])
                                            / sample->audio.getNumSamples();
    }

    void paintSignal(juce::Graphics& g)
    {
        const auto area = plot();
        const auto length = sample->audio.getNumSamples();
        const auto width = static_cast<int>(area.getWidth());
        if (length <= 0 || width <= 0) return;
        const auto begin = markerX(selected);
        g.setColour(reverbLab::amber.withAlpha(.15f));
        g.fillRect(area.withX(begin).withRight(markerX(selected + 1)));
        g.setColour(reverbLab::mint);
        const auto midY = area.getCentreY();
        const auto amplitude = .47f * area.getHeight();
        for (int x = 0; x < width; ++x)
        {
            const auto first = static_cast<int>((static_cast<int64_t>(x) * length) / width);
            const auto end = static_cast<int>((static_cast<int64_t>(x + 1) * length) / width);
            const auto stride = juce::jmax(1, (end - first) / 64);
            auto low = 0.f, high = 0.f;
            for (int channel = 0; channel < sample->audio.getNumChannels(); ++channel)
            {
                const auto* signal = sample->audio.getReadPointer(channel);
                for (int frame = first; frame < juce::jmax(first + 1, end); frame += stride)
                {
                    low = juce::jmin(low, signal[frame]);
                    high = juce::jmax(high, signal[frame]);
                }
            }
            g.drawVerticalLine(juce::roundToInt(area.getX()) + x,
                              midY - juce::jmin(1.f, high) * amplitude,
                              midY - juce::jmax(-1.f, low) * amplitude + 1.f);
        }
        for (int i = 1; i < Processor::sliceCount; ++i)
        {
            const auto x = markerX(i);
            g.setColour(reverbLab::amber.withAlpha(i == selected ? 1.f : .65f));
            g.drawLine(x, area.getY(), x, area.getBottom());
            juce::Path handle;
            handle.addTriangle(x - 4.f, area.getY(), x + 4.f, area.getY(), x, area.getY() + 6.f);
            g.fillPath(handle);
        }
    }

    void timerCallback() override { refresh(); }

    Processor& effect;
    std::shared_ptr<const Processor::Sample> sample;
    int selected = 0, grabbed = -1;
    float grabOffset = 0.f;
};

class MidiDragButton final : public instrumentPanel::SwitchButton
{
public:
    std::function<void()> dragPattern;

    void mouseDown(const juce::MouseEvent& e) override
    {
        dragged = false;
        SwitchButton::mouseDown(e);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragged || e.getDistanceFromDragStart() < 5) return;
        dragged = true;
        setState(juce::Button::buttonNormal);
        if (dragPattern) dragPattern();
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (!dragged) SwitchButton::mouseUp(e);
        else setState(juce::Button::buttonNormal);
    }

private:
    bool dragged = false;
};

class Editor final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit Editor(Processor& processor)
        : AudioProcessorEditor(processor), effect(processor), waveform(processor)
    {
        formats.registerBasicFormats();
        addAndMakeVisible(page);
        page.addAndMakeVisible(waveform);
        tone.useFaceplateFrame();
        page.addAndMakeVisible(tone);
        status.setColour(juce::Label::textColourId, reverbLab::mint);
        status.setBorderSize({});
        addAndMakeVisible(status);

        styleAction(load, "Load Sample", "Load a vocal sample.", "vocal-slicer-load");
        instrumentPanel::useFooterIcon(load, instrumentPanel::FooterAction::open);
        load.onClick = [this] { chooseFile(false); };
        styleAction(audition, "Audition Slice", "Audition the selected slice.", "vocal-slicer-audition");
        audition.icon = [](juce::Graphics& g, int) {
            juce::Path triangle;
            triangle.addTriangle(-5.f, -8.f, 8.f, 0.f, -5.f, 8.f);
            g.fillPath(triangle);
        };
        audition.onClick = [this] { effect.auditionSlice(waveform.selectedSlice()); };
        styleAction(midi, "Export MIDI Pattern", "Drag the MIDI pattern into the arrangement or click to save it.",
                    "vocal-slicer-midi");
        midi.icon = [](juce::Graphics& g, int) { instrumentPanel::drawNoteIcon(g, 1); };
        midi.onClick = [this] { chooseFile(true); };
        midi.dragPattern = [this] { startMidiDrag(); };

        constexpr std::array ids {"root", "pitch", "formant", "level"};
        constexpr std::array labels {"Root Note", "Pitch", "Formant", "Output"};
        for (size_t i = 0; i < dials.size(); ++i)
        {
            auto& dial = dials[i];
            auto& parameter = *effect.parameters.getParameter(ids[i]);
            SettingsPanel::styleParameterSlider(dial.knob, look, tr(labels[i]), true);
            SettingsPanel::styleLabel(dial.label, tr(labels[i]));
            dial.label.setColour(juce::Label::textColourId, reverbLab::ink);
            dial.label.setBorderSize({});
            dial.label.setJustificationType(juce::Justification::centred);
            dial.knob.setComponentID("vocal-slicer-" + juce::String(ids[i]));
            tone.addAndMakeVisible(dial.label);
            tone.addAndMakeVisible(dial.knob);
            dial.attachment = std::make_unique<juce::SliderParameterAttachment>(parameter, dial.knob, nullptr);
            if (i == 0)
            {
                dial.knob.textFromValueFunction = [](double value) {
                    return juce::MidiMessage::getMidiNoteName(juce::roundToInt(value), true, true, 4);
                };
                dial.knob.updateText();
            }
        }
        page.layout = [this](juce::Rectangle<int> bounds) {
            waveform.setBounds(bounds.removeFromTop(194));
            bounds.removeFromTop(SettingsPanel::padding);
            tone.setBounds(bounds);
            auto row = tone.contentBounds();
            for (size_t i = 0; i < dials.size(); ++i)
            {
                auto& dial = dials[i];
                instrumentPanel::placeCompactKnob(SettingsPanel::nextColumn(row, static_cast<int>(dials.size() - i)),
                                                   dial.knob, dial.label);
            }
        };
        setSize(instrumentPanel::SpaceControls::width, 396);
        configurePresets();
    }

    ~Editor() override
    {
        effect.stopAudition();
        stopTimer();
        cancelRead.store(true);
        if (reading.valid()) reading.wait();
        restorePreview();
    }

    bool isInterestedInFileDrag(const juce::StringArray& paths) override
    {
        return !reading.valid() && paths.size() == 1
            && formats.findFormatForFileExtension(juce::File(paths[0]).getFileExtension()) != nullptr;
    }

    void filesDropped(const juce::StringArray& paths, int, int) override
    {
        if (isInterestedInFileDrag(paths)) loadSample(juce::File(paths[0]));
    }

    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }

    void resized() override
    {
        if (presets) presets->layoutFooter();
        auto bounds = getLocalBounds();
        instrumentPanel::layoutFileButtons(bounds, load, audition);
        auto row = instrumentPanel::footerButtons(bounds);
        constexpr auto size = reverbLab::selectorSize;
        row.removeFromLeft(2 * (size + SettingsPanel::padding));
        midi.setBounds(row.removeFromLeft(size).withSizeKeepingCentre(size, size));
        row.removeFromLeft(SettingsPanel::padding);
        row.removeFromRight(2 * (size + SettingsPanel::padding));
        status.setBounds(row);
    }

private:
    void styleAction(instrumentPanel::SwitchButton& action, const char* title, const char* tooltip, const char* id)
    {
        action.setName(tr(title));
        setUiTitle(action, title);
        setUiTooltip(action, tooltip);
        action.setComponentID(id);
        action.setWantsKeyboardFocus(true);
        addAndMakeVisible(action);
    }

    void configurePresets()
    {
        SoundPresetBrowser::Options options {"Vocal Slicer Patches", "Click a factory patch to preview it.",
                                             TrackBadge::synth, "vocal-slicer-patch", {}, {tr("Factory")}, true, true};
        for (int i = 0; i < effect.getNumPrograms(); ++i)
            options.factory.push_back({tr(effect.getProgramName(i)), options.groups.front(), {}, 0, static_cast<size_t>(i)});
        auto browser = std::make_unique<SoundPresetBrowser>(browserState, std::move(options));
        browser->onPreview = [this](const SoundPresetBrowser::Patch& patch) -> juce::String {
            effect.previewFactory(preview, static_cast<int>(patch.preset));
            waveform.refresh();
            effect.auditionSlice(waveform.selectedSlice());
            return {};
        };
        presets = std::make_unique<PluginPresetPanel>(*this, page, browserOpen, std::move(browser),
                                                      "vocal-slicer-factory", "vocal-slicer-patch-browser");
        presets->usePresetFooter("vocal-slicer-patch", [this] { restorePreview(); }, [this] { preview = {}; });
    }

    void restorePreview()
    {
        if (!preview.original) return;
        effect.cancelFactoryPreview(preview);
        waveform.refresh();
    }

    void showStatus(const juce::String& message)
    {
        status.setText(message, juce::dontSendNotification);
        status.setTooltip(message);
    }

    void loadSample(const juce::File& file)
    {
        if (reading.valid()) return;
        // Join the worker on close. It never accesses editor or processor state.
        try
        {
            reading = std::async(std::launch::async, [file, &cancel = cancelRead] {
                return Processor::readSample(file, cancel);
            });
        }
        catch (...)
        {
            showStatus(tr("Could not load the sample."));
            return;
        }
        beforeRead = effect.getSample();
        showStatus(tr("Loading sample..."));
        load.setEnabled(false);
        startTimerHz(30);
    }

    void timerCallback() override
    {
        if (!reading.valid() || reading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        stopTimer();
        load.setEnabled(true);
        const auto previous = std::move(beforeRead);
        std::shared_ptr<const Processor::Sample> sample;
        try { sample = reading.get(); }
        catch (...) { sample.reset(); }
        if (!sample)
        {
            showStatus(tr("Use mono or stereo audio up to 160 MiB decoded."));
            return;
        }
        // An intervening patch choice, slice edit or host recall takes precedence.
        if (!effect.installSample(std::move(sample), previous.get()))
        {
            showStatus({});
            return;
        }
        preview = {};
        presets->clearPresetSelection();
        showStatus({});
        waveform.refresh();
    }

    void chooseFile(bool exportMidi)
    {
        if (chooser) return;
        const auto initial = exportMidi ? juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                                   .getChildFile("Vocal Slicer.mid") : juce::File{};
        chooser = std::make_unique<juce::FileChooser>(tr(exportMidi ? "Export MIDI Pattern" : "Load Sample"),
                            initial, exportMidi ? juce::String("*.mid") : formats.getWildcardForAllFormats(), true, false, this);
        using Mode = juce::FileBrowserComponent;
        chooser->launchAsync(Mode::canSelectFiles | (exportMidi ? Mode::saveMode | Mode::warnAboutOverwriting : Mode::openMode),
            [safe = juce::Component::SafePointer<Editor>(this), exportMidi](const juce::FileChooser& picker) {
                const auto file = picker.getResult();
                juce::MessageManager::callAsync([safe, file, exportMidi] {
                    if (auto* editor = safe.getComponent())
                    {
                        editor->chooser.reset();
                        if (file == juce::File{}) return;
                        if (exportMidi)
                            editor->showStatus(editor->effect.writeMidiPattern(file.withFileExtension(".mid"))
                                               ? juce::String{} : tr("Could not write the MIDI pattern."));
                        else editor->loadSample(file);
                    }
                });
            });
    }

    void startMidiDrag()
    {
        const auto temporary = std::make_shared<juce::TemporaryFile>(
            juce::File::getSpecialLocation(juce::File::tempDirectory)
                .getChildFile("uDAW Vocal Slicer " + juce::Uuid{}.toString() + ".mid"));
        const auto file = temporary->getFile();
        if (!effect.writeMidiPattern(file)
            || !juce::DragAndDropContainer::performExternalDragDropOfFiles({file.getFullPathName()}, false, &midi,
                                                                          [temporary] {}))
            showStatus(tr("Could not write the MIDI pattern."));
        else showStatus({});
    }

    struct Dial
    {
        juce::Label label;
        ValueHintSlider knob;
        std::unique_ptr<juce::SliderParameterAttachment> attachment;
        ~Dial() { knob.setLookAndFeel(nullptr); }
    };

    Processor& effect;
    juce::AudioFormatManager formats;
    SettingsPage page {"Vocal Slicer", "Chop a vocal sample into eight playable slices.", TrackBadge::synth, 4};
    SettingsPanel tone {"Sample"};
    Waveform waveform;
    reverbLab::HardwareLook look;
    std::array<Dial, 4> dials;
    instrumentPanel::SwitchButton load, audition;
    MidiDragButton midi;
    juce::Label status;
    std::atomic<bool> cancelRead {false};
    std::future<std::shared_ptr<const Processor::Sample>> reading;
    std::shared_ptr<const Processor::Sample> beforeRead;
    bool browserOpen = false;
    SoundPresetBrowser::ViewState browserState;
    Processor::FactoryPreview preview;
    std::unique_ptr<PluginPresetPanel> presets;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tips {this, 550};
};
}

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }
}
