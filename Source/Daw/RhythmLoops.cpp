#include "Mixer.h"
#include "SamplerZones.h"

std::shared_ptr<const AudioSource> Session::renderSoundPreview(Track track, std::optional<Clip> clip, double rate,
                                                                double tempo, std::shared_ptr<const MidiPattern> pattern,
                                                                bool loop) try
{
    Arrangement project;
    project.bpm = std::clamp(tempo, 30.0, 300.0);
    track.isGroup = track.frozen = false;
    track.mix.muted = track.mix.solo = false;
    track.outputGroup = juce::Uuid::null();
    track.sends = {};
    track.automation = {};
    const auto id = track.id;
    if (track.isMidi)
    {
        if (!pattern)
        {
            auto demo = std::make_shared<MidiPattern>();
            const auto* single = track.sampleInstrument ? studio::singleChromaticZone(*track.sampleInstrument) : nullptr;
            if (track.drumKit)
                *demo = Drummer::renderRegion({});
            else if (track.sampleInstrument && track.sampleInstrument->slices > 0)
                for (int i = 0; i < std::min(8, track.sampleInstrument->slices); ++i)
                    demo->notes.push_back({i * 0.5, 0.24, 36 + i, 100, 1});
            else if (track.sampleInstrument && track.sampleInstrument->padBank)
            {
                const auto& bank = *track.sampleInstrument->padBank;
                for (size_t pad = 0; pad < bank.pads.size(); ++pad)
                {
                    const auto& media = bank.pads[pad].media;
                    if (!media || !media->source) continue;
                    demo->notes.push_back({static_cast<double>(demo->notes.size()) * 0.5, 0.24,
                                           SamplerPadBank::firstNote + static_cast<int>(pad), 105, 1});
                    if (demo->notes.size() == 8) break;
                }
            }
            else if (track.sampleInstrument && track.sampleInstrument->keyboard && !single)
            {
                const auto& keyboard = *track.sampleInstrument->keyboard;
                for (const auto& zone : keyboard.zones)
                {
                    if (!zone.source) continue;
                    const auto root = std::clamp(zone.root, zone.low, zone.high);
                    for (int distance = 0; distance < 128; ++distance)
                    {
                        const auto above = root + distance;
                        const auto below = root - distance;
                        const auto key = above <= zone.high && keyboard.zoneForNote(above) == &zone ? above
                                       : below >= zone.low && keyboard.zoneForNote(below) == &zone ? below : -1;
                        if (key < 0) continue;
                        demo->notes.push_back({static_cast<double>(demo->notes.size()), 0.75, key, 105, 1});
                        break;
                    }
                    if (demo->notes.size() == 4) break;
                }
            }
            else
            {
                const auto root = single ? single->root : track.sampleInstrument ? track.sampleInstrument->root : 60;
                constexpr std::array steps {0, 7, 12, 7};
                for (int i = 0; i < 4; ++i)
                    demo->notes.push_back({static_cast<double>(i), 0.75, std::min(127, root + steps[i]), 105, 1});
            }
            pattern = std::move(demo);
        }
        const auto length = std::min(pattern->beats, 16.0);
        project.midiClips.push_back({juce::Uuid{}, id, "Preview", 0, length, pattern});
    }
    else
    {
        if (!clip)
        {
            auto demo = std::make_shared<AudioSource>();
            demo->rate = rate;
            const auto frames = static_cast<int>(rate * 2.25);
            demo->samples.setSize(1, frames);
            for (int i = 0; i < frames; ++i)
            {
                const auto time = i / rate;
                const auto pulse = time - std::floor(time * 2) * 0.5;
                const auto pitch = std::array{110.0, 146.8, 164.8, 82.4, 110.0}[static_cast<size_t>(static_cast<int>(time * 2))];
                const auto phase = juce::MathConstants<double>::twoPi * time * pitch;
                const auto envelope = std::min(1.0, pulse * 240) * std::exp(-6 * pulse);
                demo->samples.setSample(0, i, static_cast<float>(0.31 * envelope * (std::sin(phase) + 0.24 * std::sin(phase * 3))));
            }
            clip = Clip{demo, 0, 0, demo->duration()};
        }
        clip->out = std::min(clip->out, clip->in + 4.0);
        clip->start = 0;
        clip->track = clip->lane = 0;
        clip->muted = false;
        project.clips.push_back(*clip);
    }
    project.tracks.push_back(std::move(track));
    const auto frames = loop && clip ? juce::roundToInt(rate * (clip->duration() + 0.34))
        : static_cast<int>(std::min<int64_t>(static_cast<int64_t>(rate * 20), Mixer::endFrame(project, rate)));
    if (frames <= 0) return {};
    auto audio = std::make_shared<AudioSource>();
    audio->rate = rate;
    audio->name = project.tracks.front().name;
    audio->samples.setSize(2, frames);
    Mixer mixer(rate, 1);
    for (int i = 0; i < frames; i += 2048)
    {
        float* output[] {audio->samples.getWritePointer(0, i), audio->samples.getWritePointer(1, i)};
        mixer.render(project, output, 2, std::min(2048, frames - i), i);
    }
    if (loop)
    {
        const auto fade = std::min(frames / 2, juce::roundToInt(rate * 0.12));
        audio->samples.applyGainRamp(0, std::min(fade, juce::roundToInt(rate * 0.008)), 0, 1);
        audio->samples.applyGainRamp(frames - fade, fade, 1, 0);
    }
    return audio;
}
catch (const std::bad_alloc&) { return {}; }

