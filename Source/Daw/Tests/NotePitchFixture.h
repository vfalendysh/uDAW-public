#pragma once

#include "../NotePitchEditing.h"

namespace note_pitch_tests
{
inline constexpr int rate = 48000;

inline std::shared_ptr<AudioSource> phrase()
{
    auto audio = std::make_shared<AudioSource>();
    audio->name = "Single-note phrase";
    audio->rate = rate;
    audio->samples.setSize(2, 2 * rate);
    audio->samples.clear();
    double phase = 0;
    for (int frame = 0; frame < audio->frameCount(); ++frame)
    {
        const auto time = frame / static_cast<double>(rate);
        const auto first = time >= 0.20 && time < 0.85;
        const auto second = time >= 1.10 && time < 1.75;
        if (!first && !second) continue;
        const auto semitones = 0.24 + 0.09 * std::sin(11 * time) + 0.08 * std::sin(39 * time);
        const auto hz = first ? 220 * std::exp2(semitones / 12) : 330;
        phase += juce::MathConstants<double>::twoPi * hz / rate;
        const auto sample = static_cast<float>(0.36 * std::sin(phase));
        audio->samples.setSample(0, frame, sample);
        audio->samples.setSample(1, frame, sample * 0.72f);
    }
    Session::buildPeaks(*audio);
    return audio;
}
}
