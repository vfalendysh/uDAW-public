#include "VowelKeys.h"
#include "AdvancedPanel.h"
#include "../../Shared/Ui/AdvancedSettingsButton.h"
#include "../../Shared/UserWorkspace.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace studio::vowel
{
class VowelKeys::Editor final : public juce::AudioProcessorEditor
{
public:
    explicit Editor(VowelKeys& synth)
        : AudioProcessorEditor(synth), effect(synth), keyboard(synth.keyboard, juce::MidiKeyboardComponent::horizontalKeyboard)
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(display);
        page.addChildComponent(advanced);
        voice.setComponentID("vowel-quick-voice");
        page.addAndMakeVisible(presetName);
        presetName.customName = [this] {
            return namedPatch && namedPatch->first == draft.values() ? namedPatch->second : tr("Custom");
        };
        instrumentPanel::configureSynthPresetName(presetName, catalog, [this](size_t i) { return effect.normalized(i); },
                                                 [this] { return draft.values(); });
        for (auto* panel : {&voice, &ensemble, &envelope, &performance})
        {
            panel->useFaceplateFrame();
            page.addAndMakeVisible(*panel);
        }
        for (size_t i = 0; i < vowels.size(); ++i)
        {
            auto& button = vowels[i];
            button.icon = drawVowel;
            button.choice = static_cast<int>(i);
            const auto title = tr("Vowel") + " " + vowelNames[i];
            button.setName(title);
            button.setTitle(title);
            button.setTooltip(title);
            button.setComponentID("vowel-" + juce::String(static_cast<int>(i)));
            button.setToggleable(true);
            button.setWantsKeyboardFocus(true);
            button.onClick = [this, i] { morph->setValueAsCompleteGesture(static_cast<float>(i)); };
            page.addAndMakeVisible(button);
        }
        instrumentPanel::styleSelectorCaption(vowelCaption, "Vowel");
        page.addAndMakeVisible(vowelCaption);
        morph = std::make_unique<juce::ParameterAttachment>(draft.parameter(*effect.knobs[vowelShape]), [this](float v) {
            for (size_t i = 0; i < vowels.size(); ++i)
                vowels[i].setToggleState(juce::roundToInt(v) == static_cast<int>(i), juce::dontSendNotification);
            display.position = v;
            display.repaint();
        });
        morph->sendInitialUpdate();
        configureButton(open, "Open...", "Open a saved Vowel Keys patch.", "vowel-open-patch",
                        [this] { choosePatch(false); });
        configureButton(save, "Save...", "Save the current Vowel Keys sound.", "vowel-save-patch",
                        [this] { choosePatch(true); });
        status.setColour(juce::Label::textColourId, reverbLab::mint);
        status.setBorderSize({});
        status.setInterceptsMouseClicks(false, false);
        page.addAndMakeVisible(status);
        for (size_t i = 0; i < dials.size(); ++i)
        {
            auto& dial = dials[i];
            auto& control = *synth.knobs[i];
            auto& group = i <= clarity ? voice : i <= glide ? ensemble : i <= release ? envelope : performance;
            const auto title = control.getName(60);
            SettingsPanel::styleParameterSlider(dial.slider, look, title, true);
            dial.slider.setTextValueSuffix(control.getLabel().isEmpty() ? juce::String{} : " " + control.getLabel());
            SettingsPanel::styleLabel(dial.label, title);
            dial.label.setColour(juce::Label::textColourId, reverbLab::ink);
            dial.label.setBorderSize({});
            dial.label.setJustificationType(juce::Justification::centred);
            group.addAndMakeVisible(dial.label);
            group.addAndMakeVisible(dial.slider);
            dial.link = std::make_unique<juce::SliderParameterAttachment>(draft.parameter(control), dial.slider, nullptr);
        }
        keyboard.setName(tr("Synth keyboard"));
        keyboard.setTitle(tr("Synth keyboard"));
        keyboard.setAvailableRange(36, 83);
        keyboard.setScrollButtonsVisible(false);
        keyboard.setOctaveForMiddleC(4);
        keyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, accent.withAlpha(0.55f));
        page.addAndMakeVisible(keyboard);
        page.layout = [this](juce::Rectangle<int> area) {
            using Layout = instrumentPanel::SynthControls;
            constexpr auto padding = SettingsPanel::padding;
            const auto screen = area.removeFromTop(Layout::displayHeight);
            display.setBounds(screen);
            presetName.placeOnScreen(screen.toFloat());
            status.setBounds(Layout::statusBounds(screen));
            area.removeFromTop(padding);
            auto toolbar = area.removeFromTop(instrumentPanel::SpaceControls::selectorHeight);
            auto row = toolbar.removeFromTop(reverbLab::selectorSize)
                .withSizeKeepingCentre(reverbLab::selectorRowWidth(static_cast<int>(vowels.size())), reverbLab::selectorSize);
            for (auto& button : vowels)
            {
                button.setBounds(row.removeFromLeft(reverbLab::selectorSize));
                row.removeFromLeft(padding);
            }
            area.removeFromTop(padding);
            vowelCaption.setBounds(toolbar);
            keyboard.setBounds(area.removeFromBottom(84));
            keyboard.setKeyWidth(static_cast<float>(keyboard.getWidth()) / 28.f);
            area.removeFromBottom(padding);
            if (advanced.isVisible())
            {
                advanced.setBounds(area);
                return;
            }
            constexpr std::array columns {2, 2, 2, 2};
            const auto panels = Layout::panelBounds(area, columns);
            voice.setBounds(panels[0]);
            ensemble.setBounds(panels[1]);
            envelope.setBounds(panels[2]);
            performance.setBounds(panels[3]);
            placeDials(voice.contentBounds(), vowelShape, clarity, 2);
            placeDials(ensemble.contentBounds(), unison, glide, 2);
            placeDials(envelope.contentBounds(), attack, release, 2);
            placeDials(performance.contentBounds(), vibrato, output, 2);
        };
        setSize(instrumentPanel::SynthControls::width, instrumentPanel::SpaceControls::height
                - instrumentPanel::footerHeight - 2 * reverbLab::faceplateInset);
        configurePresets();
        auto settings = std::make_unique<AdvancedSettingsButton>();
        settings->onPageChange = [this](bool show) {
            for (auto* panel : {&voice, &ensemble, &envelope, &performance}) panel->setVisible(!show);
            advanced.setVisible(show);
            page.resized();
        };
        page.addHeaderAction(std::move(settings));
    }

    ~Editor() override
    {
        effect.audition.stop();
    }

    void resized() override
    {
        if (presets) presets->layoutFooter();
        else page.setBounds(getLocalBounds());
        auto row = instrumentPanel::footerButtons(getLocalBounds());
        for (auto* button : {&open, &save})
        {
            button->setBounds(row.removeFromLeft(reverbLab::selectorSize)
                                .withSizeKeepingCentre(reverbLab::selectorSize, reverbLab::selectorSize));
            row.removeFromLeft(SettingsPanel::padding);
        }
    }
    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }

