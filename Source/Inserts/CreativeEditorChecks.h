#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <stdexcept>

namespace studio
{
template<class Effect, class Bank>
void verifyCreativeEditor(const Bank& bank)
{
    const auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    auto fx = std::make_unique<Effect>();
    fx->setRateAndBufferSizeDetails(48000, 512);
    fx->prepareToPlay(48000, 512);
    auto& output = fx->control(Effect::output);
    output.setValueNotifyingHost(output.convertTo0to1(-9.f));
    const auto old = output.getValue();
    std::unique_ptr<juce::AudioProcessorEditor> editor(fx->createEditor());
    check(editor != nullptr, "Create editor");
    editor->setVisible(true);
    const auto walk = [&](const auto& self, juce::Component& c, const juce::String& id) -> juce::Component* {
        if (c.getComponentID() == id) return &c;
        for (auto* child : c.getChildren())
            if (auto* match = self(self, *child, id)) return match;
        return nullptr;
    };
    const auto find = [&](const juce::String& id) {
        auto* c = walk(walk, *editor, id);
        if (!c) throw std::runtime_error("Missing component " + id.toStdString());
        return c;
    };
    const auto click = [&](const char* id) {
        auto* key = dynamic_cast<juce::TextButton*>(find(id));
        check(key && key->onClick, id);
        key->onClick();
    };
    for (size_t i = 0; i < Effect::controlCount; ++i)
    {
        auto* knob = dynamic_cast<juce::Slider*>(find(fx->control(i).paramID + "-dial"));
        check(knob && knob->isVisible() && knob->getWantsKeyboardFocus() && knob->getTooltip().isNotEmpty(), "Dial access");
    }
    auto* display = find("creative-visual");
    check(display->getWidth() == 896 && display->getHeight() == 300, "Creative display bounds");
    const auto time = juce::Time::getCurrentTime();
    const juce::Point<float> start {226, 215}, finish {650, 83};
    const auto pointer = [&](juce::Point<float> at, bool down, bool drag) {
        return juce::MouseEvent{juce::Desktop::getInstance().getMainMouseSource(), at,
            juce::ModifierKeys(down ? juce::ModifierKeys::leftButtonModifier : 0),
            0.f, 0.f, 0.f, 0.f, 0.f, display, display, time, start, time, 1, drag};
    };
    display->mouseDown(pointer(start, true, false));
    display->mouseDrag(pointer(finish, true, true));
    display->mouseUp(pointer(finish, false, true));
    const auto edit = fx->presetAudition().displayValues();
    check(edit && std::count_if(edit->begin(), edit->end(), [](float v){return std::isfinite(v);}) >= 2,
          "Dragging the visual must preview two parameters");
    click("effect-presets-cancel");
    check(!fx->presetAudition().displayValues(), "Cancel XY preview");
    click("effect-factory-presets");
    auto& search = dynamic_cast<juce::TextEditor&>(*find("effect-presets-search"));
    auto& list = dynamic_cast<juce::ListBox&>(*find("effect-presets-results"));
    check(bank.size() >= 24 && list.getModel()->getNumRows() == static_cast<int>(bank.size()), "Factory count");
    const auto select = [&] {
        search.setText(bank.front().name, false);
        search.onTextChange();
        check(list.getModel()->getNumRows() == 1, "Preset search");
        list.deselectAllRows();
        list.selectRow(0);
    };
    select();
    check(old == output.getValue() && fx->presetAudition().displayValues().has_value(), "Non-destructive audition");
    click("effect-presets-cancel");
    check(old == output.getValue() && !fx->presetAudition().displayValues(), "Cancel preset");
    select();
    click("effect-presets-use");
    const auto expected = fx->normalized(bank.front().values);
    for (size_t i = 0; i < expected.size(); ++i)
        check(std::abs(fx->control(i).getValue() - expected[i]) < .0002f, "Apply factory values");
    const auto fixture = juce::SystemStats::getEnvironmentVariable("UDAW_CREATIVE_TEST_STATE", {});
    if (fixture.isNotEmpty())
    {
        juce::MemoryBlock data;
        fx->getStateInformation(data);
        check(data.getSize() && juce::File(fixture).replaceWithData(data.getData(), data.getSize()), "Write fixture");
    }
}
}
