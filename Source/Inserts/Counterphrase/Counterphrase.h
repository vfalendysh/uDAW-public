#pragma once

#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/Ui/PluginGraph.h"

namespace studio
{
class Counterphrase : public ParameterEffect
{
public:
    static constexpr auto id = "udaw.counterphrase";
    static juce::PluginDescription description() { return describe(id, "Counterphrase", 339); }
    void fillInPluginDescription(juce::PluginDescription& info) const override { info = description(); }
    const juce::String getName() const override { return tr("Counterphrase"); }
    double getTailLengthSeconds() const override { return 12; }

    Counterphrase()
    {
        voice = options("voice", "Reply voice", {"Reverse", "Low octave", "High fifth", "Stereo canon"});
        timing = options("timing", "Reply timing", {"In the gap", "Next beat"});
        silence = amount("gap", "Wait for silence", 70, maxGapMs, 1, 170, "ms");
        sensitivity = amount("threshold", "Input threshold", -72, -12, 1, -40, "dB");
        phraseLength = amount("history", "Maximum phrase", 0.25f, maxPhraseSeconds, 0.05f, 2.5f, "s");
        level = amount("level", "Reply level", 0, 100, 1, 45, "%");
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto display = std::make_unique<PluginGraph>("Phrase and reply", [this](const auto& plot) {
            for (size_t bin = 0; bin < peaks.size(); ++bin)
            {
                const auto x = (static_cast<float>(bin) + 0.5f) / peaks.size();
                const auto value = peaks[bin].load(std::memory_order_relaxed);
                plot.bar(x, std::sqrt(value), accent.withAlpha(0.58f));
            }
            const auto progress = replyProgress.load(std::memory_order_relaxed);
            if (progress >= 0)
                plot.marker(progress, 0.85f, juce::Colour(0xfff8b36c));
        });
        auto* editor = new EffectEditor(*this, "Counterphrase",
            "Play a phrase, then leave space for a reply. Playing again fades the reply out.",
            nullptr, {}, std::move(display));
        editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
        editor->setChoiceIcon(*voice, drawVoiceIcon);
        editor->setChoiceIcon(*timing, drawTimingIcon);
        return addEffectPresets(editor, *this, "Counterphrase presets", factory, factoryGroups, audition);
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        const auto phraseFrames = static_cast<int>(std::ceil(rate * maxPhraseSeconds));
        const auto gapFrames = static_cast<int>(std::ceil(rate * maxGapMs * 0.001));
        for (auto& buffer : phrases)
            buffer.setSize(2, std::max(2, phraseFrames + gapFrames));
        release = static_cast<float>(std::exp(-1.0 / (0.009 * rate)));
        crossfade = static_cast<float>(1 - std::exp(-1.0 / (0.008 * rate)));
        reset();
    }

