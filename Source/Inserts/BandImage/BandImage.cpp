#include "BandImage.h"

namespace studio
{
BandImage::BandImage()
{
    width[0] = amount("low", "Low side", 0, 200, 1, 100, "%");
    width[1] = amount("body", "Body side", 0, 200, 1, 100, "%");
    width[2] = amount("presence", "Presence side", 0, 200, 1, 100, "%");
    width[3] = amount("air", "Air side", 0, 200, 1, 100, "%");
    cutoff[0] = amount("split-low", "Low split", 60, 350, 1, 180, "Hz", .65f);
    cutoff[1] = amount("split-mid", "Mid split", 400, 2200, 10, 1200, "Hz", .65f);
    cutoff[2] = amount("split-high", "High split", 2500, 12000, 10, 4800, "Hz", .65f);
    listen = options("listen", "Listen", {"Full mix", "Low", "Body", "Presence", "Air"});
    setLatencySamples(bandTools::Crossover::latency);
}

void BandImage::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.band-image", "Band Image", 635);
}

bool BandImage::isBusesLayoutSupported(const BusesLayout& layout) const
{
    return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() &&
           layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void BandImage::prepareToPlay(double sampleRate, int)
{
    rate = sampleRate;
    window = std::max(1, juce::roundToInt(.1 * rate));
    crossover.prepare(rate);
    for (auto& gain : sideGain) gain.reset(rate, .012);
    for (auto& gain : routing) gain.reset(rate, .012);
    reset();
}

void BandImage::reset()
{
    crossover.reset();
    expected.reset();
    fresh = true;
    position = 0;
    for (auto& meter : meters)
    {
        meter.stereo = meter.side = 0;
        meter.publish(1);
    }
}

void BandImage::Meter::push(Stereo sample)
{
    const double l = sample[0], r = sample[1];
    stereo += .5 * (l * l + r * r);
    side += .25 * (l - r) * (l - r);
}

void BandImage::Meter::publish(int frames)
{
    stereoRms.store(static_cast<float>(std::sqrt(stereo / frames)), std::memory_order_relaxed);
    sideRms.store(static_cast<float>(std::sqrt(side / frames)), std::memory_order_relaxed);
    stereo = side = 0;
}

BandImage::Level BandImage::level(size_t band) const
{
    if (band >= meters.size()) return {};
    return {meters[band].stereoRms.load(std::memory_order_relaxed), meters[band].sideRms.load(std::memory_order_relaxed)};
}

bandTools::Crossover::Cutoffs BandImage::splits(EffectControlValues values) const
{
    return {values.get(cutoff[0]), values.get(cutoff[1]), values.get(cutoff[2])};
}

void BandImage::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    process(audio, false);
}

void BandImage::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    process(audio, true);
}

void BandImage::process(juce::AudioBuffer<float>& audio, bool bypassed)
{
    if (audio.getNumChannels() < 2 || audio.getNumSamples() == 0) return;
    const juce::ScopedNoDenormals noDenormals;
    std::optional<int64_t> start;
    if (const auto* playhead = getPlayHead())
        if (const auto pos = playhead->getPosition(); pos && pos->getIsPlaying())
            if (const auto sample = pos->getTimeInSamples()) start = *sample;
    if (start && expected && *start != *expected) reset();
    if (start) expected = *start + audio.getNumSamples();
    else expected.reset();

    const auto values = audition.playback(*this);
    crossover.configure(4, splits(values));
    const auto selected = static_cast<size_t>(values.get(listen));
    const auto set = [this](juce::SmoothedValue<float>& control, float value) {
        if (fresh) control.setCurrentAndTargetValue(value);
        else control.setTargetValue(value);
    };
    for (size_t b = 0; b < width.size(); ++b) set(sideGain[b], values.get(width[b]) * .01f);
    for (size_t path = 0; path < routing.size(); ++path) set(routing[path], selected == path ? 1.f : 0.f);
    fresh = false;

    auto* left = audio.getWritePointer(0);
    auto* right = audio.getWritePointer(1);
    for (int frame = 0; frame < audio.getNumSamples(); ++frame)
    {
        const auto bands = crossover.process(left[frame], right[frame]);
        const auto dry = crossover.dry();
        Stereo isolated {};
        float change = 0;
        for (size_t b = 0; b < width.size(); ++b)
        {
            const auto& lane = bands[b];
            const auto gain = sideGain[b].getNextValue();
            const auto delta = .5f * (lane[0] - lane[1]) * (gain - 1);
            const Stereo processed {lane[0] + delta, lane[1] - delta};
            meters[b].push(bypassed ? lane : processed);
            change += delta;
            const auto solo = routing[b + 1].getNextValue();
            isolated[0] += solo * processed[0];
            isolated[1] += solo * processed[1];
        }
        if (++position == window)
        {
            for (auto& meter : meters) meter.publish(window);
            position = 0;
        }

        // Add only the signed side difference. Unity reconstructs the
        // latency reference exactly, and the two changes cancel in mono.
        const auto full = routing[0].getNextValue();
        left[frame] = bypassed ? dry[0] : full * (dry[0] + change) + isolated[0];
        right[frame] = bypassed ? dry[1] : full * (dry[1] - change) + isolated[1];
    }
}
}
