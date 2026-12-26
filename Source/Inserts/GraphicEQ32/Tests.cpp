#include "../DeviceEditorChecks.h"
#include "GraphicEQ32Presets.h"
#include <iostream>
#include <stdexcept>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
using EQ = studio::GraphicEQ32;
using Audio = juce::AudioBuffer<float>;

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

struct Host
{
    std::unique_ptr<juce::AudioProcessor> eq {createPluginFilter()};
    juce::MidiBuffer midi;

    explicit Host(int rate = 48000, int channels = 2)
    {
        const auto set = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        require(eq->setBusesLayout({{set}, {set}}), "Mono or stereo layout rejected");
        eq->setRateAndBufferSizeDetails(rate, 257);
        eq->prepareToPlay(rate, 257);
        require(eq->getLatencySamples() == 0, "EQ introduced latency");
    }

    juce::RangedAudioParameter& parameter(const juce::String& id) const
    {
        for (auto* base : eq->getParameters())
            if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(base); parameter && parameter->paramID == id)
                return *parameter;
        throw std::runtime_error("Missing parameter " + id.toStdString());
    }

    void set(const juce::String& id, float db) const
    {
        auto& value = parameter(id);
        value.beginChangeGesture();
        value.setValueNotifyingHost(value.convertTo0to1(db));
        value.endChangeGesture();
    }

    float get(const juce::String& id) const
    {
        const auto& value = parameter(id);
        return value.convertFrom0to1(value.getValue());
    }

    void render(Audio& audio, int block = 257, bool bypass = false)
    {
        for (int start = 0; start < audio.getNumSamples(); start += block)
        {
            Audio part(audio.getArrayOfWritePointers(), audio.getNumChannels(), start,
                       std::min(block, audio.getNumSamples() - start));
            if (bypass) eq->processBlockBypassed(part, midi);
            else eq->processBlock(part, midi);
        }
    }
};

Audio tone(int sampleRate, double hz, int frames, int channels = 2)
{
    Audio signal(channels, frames);
    for (int i = 0; i < frames; ++i)
    {
        const auto sample = static_cast<float>(.03125 * std::sin(juce::MathConstants<double>::twoPi * hz * i / sampleRate));
        signal.setSample(0, i, sample);
        if (channels == 2) signal.setSample(1, i, -.375f * sample);
    }
    return signal;
}

double measuredGain(const Audio& output, const Audio& input)
{
    const auto offset = input.getNumSamples() / 2;
    const auto count = input.getNumSamples() - offset;
    return 20. * std::log10(output.getRMSLevel(0, offset, count) / input.getRMSLevel(0, offset, count));
}

void exactlyEqual(const Audio& a, const Audio& b, const char* message)
{
    for (int channel = 0; channel < a.getNumChannels(); ++channel)
        for (int sample = 0; sample < a.getNumSamples(); ++sample)
            require(a.getSample(channel, sample) == b.getSample(channel, sample), message);
}

void routingAndGain()
{
    for (const int rate : {32000, 44100, 48000, 96000})
    {
        for (const int channels : {1, 2})
        {
            Host host(rate, channels);
            require(host.eq->getParameters().size() == EQ::controlCount, "Wrong parameter count");
            const auto original = tone(rate, 997., 8192, channels);
            auto output = original;
            host.render(output);
            exactlyEqual(original, output, "Factory flat did not null exactly");
            host.set(EQ::outputID, 24.f);
            host.eq->reset();
            host.render(output, 127, true);
            exactlyEqual(original, output, "Host bypass changed samples");
            host.render(output);
            require(std::abs(measuredGain(output, original) - 24.) < .001, "Maximum output gain is incorrect");
            if (channels == 2)
                for (int sample = 0; sample < output.getNumSamples(); ++sample)
                    require(std::abs(output.getSample(1, sample) + .375f * output.getSample(0, sample)) < 1.e-6f,
                            "Output gain changed stereo balance");
        }
    }
    Host lowRate(32000);
    lowRate.set("band-20000", 12.f);
    auto signal = tone(32000, 11000., 8192);
    const auto dry = signal;
    lowRate.render(signal);
    exactlyEqual(signal, dry, "Out-of-range band was moved into the audible range");
    std::cout << "Mono, stereo, unity, bypass, +24 dB and low-rate handling passed\n";
}

