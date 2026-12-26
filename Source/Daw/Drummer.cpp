#include "Drummer.h"
#include "AutoBass.h"
#include "Mixer.h"
#include "PluginHost.h"

std::vector<Drummer::BarEnergy> Drummer::analyse(const Arrangement& project, double rate, const DrummerOptions& options,
                                                const std::atomic<bool>& cancelled)
{
    if (!options.valid()) return {};
    std::vector<BarEnergy> levels(static_cast<size_t>(options.bars));
    const auto timing = project.timing();
    const auto end = Mixer::endFrame(project, rate);
    Mixer mixer(rate, project.tracks.size(), false);
    juce::AudioBuffer<float> buffer(2, 2048);
    for (int bar = 0; bar < options.bars; ++bar)
    {
        const auto number = options.firstBar + bar;
        const auto local = timing.atBar(number);
        const auto pulses = local.meter.numerator;
        const auto first = timing.quarterAtBar(number);
        const auto beat = 4.0 / local.meter.denominator;
        auto& summary = levels[static_cast<size_t>(bar)];
        summary.pulse.resize(static_cast<size_t>(pulses));
        for (int pulse = 0; pulse < pulses; ++pulse)
        {
            auto sample = std::llround(timing.timeAtQuarter(first + pulse * beat) * rate);
            const auto finish = std::min(end, std::llround(timing.timeAtQuarter(first + (pulse + 1) * beat) * rate));
            auto energy = 0.0;
            int measured = 0;
            while (sample < finish)
            {
                if (cancelled.load(std::memory_order_relaxed))
                    return {};
                const auto count = static_cast<int>(std::min<int64_t>(buffer.getNumSamples(), finish - sample));
                mixer.render(project, buffer.getArrayOfWritePointers(), 2, count, sample);
                const auto* left = buffer.getReadPointer(0);
                const auto* right = buffer.getReadPointer(1);
                for (int i = 0; i < count; ++i)
                    energy += left[i] * left[i] + right[i] * right[i];
                sample += count;
                measured += count;
            }
            const auto value = measured > 0 ? static_cast<float>(std::sqrt(energy / (measured * 2))) : 0.0f;
            summary.pulse[static_cast<size_t>(pulse)] = value;
            summary.peak = std::max(summary.peak, value);
        }
    }
    return levels;
}

