#include "SmoozyBoard.h"
#include "BoardPresets.h"
#include "PedalArtwork.h"
#include "../../Shared/Ui/PedalSliderSwitch.h"

namespace studio
{
namespace
{
using namespace smoozy;
constexpr int gap = SettingsPanel::padding;
constexpr int editorWidth = 992;
constexpr int pedalHeight = 278;
constexpr int screenHeight = 62;

// The switches have a generous hit area. Only the hardware should light up on Tab.
class HardwareSlider final : public juce::Slider
{
public:
    HardwareSlider()
    {
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
        setColour(juce::TooltipWindow::textColourId, text);
        setSliderStyle(RotaryHorizontalVerticalDrag);
        setTextBoxStyle(NoTextBox, false, 0, 0);
    }

    void paintOverChildren(juce::Graphics& g) override
    {
        // PedalSliderSwitchLook already outlines the short groove when focused.
        if (isRotary() && hasKeyboardFocus(false))
        {
            g.setColour(accent);
            g.drawEllipse(getLocalBounds().toFloat().reduced(1.f), 1.5f);
        }
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (hasKeyboardFocus(false)) giveAwayKeyboardFocus();
        juce::Slider::mouseDown(event);
        positionHint();
    }

    void valueChanged() override { positionHint(); }

private:
    void positionHint()
    {
        if (auto* bubble = dynamic_cast<juce::BubbleComponent*>(getCurrentPopupDisplay()))
        {
            styleValueHint(*bubble);
            if (!isHorizontal()) return;
            auto target = getLocalBounds().withX(juce::roundToInt(getPositionOfValue(getValue())) - 2).withWidth(4);
            bubble->setAllowedPlacement(juce::BubbleComponent::above | juce::BubbleComponent::below);
            if (auto* parent = bubble->getParentComponent())
                target = parent->getLocalArea(this, target);
            else
                target = localAreaToGlobal(target).transformedBy(bubble->getTransform().inverted());
            bubble->setPosition(target);
        }
    }
};

class PedalView final : public juce::Component, public juce::SettableTooltipClient
{
public:
    PedalView(std::size_t index, juce::RangedAudioParameter& enabled)
        : model(pedals[index]), artIndex(index),
          toggle(enabled, [this](float value) {
              foot.setToggleState(value > .5f, juce::dontSendNotification);
              repaint();
          })
    {
        setComponentID(model.id);
        setTitle(tr(model.name));
        setDescription(tr(model.type));
        setTooltip(tr(model.description));
        setFocusContainerType(juce::Component::FocusContainerType::keyboardFocusContainer);
        foot.setComponentID(controls[model.bypass].id);
        foot.setTitle(tr(model.name) + " " + tr("Bypass"));
        foot.setTooltip(foot.getTitle());
        foot.setToggleable(true);
        foot.setWantsKeyboardFocus(true);
        foot.setMouseClickGrabsKeyboardFocus(false);
        foot.onClick = [this] { toggle.setValueAsCompleteGesture(foot.getToggleState() ? 0.f : 1.f); };
        addAndMakeVisible(foot);
        toggle.sendInitialUpdate();
    }