private:
    struct PatchScreen final : juce::Component
    {
        float position = 0;
        void paint(juce::Graphics& g) override
        {
            reverbLab::screen(g, getLocalBounds().toFloat());
            auto row = getLocalBounds().reduced(34, 12).toFloat();
            row.removeFromLeft(row.getWidth() * .54f);
            const auto pitch = row.getWidth() * .25f;
            const auto y = row.getBottom() - 8;
            g.setFont(juce::FontOptions(14.f, juce::Font::bold));
            g.setColour(reverbLab::mint.withAlpha(.28f));
            g.drawLine(row.getX(), y, row.getRight(), y, 2);
            for (int i = 0; i < 5; ++i)
            {
                const auto x = row.getX() + i * pitch;
                g.setColour(juce::roundToInt(position) == i ? reverbLab::amber : reverbLab::mint);
                g.drawText(vowelNames[i], juce::Rectangle<float>(x - 16, row.getY(), 32, 23), juce::Justification::centred);
                g.fillEllipse(x - 2, y - 2, 4, 4);
            }
            g.setColour(reverbLab::amber);
            g.fillEllipse(row.getX() + position * pitch - 5, y - 5, 10, 10);
        }
    };

    static void drawVowel(juce::Graphics& g, int index)
    {
        // Show lip width and opening, from an open jaw to rounded lips.
        constexpr std::array<float, 5> width {9, 10, 11, 7, 5};
        constexpr std::array<float, 5> height {8, 5, 2.5f, 9, 5};
        const auto w = width[index], h = height[index];
        juce::Path lips;
        lips.startNewSubPath(-w, -1);
        lips.cubicTo(-w * .6f, -h, -w * .3f, -h, 0, -.72f * h);
        lips.cubicTo(w * .3f, -h, w * .6f, -h, w, -1);
        lips.cubicTo(.65f * w, 1.4f * h, -.65f * w, 1.4f * h, -w, -1);
        g.strokePath(lips, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved));
        if (index <= 2)
        {
            juce::Path smile;
            smile.startNewSubPath(-w, -1);
            smile.quadraticTo(0, h * .5f, w, -1);
            g.strokePath(smile, juce::PathStrokeType(1.25f));
        }
    }

    static void drawFile(juce::Graphics& g, int saving)
    {
        juce::Path shape;
        if (saving)
        {
            shape.startNewSubPath(-8, -8);
            shape.lineTo(4, -8);
            shape.lineTo(8, -4);
            shape.lineTo(8, 8);
            shape.lineTo(-8, 8);
            shape.closeSubPath();
            shape.addRectangle(-4, -8, 6, 5);
            shape.addRectangle(-5, 1, 10, 7);
        }
        else
        {
            shape.startNewSubPath(-10, 7);
            shape.lineTo(-10, -7);
            shape.lineTo(-3, -7);
            shape.lineTo(0, -4);
            shape.lineTo(8, -4);
            shape.lineTo(8, -1);
            shape.startNewSubPath(-10, 7);
            shape.lineTo(-7, -1);
            shape.lineTo(10, -1);
            shape.lineTo(7, 7);
            shape.closeSubPath();
        }
        g.strokePath(shape, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved));
    }

    void configureButton(instrumentPanel::SwitchButton& button, const char* title, const char* help, const char* id,
                         std::function<void()> action)
    {
        button.icon = drawFile;
        button.choice = &button == &save ? 1 : 0;
        button.setWantsKeyboardFocus(true);
        button.setName(tr(title));
        setUiTitle(button, title);
        setUiTooltip(button, help);
        button.setComponentID(id);
        button.onClick = std::move(action);
        addAndMakeVisible(button);
    }

    void configurePresets()
    {
        SoundPresetBrowser::Options options {"Vowel Keys patches", "Play to audition a factory or saved patch.",
                                             TrackBadge::synth, "vowel-patch", {}, {}};
        for (const auto* group : groups) options.groups.push_back(tr(group));
        for (size_t i = 0; i < catalog.size(); ++i)
        {
            const auto& sound = catalog[i];
            const auto group = static_cast<size_t>(sound.group);
            options.factory.push_back({tr(sound.name), options.groups[group], {}, group, i});
        }
        options.sidePanel = true;
        options.instrument = true;
        auto content = std::make_unique<SoundPresetBrowser>(effect.scanner, effect.audition.browserState, std::move(options));
        auto* view = content.get();
        view->onPreview = [this](const SoundPresetBrowser::Patch& patch) -> juce::String {
            const auto sound = patch.isFactory() ? std::optional{effect.normalized(patch.preset)} : readPatch(patch.file);
            if (!sound) return "Could not read the patch.";
            draft.select(*sound);
            if (!patch.isFactory()) namedPatch = std::pair{draft.values(), patch.name};
            presetName.refresh();
            return {};
        };
        view->onUse = [this](const SoundPresetBrowser::Patch& patch) {
            if (!patch.isFactory()) effect.lastPatch = patch.file;
            showStatus(trf("Loaded patch {0}.", {patch.name}));
        };
        presets = std::make_unique<PluginPresetPanel>(*this, page, effect.audition.panelOpen, std::move(content),
                                                      "vowel-keys-factory", "vowel-patch-browser");
        presets->refreshLibrary = [this, view] {
            view->refreshSaved({userWorkspace::root().getChildFile(vowel::folder), {},
                                effect.lastPatch == juce::File{} ? juce::File{} : effect.lastPatch.getParentDirectory(),
                                vowel::extension});
        };
        draft.onPreview = [this](const Patch&) {
            effect.audition.preview(draft.denormalizedEdits());
        };
        const auto finish = [this](bool keep) {
            draft.finish(keep);
            effect.audition.stop();
        };
        presets->usePresetFooter("vowel-patch", [finish] { finish(false); }, [finish] { finish(true); });
    }

    void choosePatch(bool saving)
    {
        if (chooser) return;
        const auto recent = effect.lastPatch != juce::File{} && effect.lastPatch.getParentDirectory().isDirectory();
        const auto directory = recent ? effect.lastPatch.getParentDirectory() : userWorkspace::folder(vowel::folder);
        const juce::String extension(vowel::extension);
        const auto initial = saving ? directory.getChildFile(recent ? effect.lastPatch.getFileName() : "Vowel Keys" + extension)
                                    : directory;
        chooser = std::make_unique<juce::FileChooser>(tr(saving ? "Save Vowel Keys patch" : "Open Vowel Keys patch"),
                                                     initial, "*" + extension, true, false, this);
        page.setEnabled(false);
        open.setEnabled(false);
        save.setEnabled(false);
        using Mode = juce::FileBrowserComponent;
        chooser->launchAsync(Mode::canSelectFiles | (saving ? Mode::saveMode | Mode::warnAboutOverwriting : Mode::openMode),
            [safe = juce::Component::SafePointer<Editor>(this), saving](const juce::FileChooser& picker) {
                const auto file = picker.getResult();
                juce::MessageManager::callAsync([safe, file, saving] {
                    if (auto* editor = safe.getComponent()) editor->finishPatchChoice(file, saving);
                });
            });
    }

    void finishPatchChoice(juce::File file, bool saving)
    {
        chooser.reset();
        page.setEnabled(true);
        open.setEnabled(true);
        save.setEnabled(true);
        if (file == juce::File{}) return;
        juce::String error;
        if (saving)
        {
            if (file.getFileExtension().isEmpty()) file = file.withFileExtension(vowel::extension);
            error = savePatch(file, draft.values());
        }
        else if (const auto patch = readPatch(file))
        {
            presets->clearPresetSelection();
            draft.select(*patch);
            namedPatch = std::pair{draft.values(), file.getFileNameWithoutExtension()};
            presetName.refresh();
        }
        else error = "Could not read the patch.";
        if (error.isEmpty()) effect.lastPatch = file;
        showStatus(error.isEmpty() ? trf(saving ? "Saved patch {0}." : "Opened patch {0}.", {file.getFileNameWithoutExtension()})
                                    : tr(error));
    }

    void showStatus(const juce::String& message)
    {
        status.setText(message, juce::dontSendNotification);
        status.setTooltip(message);
    }

    void placeDials(juce::Rectangle<int> area, Dial first, Dial last, int columns)
    {
        for (int row = first; row <= last; row += columns)
        {
            auto strip = SettingsPanel::nextRow(area, instrumentPanel::compactKnobHeight);
            for (int column = 0; column < columns && row + column <= last; ++column)
            {
                auto& control = dials[static_cast<size_t>(row + column)];
                const auto cell = SettingsPanel::nextColumn(strip, columns - column);
                instrumentPanel::placeCompactKnob(cell, control.slider, control.label);
            }
        }
    }

    struct Field
    {
        juce::Label label;
        ValueHintSlider slider;
        std::unique_ptr<juce::SliderParameterAttachment> link;
        ~Field() { slider.setLookAndFeel(nullptr); }
    };
    VowelKeys& effect;
    PluginParameterDraft<Patch> draft {effect};
    AdvancedPanel advanced {effect.knobs, draft};
    SettingsPage page {"Vowel Keys", "Morph five vowels with up to ten detuned voices per note.", TrackBadge::synth, 4};
    SettingsPanel voice {"Voice"}, ensemble {"Ensemble"}, envelope {"Amplitude"}, performance {"Performance"};
    PatchScreen display;
    instrumentPanel::PresetName presetName {"vowel-keys-preset"};
    std::optional<std::pair<Patch, juce::String>> namedPatch;
    reverbLab::HardwareLook look;
    std::array<Field, quickCount> dials;
    instrumentPanel::SwitchButton open, save;
    std::array<instrumentPanel::SwitchButton, 5> vowels;
    juce::Label status, vowelCaption;
    std::unique_ptr<PluginPresetPanel> presets;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::ParameterAttachment> morph;
    juce::MidiKeyboardComponent keyboard;
    juce::TooltipWindow tips {this, 550};
};

juce::AudioProcessorEditor* VowelKeys::createEditor() { return new Editor(*this); }
}