void filterResponse()
{
    constexpr int rate = 48000;
    Host host(rate);
    for (size_t band = 0; band < EQ::bandCount; ++band)
    {
        const auto id = EQ::bandID(band);
        const auto db = band % 2 == 0 ? 8.f : -8.f;
        host.set(id, db);
        host.eq->reset();
        const auto frequency = EQ::frequencies[band];
        const auto input = tone(rate, frequency, frequency < 32.f ? 2 * rate : rate);
        auto output = input;
        host.render(output, 211);
        require(std::abs(measuredGain(output, input) - db) < .02, "Band missed its nominal frequency or gain");
        host.set(id, 0.f);
    }
    for (const int sampleRate : {44100, 96000})
    {
        Host highBand(sampleRate);
        highBand.set("band-20000", 12.f);
        const auto input = tone(sampleRate, 20000, sampleRate / 4);
        auto output = input;
        highBand.render(output);
        require(std::abs(measuredGain(output, input) - 12.) < .02, "High band lost its centre at another rate");
    }
    host.set("band-1000", 12.f);
    host.eq->reset();
    const auto input = tone(rate, 100., rate);
    auto output = input;
    host.render(output);
    require(std::abs(measuredGain(output, input)) < .04, "A narrow bell changed a remote octave");
    std::cout << "All 32 nominal band centres, high-band rate changes and remote rejection passed\n";
}

void smoothingRecallAndIsolation()
{
    Host first, second;
    auto warm = tone(48000, 997., 1024);
    auto copy = warm;
    first.render(warm);
    second.render(copy);
    for (const auto* host : {&first, &second})
    {
        host->set("band-1000", 12.f);
        host->set(EQ::outputID, 12.f);
    }
    const auto dry = tone(48000, 1000., 8192);
    auto a = dry, b = dry;
    first.render(a, 127);
    second.render(b, 257);
    exactlyEqual(a, b, "Smoothing depended on audio block partition");
    require(std::abs(a.getSample(0, 12)) < .036f, "Band or output automation jumped instantly");
    require(std::abs(measuredGain(a, dry) - 24.) < .02, "Automated ramp never reached the target");

    juce::MemoryBlock patch;
    first.eq->getStateInformation(patch);
    Host recalled;
    recalled.eq->setNonRealtime(true);
    recalled.eq->setStateInformation(patch.getData(), static_cast<int>(patch.getSize()));
    first.eq->reset();
    a = dry;
    b = dry;
    first.render(a);
    recalled.render(b, 129);
    exactlyEqual(a, b, "Preset state did not reproduce the offline output");

    Host extremes(44100);
    for (size_t band = 0; band < EQ::bandCount; ++band) extremes.set(EQ::bandID(band), 12.f);
    extremes.set(EQ::outputID, 24.f);
    Audio impulse(2, 44100);
    impulse.clear();
    impulse.setSample(0, 0, .025f);
    extremes.render(impulse);
    for (int i = 0; i < impulse.getNumSamples(); ++i)
    {
        require(std::isfinite(impulse.getSample(0, i)), "Non-finite output under simultaneous maximum boost");
        require(impulse.getSample(1, i) == 0.f, "Filter state leaked into the silent channel");
    }
    extremes.eq->reset();
    impulse.clear();
    extremes.render(impulse);
    require(impulse.getMagnitude(0, impulse.getNumSamples()) == 0.f, "Filter state survived reset");
    std::cout << "Automation ramps, block partitioning, state recall, finite extremes and channel isolation passed\n";
}

template<class Type>
Type& find(juce::Component& root, const juce::String& id)
{
    const auto walk = [&](const auto& self, juce::Component& component) -> juce::Component* {
        if (component.getComponentID() == id) return &component;
        for (auto* child : component.getChildren())
            if (auto* match = self(self, *child)) return match;
        return nullptr;
    };
    if (auto* match = dynamic_cast<Type*>(walk(walk, root))) return *match;
    throw std::runtime_error("Missing editor component " + id.toStdString());
}