    void reset() override
    {
        recordBank = 0;
        replyBank = 1;
        recorded = lastSound = quiet = replyLength = replyStart = wait = 0;
        replyFrame = 0;
        envelope = wet = peak = 0;
        listening = answering = false;
        clearDisplay();
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const auto capacity = phrases[0].getNumSamples();
        if (capacity < 2) return;
        const auto values = audition.playback(*this);
        const auto history = std::clamp(juce::roundToInt(values.get(phraseLength) * rate), 2, capacity);
        const auto gap = juce::roundToInt(values.get(silence) * rate * 0.001);
        const auto minimum = juce::roundToInt(rate * 0.04);
        const auto threshold = juce::Decibels::decibelsToGain(values.get(sensitivity));
        const auto mix = values.get(level) * 0.01f;
        const auto style = values.get(voice);
        const auto fade = std::max(1.0, rate * 0.012);
        const auto canonDelay = rate * 0.115;
        const auto [beat, step] = clock(values.get(timing));
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        auto& progress = replyProgress;
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto magnitude = std::max(std::abs(left[i]), std::abs(right[i]));
            envelope = std::max(magnitude, envelope * release);
            const auto audible = envelope >= threshold * (listening ? 0.72f : 1.0f);
            if (audible && !listening)
            {
                listening = true;
                answering = false;
                recorded = lastSound = quiet = 0;
                peak = 0;
                clearDisplay();
            }
            if (listening)
            {
                auto& buffer = phrases[static_cast<size_t>(recordBank)];
                const auto destination = static_cast<int>(recorded % capacity);
                buffer.setSample(0, destination, left[i]);
                buffer.setSample(1, destination, right[i]);
                ++recorded;
                if (audible)
                {
                    quiet = 0;
                    lastSound = recorded;
                    addPeak(magnitude, history);
                }
                else if (++quiet >= gap)
                {
                    finishPhrase(capacity, history, minimum, beat + i * step, step);
                }
            }

            const auto playing = answering && wait == 0;
            if (answering && wait > 0) --wait;
            wet += crossfade * ((playing ? mix : 0.0f) - wet);
            if (replyLength > 1 && (playing || wet > 0.0001f))
            {
                const auto& reply = phrases[static_cast<size_t>(replyBank)];
                const auto sample = [&](int channel, double frame) {
                    if (frame < 0 || frame >= replyLength) return 0.0f;
                    const auto edge = std::min({1.0, frame / fade, (replyLength - frame) / fade});
                    const auto offset = static_cast<int>(frame);
                    const auto a = (replyStart + offset) % capacity;
                    const auto b = (replyStart + std::min(offset + 1, replyLength - 1)) % capacity;
                    return static_cast<float>(edge) * std::lerp(reply.getSample(channel, a), reply.getSample(channel, b),
                                                                static_cast<float>(frame - offset));
                };
                const auto position = style == 0 ? replyLength - 1 - replyFrame :
                    replyFrame * (style == 1 ? 0.5 : style == 2 ? 1.498307 : 1.0);
                left[i] += wet * sample(0, position);
                right[i] += wet * sample(1, style == 3 ? position - canonDelay : position);
                const auto isFinished = style == 0 ? position < 0 :
                    position >= replyLength + (style == 3 ? canonDelay : 0);
                if (isFinished) answering = false;
                ++replyFrame;
            }
        }
        progress.store(answering && wait == 0 && replyLength > 0
            ? std::clamp(static_cast<float>(replyFrame / replyLength), 0.0f, 1.0f) : -1.0f,
            std::memory_order_relaxed);
    }

private:
    static void drawVoiceIcon(juce::Graphics& g, int choice)
    {
        if (choice == 0)
        {
            juce::Path arrow;
            arrow.startNewSubPath(8, 6);
            arrow.lineTo(8, 1);
            arrow.quadraticTo(8, -4, 3, -4);
            arrow.lineTo(-8, -4);
            arrow.startNewSubPath(-3, -9);
            arrow.lineTo(-8, -4);
            arrow.lineTo(-3, 1);
            g.strokePath(arrow, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else if (choice == 3)
        {
            juce::Path voices;
            for (const auto& [x, y] : {juce::Point<float>(-9.f, -4.f), juce::Point<float>(-5.f, 4.f)})
            {
                voices.startNewSubPath(x, y);
                voices.cubicTo(x + 3, y - 7, x + 7, y + 7, x + 14, y);
            }
            g.strokePath(voices, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else
        {
            const bool higher = choice == 2;
            const float tip = higher ? -8.f : 8.f;
            g.drawArrow(juce::Line<float>(-5.f, -tip, -5.f, tip), 1.5f, 6.f, 5.f);
            g.fillEllipse(1.f, -2.f, 6.f, 4.f);
            g.fillEllipse(4.f, higher ? -8.f : 6.f, 6.f, 4.f);
        }
    }

    static void drawTimingIcon(juce::Graphics& g, int choice)
    {
        juce::Path timingMark;
        if (choice == 0)
        {
            timingMark.startNewSubPath(-10, 0);
            timingMark.lineTo(-7, -5);
            timingMark.lineTo(-4, 0);
            timingMark.startNewSubPath(4, 0);
            timingMark.lineTo(7, 5);
            timingMark.lineTo(10, 0);
        }
        else
        {
            timingMark.startNewSubPath(-8, 8);
            timingMark.lineTo(-4, -8);
            timingMark.lineTo(4, -8);
            timingMark.lineTo(8, 8);
            timingMark.closeSubPath();
            timingMark.startNewSubPath(-1, 4);
            timingMark.lineTo(6, -5);
        }
        g.strokePath(timingMark, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    static constexpr std::array factoryGroups {"In the gap", "On the beat"};
    static constexpr std::array factory {
        FactoryEffectPreset<6>{"Backwards Answer", 0, {0, 0, 170, -40, 2.5f, 45}},
        FactoryEffectPreset<6>{"Bass Aside", 0, {1, 0, 240, -44, 1.7f, 38}},
        FactoryEffectPreset<6>{"Fifth on Four", 1, {2, 1, 120, -38, 3.2f, 50}},
        FactoryEffectPreset<6>{"Parallel Reply", 1, {3, 1, 95, -42, 2, 48}},
        FactoryEffectPreset<6>{"Reverse Pickup", 0, {0, 0, 85, -36, .45f, 46}},
        FactoryEffectPreset<6>{"Slow Reveal", 0, {0, 0, 420, -46, 3.6f, 33}},
        FactoryEffectPreset<6>{"Low Whisper", 0, {1, 0, 200, -58, .85f, 30}},
        FactoryEffectPreset<6>{"Quick Fifth", 0, {2, 0, 80, -34, .65f, 52}},
        FactoryEffectPreset<6>{"Wide Aside", 0, {3, 0, 150, -42, 1.3f, 40}},
        FactoryEffectPreset<6>{"Long Conversation", 0, {3, 0, 540, -48, 4.f, 35}},
        FactoryEffectPreset<6>{"Reverse Downbeat", 1, {0, 1, 155, -39, 1.5f, 54}},
        FactoryEffectPreset<6>{"Quiet Turnaround", 1, {0, 1, 270, -52, 2.75f, 26}},
        FactoryEffectPreset<6>{"Bass on Cue", 1, {1, 1, 100, -32, .55f, 55}},
        FactoryEffectPreset<6>{"Soft Low Answer", 1, {1, 1, 310, -52, 2.2f, 34}},
        FactoryEffectPreset<6>{"Fifth Pickup", 1, {2, 1, 90, -40, .85f, 42}},
        FactoryEffectPreset<6>{"Wide Downbeat", 1, {3, 1, 130, -36, 1.1f, 57}}
    };
    EffectPresetAudition<6> audition;
    static constexpr float maxGapMs = 650, maxPhraseSeconds = 4;

    std::pair<double, double> clock(int replyTiming) const
    {
        if (replyTiming != 0)
            if (const auto* head = getPlayHead())
                if (const auto position = head->getPosition(); position && position->getIsPlaying())
                    if (const auto beat = position->getPpqPosition())
                        return {*beat, std::clamp(position->getBpm().orFallback(120.0), 20.0, 400.0) / (60 * rate)};
        return {0, 0};
    }

    void finishPhrase(int capacity, int history, int minimum, double beat, double step)
    {
        listening = false;
        const auto end = lastSound;
        const auto start = std::max({int64_t{0}, recorded - capacity, end - history});
        if (end - start < minimum) return;
        std::swap(recordBank, replyBank);
        replyLength = static_cast<int>(end - start);
        replyStart = static_cast<int>(start % capacity);
        replyFrame = 0;
        wait = step > 0 ? juce::roundToInt((std::ceil(beat - 1e-7) - beat) / step) : 0;
        answering = true;
    }

    void addPeak(float value, int history)
    {
        const auto bins = static_cast<int>(peaks.size());
        const auto stride = std::max(1, history / bins);
        const auto bin = static_cast<size_t>(((recorded - 1) / stride) % bins);
        if ((recorded - 1) % stride == 0) peak = 0;
        peak = std::max(peak, std::min(value, 1.0f));
        peaks[bin].store(peak, std::memory_order_relaxed);
    }

    void clearDisplay()
    {
        for (auto& value : peaks) value.store(0, std::memory_order_relaxed);
        replyProgress.store(-1, std::memory_order_relaxed);
    }

    juce::AudioParameterChoice *voice, *timing;
    juce::AudioParameterFloat *silence, *sensitivity, *phraseLength, *level;
    std::array<juce::AudioBuffer<float>, 2> phrases;
    std::array<std::atomic<float>, 64> peaks {};
    std::atomic<float> replyProgress {-1};
    double rate = 48000, replyFrame = 0;
    int64_t recorded = 0, lastSound = 0;
    int recordBank = 0, replyBank = 1, quiet = 0, replyLength = 0, replyStart = 0, wait = 0;
    float envelope = 0, wet = 0, release = 0, crossfade = 0, peak = 0;
    bool listening = false, answering = false;
};
}
