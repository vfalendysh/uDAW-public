#include "PrismChoir.h"

namespace studio
{
namespace
{
constexpr float turn = juce::MathConstants<float>::twoPi;

float tempered(float note)
{
    return 440.f * std::exp2((note - 69.f) / 12.f);
}

float response(float frequency, float centre, float width)
{
    const auto offset = (frequency - centre) / width;
    return 1.f / (1.f + offset * offset);
}
}

PrismChoir::PrismChoir()
{
    const auto add = [this](Control id, const char* key, const char* name) {
        parameters[id] = amount(key, name, 0, 100, .1f, defaults[id], "%");
    };
    add(vowel, "vowel", "Vowel");
    add(focus, "focus", "Focus");
    add(drift, "drift", "Drift");
    add(width, "width", "Width");
    add(breath, "breath", "Breath");
    add(bloom, "bloom", "Bloom");
    add(sustain, "sustain", "Sustain");
    add(gravity, "gravity", "Tonal gravity");
    add(mix, "mix", "Mix");
    parameters[output] = amount("output-gain", "Output gain", -18, 12, .1f, defaults[output], "dB");
    float total = 0;
    for (size_t i = 0; i < window.size(); ++i)
    {
        window[i] = .5f - .5f * std::cos(turn * static_cast<float>(i) / static_cast<float>(window.size() - 1));
        total += window[i];
    }
    amplitudeScale = 2.f / total;
    for (size_t i = 0; i < wavetable.size(); ++i)
        wavetable[i] = std::sin(turn * static_cast<float>(i) / static_cast<float>(tableSize));
    wavetable.back() = 0;
}

void PrismChoir::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.prism-choir", "Prism Choir", 674);
    info.category = "Other";
}

PrismChoir::Sound PrismChoir::normalized(Sound values) const
{
    for (size_t i = 0; i < values.size(); ++i) values[i] = control(i).convertTo0to1(values[i]);
    return values;
}

void PrismChoir::prepareToPlay(double sampleRate, int)
{
    rate = static_cast<float>(std::max(8000., sampleRate));
    decimation = std::max(1, juce::roundToInt(rate / 12000.f));
    analysisRate = rate / static_cast<float>(decimation);
    inputPole = pole(rate, std::min(3100.f, analysisRate * .28f));
    onsetFast = pole(rate, 128.f);
    onsetSlow = pole(rate, 8.f);
    pitchPole = pole(rate, 11.f);
    breathHigh = pole(rate, 4400.f);
    breathLow = pole(rate, 1200.f);
    reset();
}

void PrismChoir::reset()
{
    detectors = {};
    voices = {};
    chroma = {};
    air = {};
    peakFast = peakSlow = 0;
    decimationPhase = write = filled = hop = colorClock = 0;
    randomState = 0x9a2514b3u;
    for (auto& value : smooth) value.reset(rate, .035);
    fresh = true;
    bypassed = false;
    writeScene();
}

void PrismChoir::collectSpectrum(const Detector& detector, int maxBin, bool add)
{
    float energy = 0;
    auto read = write;
    for (int i = 0; i < windowSize; ++i)
    {
        const auto sample = detector.samples[static_cast<size_t>(read)] * window[static_cast<size_t>(i)];
        fftInput[static_cast<size_t>(i)] = {sample, 0};
        energy += sample * sample;
        if (++read == windowSize) read = 0;
    }
    if (energy < 1e-8f) return;
    std::fill(fftInput.begin() + windowSize, fftInput.end(), juce::dsp::Complex<float>{});
    fft.perform(fftInput.data(), fftOutput.data(), false);
    for (int k = 2; k <= maxBin + 1; ++k)
    {
        const auto index = static_cast<size_t>(k);
        const auto power = std::norm(fftOutput[index]);
        spectrum[index] = add ? spectrum[index] + power : power;
    }
}

size_t PrismChoir::peaks(std::array<Peak, maxPeaks>& found, int maxBin, float binHz, float selectivity) const
{
    float highest = 0, average = 0;
    for (int bin = 3; bin <= maxBin; ++bin)
    {
        const auto power = spectrum[static_cast<size_t>(bin)];
        highest = std::max(highest, power);
        average += power;
    }
    if (highest * amplitudeScale * amplitudeScale < 1.2e-7f) return 0;
    const auto threshold = std::max(highest * std::lerp(.0018f, .0125f, selectivity),
                                    average * 6.5f / static_cast<float>(maxBin - 2));

    size_t count = 0;
    for (int bin = 3; bin <= maxBin; ++bin)
    {
        const auto index = static_cast<size_t>(bin);
        const auto lower = spectrum[index - 1], middle = spectrum[index], upper = spectrum[index + 1];
        if (middle < threshold || middle <= lower || middle < upper) continue;
        const auto l = std::log(std::max(lower, 1e-16f));
        const auto m = std::log(middle);
        const auto u = std::log(std::max(upper, 1e-16f));
        const auto offset = std::clamp(.5f * (l - u) / std::min(-1e-6f, l - 2.f * m + u), -.5f, .5f);
        const auto hz = (static_cast<float>(bin) + offset) * binHz;
        if (hz < 68.f) continue;
        const Peak peak {hz, std::sqrt(middle) * amplitudeScale};
        if (count < found.size()) found[count++] = peak;
        else
        {
            auto lowest = std::min_element(found.begin(), found.end(),
                [](auto a, auto b) { return a.amplitude < b.amplitude; });
            if (peak.amplitude > lowest->amplitude) *lowest = peak;
        }
    }
    return count;
}