void checkQuickPresets()
{
    constexpr auto& shortcuts = studio::graphicEQ32::quickPresets;
    Host host;
    std::unique_ptr<juce::AudioProcessorEditor> editor(host.eq->createEditor());
    editor->setVisible(true);
    std::array<juce::TextButton*, shortcuts.size()> buttons {};
    std::array<juce::Image, shortcuts.size()> faces;
    juce::Rectangle<int> previous;
    for (size_t i = 0; i < buttons.size(); ++i)
    {
        auto& key = find<juce::TextButton>(*editor, "graphic-eq-32-quick-" + juce::String(shortcuts[i].id));
        buttons[i] = &key;
        require(key.getWantsKeyboardFocus() && key.getTitle().isNotEmpty() && key.getTooltip().isNotEmpty()
                && !key.getToggleState(), "Quick preset key is inaccessible or selected on the flat default");
        const auto bounds = key.getBounds();
        require(bounds.getWidth() == 36 && bounds.getHeight() == 36, "Quick preset key must be 36 by 36");
        if (!previous.isEmpty())
            require(bounds.getX() - previous.getRight() == 12 && bounds.getY() == previous.getY(),
                    "Quick preset keys must have equal 12 px gaps");
        previous = bounds;
        faces[i] = studio::deviceChecks::face(key);
        for (size_t other = 0; other < i; ++other)
            require(studio::deviceChecks::differentPixels(faces[i], faces[other]) > 12, "Quick preset icons are indistinct");
    }

    for (size_t i = 0; i < shortcuts.size(); ++i)
    {
        buttons[i]->onClick();
        const auto& preset = studio::graphicEQ32::factory[shortcuts[i].preset];
        for (size_t band = 0; band < EQ::bandCount; ++band)
        {
            const auto id = EQ::bandID(band);
            const auto& slider = find<juce::Slider>(*editor, id + "-fader");
            const auto& parameter = host.parameter(id);
            const auto target = parameter.convertFrom0to1(parameter.convertTo0to1(preset.values[band]));
            require(std::abs(slider.getValue() - target) < .001 && host.get(id) == 0.f,
                    "One-click preset did not load the factory curve into the draft");
        }
        require(std::abs(find<juce::Slider>(*editor, "output-gain-dial").getValue() - preset.values.back()) < .001,
                "Quick preset output did not match its drawer counterpart");
        require(find<juce::Label>(*editor, "graphic-eq-32-current-preset").getText() == studio::tr(preset.name),
                "Quick preset name did not appear on the EQ display");
        for (size_t j = 0; j < shortcuts.size(); ++j)
            require(buttons[j]->getToggleState() == (i == j), "Quick preset selection highlight is wrong");
    }

   #if JUCE_WINDOWS
    require(static_cast<juce::Component&>(*buttons[0]).keyPressed(juce::KeyPress(juce::KeyPress::returnKey))
            && studio::app::dispatchWindowMessagesUntil([&] { return buttons[0]->getToggleState(); }),
            "Enter did not load the focused quick preset");
   #endif
    find<juce::TextButton>(*editor, "effect-presets-cancel").onClick();
    for (const auto* key : buttons) require(!key->getToggleState(), "Cancel left a quick preset highlighted");

    buttons[1]->onClick();
    find<juce::TextButton>(*editor, "effect-presets-use").onClick();
    require(std::abs(host.get("band-80") - 2.f) < .001f && buttons[1]->getToggleState(),
            "Apply did not commit the quick preset");
    std::cout << shortcuts.size() << " one-click presets, distinct icons, spacing, draft recall and highlight passed\n";
}

