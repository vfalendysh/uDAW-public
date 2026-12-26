#include "PitchKeyboard.h"
#include "../../Shared/Ui/ReverbLab.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace studio::pitchKeyboard
{
namespace
{
using Rect = juce::Rectangle<float>;
using Colour = juce::Colour;

void shade(juce::Graphics& g, Rect box, Colour top, Colour bottom, float radius)
{
    g.setGradientFill(juce::ColourGradient::vertical(top, box.getY(), bottom, box.getBottom()));
    g.fillRoundedRectangle(box, radius);
}

void ivory(juce::Graphics& g, Rect key)
{
    shade(g, key, Colour(0xffafb2a5), Colour(0xff767b72), 1.f);
    const auto face = key.withTrimmedBottom(5.f);
    auto finish = juce::ColourGradient::vertical(Colour(0xff91988f), face.getY(),
                                                 Colour(0xfff8f7ed), face.getBottom());
    finish.addColour(0.10, Colour(0xffd0d5cc));
    finish.addColour(0.64, Colour(0xffe5e6dd));
    g.setGradientFill(finish);
    g.fillRoundedRectangle(face, 1.f);
    g.setColour(juce::Colours::white.withAlpha(0.75f));
    g.drawHorizontalLine(juce::roundToInt(face.getBottom() - 2.f), face.getX() + 3.f, face.getRight() - 3.f);
}

void ebony(juce::Graphics& g, Rect key)
{
    // Cast the shadow on the neighbouring white keys before painting the raised key.
    for (int spread = 2; spread > 0; --spread)
    {
        g.setColour(juce::Colours::black.withAlpha(0.18f));
        g.fillRoundedRectangle(key.translated(0.6f, 1.2f).expanded(static_cast<float>(spread)), 5.f);
    }
    shade(g, key, Colour(0xff191e1c), Colour(0xff060807), 1.5f);
    const auto face = key.reduced(1.1f, 0.f).withTrimmedBottom(5.f);
    shade(g, face, Colour(0xff121615), Colour(0xff363c39), 2.f);
    g.setColour(Colour(0xff545b58));
    g.drawHorizontalLine(juce::roundToInt(face.getBottom() - 1.f), face.getX() + 1.f, face.getRight() - 1.f);
    g.setColour(juce::Colours::white.withAlpha(0.13f));
    g.drawVerticalLine(juce::roundToInt(face.getX()), face.getY() + 1.f, face.getBottom() - 2.f);
}

void lamps(juce::Graphics& g, Rect key, int note, int input, int target)
{
    const auto lamp = [&](float y, Colour colour) {
        const auto lens = Rect(5.5f, 5.5f).withCentre({key.getCentreX(), key.getBottom() - y});
        g.setColour(reverbLab::glass);
        g.fillEllipse(lens.expanded(0.9f));
        g.setColour(colour);
        g.fillEllipse(lens);
    };
    if (note == input) lamp(23.f, reverbLab::amber);
    if (note == target) lamp(13.f, reverbLab::mint);
}
}

void paint(juce::Graphics& g, juce::Rectangle<float> bounds, int input, int target)
{
    juce::Graphics::ScopedSaveState saved(g);
    if (!g.reduceClipRegion(bounds.toNearestInt())) return;

    // Scale the whole keybed uniformly. A wider window adds margins, not wider keys.
    constexpr float octaveSpan = 165.f, whiteLength = 150.f, blackLength = 90.f, blackWidth = 13.5f;
    constexpr int octaves = 3;
    const auto scale = std::min((bounds.getWidth() - 2.f) / (octaves * octaveSpan),
                                (bounds.getHeight() - 4.f) / whiteLength);
    if (scale <= 0.f) return;
    const auto area = bounds.withSizeKeepingCentre(octaves * octaveSpan * scale, whiteLength * scale);
    const auto width = scale * octaveSpan / 7.f;
    const auto firstNote = (input >= 0 ? (input / 12) * 12 : 60) - 12;
    constexpr std::array whiteNotes {0, 2, 4, 5, 7, 9, 11};
    constexpr std::array blackNotes {1, 3, 6, 8, 10};
    constexpr std::array centres {0.94f, 2.06f, 3.89f, 5.f, 6.11f};

    g.setColour(juce::Colour(0xff090d0b));
    g.fillRoundedRectangle(area.expanded(1.5f), 2.f);
    for (int octave = 0; octave < octaves; ++octave)
    {
        const auto left = area.getX() + static_cast<float>(octave) * octaveSpan * scale;
        const auto base = firstNote + octave * 12;
        const auto whiteKey = [&](size_t i) {
            return Rect(left + static_cast<float>(i) * width, area.getY(), width, area.getHeight()).reduced(0.42f, 0.f);
        };
        for (size_t i = 0; i < whiteNotes.size(); ++i)
            ivory(g, whiteKey(i));
        for (size_t i = 0; i < blackNotes.size(); ++i)
        {
            const auto key = Rect(left + centres[i] * width - blackWidth * scale * 0.5f, area.getY(),
                                  blackWidth * scale, blackLength * scale);
            ebony(g, key);
            lamps(g, key, base + blackNotes[i], input, target);
        }
        for (size_t i = 0; i < whiteNotes.size(); ++i)
            lamps(g, whiteKey(i), base + whiteNotes[i], input, target);
    }
}
}