std::shared_ptr<const AudioSource> Session::renderMusePreview(Arrangement project, const juce::Uuid& sourceTrack,
                                                              TimeRange range, MidiPattern notes, double rate) try
{
    if (!notes.valid() || notes.notes.empty() || !std::isfinite(rate) || rate < 8000 || rate > 768000 ||
        !range.valid() || !std::isfinite(range.start) || !std::isfinite(range.end) || range.start < 0 ||
        range.end > maxTime || range.length() > 60.0) return {};
    const auto timing = project.timing();
    const auto start = timing.quarterAtTime(range.start);
    const auto ending = timing.quarterAtTime(range.end);
    const auto found = std::find_if(project.tracks.begin(), project.tracks.end(),
                                    [&](const Track& track) { return track.id == sourceTrack && !track.isGroup; });
    const auto hasSource = found != project.tracks.end();
    const auto row = static_cast<int>(found - project.tracks.begin());
    std::optional<Track> source;
    if (hasSource)
    {
        source = *found;
        source->instrument.reset();
        source->plugins.clear();
        source->guitarRig.reset();
        source->automation = {};
        source->sends = {};
        source->outputGroup = juce::Uuid::null();
        source->mix.muted = source->mix.solo = false;
        source->mix.gain = std::clamp(source->mix.gain, 0.15f, 0.84f);
        source->mix.effectsEnabled = false;
    }
    std::erase_if(project.clips, [&](const Clip& clip) {
        return !source || clip.track != row || clip.muted || clip.start >= range.end || clip.end() <= range.start ||
               clip.lane != (source->frozen ? Clip::frozenLane : 0);
    });
    for (auto& clip : project.clips) clip.track = 0;
    std::erase_if(project.midiClips, [&](const MidiClip& clip) {
        return !source || source->frozen || clip.track != sourceTrack || clip.muted || clip.takeLane != 0 ||
               clip.beat >= ending || clip.end() <= start;
    });
    project.tracks.clear();
    project.master = Track{"Master", {}, {}, 0, {}};
    if (source) project.tracks.push_back(std::move(*source));
    auto& piano = project.tracks.emplace_back();
    piano.name = "Muse Harmony";
    piano.isMidi = true;
    piano.mix.gain = hasSource ? 0.38f : 0.70f;
    const auto duration = ending - start;
    project.midiClips.push_back({juce::Uuid{}, piano.id, piano.name, start, duration,
                                std::make_shared<const MidiPattern>(std::move(notes))});

    const auto firstFrame = static_cast<int64_t>(std::llround(range.start * rate));
    const auto frames = juce::roundToInt(range.length() * rate);
    if (frames <= 0) return {};
    auto audio = std::make_shared<AudioSource>();
    audio->rate = rate;
    audio->name = "Muse Harmony";
    audio->samples.setSize(2, frames);
    Mixer mixer(rate, project.tracks.size());
    for (int offset = 0; offset < frames; offset += 2048)
    {
        float* outputs[] {audio->samples.getWritePointer(0, offset), audio->samples.getWritePointer(1, offset)};
        mixer.render(project, outputs, 2, std::min(2048, frames - offset), firstFrame + offset);
    }
    const auto fade = std::min(frames / 2, juce::roundToInt(rate * 0.012));
    audio->samples.applyGainRamp(0, fade, 0.0f, 1.0f);
    audio->samples.applyGainRamp(frames - fade, fade, 1.0f, 0.0f);
    return audio;
}
catch (const std::exception&) { return {}; }

std::shared_ptr<const AudioSource> Session::renderRhythmLoop(int style, int bars, double tempo, TimeSignature signature, double sampleRate) try
{
    if (!RhythmStyles::validStyle(style) || bars < 1 || bars > 4 ||
        !std::isfinite(tempo) || tempo < 30 || tempo > 300 || !signature.isValid() ||
        sampleRate < 44100 || sampleRate > 192000 || !std::isfinite(sampleRate))
        return {};
    Arrangement project;
    project.bpm = tempo;
    project.signature = signature;
    auto& drums = project.tracks.emplace_back();
    drums.isMidi = true;
    drums.drumKit = true;
    DrummerOptions options;
    options.style = style;
    options.bars = bars;
    options.followMix = false;
    const std::atomic<bool> cancelled {false};
    project.midiClips = Drummer::generate(project, sampleRate, drums.id, options, cancelled);
    auto source = std::make_shared<AudioSource>();
    source->name = juce::String(RhythmStyles::at(style).name) + " Drums " + juce::String(tempo, 1) + " BPM";
    source->rate = sampleRate;
    const auto frames = juce::roundToInt(bars * quarterNotesPerBar(signature.numerator, signature.denominator) * 60 * sampleRate / tempo);
    source->samples.setSize(2, frames);
    Mixer mixer(sampleRate, project.tracks.size());
    mixer.render(project, source->samples.getArrayOfWritePointers(), 2, frames, 0);
    source->samples.applyGainRamp(frames - 128, 128, 1.0f, 0.0f);
    buildPeaks(*source);
    return source;
}
catch (const std::bad_alloc&)
{
    return {};
}