void checkSmooth()
{
    Host host;
    host.set("band-63", 11.f);
    host.set("band-80", -2.f);
    host.set("band-125", 1.f);
    host.set("band-160", -4.f);
    std::unique_ptr<juce::AudioProcessorEditor> editor(host.eq->createEditor());
    editor->setVisible(true);
    auto& smooth = find<juce::TextButton>(*editor, "graphic-eq-32-smooth");
    require(!smooth.getToggleState() && smooth.getWantsKeyboardFocus() && smooth.getTooltip() == studio::tr("Smooth"),
            "Smooth must be accessible and off by default");

    const auto fader = [&](const char* id) -> juce::Slider& {
        return find<juce::Slider>(*editor, juce::String(id) + "-fader");
    };
    const auto atGain = [&](const char* id, double value) { return std::abs(fader(id).getValue() - value) < .051; };
    struct Pointer
    {
        juce::Slider& slider;
        juce::Point<float> down;
        juce::Time time = juce::Time::getCurrentTime();

        explicit Pointer(juce::Slider& control) : slider(control), down(position(control.getValue()))
        {
            static_cast<juce::Component&>(slider).mouseDown(event(down, false, true));
        }
        ~Pointer() { static_cast<juce::Component&>(slider).mouseUp(event(down, true, false)); }
        void move(double db) { static_cast<juce::Component&>(slider).mouseDrag(event(position(db), true, true)); }

        juce::Point<float> position(double db) const
        {
            return {static_cast<float>(slider.getWidth()) * .5f, slider.getPositionOfValue(db)};
        }
        juce::MouseEvent event(juce::Point<float> at, bool dragged, bool pressed) const
        {
            return {juce::Desktop::getInstance().getMainMouseSource(), at,
                    juce::ModifierKeys(pressed ? juce::ModifierKeys::leftButtonModifier : 0),
                    0.f, 0.f, 0.f, 0.f, 0.f, &slider, &slider, time, down, time, 1, dragged};
        }
    };

    {
        Pointer off(fader("band-100"));
        off.move(8.);
        require(atGain("band-100", 8.) && atGain("band-80", -2.) && atGain("band-125", 1.),
                "Smooth changed neighbours while off");
        off.move(0.);
    }
    smooth.setToggleState(true, juce::sendNotificationSync);
    {
        Pointer on(fader("band-100"));
        on.move(8.);
        require(atGain("band-100", 8.) && atGain("band-63", 12.) && atGain("band-80", 2.)
                && atGain("band-125", 5.) && atGain("band-160", -2.) && atGain("band-50", 0.) && atGain("band-200", 0.),
                "Smooth weights, clamping, or affected band range are wrong");
        on.move(-8.);
        require(atGain("band-63", 9.) && atGain("band-80", -6.) && atGain("band-125", -3.) && atGain("band-160", -6.),
                "Reverse drag accumulated changes relative to the previous pointer position");
        on.move(0.);
        require(atGain("band-63", 11.) && atGain("band-80", -2.) && atGain("band-125", 1.) && atGain("band-160", -4.),
                "Returning to the starting position did not restore the neighbouring values");
    }
    {
        Pointer edge(fader("band-16"));
        edge.move(8.);
        require(atGain("band-16", 8.) && atGain("band-20", 4.) && atGain("band-25", 2.) && atGain("band-31-5", 0.)
                && atGain("band-20000", 0.), "Smooth wrapped around the edge of the EQ");
    }
    host.set("band-1000", 8.f);
    require(atGain("band-1000", 8.) && atGain("band-800", 0.) && atGain("band-1250", 0.),
            "Host automation triggered the editing gesture");
    auto& middle = fader("band-1000");
    static_cast<juce::Component&>(middle).keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    require(atGain("band-1000", 8.1) && atGain("band-800", 0.) && atGain("band-1250", 0.),
            "A keyboard step triggered the pointer smoothing feature");
    require(host.get("band-16") == 0.f && host.get("band-20") == 0.f, "Smooth changed the saved state before Apply");
    find<juce::TextButton>(*editor, "effect-presets-use").onClick();
    require(std::abs(host.get("band-16") - 8.f) < .001f && std::abs(host.get("band-20") - 4.f) < .001f,
            "Apply did not commit the smoothed draft");
    std::cout << "Smooth toggle, weighted pointer drag, clamping, boundary, automation and draft Apply passed\n";
}

