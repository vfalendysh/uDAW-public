#include "LibraryHandoff.h"
#include "AudioFileFormats.h"
#include "../Shared/Ui/UiLanguage.h"
#include <regex>

namespace studio
{
std::optional<MusicalKey> taggedLibraryKey(const juce::String& filename)
{
    // A lone letter may be a take or variant name. Demand an accidental, an
    // explicit mode, or a "key" marker before treating the token as a root.
    static const std::regex token(R"((?:^|[^A-Za-z0-9])(?:(key)[ _:-]+)?([A-G])([#b]?)(?:[ _-]*(major|minor|maj|min|m))?(?=$|[^A-Za-z0-9]))",
                                  std::regex::icase);
    constexpr std::array roots{9, 11, 0, 2, 4, 5, 7};
    const auto text = filename.toStdString();
    std::optional<MusicalKey> result;
    for (auto match = std::sregex_iterator(text.begin(), text.end(), token); match != std::sregex_iterator{}; ++match)
    {
        const auto accidental = juce::String((*match)[3].str()).toLowerCase();
        const auto mode = juce::String((*match)[4].str()).toLowerCase();
        if (!(*match)[1].matched && accidental.isEmpty() && mode.isEmpty()) continue;
        const auto letter = juce::String((*match)[2].str()).toUpperCase()[0];
        const auto semitone = roots[static_cast<size_t>(letter - 'A')] + (accidental == "#" ? 1 : accidental == "b" ? -1 : 0);
        const MusicalKey key{(semitone + 12) % 12, mode == "m" || mode.startsWith("min") ? 1 : 0};
        if (result && *result != key) return {};
        result = key;
    }
    return result;
}

juce::String libraryKeyName(MusicalKey key)
{
    if (!key.valid() || key.root < 0) return tr("No key");
    constexpr std::array roots{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return juce::String(roots[static_cast<size_t>(key.root)]) + " " + tr(MusicalKey::names[static_cast<size_t>(key.scale)]);
}

LibraryDestination resolveLibraryDestination(TempoMap timing, double time)
{
    const auto local = timing.atTime(time);
    return {local.bpmAt(local.quartersAt(time)), local.overrides.key};
}

LibraryHandoff resolveLibraryHandoff(const LibrarySound& item, LibraryDestination destination, const LibraryHandoffOptions& options)
{
    const auto validTempo = item.bpm >= 30 && item.bpm <= 300 && std::isfinite(destination.tempo) && destination.tempo > 0;
    LibraryHandoff result;
    if (validTempo && options.matchTempo) result.durationRatio = item.bpm / destination.tempo;
    result.canMatchKey = !item.builtIn() && item.kind == LibrarySound::Kind::audio && validTempo &&
        item.taggedKey && item.taggedKey->valid() && item.taggedKey->root >= 0 && destination.key.valid() && destination.key.root >= 0;
    if (!result.canMatchKey) return result;
    if (item.taggedKey->scale == destination.key.scale)
        result.suggestedSemitones = (destination.key.root - item.taggedKey->root + 18) % 12 - 6;
    if (options.matchKey)
        result.semitones = std::clamp(options.overrideSemitones.value_or(result.suggestedSemitones.value_or(0)), -24, 24);
    return result;
}

namespace
{
int64_t sampleBytes(const AudioSource& audio)
{
    return static_cast<int64_t>(audio.samples.getNumSamples()) * audio.samples.getNumChannels() * static_cast<int64_t>(sizeof(float));
}

juce::String auditionClip(const AudioSource& native, double playbackRate, int64_t budget,
                          std::shared_ptr<const AudioSource>& result)
{
    if (!std::isfinite(playbackRate) || playbackRate < 8000 || playbackRate > 384000)
        return "The audio preview uses an unsupported sample rate.";
    const auto frames = std::max(1, juce::roundToInt(std::min(20.0, native.duration()) * playbackRate));
    if (const auto error = AudioFileFormats::validateLength(frames, playbackRate, 2, budget); error.isNotEmpty())
        return error;
    auto stereo = std::make_shared<AudioSource>();
    stereo->name = native.name;
    stereo->rate = playbackRate;
    stereo->samples.setSize(2, frames);
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto* input = native.samples.getReadPointer(std::min(channel, native.samples.getNumChannels() - 1));
        if (native.rate == playbackRate)
            stereo->samples.copyFrom(channel, 0, input, frames);
        else
        {
            juce::LagrangeInterpolator interpolator;
            interpolator.process(native.rate / playbackRate, input, stereo->samples.getWritePointer(channel), frames,
                                 native.samples.getNumSamples(), 0);
        }
    }
    result = std::move(stereo);
    return {};
}
}

juce::String prepareLibraryAudio(const LibrarySound& item, const LibraryHandoff& handoff, double playbackRate, int64_t budget,
                                 bool preview, std::shared_ptr<const AudioSource>& result)
{
    result.reset();
    if (preview && !handoff.needsRender())
    {
        auto stereo = std::make_shared<AudioSource>();
        const auto error = AudioFileFormats::readPreview(item.file, playbackRate, *stereo);
        if (error.isEmpty()) result = std::move(stereo);
        return error;
    }

    SampleInstrument sample;
    if (const auto error = Session::readSampleInstrument(item.file, budget, sample); error.isNotEmpty()) return error;
    Clip clip{std::move(sample.source), 0, sample.in, sample.out};
    if (handoff.durationRatio != 1)
    {
        const auto remaining = std::max<int64_t>(0, budget - sampleBytes(*clip.source));
        if (const auto error = Session::renderStretchedClip(clip, clip.duration() * handoff.durationRatio, remaining); error.isNotEmpty())
            return error;
    }
    if (handoff.semitones != 0)
    {
        const auto remaining = std::max<int64_t>(0, budget - sampleBytes(*clip.source));
        if (const auto error = Session::renderTransposedClip(clip, static_cast<float>(handoff.semitones), remaining); error.isNotEmpty())
            return error;
    }
    if (preview)
        return auditionClip(*clip.source, playbackRate, std::max<int64_t>(0, budget - sampleBytes(*clip.source)), result);
    result = std::move(clip.source);
    return {};
}
}