    void addControl(Control key, juce::RangedAudioParameter& source, juce::RangedAudioParameter& bound)
    {
        auto dial = std::make_unique<Dial>(key);
        auto& slider = dial->slider;
        auto& caption = dial->caption;
        const auto& spec = controls[key];
        const auto localName = tr(spec.caption);
        const bool sliding = isSlide(key);
        setUiTitle(slider, source.getName(128));
        setUiTooltip(slider, source.getName(128));
        slider.setLookAndFeel(&hardware);
        slider.setComponentID(spec.id);
        slider.setScrollWheelEnabled(false);
        slider.setDoubleClickReturnValue(true, source.convertFrom0to1(source.getDefaultValue()));
        caption.setBorderSize({});
        caption.setColour(juce::Label::textColourId, juce::Colour(model.ink));
        caption.setFont(juce::FontOptions(11.f, juce::Font::bold));
        caption.setJustificationType(juce::Justification::centred);
        caption.setInterceptsMouseClicks(false, false);
        caption.setText(localName, juce::dontSendNotification);
        slider.setPopupDisplayEnabled(true, false, nullptr);

        if (sliding)
        {
            auto& face = dial->slide;
            for (int i = 0; i < bound.getNormalisableRange().end + 1; ++i)
                face.names.add(juce::String{});
            face.captionSize = 11.f;
            face.captionInk = face.selectedInk = juce::Colour(model.ink);
            slider.setLookAndFeel(&face);
            slider.setSliderStyle(juce::Slider::LinearHorizontal);
            slider.setSliderSnapsToMousePosition(true);
        }
        addAndMakeVisible(slider);
        addAndMakeVisible(caption);
        dial->link = std::make_unique<juce::SliderParameterAttachment>(bound, slider, nullptr);
        if (spec.units[0] != '\0')
            slider.textFromValueFunction = [&source, unit = juce::String(spec.units)](double v) {
                auto value = source.getText(source.convertTo0to1(static_cast<float>(v)), 32);
                return value.endsWith(unit) ? value : value + (unit == "%" ? "" : " ") + unit;
            };
        dials.push_back(std::move(dial));
    }

    void resized() override
    {
        skin = juce::Image(juce::Image::ARGB, getWidth(), getHeight(), true);
        juce::Graphics g(skin);
        enclosure(g, getLocalBounds().toFloat(), model, artIndex);
        constexpr int size = reverbLab::selectorSize;
        foot.setBounds(juce::Rectangle<int>(size, size).withCentre({getWidth() / 2, getHeight() - 30}));
        int main = 0;
        for (const auto& dial : dials)
        {
            if (isSlide(dial->id))
            {
                dial->slider.setBounds(juce::Rectangle<int>(getWidth() - 22, 14).withCentre({getWidth() / 2, 156}));
                dial->caption.setBounds(8, 163, getWidth() - 16, 14);
                continue;
            }
            // Shared drill pattern. Aurum has a single centred control on the top row.
            constexpr int width = 46, pitch = 68;
            const auto slot = model.bypass == goldOn && main > 0 ? main + 1 : main;
            const int offset = dial->id == goldGain ? 0 : (slot % 2 == 0 ? -pitch : pitch) / 2;
            const int x = getWidth() / 2 + offset;
            const int y = 12 + (slot / 2) * pitch;
            dial->slider.setBounds(x - width / 2, y, width, width);
            // Leave the area below the third knob for the pedal title.
            if (dial->id == sunTrim)
                dial->caption.setBounds(x + width / 2 + 4, y + 15, pitch, 15);
            else
                dial->caption.setBounds(x - pitch / 2, y + width + 1, pitch, 15);
            ++main;
        }
    }

    void paint(juce::Graphics& g) override
    {
        g.drawImageAt(skin, 0, 0);
        const juce::Point<float> centre(static_cast<float>(getWidth() - 34), static_cast<float>(getHeight() - 30));
        const auto lit = foot.getToggleState();
        const auto dot = juce::Rectangle<float>(8.f, 8.f).withCentre(centre);
        if (lit)
        {
            g.setGradientFill({juce::Colour(0xffbdfaaf).withAlpha(.68f), centre,
                               juce::Colour(0xff7dec89).withAlpha(0.f), centre.translated(0, 13.f), true});
            g.fillEllipse(dot.expanded(9.f));
        }
        g.setColour(juce::Colour(0xff302e2b));
        g.fillEllipse(dot.expanded(1.25f));
        g.setColour(juce::Colour(lit ? 0xffa9ffb2 : 0xff53524b));
        g.fillEllipse(dot);
        g.setColour(juce::Colour(lit ? 0xfff0ffdb : 0xff7f7c6f));
        g.fillEllipse(dot.reduced(2.4f).translated(-.6f, -1.1f));
    }

private:
    static bool isSlide(Control id) { return id == compPickup || id == cutClip || id == echoTrails; }

