#include "MidiRandomizer.h"
#include "Mixer.h"

namespace studio::randomizer
{
bool PreviewKey::operator==(const PreviewKey& other) const
{
    return rate == other.rate && revision == other.revision && instrumentChanges == other.instrumentChanges &&
        !instrument.owner_before(other.instrument) && !other.instrument.owner_before(instrument) &&
        pattern == other.pattern;
}

std::shared_ptr<const AudioSource> PreviewCache::find(const PreviewKey& request) const
{
    return audio && key == request ? audio : nullptr;
}

void PreviewCache::store(PreviewKey request, std::shared_ptr<const AudioSource> rendered)
{
    audio.reset();
    if (!rendered || rendered->samples.getNumChannels() != 2 ||
        rendered->samples.getNumSamples() > maxBytes / (2 * static_cast<int>(sizeof(float)))) return;
    key = std::move(request);
    audio = std::move(rendered);
}

BarLengths barLengths(TempoMap timing, int firstBar)
{
    BarLengths lengths;
    for (size_t i = 0; i < lengths.size(); ++i)
    {
        const int index = firstBar + static_cast<int>(i);
        lengths[i] = timing.quarterAtBar(index + 1) - timing.quarterAtBar(index);
    }
    return lengths;
}

MidiPattern compose(const Settings& s, const BarLengths& lengths)
{
    MidiPattern result;
    result.beats = 0;
    if (!s.key.valid() || s.key.root < 0 || s.bars < 1 || s.bars > 8) return result;
    const auto& scale = MusicalKey::intervals[static_cast<size_t>(s.key.scale)];
    const int root = 12 * (1 + std::clamp(s.octave, 1, 6)) + s.key.root;
    // Keep rhythm, pitch and variation independent so a density edit preserves
    // the notes that were already there. Bar zero supplies the repeating motif.
    const auto draw = [seed = static_cast<uint32_t>(s.seed)](int bar, int step, int stream) {
        auto value = seed * 2654435761u + static_cast<uint32_t>((bar * 48 + step) * 8 + stream);
        value = (value ^ (value >> 16)) * 0x7feb352du;
        value = (value ^ (value >> 15)) * 0x846ca68bu;
        return value ^ (value >> 16);
    };
    for (int bar = 0; bar < s.bars; ++bar)
    {
        const auto length = lengths[static_cast<size_t>(bar)];
        const auto steps = juce::roundToInt(length * 4);
        for (int i = 0; i < steps; ++i)
        {
            const auto motif = static_cast<int>(draw(bar, i, 0) % 100) < s.variation ? bar : 0;
            const int weight = i % 4 == 0 ? 2 : (i % 2 == 0 ? 0 : -1);
            const int bias = (50 - s.syncopation) * std::min(s.density, 100 - s.density) / 100;
            if (i != 0 && static_cast<int>(draw(motif, i, 1) % 100) >= s.density + weight * bias) continue;
            const auto degree = i == 0 ? 0u : draw(motif, i, 2) % 8;
            const int pitch = root + (degree == 7 ? 12 : scale[degree]);
            const int velocity = 78 + static_cast<int>(draw(motif, i, 3) % 20) + (i % 4 == 0 ? 13 : 0);
            result.notes.push_back({result.beats + i * 0.25, 0.20, pitch, velocity, 1, 100, 0, true});
        }
        result.beats += length;
    }
    // Let notes ring across rests, leaving a small gap before the next attack.
    for (size_t i = 0; i < result.notes.size(); ++i)
    {
        const auto next = i + 1 < result.notes.size() ? result.notes[i + 1].beat : result.beats;
        result.notes[i].length = std::min(1.0, next - result.notes[i].beat) * 0.875;
    }
    return result;
}

// Render only the cloned instrument, at the real project position, including
// tempo ramps and meter changes. Never render a live processor on this worker.
std::shared_ptr<const AudioSource> render(Arrangement project, double start, double rate, const std::atomic<bool>& cancel) try
{
    if (project.tracks.size() != 1 || project.midiClips.size() != 1 || !std::isfinite(rate) ||
        rate < 8000 || rate > 768000 || cancel.load()) return {};
    const auto duration = project.timing().timeAtQuarter(project.midiClips.front().end()) - start;
    if (!std::isfinite(duration) || duration <= 0 || duration * rate > 40000000) return {};
    const auto first = static_cast<int64_t>(std::llround(start * rate));
    const int frames = juce::roundToInt(duration * rate);
    auto audio = std::make_shared<AudioSource>();
    audio->rate = rate;
    audio->name = "MIDI Randomizer";
    audio->samples.setSize(2, frames);
    Mixer mixer(rate, 1);
    for (int offset = 0; offset < frames; offset += 2048)
    {
        if (cancel.load()) return {};
        float* channels[]{audio->samples.getWritePointer(0, offset), audio->samples.getWritePointer(1, offset)};
        mixer.render(project, channels, 2, std::min(frames - offset, 2048), first + offset);
    }
    const auto fade = std::min(frames, juce::roundToInt(rate * 0.010));
    audio->samples.applyGainRamp(frames - fade, fade, 1, 0);
    return audio;
}
catch (const std::exception&) { return {}; }
}