size_t PrismChoir::pitches(const std::array<Peak, maxPeaks>& found, size_t peakCount,
                           std::array<Pitch, voiceCount>& selected, float selectivity) const
{
    std::array<Pitch, maxPeaks> candidates {};
    size_t candidateCount = 0;
    for (size_t i = 0; i < peakCount; ++i)
    {
        const auto peak = found[i];
        if (peak.hz > 1150.f) continue;
        const auto note = juce::roundToInt(69.f + 12.f * std::log2(peak.hz / 440.f));
        float score = peak.amplitude;
        for (size_t other = 0; other < peakCount; ++other)
        {
            if (i == other) continue;
            const auto ratio = found[other].hz / peak.hz;
            const auto multiple = juce::roundToInt(ratio);
            if (multiple >= 2 && multiple <= 6 &&
                std::abs(found[other].hz - peak.hz * static_cast<float>(multiple)) < std::max(4.f, found[other].hz * .012f))
                score += .70f * found[other].amplitude / std::sqrt(static_cast<float>(multiple));
        }
        candidates[candidateCount++] = {peak.hz, peak.amplitude, score, note};
    }
    std::sort(candidates.begin(), candidates.begin() + candidateCount,
              [](auto a, auto b) { return a.score > b.score; });
    const auto relative = std::lerp(.14f, .46f, selectivity);
    const auto limit = static_cast<size_t>(std::clamp(juce::roundToInt(6.f - 3.f * selectivity), 3, 6));
    const auto threshold = candidateCount > 0 ? relative * candidates[0].score : 0.f;
    size_t count = 0;
    for (size_t j = 0; j < candidateCount && count < limit; ++j)
    {
        const auto candidate = candidates[j];
        if (candidate.score < threshold) break;
        bool explained = false;
        for (size_t i = 0; i < count; ++i)
        {
            const auto fundamental = selected[i];
            const auto ratio = candidate.hz / fundamental.hz;
            const auto multiple = juce::roundToInt(ratio);
            const auto harmonic = multiple >= 2 && multiple <= 7 &&
                                  std::abs(ratio - static_cast<float>(multiple)) < .025f * static_cast<float>(multiple);
            if (candidate.note == fundamental.note || (harmonic && candidate.amplitude < fundamental.amplitude * .92f))
            {
                explained = true;
                break;
            }
        }
        if (!explained) selected[count++] = candidate;
    }
    return count;
}

void PrismChoir::track(const std::array<Pitch, voiceCount>& selected, size_t count, float pull)
{
    for (auto& note : chroma) note *= .88f;
    for (auto& voice : voices) { voice.matched = false; voice.targetLevel = 0; }
    for (size_t i = 0; i < count; ++i)
    {
        const auto& pitch = selected[i];
        auto& notePower = chroma[static_cast<size_t>(pitch.note % 12)];
        notePower = std::min(1.f, notePower + .55f * pitch.amplitude);
        auto voice = std::find_if(voices.begin(), voices.end(), [&](const auto& v) {
            return !v.matched && v.note == pitch.note;
        });
        if (voice == voices.end())
            voice = std::find_if(voices.begin(), voices.end(), [](const auto& v) { return !v.matched && v.level < .0015f; });
        if (voice == voices.end()) continue;

        if (voice->note != pitch.note)
        {
            const auto phase = static_cast<float>(voice - voices.begin()) * .139f;
            *voice = {};
            voice->note = pitch.note;
            voice->frequency = pitch.hz;
            voice->phase = {phase, phase + .13f, phase + .28f};
            voice->motion = phase;
        }
        voice->matched = true;
        voice->targetFrequency = std::lerp(pitch.hz, tempered(static_cast<float>(pitch.note)), pull * .88f);
        const auto prominence = 1.f + pull * notePower * .42f;
        voice->targetLevel = std::min(.38f, pitch.amplitude * 1.65f * prominence);
    }
}