namespace
{
using Drummer::BarEnergy;

MidiPattern buildBar(TimeSignature meter, int style, int bar, const BarEnergy* energy, float loudness, bool fill)
{
    MidiPattern pattern;
    const auto pulseLength = 4.0 / meter.denominator;
    pattern.beats = meter.numerator * pulseLength;
    const auto add = [&](double pulse, int key, int velocity) {
        const auto beat = pulse * pulseLength;
        if (beat < pattern.beats)
        {
            const auto colour = (bar * 17 + juce::roundToInt(pulse * 19) + key * 7) % 7 - 3;
            pattern.notes.push_back({beat, std::min(0.12, pattern.beats - beat), key,
                juce::jlimit(1, 127, juce::roundToInt((velocity + colour) * loudness)), 10});
        }
    };
    const bool half = style == 3;
    const bool swing = style == 4;
    const auto snare = [=](int pulse) { return half ? pulse == meter.numerator / 2 : pulse % 2 == 1; };
    for (int pulse = 0; pulse < meter.numerator; ++pulse)
    {
        const auto final = pulse + 1 == meter.numerator;
        const auto accented = energy && energy->pulse[static_cast<size_t>(pulse)] >= energy->peak * 0.86f;
        if (pulse == 0 || (pulse % 2 == 0 && !half && !swing) || (accented && pulse > 0 && !snare(pulse) && !final))
            add(pulse, 36, pulse == 0 ? 104 : 83);
        if (snare(pulse) && !(fill && final))
            add(pulse, 38, swing ? 76 : 95);
        add(pulse, swing ? 51 : 42, pulse == 0 ? 74 : 63);
        if (!(fill && final))
            add(pulse + (swing ? 2.0 / 3 : 0.5), style == 1 && final ? 46 : 42, 48);
        if (style == 2 && !final)
        {
            add(pulse + 0.75, pulse % 2 == 0 ? 36 : 42, 67);
            if (pulse % 2 == 1) add(pulse + 0.25, 38, 39);
        }
        else if (style == 1 && pulse == 1)
            add(pulse + 0.5, 36, 71);
        if (fill && final)
        {
            add(pulse + 0.25, 50, 80);
            add(pulse + 0.5, 47, 88);
            add(pulse + 0.75, 45, 92);
        }
        if (pulse == 0 && bar > 0 && bar % 8 == 0)
            add(pulse, 49, 74);
    }
    std::stable_sort(pattern.notes.begin(), pattern.notes.end(), [](const MidiNote& a, const MidiNote& b) { return a.beat < b.beat; });
    return pattern;
}

MidiPattern buildStyleBar(const DrummerRegion& region, float loudness)
{
    using namespace RhythmStyles;
    const auto style = variationStyle(region.style, region.grooveVariation, region.variation);
    const auto role = region.grooveVariation >= alternateVariation ? main : region.grooveVariation;
    const auto pulseLength = 4.0 / region.unit;
    MidiPattern pattern;
    pattern.beats = pulseLength * region.pulses;
    for (int pulse = 0; pulse < region.pulses; ++pulse)
    {
        const auto phrasePulse = pulseInPhrase(style, pulse, region.pulses);
        const auto final = pulse + 1 == region.pulses;
        const auto fill = region.fill && final;
        const auto follows = (region.accents & (1 << pulse)) != 0;
        for (int step = 0; step < 4; ++step)
        {
            const auto beat = (pulse + offset(style.grid, step)) * pulseLength;
            const auto firstNote = pattern.notes.size();
            const auto add = [&](int key, int velocity) {
                if ((region.kit & (1 << drumRow(key))) == 0) return;
                const auto human = (region.variation * 17 + (4 * pulse + step) * 13 + key * 7) % 9 - 4;
                constexpr std::array dynamics {1.0f, 0.91f, 1.06f, 0.83f};
                const auto value = std::clamp(juce::roundToInt((velocity + human + (follows ? 5 : 0)) * loudness * style.dynamics *
                    dynamics[static_cast<size_t>(role)]), 1, 127);
                for (size_t i = firstNote; i < pattern.notes.size(); ++i)
                    if (pattern.notes[i].key == key)
                    {
                        pattern.notes[i].velocity = std::max(pattern.notes[i].velocity, value);
                        return;
                    }
                pattern.notes.push_back({beat, std::min(0.10, pattern.beats - beat), key, value, 10});
            };
            const auto light = role == verse || role == breakdown;
            const auto extra = (pulse * 19 + step * 11 + region.style * 7 + region.variation) % 50;
            const auto allowDetail = region.complexity >= 50 || extra < region.complexity;
            if ((hit(style.kick, phrasePulse, step) && (step % 2 == 0 || (!light && allowDetail))) ||
                (follows && pulse > 0 && step == 0 && !hit(style.snare, phrasePulse, 0) && !fill && role != breakdown))
                add(36, pulse == 0 && step == 0 ? 103 : 88);
            if (hit(style.snare, phrasePulse, step) && (step % 2 == 0 || (allowDetail && role != breakdown)))
                add(role == breakdown ? 40 : style.snareKey, step % 2 == 0 ? (light ? 80 : 98) : 54);
            const auto hat = hit(style.cymbal, phrasePulse, step);
            const auto openUp = role == chorus && step == 2 && pulse % 2 == 1;
            if (!fill && (hat || openUp) && (step == 0 || (role != breakdown && (allowDetail || step == 2))) &&
                !(role == verse && step != 0 && pulse % 2 == 1))
            {
                auto cymbal = style.cymbalKey;
                if (openUp) cymbal = style.cymbalKey == 51 ? 51 : 46;
                else if (light && cymbal == 46) cymbal = 42;
                add(cymbal, step == 0 ? 72 : 54);
            }
            if (!fill && allowDetail && role != breakdown && hit(style.percussion, phrasePulse, step))
                add(style.percussionKey, step == 0 ? 63 : 49);
            if (!fill && region.complexity > 50 + extra && !light && step % 2 == 1)
                add(style.cymbalKey == 51 ? 44 : 42, 44);
            if (pulse == 0 && step == 0 && role == chorus)
                add(49, 91);
            if (fill && step > 0)
            {
                const bool lightFill = style.family == jazz || style.family == reggae || role == verse || role == breakdown;
                const std::array voices = lightFill ? std::array{38, 50, 38} :
                    (region.variation % 2 == 0 ? std::array{50, 47, 45} : std::array{38, 50, 45});
                add(voices[static_cast<size_t>(step - 1)], (lightFill ? 62 : 69) + step * 8);
            }
        }
    }
    return pattern;
}
}

