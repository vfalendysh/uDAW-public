#include "MultisamplePatch.h"
#include "FactoryInsert.h"
#include "../Inserts/StereoTempoDelay/CreativeEffects.h"
#include <complex>

namespace studio
{
namespace
{
// Original struck-glass model. Each bar has its own inharmonic modes and
// damping. Render once when the factory patch is requested, outside playback.
std::shared_ptr<const AudioSource> renderBar(int root)
{
    constexpr int rate = 48000, frames = rate * 2;
    auto source = std::make_shared<AudioSource>();
    source->name = "Glass " + juce::MidiMessage::getMidiNoteName(root, true, true, 4);
    source->rate = rate;
    source->samples.setSize(1, frames);
    source->samples.clear();
    auto* data = source->samples.getWritePointer(0);
    const auto frequency = juce::MidiMessage::getMidiNoteInHertz(root);
    const auto registerHeight = (root - 24) / 96.0;
    const auto mode = [&](double ratio, double amplitude, double decay) {
        const auto hz = frequency * ratio;
        if (hz > 14000) return; // Leave headroom for upward transposition.
        const auto advance = std::polar(std::exp(-1.0 / (rate * decay)),
                                        juce::MathConstants<double>::twoPi * hz / rate);
        std::complex<double> oscillator {amplitude, 0};
        for (int i = 0; i < frames; ++i)
        {
            data[i] += static_cast<float>(oscillator.imag());
            oscillator *= advance;
        }
    };
    mode(1.0, 0.54, 0.48 - 0.29 * registerHeight);
    mode(2.72 + 0.18 * registerHeight, 0.19, 0.17 - 0.09 * registerHeight);
    mode(5.37 - 0.23 * registerHeight, 0.11, 0.065);
    mode(8.91, 0.07, 0.015);
    constexpr int fade = rate / 20;
    for (int i = 0; i < fade; ++i)
        data[frames - 1 - i] *= static_cast<float>(i) / fade;
    Session::buildPeaks(*source);
    return source;
}

std::shared_ptr<const SamplerKeyboardMap> buildBars()
{
    auto map = std::make_shared<SamplerKeyboardMap>();
    map->envelope = {6, 210, 11800, 1500, 390};
    for (int root = 24; root <= 120; root += 12)
    {
        SamplerZone zone;
        zone.low = root == 24 ? 0 : root - 6;
        zone.high = root == 120 ? 127 : root + 5;
        zone.root = root;
        zone.source = renderBar(root);
        zone.out = zone.source->duration();
        map->zones.push_back(std::move(zone));
    }
    return map;
}
}

Track buildMultisamplePatch()
{
    static const auto bars = buildBars();
    Track track;
    track.name = tr("Glass Mallets");
    track.badge = TrackBadge::sample;
    track.isMidi = true;
    track.sampleInstrument.emplace().keyboard = bars;

    CreativeEffect eq(CreativeEffect::Kind::equalizer);
    factoryInsert::set(eq, {{"low-cut", 32}, {"band-1-frequency", 420}, {"band-1-gain", -1.5f}, {"band-4-gain", 1}});
    track.plugins.push_back(factoryInsert::slot(eq));

    CreativeEffect chorus(CreativeEffect::Kind::modulation);
    factoryInsert::set(chorus, {{"mode", 0}, {"rate", .42f}, {"depth", 19}, {"mix", 16}});
    track.plugins.push_back(factoryInsert::slot(chorus));
    return track;
}
}
