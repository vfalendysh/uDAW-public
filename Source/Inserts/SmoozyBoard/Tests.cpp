#include "../DeviceEditorChecks.h"
#include "SmoozyBoard.h"
#include "BoardPresets.h"
#include <stdexcept>

namespace
{
namespace board = studio::smoozy;
using Audio = juce::AudioBuffer<float>;
using Plugin = studio::SmoozyBoard;

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

std::unique_ptr<Plugin> makePlugin()
{
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    auto* plugin = dynamic_cast<Plugin*>(processor.get());
    require(plugin != nullptr, "VST3 entry point");
    processor.release();
    return std::unique_ptr<Plugin>(plugin);
}

juce::RangedAudioParameter& parameter(Plugin& plugin, board::Control control)
{
    return static_cast<juce::RangedAudioParameter&>(*plugin.getParameters()[static_cast<int>(control)]);
}

void applyBoardSound(Plugin& plugin, const board::Sound& sound)
{
    for (std::size_t i = 0; i < sound.size(); ++i)
    {
        auto& param = parameter(plugin, static_cast<board::Control>(i));
        param.setValueNotifyingHost(param.convertTo0to1(sound[i]));
    }
}

void prepare(Plugin& plugin, double rate)
{
    plugin.setRateAndBufferSizeDetails(rate, 512);
    plugin.prepareToPlay(rate, 512);
}

void process(Plugin& plugin, Audio& data, int blockSize = 137, bool bypass = false)
{
    juce::MidiBuffer midi;
    for (int first = 0; first < data.getNumSamples(); first += blockSize)
    {
        Audio sub(data.getArrayOfWritePointers(), data.getNumChannels(), first,
                  std::min(blockSize, data.getNumSamples() - first));
        if (bypass) plugin.processBlockBypassed(sub, midi);
        else plugin.processBlock(sub, midi);
    }
}

Audio tones(double rate, int length)
{
    Audio result(2, length);
    for (int i = 0; i < length; ++i)
    {
        const auto phase = juce::MathConstants<double>::twoPi * i / rate;
        const auto sample = static_cast<float>(.18 * std::sin(phase * 223) + .06 * std::sin(phase * 1649));
        result.setSample(0, i, sample);
        result.setSample(1, i, sample * .69f);
    }
    return result;
}

Audio impulse(int length)
{
    Audio result(2, length);
    result.clear();
    result.setSample(0, 0, .6f);
    result.setSample(1, 0, .43f);
    return result;
}

float difference(const Audio& first, const Audio& second)
{
    float worst = 0;
    for (int channel = 0; channel < first.getNumChannels(); ++channel)
        for (int i = 0; i < first.getNumSamples(); ++i)
        {
            const auto value = first.getSample(channel, i);
            require(std::isfinite(value), "nonfinite output");
            worst = std::max(worst, std::abs(value - second.getSample(channel, i)));
        }
    return worst;
}

void checkSignal(double rate)
{
    auto effect = makePlugin();
    prepare(*effect, rate);
    const auto dry = tones(rate, 5000);
    auto signal = dry;
    applyBoardSound(*effect, board::board({}));
    process(*effect, signal);
    require(difference(signal, dry) == 0.f, "individual bypass must pass stereo input");

    for (const auto preset : {board::board({board::linen(66, 78, 69, 1)}),
                              board::board({board::clearcut(66, 2, 24, 59, 1)}),
                              board::board({board::sunroom(65, 1, 54, 61, 72)}),
                              board::board({board::aurum(78, 43, 4)})})
    {
        applyBoardSound(*effect, preset);
        effect->reset();
        signal = dry;
        process(*effect, signal);
        require(difference(signal, dry) > .025f, "a dynamics or drive stage is inaudible");
    }

    applyBoardSound(*effect, board::board({board::aurum(11, 61, 3)}));
    effect->reset();
    signal = dry;
    process(*effect, signal);
    juce::MemoryBlock state;
    effect->getStateInformation(state);
    auto reopened = makePlugin();
    reopened->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    prepare(*reopened, rate);
    reopened->setNonRealtime(true);
    auto rendered = dry;
    process(*reopened, rendered, 512);
    require(difference(rendered, signal) < 1.e-7f, "saved, live and offline state disagree");
    rendered = dry;
    process(*reopened, rendered, 62, true);
    require(difference(rendered, dry) == 0, "host bypass does not pass stereo input");

    applyBoardSound(*effect, board::board({board::glassline(70, 35, 181, board::digital)}));
    effect->reset();
    const int time = juce::roundToInt(rate * .181);
    auto pulse = impulse(time * 3);
    process(*effect, pulse);
    const auto weight = 1.f - static_cast<float>(std::abs(time - rate * .181));
    require(std::abs(pulse.getSample(0, time) - .42f * weight) < .015f &&
            std::abs(pulse.getSample(1, time) - .301f * weight) < .015f, "stereo digital delay time or level");
}

void checkModes()
{
    auto effect = makePlugin();
    prepare(*effect, 48000);
    constexpr auto frames = 24000;
    const auto dry = impulse(frames);
    std::vector<Audio> responses;
    for (std::size_t i = 0; i < board::echoNames.size(); ++i)
    {
        applyBoardSound(*effect, board::board({board::glassline(64, 47, 143, static_cast<board::EchoMode>(i))}));
        effect->reset();
        auto signal = dry;
        process(*effect, signal);
        require(difference(signal, dry) > .005f, "inaudible delay mode");
        for (const auto& previous : responses)
            require(difference(signal, previous) > .001f, "duplicate delay response");
        responses.push_back(std::move(signal));
    }
    responses.clear();
    for (std::size_t i = 0; i < board::roomNames.size(); ++i)
    {
        applyBoardSound(*effect, board::board({board::afterglow(63, 64, 3.f, static_cast<board::RoomMode>(i))}));
        effect->reset();
        auto signal = dry;
        process(*effect, signal);
        require(difference(signal, dry) > .005f && signal.getMagnitude(0, 7500, frames - 7500) > .00001f,
                "inaudible reverb mode or missing tail");
        for (const auto& previous : responses)
            require(difference(signal, previous) > .001f, "duplicate reverb response");
        responses.push_back(std::move(signal));
    }

    for (bool tails : {false, true})
    {
        auto sound = board::board({board::glassline(60, 30, 180, board::digital, tails)});
        applyBoardSound(*effect, sound);
        effect->reset();
        auto burst = impulse(1024);
        process(*effect, burst);
        sound[board::echoOn] = 0;
        applyBoardSound(*effect, sound);
        Audio after(2, 14000);
        after.clear();
        process(*effect, after);
        require(tails == (after.getMagnitude(0, 14000) > .1f), "delay trails bypass");
    }

    auto layout = effect->getBusesLayout();
    layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
    require(effect->setBusesLayout(layout), "mono-to-stereo layout");
    applyBoardSound(*effect, board::board({}));
    effect->reset();
    auto mono = impulse(500);
    process(*effect, mono);
    require(std::equal(mono.getReadPointer(0), mono.getReadPointer(0) + 500, mono.getReadPointer(1)),
            "mono input must feed both outputs");
}

template<class Component>
Component* find(juce::Component& parent, const juce::String& id)
{
    if (parent.getComponentID() == id)
        if (auto* value = dynamic_cast<Component*>(&parent)) return value;
    for (auto* child : parent.getChildren())
        if (auto* value = find<Component>(*child, id)) return value;
    return nullptr;
}

void checkEditor(const char* output)
{
    auto fx = makePlugin();
    prepare(*fx, 48000);
    require(fx->getParameters().size() == board::controlCount, "processor control count");
    for (std::size_t i = 0; i < board::controls.size(); ++i)
        require(parameter(*fx, static_cast<board::Control>(i)).paramID == board::controls[i].id, "parameter order or ID");
    std::unique_ptr<juce::AudioProcessorEditor> editor(fx->createEditor());
    editor->setVisible(true);
    const auto* title = find<juce::Label>(*editor, "smoozy-preset-name");
    require(title && title->getHeight() >= title->getFont().getHeight() &&
            title->getParentComponent()->getLocalBounds().contains(title->getBounds()), "readout must contain full preset title");
    const auto* readout = find<juce::Component>(*editor, "smoozy-readout");
    require(readout != nullptr, "board readout");
    juce::Rectangle<int> previous;
    for (const auto& spec : board::pedals)
    {
        auto* pedal = find<juce::Component>(*editor, spec.id);
        require(pedal != nullptr, "missing pedal enclosure");
        const auto frame = pedal->getBounds();
        require(frame.getWidth() == 150 && frame.getHeight() == 278, "pedal enclosure proportions");
        require(previous.isEmpty() || (previous.getX() - frame.getRight() == 12 &&
                    frame.getY() == previous.getY() && frame.getHeight() == previous.getHeight()),
                "pedal order, clearance or alignment");
        if (previous.isEmpty()) require(frame.getRight() == readout->getRight(), "input pedal right inset");
        previous = frame;
        auto* foot = find<juce::Button>(*pedal, board::controls[spec.bypass].id);
        require(foot && foot->getWidth() == 36 && foot->getHeight() == 36, "footswitch bounds");
        require(foot->getWantsKeyboardFocus() && !foot->getMouseClickGrabsKeyboardFocus(), "footswitch focus policy");
        int slot = 0;
        for (auto i = static_cast<std::size_t>(spec.bypass) + 1; i < spec.end; ++i)
        {
            auto* dial = find<juce::Slider>(*pedal, board::controls[i].id);
            require(dial && pedal->getLocalBounds().contains(dial->getBounds()) &&
                    dial->getWantsKeyboardFocus() && dial->getTitle().isNotEmpty(), "hardware control hit bounds");
            require(!dial->getMouseClickGrabsKeyboardFocus(), "pointer click must not draw a keyboard focus frame");
            if (slot >= 4 && i != board::sunTrim) continue;
            const auto centre = i == board::goldGain ? 75 : (slot % 2 == 0 ? 41 : 109);
            require(dial->getBounds() == juce::Rectangle<int>(centre - 23, 12 + (slot / 2) * 68, 46, 46),
                    "shared pedal knob grid");
            slot += i == board::goldGain ? 2 : 1;
        }
    }
    require(previous.getX() == readout->getX(), "output pedal left inset");
    if (output)
    {
        auto stream = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(output)).createOutputStream();
        require(stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream),
            "editor preview");
    }

   #if JUCE_WINDOWS
    if (juce::SystemStats::getEnvironmentVariable("UDAW_TEST_EDITOR_FOCUS", {}) == "1")
    {
        editor->setTopLeftPosition(-10000, -10000);
        editor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        for (auto key : {board::compPickup, board::echoTrails, board::cutClip})
        {
            auto* control = find<juce::Slider>(*editor, board::controls[key].id);
            require(control && control->getWidth() == 128, "keep the switch hit target");
            control->giveAwayKeyboardFocus();
            const auto plain = control->createComponentSnapshot(control->getLocalBounds());
            control->grabKeyboardFocus();
            const auto focused = control->createComponentSnapshot(control->getLocalBounds());
            int different = 0;
            for (int y = 0; y < focused.getHeight(); ++y)
                for (int x = 0; x < focused.getWidth(); ++x)
                    if (plain.getPixelAt(x, y) != focused.getPixelAt(x, y))
                    {
                        require(std::abs(x - 64) <= 22, "focus decoration escaped the switch groove");
                        ++different;
                    }
            require(control->hasKeyboardFocus(false) && different > 8, "visible keyboard focus on switch");
            const auto capture = [&](const char* name) {
                if (!output || key != board::cutClip) return;
                juce::MemoryOutputStream png;
                const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(output).getSiblingFile(name);
                require(juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), png)
                        && file.replaceWithData(png.getData(), png.getDataSize()), "switch focus capture");
            };
            capture("SmoozyBoard-keyboard.png");
            const auto now = juce::Time::getCurrentTime();
            const juce::Point<float> pos{control->getPositionOfValue(control->getValue()), 7.f};
            const auto pointer = [&](int modifiers) {
                return juce::MouseEvent{juce::Desktop::getInstance().getMainMouseSource(), pos,
                    juce::ModifierKeys(modifiers), 0.f, 0.f, 0.f, 0.f, 0.f, control, control, now, pos, now, 1, false};
            };
            static_cast<juce::Component*>(control)->mouseDown(pointer(juce::ModifierKeys::leftButtonModifier));
            static_cast<juce::Component*>(control)->mouseUp(pointer(0));
            require(!control->hasKeyboardFocus(false), "pointer must dismiss the keyboard cue");
            capture("SmoozyBoard-click.png");
        }
        editor->removeFromDesktop();
    }
   #endif
    const auto click = [&](const char* id) {
        auto* button = find<juce::Button>(*editor, id);
        require(button && button->isVisible() && button->onClick, id);
        button->onClick();
    };
    click("smoozy-presets");
    auto* search = find<juce::TextEditor>(*editor, "smoozy-library-search");
    auto* list = find<juce::ListBox>(*editor, "smoozy-library-results");
    require(search && list && list->getListBoxModel() && list->getListBoxModel()->getNumRows() == 48,
            "factory library count");
    const auto select = [&] {
        search->setText("Aurum Clean Lift", false);
        search->onTextChange();
        require(list->getListBoxModel()->getNumRows() == 1, "search and select a preset");
        list->deselectAllRows();
        list->selectRow(0);
    };
    auto base = tones(48000, 7500);
    fx->reset();
    process(*fx, base);
    select();
    auto preview = tones(48000, 7500);
    fx->reset();
    process(*fx, preview);
    require(difference(preview, base) > .02f && parameter(*fx, board::goldOn).getValue() == 0.f,
            "audition must sound without changing committed state");
    fx->setNonRealtime(true);
    auto offline = tones(48000, 7500);
    fx->reset();
    process(*fx, offline);
    require(difference(offline, base) == 0.f, "offline rendering must ignore audition");
    fx->setNonRealtime(false);
    click("smoozy-library-cancel");
    auto cancelled = tones(48000, 7500);
    fx->reset();
    process(*fx, cancelled);
    require(difference(cancelled, base) == 0.f, "cancel must restore the committed sound");
    select();
    click("smoozy-library-use");
    require(parameter(*fx, board::goldOn).getValue() == 1.f &&
            parameter(*fx, board::goldOutput).convertFrom0to1(parameter(*fx, board::goldOutput).getValue()) == 3.f,
            "apply must commit the selected preset");
    const auto fixture = juce::SystemStats::getEnvironmentVariable("UDAW_SMOOZY_BOARD_TEST_STATE", {});
    if (fixture.isNotEmpty())
    {
        juce::MemoryBlock data;
        fx->getStateInformation(data);
        require(juce::File::getCurrentWorkingDirectory().getChildFile(fixture).replaceWithData(data.getData(), data.getSize()),
                "write the committed VST3 state fixture");
    }
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto* image = argc > 1 ? argv[1] : nullptr;
    if (!studio::deviceChecks::verifyEditor(image)) return 98;
    try
    {
        for (const auto rate : {44100., 48000., 96000., 192000.}) checkSignal(rate);
        checkModes();
        checkEditor(image);
        std::puts("BOARD-001 Smoozy Board fixed signal path, stereo modes, presets, state and native editor passed.");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "BOARD-001: %s\n", error.what());
        return 1;
    }
}