static MidiPattern renderDrumStyle(const DrummerRegion& region)
{
    if (!region.valid()) return {};
    const auto level = (0.62f + region.energy * 0.0038f) * region.intensity * 0.01f;
    if (region.style >= RhythmStyles::legacyCount || region.grooveVariation > RhythmStyles::main)
        return buildStyleBar(region, level);
    const TimeSignature meter {region.pulses, region.unit};
    BarEnergy energy;
    energy.peak = 1.0f;
    for (int pulse = 0; pulse < region.pulses; ++pulse)
        energy.pulse.push_back((region.accents & (1 << pulse)) != 0 ? 1.0f : 0.0f);
    auto pattern = buildBar(meter, region.style, region.variation, region.accents != 0 ? &energy : nullptr, level, region.fill);
    const auto subdivision = meter.quartersPerBar() / (4 * meter.numerator);
    std::erase_if(pattern.notes, [&](const MidiNote& note) {
        if ((region.kit & (1 << drumRow(note.key))) == 0) return true;
        if (region.complexity >= 50 || (region.fill && drumRow(note.key) >= 4)) return false;
        const auto pulse = note.beat / (4 * subdivision);
        const auto offset = pulse - std::floor(pulse + 1e-7);
        if (offset < 0.1) return false;
        const auto variation = (juce::roundToInt(note.beat * 960) * 17 + note.key * 11 + region.variation * 7) % 50;
        return region.complexity <= variation;
    });
    for (int pulse = 0; pulse < region.pulses; ++pulse)
    {
        if (region.complexity > 50 && (region.kit & (1 << 2)) != 0)
            for (int step : {1, 3})
            {
                if (region.complexity < 72 && (pulse + step + region.variation) % 2 != 0) continue;
                const auto beat = (4 * pulse + step) * subdivision;
                if (std::none_of(pattern.notes.begin(), pattern.notes.end(), [&](const MidiNote& note) {
                        return note.key == 42 && std::abs(note.beat - beat) < 1e-6;
                    }))
                    pattern.notes.push_back({beat, std::min(0.10, subdivision), 42, std::clamp(juce::roundToInt(46 * level), 1, 127), 10});
            }
    }
    std::stable_sort(pattern.notes.begin(), pattern.notes.end(), [](const MidiNote& a, const MidiNote& b) { return a.beat < b.beat; });
    return pattern;
}

void Drummer::setRegionRhythm(DrummerRegion& region, const std::vector<double>& attacks)
{
    region.attacks.clear();
    const auto end = 3840 * region.pulses / region.unit;
    for (const auto attack : attacks)
    {
        const auto tick = juce::roundToInt(attack * 960);
        if (tick >= 0 && tick < end && (region.attacks.empty() || tick > region.attacks.back()))
            region.attacks.push_back(tick);
        if (region.attacks.size() == 128) break;
    }
}

MidiPattern Drummer::renderRegion(const DrummerRegion& region)
{
    auto pattern = renderDrumStyle(region);
    if (pattern.beats <= 0 || region.attacks.empty() || !region.valid() || (region.kit & 1) == 0) return pattern;
    std::erase_if(pattern.notes, [](const MidiNote& note) { return note.key == 35 || note.key == 36; });
    for (const auto tick : region.attacks)
    {
        const auto beat = tick / 960.0;
        pattern.notes.push_back({beat, std::min(0.08, pattern.beats - beat), 36,
            std::clamp(82 * region.intensity / 100, 1, 127), 10});
    }
    std::stable_sort(pattern.notes.begin(), pattern.notes.end(), [](const MidiNote& a, const MidiNote& b) { return a.beat < b.beat; });
    return pattern;
}