void checkBrowserAndSnapshot(const char* path)
{
    Host host;
    std::unique_ptr<juce::AudioProcessorEditor> editor(host.eq->createEditor());
    editor->setVisible(true);
    for (size_t i = 0; i < EQ::bandCount; ++i)
    {
        auto& slider = find<juce::Slider>(*editor, EQ::bandID(i) + "-fader");
        require(slider.isVisible() && slider.getWantsKeyboardFocus() && !slider.getTooltip().isEmpty(),
                "Band fader missing or inaccessible");
    }
    auto& band = find<juce::Slider>(*editor, "band-1000-fader");
    require(static_cast<juce::Component&>(band).keyPressed(juce::KeyPress(juce::KeyPress::upKey))
            && std::abs(band.getValue() - .1) < .001 && host.get("band-1000") == 0.f,
            "Keyboard edits did not audition the selected band");
    find<juce::TextButton>(*editor, "graphic-eq-32-flatten").onClick();
    require(band.getValue() == 0., "Flatten did not reset the edited band");

    auto& toggle = find<juce::TextButton>(*editor, "effect-factory-presets");
    const auto openWidth = editor->getWidth() + studio::PluginPresetPanel::width;
    toggle.onClick();
    require(editor->getWidth() == openWidth, "Preset drawer did not expand editor");
    auto& search = find<juce::TextEditor>(*editor, "effect-presets-search");
    auto& results = find<juce::ListBox>(*editor, "effect-presets-results");
    require(results.getModel()->getNumRows() == studio::graphicEQ32::factory.size(), "Factory presets missing");
    const auto select = [&](const char* name) {
        search.setText(name, false);
        search.onTextChange();
        require(results.getModel()->getNumRows() == 1, "Preset search did not find one factory match");
        results.deselectAllRows();
        results.selectRow(0);
    };
    const auto dry = tone(48000, 1000., 8192);
    select("Clean Lift");
    auto b = dry;
    host.eq->reset();
    host.render(b);
    require(std::abs(measuredGain(b, dry) - 6.) < .002 && host.get(EQ::outputID) == 0.f,
            "Factory preset preview did not audition independently of saved values");
    host.eq->setNonRealtime(true);
    host.eq->reset();
    b = dry;
    host.render(b);
    exactlyEqual(b, dry, "Unapplied audition leaked into export");
    host.eq->setNonRealtime(false);
    find<juce::TextButton>(*editor, "effect-presets-cancel").onClick();
    host.eq->reset();
    b = dry;
    host.render(b);
    exactlyEqual(b, dry, "Cancel did not clear audition");
    select("Clean Lift");
    find<juce::TextButton>(*editor, "effect-presets-use").onClick();
    require(std::abs(host.get(EQ::outputID) - 6.f) < .001f, "Apply did not commit Clean Lift");
    const auto fixture = juce::SystemStats::getEnvironmentVariable("UDAW_GRAPHIC_EQ_32_TEST_STATE", {});
    if (fixture.isNotEmpty())
    {
        juce::MemoryBlock state;
        host.eq->getStateInformation(state);
        require(juce::File::getCurrentWorkingDirectory().getChildFile(fixture).replaceWithData(state.getData(), state.getSize()),
                "Could not write hosted Clean Lift state fixture");
    }
    select("Drum Room Punch");
    toggle.onClick();
    if (path != nullptr)
    {
        const auto preview = juce::File::getCurrentWorkingDirectory().getChildFile(path);
        juce::MemoryOutputStream stream;
        const auto snapshot = editor->createComponentSnapshot(editor->getLocalBounds());
        require(juce::PNGImageFormat().writeImageToStream(snapshot, stream)
                && preview.replaceWithData(stream.getData(), stream.getDataSize()), "Could not write editor preview");
    }
    std::cout << studio::graphicEQ32::factory.size() << " factory presets, searching, audition, Apply and Cancel passed\n";
}
}

int main(int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto* path = argc > 1 ? argv[1] : nullptr;
    try
    {
        require(studio::deviceChecks::verifyEditor(path), "Shared editor verification failed");
        routingAndGain();
        filterResponse();
        smoothingRecallAndIsolation();
        checkQuickPresets();
        checkSmooth();
        checkBrowserAndSnapshot(path);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "EQ32-001 failure: " << error.what() << '\n';
        return 1;
    }
}
