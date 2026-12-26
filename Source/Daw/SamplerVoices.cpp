#include "SamplerVoices.h"
#include "Session.h"

void SampleVoices::reset()
{
    voices = {};
    patch = {};
}

void SampleVoices::render(const SampleInstrument& settings, const juce::MidiBuffer& events, float* left, float* right,
                          int count, double rate)
{
    if (settings != patch)
    {
        voices = {};
        patch = settings;
    }
    int offset = 0;
    for (const auto event : events)
    {
        const auto at = std::clamp(event.samplePosition, offset, count);
        mix(left, right, offset, at, rate);
        const auto message = event.getMessage();
        if (message.isNoteOn()) trigger(message, rate);
        else if (message.isNoteOff() && settings.slices == 0 && !settings.padBank)
            for (auto& voice : voices)
                if (voice.key == message.getNoteNumber() && voice.channel == message.getChannel())
                    voice.releasing = true;
        if (message.isAllSoundOff() || message.isAllNotesOff()) voices = {};
        offset = at;
    }
    mix(left, right, offset, count, rate);
}

void SampleVoices::trigger(const juce::MidiMessage& message, double rate)
{
    const auto key = message.getNoteNumber();
    if (patch.padBank)
    {
        if (const auto* pad = patch.padBank->forNote(key); pad && pad->media->source)
            triggerPad(*pad, message, rate);
        return;
    }
    const auto* zone = patch.keyboard ? patch.keyboard->zoneForNote(key) : nullptr;
    const auto* source = patch.keyboard ? (zone ? zone->source.get() : nullptr) : patch.source.get();
    if (!source) return;

    const auto in = zone ? zone->in : patch.in;
    const auto out = zone ? zone->out : patch.out;
    const auto root = zone ? zone->root : patch.root;
    const auto slice = key - 36;
    if (patch.slices > 0 && !juce::isPositiveAndBelow(slice, patch.slices)) return;
    auto* voice = &allocateVoice();
    const auto native = source->rate;
    const auto length = (out - in) * native;
    const auto begin = in * native;
    const auto first = patch.slices == 0 ? begin : begin + slice * length / patch.slices;
    const auto end = patch.slices == 0 ? begin + length : begin + (slice + 1) * length / patch.slices;
    const auto speed = patch.slices == 0 ? std::exp2((key - root) / 12.0) : 1.0;
    *voice = {first, end, speed * native / rate, 0.85f * message.getFloatVelocity(), 0, key, message.getChannel(), false};
    voice->source = source;
    voice->regionStart = begin;
    voice->regionLength = out * native - begin;
    if (patch.keyboard && patch.keyboard->envelope.filterDecayMs > 0)
    {
        // Ramp the one-pole coefficient once per frame. Zero decay bypasses filtering entirely.
        const auto& env = patch.keyboard->envelope;
        const auto coefficient = [rate](int hz) {
            return -std::expm1(-juce::MathConstants<double>::twoPi * std::min(0.45, hz / rate));
        };
        voice->filter = coefficient(env.filterStartHz);
        voice->filterFrames = std::max(1, juce::roundToInt(env.filterDecayMs * rate * 0.001));
        voice->filterStep = (coefficient(env.filterEndHz) - voice->filter) / voice->filterFrames;
    }
    if (patch.grainMs > 0)
    {
        voice->position = std::lerp(first, end, patch.grainPosition * 0.01);
        voice->grainOrigin.fill(voice->position);
    }
}

SampleVoices::Voice& SampleVoices::allocateVoice()
{
    auto voice = std::find_if(voices.begin(), voices.end(), [](const Voice& item) { return item.key < 0; });
    if (voice == voices.end())
        voice = std::min_element(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) {
            return a.envelope * a.gain < b.envelope * b.gain;
        });
    return *voice;
}

void SampleVoices::triggerPad(const SamplerPad& pad, const juce::MidiMessage& message, double rate)
{
    if (pad.choke != 0)
        for (auto& voice : voices)
            if (voice.source && voice.choke == pad.choke) voice.releasing = true;

    const auto& media = *pad.media;
    const auto* source = media.source.get();
    const auto start = media.in * source->rate, end = media.out * source->rate;
    const auto speed = std::exp2(pad.tune / 12.0) * source->rate / rate;
    const auto volume = 0.85f * juce::Decibels::decibelsToGain(pad.gainDb) *
                        std::lerp(1.0f, message.getFloatVelocity(), pad.velocity);
    auto& voice = allocateVoice();
    voice = {start, end, speed, volume, 0, message.getNoteNumber(), message.getChannel(), false};
    voice.source = source;
    voice.regionStart = start;
    voice.leftGain = 1.0f - std::max(0.0f, pad.pan);
    voice.rightGain = 1.0f + std::min(0.0f, pad.pan);
    voice.reverse = pad.reverse;
    voice.choke = pad.choke;
}