juce::String Drummer::prepareBacking(Arrangement& backing, double rate, const juce::Uuid& exclude)
{
    const auto prepare = [=](Track& track) {
        if (track.id == exclude)
        {
            track.mix.muted = true;
            track.mix.solo = false;
            if (track.instrument) track.instrument->live.reset();
            track.plugins.clear();
            return juce::String{};
        }
        const auto copy = [=](PluginSlot& slot, bool instrument) {
            juce::String problem;
            if (slot.live && !slot.bypassed && (instrument || track.mix.effectsEnabled))
                slot.live = PluginRuntime::cloneForOffline(slot, rate, problem, instrument);
            else
                slot.live.reset();
            return problem;
        };
        if (track.instrument)
            if (const auto error = copy(*track.instrument, true); error.isNotEmpty())
                return error;
        for (auto& slot : track.plugins)
            if (const auto error = copy(slot, false); error.isNotEmpty())
                return error;
        return juce::String{};
    };
    for (auto& track : backing.tracks)
        if (const auto error = prepare(track); error.isNotEmpty())
            return error;
    return prepare(backing.master);
}

int Drummer::endBarForContent(const Arrangement& project)
{
    const auto timing = project.timing();
    auto last = 1.0;
    for (const auto& clip : project.clips)
        if (clip.lane == 0 || (clip.lane == Clip::frozenLane &&
                              project.tracks[static_cast<size_t>(clip.track)].frozen))
            last = std::max(last, timing.barAtTime(std::max(0.0, clip.end() - 0.5 / clip.source->rate)));
    for (const auto& clip : project.midiClips)
        if (clip.takeLane == 0)
            last = std::max(last, timing.barAtQuarter(clip.end()));
    return static_cast<int>(std::ceil(last - 1.0e-9));
}

std::shared_ptr<const AudioSource> Drummer::renderPreview(const Arrangement& backing, Track track, double rate,
                                                         DrummerOptions options, const std::atomic<bool>& cancelled)
{
    if (!options.valid() || cancelled.load(std::memory_order_relaxed)) return {};
    const auto timing = backing.timing();
    options.bars = std::min(options.bars, DrummerOptions::previewBars);
    if (options.builtInKit)
    {
        track.drumKit = true;
        track.instrument.reset();
        track.synth.reset();
        track.sampleInstrument.reset();
    }
    if (!track.drumKit && (!track.instrument || !track.instrument->live)) return {};
    Arrangement project;
    project.bpm = backing.bpm;
    project.signature = backing.signature;
    project.tempoChanges = backing.tempoChanges;
    project.midiClips = generate(backing, rate, track.id, options, cancelled);
    if (project.midiClips.empty()) return {};
    track.mix.muted = track.mix.solo = track.frozen = false;
    track.outputGroup = juce::Uuid::null();
    track.sends = {};
    project.tracks.push_back(std::move(track));
    const auto first = std::llround(timing.timeAtBar(options.firstBar) * rate);
    const auto last = std::max(std::llround(timing.timeAtBar(options.firstBar + options.bars) * rate),
                               static_cast<long long>(Mixer::endFrame(project, rate)));
    const auto count = static_cast<int>(std::min(last - first, std::llround(20 * rate)));
    if (count <= 0) return {};
    auto audio = std::make_shared<AudioSource>();
    audio->name = "Drum preview";
    audio->rate = rate;
    audio->samples.setSize(2, count);
    Mixer mixer(rate, 1, false);
    for (int offset = 0; offset < count; offset += 2048)
    {
        if (cancelled.load(std::memory_order_relaxed)) return {};
        float* output[] {audio->samples.getWritePointer(0, offset), audio->samples.getWritePointer(1, offset)};
        mixer.render(project, output, 2, std::min(2048, count - offset), first + offset);
    }
    const auto fade = std::min(128, count);
    audio->samples.applyGainRamp(count - fade, fade, 1.0f, 0.0f);
    return audio;
}

