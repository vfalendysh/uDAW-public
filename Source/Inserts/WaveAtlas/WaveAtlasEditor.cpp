#include "AtlasPanel.h"
#include "../../Shared/UserWorkspace.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace studio
{
class WaveAtlas::Editor final : public juce::AudioProcessorEditor, private juce::MidiKeyboardState::Listener
{
public:
    explicit Editor(WaveAtlas& processor) : AudioProcessorEditor(processor), synth(processor)
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(surface);
        page.addAndMakeVisible(readout);
        readout.customName = [this] {
            return named && named->first == draft.values() ? named->second : tr("Custom");
        };
        instrumentPanel::configureSynthPresetName(readout, atlas::presets(),
            [this](size_t i) { return synth.factoryPatch(i); }, [this] { return draft.values(); });

        for (size_t i = 0; i < dials.size(); ++i)
        {
            auto& dial = dials[i];
            auto& parameter = synth.control(i);
            instrumentPanel::styleHardwareDial(dial.slider, dial.label, hardware, parameter);
            dial.slider.setComponentID(parameter.paramID);
            dial.slider.setScrollWheelEnabled(false);
            page.addAndMakeVisible(dial.slider);
            page.addAndMakeVisible(dial.label);
            dial.link = std::make_unique<juce::SliderParameterAttachment>(draft.parameter(parameter), dial.slider, nullptr);
        }
        configureButton(open, false);
        configureButton(save, true);
        keyboard.setComponentID("atlas-keyboard");
        keyboard.setName(tr("Synth keyboard"));
        keyboard.setTitle(tr("Synth keyboard"));
        keyboard.setAvailableRange(36, 83);
        keyboard.setScrollButtonsVisible(false);
        keyboard.setOctaveForMiddleC(4);
        keyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, accent.withAlpha(.55f));
        keys.addListener(this);
        page.addAndMakeVisible(keyboard);
        page.layout = [this](juce::Rectangle<int> area) {
            constexpr int padding = SettingsPanel::padding;
            using Controls = instrumentPanel::SpaceControls;
            keyboard.setBounds(area.removeFromBottom(84));
            keyboard.setKeyWidth(keyboard.getWidth() / 28.f);
            area.removeFromBottom(padding);
            auto row = area.removeFromBottom(Controls::dialSize + Controls::labelHeight);
            for (int i = 0; i < static_cast<int>(dials.size()); ++i)
            {
                auto cell = row.removeFromLeft(row.getWidth() / (static_cast<int>(dials.size()) - i));
                auto& dial = dials[i];
                dial.slider.setBounds(cell.removeFromTop(Controls::dialSize)
                                      .withSizeKeepingCentre(Controls::dialSize, Controls::dialSize));
                dial.label.setBounds(cell);
            }
            area.removeFromBottom(padding);
            surface.setBounds(area);
            readout.placeOnScreen(area.toFloat());
            readout.setBounds(area.getX() + 19, area.getY() + 28, area.getWidth() / 2 - 126, 22);
        };
        setSize(1024, 690 - instrumentPanel::footerHeight - 2 * reverbLab::faceplateInset);
        configureBrowser();
    }

    ~Editor() override
    {
        keys.removeListener(this);
        for (auto& key : synth.keyboard) key.store(false, std::memory_order_relaxed);
        synth.audition.stop();
    }

    void resized() override
    {
        if (presets) presets->layoutFooter();
        else page.setBounds(getLocalBounds());
        constexpr int size = reverbLab::selectorSize;
        auto row = getLocalBounds().removeFromBottom(instrumentPanel::footerHeight);
        row.removeFromLeft(SettingsPanel::padding);
        open.setBounds(row.removeFromLeft(size).withSizeKeepingCentre(size, size));
        row.removeFromLeft(SettingsPanel::padding);
        save.setBounds(row.removeFromLeft(size).withSizeKeepingCentre(size, size));
    }

    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }

private:
    void handleNoteOn(juce::MidiKeyboardState*, int, int note, float) override
    {
        synth.keyboard[static_cast<size_t>(note)].store(true, std::memory_order_relaxed);
    }

    void handleNoteOff(juce::MidiKeyboardState*, int, int note, float) override
    {
        synth.keyboard[static_cast<size_t>(note)].store(false, std::memory_order_relaxed);
    }

    void configureButton(instrumentPanel::SwitchButton& button, bool saving)
    {
        button.icon = atlas::Panel::drawFileIcon;
        button.choice = saving ? 1 : 0;
        button.setComponentID(saving ? "atlas-save" : "atlas-open");
        button.setWantsKeyboardFocus(true);
        const auto* title = saving ? "Save Wave Atlas patch" : "Open Wave Atlas patch";
        setUiTitle(button, title);
        setUiTooltip(button, title);
        button.onClick = [this, saving] { chooseFile(saving); };
        addAndMakeVisible(button);
    }

    void configureBrowser()
    {
        SoundPresetBrowser::Options options {"Wave Atlas patches", "Play to audition a factory or saved patch.",
                                             TrackBadge::synth, "atlas-patch", {}, {}};
        options.sidePanel = options.instrument = true;
        for (const auto* group : atlas::groups) options.groups.push_back(tr(group));
        const auto& libraryPresets = atlas::presets();
        for (size_t i = 0; i < libraryPresets.size(); ++i)
        {
            const auto& sound = libraryPresets[i];
            options.factory.push_back({tr(sound.name), options.groups[sound.group], {}, sound.group, i});
        }

        auto content = std::make_unique<SoundPresetBrowser>(synth.scanner, synth.audition.browserState, std::move(options));
        browser = content.get();
        browser->onPreview = [this](const SoundPresetBrowser::Patch& patch) -> juce::String {
            const auto sound = patch.isFactory() ? std::optional{synth.factoryPatch(patch.preset)} : readPatch(patch.file);
            if (!sound) return "Could not read the patch.";
            draft.select(*sound);
            if (!patch.isFactory()) named = std::pair{draft.values(), patch.name};
            readout.refresh();
            return {};
        };
        browser->onUse = [this](const SoundPresetBrowser::Patch& patch) {
            if (!patch.isFactory()) synth.lastPatch = patch.file;
        };
        draft.onPreview = [this](const Patch&) { synth.audition.preview(draft.denormalizedEdits()); };
        presets = std::make_unique<PluginPresetPanel>(*this, page, synth.audition.panelOpen, std::move(content),
                                                      "atlas-presets", "atlas-browser");
        presets->refreshLibrary = [this] {
            browser->refreshSaved({userWorkspace::root().getChildFile(library), {},
                                   synth.lastPatch == juce::File{} ? juce::File{} : synth.lastPatch.getParentDirectory(),
                                   extension});
        };
        const auto finish = [this](bool apply) { draft.finish(apply); synth.audition.stop(); };
        presets->usePresetFooter("atlas-patch", [finish] { finish(false); }, [finish] { finish(true); });
    }

    void chooseFile(bool saving)
    {
        if (chooser) return;
        const bool recent = synth.lastPatch != juce::File{} && synth.lastPatch.getParentDirectory().isDirectory();
        const auto directory = recent ? synth.lastPatch.getParentDirectory() : userWorkspace::folder(library);
        const auto initial = saving ? directory.getChildFile(recent ? synth.lastPatch.getFileName()
                                                                     : juce::String("Wave Atlas") + extension)
                                    : directory;
        chooser = std::make_unique<juce::FileChooser>(tr(saving ? "Save Wave Atlas patch" : "Open Wave Atlas patch"),
                                                     initial, juce::String("*") + extension, true, false, this);
        page.setEnabled(false);
        open.setEnabled(false);
        save.setEnabled(false);
        using Mode = juce::FileBrowserComponent;
        chooser->launchAsync(Mode::canSelectFiles | (saving ? Mode::saveMode | Mode::warnAboutOverwriting : Mode::openMode),
            [safe = juce::Component::SafePointer<Editor>(this), saving](const juce::FileChooser& dialog) {
                juce::MessageManager::callAsync([safe, saving, file = dialog.getResult()] {
                    if (auto* owner = safe.getComponent()) owner->finishChoice(file, saving);
                });
            });
    }

    void finishChoice(juce::File file, bool saving)
    {
        chooser.reset();
        page.setEnabled(true);
        open.setEnabled(true);
        save.setEnabled(true);
        if (file == juce::File{}) return;
        if (saving)
        {
            if (file.getFileExtension().isEmpty()) file = file.withFileExtension(extension);
            if (const auto error = savePatch(file, draft.values()); error.isNotEmpty())
            {
                surface.notify(tr(error));
                return;
            }
        }
        else if (const auto patch = readPatch(file))
        {
            presets->clearPresetSelection();
            draft.select(*patch);
        }
        else
        {
            surface.notify(tr("Could not read the patch."));
            return;
        }
        synth.lastPatch = file;
        named = std::pair{draft.values(), file.getFileNameWithoutExtension()};
        readout.refresh();
        surface.notify(trf(saving ? "Saved patch {0}." : "Opened patch {0}.", {file.getFileNameWithoutExtension()}));
        if (synth.audition.panelOpen) presets->refreshLibrary();
    }

    struct Dial
    {
        ValueHintSlider slider;
        juce::Label label;
        std::unique_ptr<juce::SliderParameterAttachment> link;
        ~Dial() { slider.setLookAndFeel(nullptr); }
    };
    WaveAtlas& synth;
    atlas::Draft draft {synth};
    SettingsPage page {"Wave Atlas", "Four wavetable oscillators, two parallel filters and a tempo-synced arpeggiator.",
                       TrackBadge::synth, 0};
    atlas::Panel surface {synth, draft};
    instrumentPanel::PresetName readout {"atlas-current-preset"};
    std::optional<std::pair<Patch, juce::String>> named;
    reverbLab::HardwareLook hardware;
    std::array<Dial, atlas::oscillators> dials;
    instrumentPanel::SwitchButton open, save;
    juce::MidiKeyboardState keys;
    juce::MidiKeyboardComponent keyboard {keys, juce::MidiKeyboardComponent::horizontalKeyboard};
    SoundPresetBrowser* browser = nullptr;
    std::unique_ptr<PluginPresetPanel> presets;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tips {this, 500};
};

juce::AudioProcessorEditor* WaveAtlas::createEditor() { return new Editor(*this); }
}