void SampleVoices::mix(float* left, float* right, int first, int end, double rate)
{
    const auto smoothing = static_cast<float>(1.0 / (0.005 * rate));
    const auto attack = patch.keyboard ? static_cast<float>(1.0 / (patch.keyboard->envelope.attackMs * 0.001 * rate)) : smoothing;
    const auto release = patch.keyboard ? static_cast<float>(1.0 / (patch.keyboard->envelope.releaseMs * 0.001 * rate)) : smoothing;
    const auto grain = std::max(2, 2 * juce::roundToInt(rate * patch.grainMs * 0.0005));
    for (auto& voice : voices)
        if (voice.source)
        {
            const auto& samples = voice.source->samples;
            const auto* a = samples.getReadPointer(0);
            const auto* b = samples.getReadPointer(samples.getNumChannels() - 1);
            const auto last = samples.getNumSamples() - 1;
            const auto scan = patch.grainSpeed * 0.01 * voice.source->rate / rate;
            const auto regionStart = voice.regionStart, regionLength = voice.regionLength;
            for (int frame = first; frame < end; ++frame)
            {
                if (patch.grainMs > 0)
                {
                    voice.envelope = std::clamp(voice.envelope + (voice.releasing ? -smoothing : smoothing), 0.0f, 1.0f);
                    if (voice.releasing && voice.envelope == 0)
                    {
                        voice = {};
                        break;
                    }
                    const auto wrap = [&](double position) { return regionStart + std::fmod(position - regionStart, regionLength); };
                    for (size_t slot = 0; slot < 2; ++slot)
                    {
                        const auto phase = (voice.grainFrame + static_cast<int>(slot) * grain / 2) % grain;
                        if (phase == 0) voice.grainOrigin[slot] = voice.position;
                        const auto position = wrap(voice.grainOrigin[slot] + phase * voice.step);
                        const auto i = std::clamp(static_cast<int>(position), 0, last);
                        const auto next = std::min(i + 1, std::min(last, static_cast<int>(std::ceil(voice.end)) - 1));
                        const auto gain = voice.gain * voice.envelope *
                            static_cast<float>(0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * phase / grain));
                        left[frame] += gain * std::lerp(a[i], a[next], static_cast<float>(position - i));
                        right[frame] += gain * std::lerp(b[i], b[next], static_cast<float>(position - i));
                    }
                    voice.position = wrap(voice.position + scan);
                    voice.grainFrame = (voice.grainFrame + 1) % grain;
                    continue;
                }
                if (voice.position >= voice.end || (voice.releasing && voice.envelope <= 0))
                {
                    voice = {};
                    break;
                }
                const auto position = voice.reverse
                    ? std::max(std::floor(regionStart), std::ceil(voice.end) - 1.0 - (voice.position - regionStart))
                    : voice.position;
                const auto index = std::min(last, static_cast<int>(position));
                const auto next = std::min(index + 1, std::min(last, static_cast<int>(std::ceil(voice.end)) - 1));
                const auto fraction = static_cast<float>(position - index);
                voice.envelope = std::clamp(voice.envelope + (voice.releasing ? -release : attack), 0.0f, 1.0f);
                const auto tail = std::min(1.0, (voice.end - voice.position) / voice.step * smoothing);
                const auto gain = voice.gain * voice.envelope * static_cast<float>(tail);
                auto l = juce::jmap(fraction, a[index], a[next]);
                auto r = juce::jmap(fraction, b[index], b[next]);
                if (voice.filter > 0)
                {
                    const auto k = static_cast<float>(voice.filter);
                    voice.lowLeft += k * (l - voice.lowLeft);
                    voice.lowRight += k * (r - voice.lowRight);
                    l = voice.lowLeft;
                    r = voice.lowRight;
                    if (voice.filterFrames > 0)
                    {
                        voice.filter += voice.filterStep;
                        --voice.filterFrames;
                    }
                }
                left[frame] += gain * voice.leftGain * l;
                right[frame] += gain * voice.rightGain * r;
                voice.position += voice.step;
            }
        }
}