void PrismChoir::analyse(float selectivity, float pull)
{
    const auto binHz = analysisRate / static_cast<float>(fftSize);
    const auto maxBin = std::clamp(static_cast<int>(3200.f / binHz), 8, fftSize / 2 - 2);
    std::fill(spectrum.begin(), spectrum.begin() + maxBin + 2, 0.f);
    collectSpectrum(detectors[0], maxBin, false);
    collectSpectrum(detectors[1], maxBin, true);
    std::array<Peak, maxPeaks> found {};
    const auto number = peaks(found, maxBin, binHz, selectivity);
    std::array<Pitch, voiceCount> selected {};
    const auto count = pitches(found, number, selected, selectivity);
    track(selected, count, pull);
    writeScene();
}

void PrismChoir::updateColor(float position, float attack, float release)
{
    // Morph from rounded U through O, A and E to a forward I.
    constexpr std::array first {300.f, 405.f, 790.f, 490.f, 290.f};
    constexpr std::array second {820.f, 940.f, 1240.f, 1850.f, 2350.f};
    constexpr std::array third {2240.f, 2520.f, 2770.f, 2640.f, 3110.f};
    const auto shape = position * 4.f;
    const auto i = std::min<size_t>(3, static_cast<size_t>(shape));
    const auto fraction = shape - static_cast<float>(i);
    const auto f1 = std::lerp(first[i], first[i + 1], fraction);
    const auto f2 = std::lerp(second[i], second[i + 1], fraction);
    const auto f3 = std::lerp(third[i], third[i + 1], fraction);
    attackPole = pole(rate, 1.f / (turn * std::lerp(.019f, .19f, attack)));
    releasePole = pole(rate, 1.f / (turn * std::lerp(.045f, .25f, release)));
    for (auto& voice : voices)
    {
        if (voice.note < 0) continue;
        float total = 0;
        for (size_t h = 0; h < voice.harmonics.size(); ++h)
        {
            const auto multiple = static_cast<float>(h + 1);
            const auto hz = voice.frequency * multiple;
            const auto shelf = std::clamp((rate * .46f - hz) / (rate * .06f), 0.f, 1.f);
            const auto formant = .74f * response(hz, f1, 135.f) + .39f * response(hz, f2, 190.f)
                               + .17f * response(hz, f3, 270.f);
            voice.harmonics[h] = shelf * (.31f + formant + (h == 0 ? .28f : 0.f)) / std::pow(multiple, 1.30f);
            total += voice.harmonics[h];
        }
        if (total > 0)
            for (auto& h : voice.harmonics) h /= total;
    }
}

float PrismChoir::sine(float phase) const
{
    const auto position = phase * static_cast<float>(tableSize);
    const auto integral = static_cast<size_t>(position);
    const auto a = integral & (tableSize - 1);
    return std::lerp(wavetable[a], wavetable[a + 1], position - static_cast<float>(integral));
}

float PrismChoir::noise(Breath& section)
{
    randomState ^= randomState << 13;
    randomState ^= randomState >> 17;
    randomState ^= randomState << 5;
    const auto white = static_cast<float>(randomState >> 8) * (2.f / 16777216.f) - 1.f;
    section.high += breathHigh * (white - section.high);
    section.low += breathLow * (section.high - section.low);
    return section.high - section.low;
}

std::array<float, 2> PrismChoir::sing(float spread, float wander, float airAmount)
{
    float left = 0, right = 0, energy = 0;
    for (size_t index = 0; index < voices.size(); ++index)
    {
        auto& voice = voices[index];
        if (voice.note < 0) continue;
        voice.level += (voice.targetLevel > voice.level ? attackPole : releasePole) * (voice.targetLevel - voice.level);
        if (voice.targetLevel == 0 && voice.level < 1.e-5f) { voice = {}; continue; }
        voice.frequency += pitchPole * (voice.targetFrequency - voice.frequency);
        voice.motion += (.28f + .073f * static_cast<float>(index)) / rate;
        if (voice.motion >= 1.f) voice.motion -= 1.f;
        const auto flutter = wander * (.0037f * sine(voice.motion) + .00065f * sine(voice.motion * 7.f));
        const auto fundamental = (1.f + flutter) * voice.frequency / rate;
        const auto detune = spread * (.0032f + .0004f * static_cast<float>(index));
        const std::array phaseStep {fundamental, fundamental * (1.f - detune), fundamental * (1.f + detune)};
        for (size_t j = 0; j < voice.phase.size(); ++j)
        {
            voice.phase[j] += phaseStep[j];
            if (voice.phase[j] >= 1.f) voice.phase[j] -= 1.f;
        }
        std::array<float, 3> ensemble {};
        for (size_t h = 0; h < voice.harmonics.size(); ++h)
        {
            const auto partial = static_cast<float>(h + 1);
            const auto weight = voice.harmonics[h];
            for (size_t j = 0; j < ensemble.size(); ++j) ensemble[j] += weight * sine(voice.phase[j] * partial);
        }
        const auto centre = ensemble[0] * voice.level;
        const auto outer = voice.level * spread * .65f;
        const auto side = .5f * (ensemble[1] - ensemble[2]);
        const auto body = std::lerp(centre, voice.level * .5f * (ensemble[1] + ensemble[2]), spread * .55f);
        const auto pan = (static_cast<float>(index % 3) - 1.f) * spread * .22f;
        left += body * (1.f - pan) + outer * side;
        right += body * (1.f + pan) - outer * side;
        energy += voice.level;
    }
    const auto airLevel = std::min(energy, .55f) * .17f * airAmount;
    const auto centreAir = noise(air[0]) * airLevel;
    const auto sideAir = noise(air[1]) * airLevel * spread * .6f;
    left += centreAir + sideAir;
    right += centreAir - sideAir;
    return {left / (1.f + .55f * std::abs(left)), right / (1.f + .55f * std::abs(right))};
}

