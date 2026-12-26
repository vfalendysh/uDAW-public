#include "StudioCases.h"
#include "../../Mixer.h"
#include "../../PhaseScope.h"

namespace studio_tests
{
bool phaseScopeFollowsProjectTime()
{
    constexpr int testLength = static_cast<int>(MasterSpectrum::frames);
    Arrangement project;
    project.tracks.resize(2);
    for (int i = 0; i < 2; ++i)
    {
        auto source = std::make_shared<AudioSource>();
        source->rate = 48000;
        source->samples.setSize(1, testLength);
        source->samples.clear();
        source->samples.setSample(0, 1920 + i * 73, i ? -.7f : .7f);
        project.clips.push_back({source, 0, 0, source->duration(), 1, false, i});
    }
    juce::AudioBuffer<float> baseline(2, testLength);
    auto clean = std::make_unique<Mixer>(48000, 2);
    clean->render(project, baseline.getArrayOfWritePointers(), 2, testLength, 0);
    auto scope = std::make_unique<studio::PhaseScope>();
    auto a = std::make_unique<studio::TrackAnalysisSnapshot>();
    auto b = std::make_unique<studio::TrackAnalysisSnapshot>();
    for (auto block : {64, 317, 1024})
    {
        auto mixer = std::make_unique<Mixer>(48000, 2);
        mixer->enableTrackAnalysis(0, true);
        mixer->enableTrackAnalysis(1, true);
        juce::AudioBuffer<float> output(2, testLength);
        for (int pos = 0; pos < testLength; pos += block)
        {
            float* channels[] {output.getWritePointer(0, pos), output.getWritePointer(1, pos)};
            mixer->render(project, channels, 2, std::min(block, testLength - pos), pos);
        }
        for (int ch = 0; ch < 2; ++ch)
            if (!std::equal(output.getReadPointer(ch), output.getReadPointer(ch) + testLength, baseline.getReadPointer(ch)))
                return false;
        mixer->readTrackAnalysis(0, *a);
        mixer->readTrackAnalysis(1, *b);
        if (a->attackCount != 1 || b->attackCount != 1 ||
            std::abs(a->attacks[0].time * 48000 - 1920) > 0.5 ||
            std::abs(b->attacks[0].time * 48000 - 1993) > 0.5) return false;
        scope->reset();
        scope->update(*a, b.get(), "B", {120, {}, {}});
        if (scope->trigger() != 1920 || scope->sampleOffset() != 73 || !scope->inverted()) return false;
    }
    const std::array changes {TempoChange{2, 60, {}, {}}};
    const TempoMap timing {120, {}, changes};
    scope->configure(2);
    for (int64_t at : {24000, 96000, 144000})
    {
        a->endSample = b->endSample = at + testLength - 1920;
        scope->update(*a, b.get(), "B", timing);
        if (scope->trigger() != at || scope->sampleOffset() != 73) return false;
    }
    // Different tap latency and the same project time should indicate zero lag.
    b->endSample -= 73;
    scope->reset();
    scope->update(*a, b.get(), "B", timing);
    if (scope->sampleOffset() != 0) return false;
    scope->update(*a, nullptr, {}, timing);
    return !scope->comparing() && !scope->sampleOffset();
}
}
