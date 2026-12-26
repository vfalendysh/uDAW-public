#include "PhaseAlign.h"

namespace studio
{
PhaseAlign::PhaseAlign()
{
    mode = options("mode", "Mode", {"Measure", "Correct"});
    polarity = options("polarity", "Polarity", {"Normal", "Flip left", "Flip right", "Flip both"});
    offset = amount("offset", "Left offset", -256, 256, 1, 0, "samples");
    range = amount("range", "Search range", 1, 256, 1, 256, "samples");
    fade = amount("fade", "Crossfade", 1, 25, 1, 5, "ms");
    setLatencySamples(AlignmentMeter::radius);
}

void PhaseAlign::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.phase-align", "Phase Align", 664);
}

bool PhaseAlign::isBusesLayoutSupported(const BusesLayout& layout) const
{
    return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() &&
           layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void PhaseAlign::prepareToPlay(double sampleRate, int)
{
    rate = sampleRate;
    reset();
}

void PhaseAlign::reset()
{
    history = {};
    head = remaining = 0;
    fresh = true;
    meter.reset();
    nextSample.reset();
}

void PhaseAlign::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    process(audio, false);
}

void PhaseAlign::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    process(audio, true);
}

PhaseAlign::Stereo PhaseAlign::read(Correction settings) const
{
    // The right channel is always the latency reference. Positive offsets
    // delay the left further, negative offsets use the available lookahead.
    auto left = head - AlignmentMeter::radius - settings.offset;
    auto right = head - AlignmentMeter::radius;
    if (left < 0) left += static_cast<int>(history.size());
    if (right < 0) right += static_cast<int>(history.size());
    const auto l = history[static_cast<size_t>(left)][0];
    const auto r = history[static_cast<size_t>(right)][1];
    return {(settings.polarity & 1) ? -l : l, (settings.polarity & 2) ? -r : r};
}

void PhaseAlign::process(juce::AudioBuffer<float>& audio, bool bypassed)
{
    if (audio.getNumChannels() < 2 || audio.getNumSamples() == 0) return;
    const juce::ScopedNoDenormals noDenormals;
    std::optional<int64_t> start;
    if (const auto* playhead = getPlayHead())
        if (const auto pos = playhead->getPosition(); pos && pos->getIsPlaying())
            if (const auto at = pos->getTimeInSamples()) start = *at;
    if (start && nextSample && *start != *nextSample) reset();
    if (start) nextSample = *start + audio.getNumSamples();
    else nextSample.reset();

    const auto values = audition.playback(*this);
    const bool correct = !bypassed && values.get(mode) == 1;
    const auto requested = correct ? Correction{juce::roundToInt(values.get(offset)), values.get(polarity)}
                                   : Correction{};
    if (!correct || fresh)
    {
        current = requested;
        remaining = 0;
        fresh = false;
    }
    auto* left = audio.getWritePointer(0);
    auto* right = audio.getWritePointer(1);
    const auto frames = std::max(1, juce::roundToInt(values.get(fade) * rate * .001));
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        meter.push(left[i], right[i]);
        history[static_cast<size_t>(head)] = {left[i], right[i]};
        if (remaining == 0 && current != requested)
        {
            previous = current;
            current = requested;
            transition = remaining = frames;
        }

        auto result = read(current);
        if (remaining > 0)
        {
            const auto old = read(previous);
            const auto weight = static_cast<float>(remaining--) / transition;
            for (size_t ch = 0; ch < result.size(); ++ch) result[ch] = std::lerp(result[ch], old[ch], weight);
        }
        left[i] = result[0];
        right[i] = result[1];
        if (++head == static_cast<int>(history.size())) head = 0;
    }
}
}