    struct Dial
    {
        explicit Dial(Control key) : id(key) {}
        ~Dial() { slider.setLookAndFeel(nullptr); }

        Control id;
        PedalSliderSwitchLook slide;
        HardwareSlider slider;
        juce::Label caption;
        std::unique_ptr<juce::SliderParameterAttachment> link;
    };

    const Pedal& model;
    std::size_t artIndex;
    PedalKnobLook hardware;
    Footswitch foot;
    juce::ParameterAttachment toggle;
    std::vector<std::unique_ptr<Dial>> dials;
    juce::Image skin;
};

class Readout final : public juce::Component, private juce::Timer
{
public:
    explicit Readout(std::array<std::atomic<float>, 2>& levels) : readings(levels)
    {
        setComponentID("smoozy-readout");
        addAndMakeVisible(name);
        startTimerHz(24);
    }

    void resized() override
    {
        name.placeOnScreen(getLocalBounds().toFloat());
        name.setBounds(name.getX(), (getHeight() - 14) / 2, name.getWidth(), 24);
    }

    void paint(juce::Graphics& g) override
    {
        reverbLab::screen(g, getLocalBounds().toFloat());
        auto area = getLocalBounds().reduced(19, 10);
        auto meters = area.removeFromRight(area.getWidth() / 2);
        meter(g, meters.removeFromTop(meters.getHeight() / 2), tr("Input"), display[0]);
        meter(g, meters, tr("Output"), display[1]);
    }

    instrumentPanel::PresetName name {"smoozy-preset-name"};

private:
    void timerCallback() override
    {
        for (std::size_t i = 0; i < readings.size(); ++i)
        {
            const float peak = readings[i].exchange(0.f, std::memory_order_relaxed);
            display[i] = std::max(peak, .83f * display[i]);
        }
        repaint();
    }

    static void meter(juce::Graphics& g, juce::Rectangle<int> row, const juce::String& label, float peak)
    {
        g.setColour(reverbLab::mint);
        g.setFont(juce::FontOptions(11.f, juce::Font::bold));
        g.drawFittedText(label, row.removeFromLeft(57), juce::Justification::centredLeft, 1);
        const auto db = juce::Decibels::gainToDecibels(peak, -54.f);
        const auto steps = std::clamp(static_cast<int>(std::ceil((db + 54.f) / 2.5f)), 0, 24);
        auto track = row.removeFromLeft(row.getWidth() - 46);
        const auto step = static_cast<float>(track.getWidth()) / 24.f;
        for (int i = 0; i < 24; ++i)
        {
            g.setColour(i < steps ? (i > 20 ? reverbLab::amber : reverbLab::mint) : juce::Colour(0xff314038));
            g.fillRoundedRectangle(track.getX() + i * step, track.getCentreY() - 3.f, step - 2.f, 6.f, 1.f);
        }
        g.setColour(peak >= 1.f ? reverbLab::amber : reverbLab::mint);
        g.drawText(db <= -54.f ? juce::String("-inf") : juce::String(db, 1), row, juce::Justification::centredRight);
    }