std::vector<MidiClip> Drummer::generate(const Arrangement& project, double rate, const juce::Uuid& track,
                                       const DrummerOptions& options, const std::atomic<bool>& cancelled,
                                       const std::vector<BarEnergy>* analysis)
{
    if (!options.valid() || cancelled.load(std::memory_order_relaxed))
        return {};
    const auto timing = project.timing();
    const auto measured = options.followMix && options.rhythm.isNull() && !analysis
        ? analyse(project, rate, options, cancelled) : std::vector<BarEnergy>{};
    const auto& levels = analysis ? *analysis : measured;
    float maximum = 0;
    for (const auto& bar : levels)
        maximum = std::max(maximum, bar.peak);
    const auto useMix = options.followMix && levels.size() == static_cast<size_t>(options.bars) && maximum > 0.007f;
    const auto rhythm = bandRhythm(project, options.rhythm, options.firstBar, options.bars);
    std::vector<MidiClip> result;
    for (int bar = 0; bar < options.bars; ++bar)
    {
        if (cancelled.load(std::memory_order_relaxed))
            return {};
        const auto level = useMix ? levels[static_cast<size_t>(bar)].peak / maximum : 1.0f;
        if (level < 0.11f)
            continue;
        const auto next = useMix && bar + 1 < options.bars ? levels[static_cast<size_t>(bar + 1)].peak / maximum : level;
        const bool transition = next > level + 0.2f || (level > 0.34f && next < level * 0.45f);
        const int fillInterval = options.fills == RhythmStyles::frequentFills ? 2 : 4;
        const bool fill = options.fills != RhythmStyles::noFills &&
            ((bar + 1) % fillInterval == 0 || transition);
        const auto number = options.firstBar + bar;
        const auto meter = timing.atBar(number).meter;
        const auto variation = options.style < RhythmStyles::legacyCount && options.variation == RhythmStyles::main
            ? -1 : options.variation;
        DrummerRegion region {options.style, RhythmStyles::intensity(options.feel), options.complexity, 255, 0,
                              juce::roundToInt(level * 100), meter.numerator, meter.denominator, number - 1, fill, variation};
        if (useMix)
            for (int pulse = 0; pulse < meter.numerator; ++pulse)
                if (levels[static_cast<size_t>(bar)].pulse[static_cast<size_t>(pulse)] >=
                    levels[static_cast<size_t>(bar)].peak * 0.86f)
                    region.accents |= 1 << pulse;
        region.rhythm = options.rhythm;
        if (!region.rhythm.isNull()) setRegionRhythm(region, rhythm[static_cast<size_t>(bar)]);
        auto pattern = renderRegion(region);
        const auto* phrase = options.variation >= RhythmStyles::alternateVariation
            ? RhythmStyles::variationName(options.style, options.variation) : RhythmStyles::at(options.style).name;
        auto name = juce::String(phrase) + (fill ? " Fill" : " Drums");
        result.push_back({juce::Uuid{}, track, name, timing.quarterAtBar(number), pattern.beats,
                          std::make_shared<const MidiPattern>(std::move(pattern)), false, 0, region});
    }
    return result;
}

bool Drummer::prepareSongPreview(Arrangement& project, const juce::Uuid& id, const DrummerOptions& options,
                                 std::vector<MidiClip> part)
{
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& item) { return item.id == id; });
    if (track == project.tracks.end() || !track->isMidi || track->frozen || !options.valid() || part.empty()) return false;
    if (options.builtInKit)
    {
        track->instrument.reset();
        track->synth.reset();
        track->sampleInstrument.reset();
        track->drumKit = true;
    }
    else if (!track->drumKit && (!track->instrument || !track->instrument->live || track->instrument->bypassed))
        return false;

    const auto timing = project.timing();
    const auto first = timing.quarterAtBar(options.firstBar);
    const auto last = timing.quarterAtBar(options.firstBar + options.bars);
    std::vector<MidiClip> clips;
    clips.reserve(project.midiClips.size() + part.size());
    for (auto& clip : project.midiClips)
    {
        if (clip.track != id || clip.takeLane != 0 || clip.end() <= first || clip.beat >= last)
        {
            clips.push_back(std::move(clip));
            continue;
        }
        if (clip.beat < first)
        {
            auto left = sliceMidiClip(clip, clip.beat, first, clip.beat, true);
            if (!left) return false;
            clips.push_back(std::move(*left));
        }
        if (clip.end() > last)
        {
            auto right = sliceMidiClip(clip, last, clip.end(), last, false);
            if (!right) return false;
            clips.push_back(std::move(*right));
        }
    }
    for (auto& clip : part) clips.push_back(std::move(clip));
    project.midiClips = std::move(clips);
    return true;
}
