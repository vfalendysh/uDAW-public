#include "PluginCases.h"
#include "../../../Inserts/Pitch/PitchCorrection.h"
#include "../../../Inserts/GuitarPedalboard/GuitarPedalboard.h"
#include "../../../Inserts/PulseGrid/PulseGrid.h"
#include "../../../Inserts/InteractiveDynamicEq/InteractiveDynamicEq.h"
#include "../../../Inserts/TempoCurveShaper/TempoCurveShaper.h"
#include "../../../Inserts/Voice/VoiceEffects.h"
#include "../../../Shared/Ui/PluginAbout.h"
#include "../../../Shared/Ui/UiLanguage.h"
#include <cstdio>

namespace plugin_tests
{
static bool verifyPitchKeyboard()
{
    // Exercise the smaller of the two displays, including coincident pitch classes.
    juce::Image image(juce::Image::RGB, 540, 116, true);
    const auto render = [&](int input, int output) {
        juce::Graphics g(image);
        g.fillAll(studio::reverbLab::glass);
        studio::pitchKeyboard::paint(g, image.getBounds().toFloat(), input, output);
    };
    const auto marker = [&](juce::Colour colour) {
        juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
        juce::Point<int> sum;
        int count = 0;
        for (int y = 0; y < pixels.height; ++y)
            for (int x = 0; x < pixels.width; ++x)
                if (pixels.getPixelColour(x, y) == colour)
                {
                    sum += juce::Point<int>(x, y);
                    ++count;
                }
        return count >= 8 ? sum / count : juce::Point<int>(-1, -1);
    };
    render(-1, -1);
    if (marker(studio::reverbLab::amber).x >= 0 || marker(studio::reverbLab::mint).x >= 0) return false;
    int previous = -1;
    for (int note = 0; note < 12; ++note)
    {
        render(note, note);
        const auto input = marker(studio::reverbLab::amber);
        const auto output = marker(studio::reverbLab::mint);
        if (input.x <= previous || output.x < 0 || std::abs(output.x - input.x) > 1 ||
            output.y <= input.y || (input.y < image.getHeight() / 2) != juce::MidiMessage::isMidiNoteBlack(note))
            return false;
        previous = output.x;
    }
    render(6, 7);
    const auto sharp = marker(studio::reverbLab::amber);
    const auto natural = marker(studio::reverbLab::mint);
    if (sharp.x < 0 || sharp.x >= natural.x || sharp.y >= natural.y) return false;

    render(60, 72);
    const auto middleC = marker(studio::reverbLab::amber);
    const auto highC = marker(studio::reverbLab::mint);
    const auto expectedSpan = (image.getHeight() - 4) * 165.f / 150.f;
    return middleC.x > 0 && std::abs(highC.x - middleC.x - expectedSpan) < 2.f;
}

int PluginCases::testPluginEditors()
{
    if (!verifyPitchKeyboard()) return 2206;
    if (const auto shot = juce::SystemStats::getEnvironmentVariable("UDAW_PEDAL_FINISH_SCREENSHOT", {});
        juce::File::isAbsolutePath(shot))
    {
        auto board = std::make_unique<studio::GuitarPedalboard>();
        constexpr std::array showcase {studio::PedalType::blues, studio::PedalType::super, studio::PedalType::hardClip,
            studio::PedalType::midDrive, studio::PedalType::graphicEq, studio::PedalType::phaser, studio::PedalType::dimension};
        for (size_t i = 0; i < board->slotCount; ++i)
            if (!board->setPedal(i, i < showcase.size() ? static_cast<int>(showcase[i]) : board->emptySlot)) return 1929;
        const auto editor = std::unique_ptr<juce::AudioProcessorEditor>(board->createEditor());
        if (!editor) return 1929;
        studio::addPluginAbout(*editor, {board->getName(), juce::JUCEApplication::getInstance()->getApplicationVersion(),
                                         "uDAW", studio::tr("Built-in"), false});
        auto stream = juce::File(shot).createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream))
            return 1929;
        auto* library = editor->findChildWithID("pedal-library");
        auto* search = library ? dynamic_cast<juce::TextEditor*>(library->findChildWithID("pedal-library-search")) : nullptr;
        if (!search) return 1929;
        search->setText("Boss BD-2", false);
        search->onTextChange();
        stream = juce::File(shot).getSiblingFile("Pedalboard - BD-2 search.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream))
            return 1929;
    }
    const auto pulseGrid = std::make_unique<studio::PulseGrid>();
    if (!verifyFactoryPresetMenu(*pulseGrid) || !verifyDraftAutomation()) return 2205;
    struct DrawerFixture
    {
        std::unique_ptr<juce::AudioProcessor> effect;
        const char* toggle;
        const char* footer;
    };
    const std::array<DrawerFixture, 6> ivoryEditors {{
        {std::make_unique<studio::InteractiveDynamicEq>(), "dynamic-eq-preset-toggle", "dynamic-eq-preset"},
        {std::make_unique<studio::TempoCurveShaper>(), "curve-shaper-preset-toggle", "curve-shaper-preset"},
        {std::make_unique<studio::PitchCorrection>(), "pitch-preset-toggle", "pitch-preset"},
        {std::make_unique<studio::PitchCorrection>(true), "pitch-preset-toggle", "pitch-preset"},
        {std::make_unique<studio::VoiceChanger>(), "effect-factory-presets", "effect-presets"},
        {std::make_unique<studio::RobotVoice>(), "effect-factory-presets", "effect-presets"}
    }};
    for (const auto& entry : ivoryEditors)
        if (!verifyIvoryPresetDrawer(*entry.effect, entry.toggle, entry.footer))
        {
            std::fprintf(stderr, "Ivory preset audition or commit failed for %s.\n", entry.effect->getName().toRawUTF8());
            return 2205;
        }
    return 0;
}
}