    std::array<std::atomic<float>, 2>& readings;
    std::array<float, 2> display {};
};
}

class SmoozyBoard::Editor final : public juce::AudioProcessorEditor
{
public:
    explicit Editor(SmoozyBoard& owner) : AudioProcessorEditor(owner), board(owner), readout(owner.meter)
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(readout);
        for (std::size_t i = 0; i < pedals.size(); ++i)
        {
            const auto& spec = pedals[i];
            auto& pedal = units[i];
            pedal = std::make_unique<PedalView>(i, draft.parameter(board.control(spec.bypass)));
            for (auto j = static_cast<int>(spec.bypass) + 1; j < static_cast<int>(spec.end); ++j)
            {
                const auto id = static_cast<Control>(j);
                auto& host = board.control(id);
                pedal->addControl(id, host, draft.parameter(host));
            }
            page.addAndMakeVisible(*pedal);
        }
        page.layout = [this](juce::Rectangle<int> area) {
            readout.setBounds(area.removeFromTop(screenHeight));
            area.removeFromTop(gap);
            pack = area.removeFromTop(pedalHeight);
            // Physical boards take the guitar on the right. Keep units in audio and parameter order.
            auto row = pack;
            for (std::size_t i = 0; i < units.size(); ++i)
            {
                const auto remaining = static_cast<int>(units.size() - i);
                const auto width = (row.getWidth() - (remaining - 1) * gap) / remaining;
                units[i]->setBounds(row.removeFromRight(width));
                row.removeFromRight(gap);
            }
        };
        setSize(editorWidth, 2 * gap + settingsFooterHeight + gap + screenHeight + gap + pedalHeight);
        configureBrowser();
    }

    ~Editor() override { board.audition.stop(); }

    void resized() override
    {
        if (browser) browser->layoutFooter();
        else page.setBounds(getLocalBounds());
    }

    void paint(juce::Graphics& g) override
    {
        instrumentPanel::paint(g, getLocalBounds());
        const auto rail = pack.toFloat().translated(static_cast<float>(page.getX()), static_cast<float>(page.getY()));
        if (rail.isEmpty()) return;
        // The braid runs behind the enclosures at their common mid-height.
        g.reduceClipRegion(page.getBounds());
        const float y = rail.getCentreY();
        juce::Path cable;
        cable.startNewSubPath(rail.getRight() + 18.f, y);
        cable.lineTo(rail.getX() - 18.f, y);
        braidedCord(g, cable);
    }

private:
    void configureBrowser()
    {
        SoundPresetBrowser::Options options {"Smoozy Board Presets", "Audition a complete pedalboard while audio plays.",
                                             TrackBadge::effects, "smoozy-library", {}, {}};
        options.sidePanel = options.instrument = true;
        for (const auto* group : groups) options.groups.push_back(tr(group));
        for (std::size_t i = 0; i < presets.size(); ++i)
            options.factory.push_back({tr(presets[i].name), options.groups[presets[i].group], {}, presets[i].group, i});
        instrumentPanel::configureSynthPresetName(readout.name, presets,
            [this](std::size_t i) { return board.normalized(presets[i].values); }, [this] { return draft.values(); });
        auto content = std::make_unique<SoundPresetBrowser>(board.audition.browserState, std::move(options));
        content->onPreview = [this](const SoundPresetBrowser::Patch& patch) {
            draft.select(board.normalized(presets[patch.preset].values));
            readout.name.refresh();
            return juce::String{};
        };
        draft.onPreview = [this](const Sound&) {
            board.audition.preview(draft.denormalizedEdits());
            readout.name.refresh();
        };
        browser = std::make_unique<PluginPresetPanel>(*this, page, board.audition.panelOpen,
                                                     std::move(content), "smoozy-presets", "smoozy-browser");
        browser->current = readout.name.current;
        const auto finish = [this](bool use) {
            draft.finish(use);
            board.audition.stop();
            readout.name.refresh();
        };
        browser->usePresetFooter("smoozy-library", [finish] { finish(false); }, [finish] { finish(true); });
    }

    SmoozyBoard& board;
    SettingsPage page {"Smoozy Board", "Six Boutique Pedals", TrackBadge::effects, 0};
    PluginParameterDraft<Sound> draft {board};
    Readout readout;
    juce::TooltipWindow hints {this};
    std::array<std::unique_ptr<PedalView>, pedals.size()> units;
    juce::Rectangle<int> pack;
    std::unique_ptr<PluginPresetPanel> browser;
};

juce::AudioProcessorEditor* SmoozyBoard::createEditor()
{
    return new Editor(*this);
}
}