void PrismChoir::writeScene()
{
    float total = 0;
    for (size_t i = 0; i < voices.size(); ++i)
    {
        visualFrequency[i].store(voices[i].frequency, std::memory_order_relaxed);
        visualLevel[i].store(voices[i].level, std::memory_order_relaxed);
        total += voices[i].level;
    }
    for (size_t i = 0; i < chroma.size(); ++i) visualChroma[i].store(chroma[i], std::memory_order_relaxed);
    visualPresence.store(std::min(1.f, total), std::memory_order_release);
}

PrismChoir::Scene PrismChoir::scene() const
{
    Scene result;
    result.presence = visualPresence.load(std::memory_order_acquire);
    for (size_t i = 0; i < voices.size(); ++i)
        result.voices[i] = {visualFrequency[i].load(std::memory_order_relaxed), visualLevel[i].load(std::memory_order_relaxed)};
    for (size_t i = 0; i < chroma.size(); ++i) result.chroma[i] = visualChroma[i].load(std::memory_order_relaxed);
    return result;
}

void PrismChoir::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    if (audio.getNumChannels() == 0 || audio.getNumSamples() == 0) return;
    const juce::ScopedNoDenormals noDenormals;
    if (bypassed) reset();
    const auto values = audition.playback(*this);
    for (size_t i = 0; i < smooth.size(); ++i)
    {
        const auto value = values.get(parameters[i]);
        const auto target = i == output ? juce::Decibels::decibelsToGain(value) : value * .01f;
        if (fresh) smooth[i].setCurrentAndTargetValue(target);
        else smooth[i].setTargetValue(target);
    }
    fresh = false;

    StereoBlock block(audio, getTotalNumInputChannels() > 1);
    for (int sample = 0; sample < audio.getNumSamples(); ++sample)
    {
        auto input = block.input(sample);
        for (auto& value : input)
            if (!std::isfinite(value)) value = 0.f;
        const std::array channels {.5f * (input[0] + input[1]), .5f * (input[0] - input[1])};
        for (size_t i = 0; i < detectors.size(); ++i)
        {
            auto& detector = detectors[i];
            detector.low += inputPole * (std::clamp(channels[i], -8.f, 8.f) - detector.low);
            detector.filtered += inputPole * (detector.low - detector.filtered);
        }
        Sound setting {};
        for (size_t i = 0; i < setting.size(); ++i) setting[i] = smooth[i].getNextValue();
        if (++decimationPhase >= decimation)
        {
            decimationPhase = 0;
            for (auto& detector : detectors) detector.samples[static_cast<size_t>(write)] = detector.filtered;
            if (++write == windowSize) write = 0;
            if (filled < windowSize) ++filled;
            if (++hop >= hopSize && filled == windowSize)
            {
                hop = 0;
                analyse(setting[focus], setting[gravity]);
            }
        }
        if (++colorClock >= 64) { colorClock = 0; updateColor(setting[vowel], setting[bloom], setting[sustain]); }
        const auto loudness = std::min(4.f, std::max(std::abs(input[0]), std::abs(input[1])));
        peakFast += onsetFast * (loudness - peakFast);
        peakSlow += onsetSlow * (loudness - peakSlow);
        const auto edge = std::clamp((peakFast - peakSlow) / (peakFast + .002f) - .33f, 0.f, .65f);
        const auto choir = sing(setting[width], setting[drift], setting[breath]);
        const auto dry = std::clamp(1.f - setting[mix] + .52f * edge * setting[mix], 0.f, 1.f);
        const auto wet = setting[mix] * setting[output] * (1.f - .4f * edge);
        block.output(sample, input[0] * dry + choir[0] * wet, input[1] * dry + choir[1] * wet);
    }
}

void PrismChoir::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    if (!bypassed)
    {
        reset();
        bypassed = true;
    }
    if (getTotalNumInputChannels() == 1 && audio.getNumChannels() > 1)
        audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
}
}
