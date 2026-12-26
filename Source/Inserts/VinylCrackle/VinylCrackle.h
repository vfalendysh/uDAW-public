#pragma once

#include "../../Shared/Dsp/SpatialEffect.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class VinylCrackle : public SpatialEffect
{
public:
    VinylCrackle()
    {
        density = amount("density", "Crackle density", 0, 80, 1, 17, "pops/s");
        level = amount("pop-level", "Pop level", -60, -12, 0.1f, -28, "dB");
        tone = amount("tone", "Crackle tone", 700, 10000, 1, 5200, "Hz", 0.55f);
        surface = amount("surface", "Surface noise", 0, 100, 1, 10, "%");
    }

    const juce::String getName() const override { return "Vinyl Crackle"; }

    void fillInPluginDescription(juce::PluginDescription& info) const override
    {
        info = describe("udaw.vinyl-crackle", "Vinyl Crackle", 354);
    }

    double getTailLengthSeconds() const override { return 0; }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto graph = std::make_unique<PluginGraph>("Surface noise", [this](const PluginGraph::Plot& plot) {
            const auto position = tracePosition.load(std::memory_order_acquire);
            auto bounds = plot.area;
            const auto turntable = bounds.removeFromLeft(std::floor(std::min(bounds.getWidth() * .54f,
                                                                             bounds.getHeight() * deckWidth / deckHeight)));
            // At one step per 12 ms, 150 steps make a turn at 33 1/3 RPM.
            const auto phase = platterStep.load(std::memory_order_relaxed);
            const auto rotation = juce::MathConstants<float>::twoPi * static_cast<float>(phase) / stepsPerTurn;
            auto& g = plot.graphics;
            paintTurntable(g, turntable, rotation);
            bounds.removeFromLeft(SettingsPanel::padding);
            g.setColour(reverbLab::glass.darker(.35f));
            g.fillRoundedRectangle(bounds, 9.f);
            g.setColour(reverbLab::mint.withAlpha(.29f));
            g.drawRoundedRectangle(bounds.reduced(.5f), 9.f, 1.f);
            // Leave the full gutter between the visible frame and grid strokes.
            const PluginGraph::Plot noise {g, bounds.reduced(SettingsPanel::padding + 2.f)};
            if (noise.area.isEmpty()) return;
            noise.drawGrid(reverbLab::mint.withAlpha(.18f));
            const PluginGraph::Plot bars {g, noise.area.reduced(1.f, 0.f)};
            for (size_t i = 0; i < trace.size(); ++i)
                bars.bar(static_cast<float>(i) / (trace.size() - 1),
                         trace[(position + i) % trace.size()].load(std::memory_order_relaxed),
                         reverbLab::mint.withAlpha(.82f), 2.f);
        });
        graph->setGridVisible(false);
        auto* editor = new EffectEditor(*this, "Vinyl Crackle", "Add record pops and surface noise.", nullptr, {}, std::move(graph));
        editor->useSpaceControlLayout(instrumentPanel::PresetPosition::controlRow);
        return addEffectPresets(editor, *this, "Vinyl Crackle presets", factory, groups, audition);
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = std::isfinite(sampleRate) && sampleRate >= 1000 ? sampleRate : 0;
        if (rate == 0) return;
        traceInterval = std::max(1, juce::roundToInt(rate * .012));
        signalHold = juce::roundToInt(rate * .05);
        popFall = static_cast<float>(std::exp(-1.0 / (rate * .00064)));
        thumpFall = static_cast<float>(std::exp(-1.0 / (rate * .0022)));
        dcPole = pole(rate, 170);
        dustBodyPole = pole(rate, 740);
        bearingPole = pole(rate, 78);
        rotationStep = 1.0 / (1.8 * rate);
        popGain.reset(rate, 0.015);
        surfaceGain.reset(rate, 0.015);
        activityGain.reset(rate, 0.012);
        reset();
    }

    void reset() override
    {
        for (auto& value : trace) value.store(0, std::memory_order_relaxed);
        tracePosition.store(0, std::memory_order_relaxed);
        platterStep.store(0, std::memory_order_relaxed);
        platterSamples = 0;
        groovePosition = 0.0;
        bearing = 0.f;
        signalRemaining = 0;
        traceSamples = 0;
        tracePeak = 0;
        pops.setSeed(0x061fb483);
        dust.setSeed(0x023a1d7b);
        untilNextPop = nextInterval();
        channels = {};
        popGain.setCurrentAndTargetValue(popAmplitude(level->get()));
        surfaceGain.setCurrentAndTargetValue(surfaceAmplitude(surface->get()));
        activityGain.setCurrentAndTargetValue(0);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        StereoBlock stereo(audio, getTotalNumInputChannels() > 1);
        if (!stereo.left || rate == 0) return;

        const auto controls = audition.playback(*this);
        const auto popDensity = controls.get(density);
        const auto eventsPerFrame = popDensity / rate;
        const auto scratch = .16f * std::clamp((popDensity - 10.f) / 45.f, 0.f, 1.f);
        const auto tonePole = pole(rate, controls.get(tone));
        const auto* head = getPlayHead();
        const auto position = head ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
        const bool stopped = !isNonRealtime() && position && !position->getIsPlaying() && !position->getIsRecording();
        popGain.setTargetValue(popAmplitude(controls.get(level)));
        surfaceGain.setTargetValue(surfaceAmplitude(controls.get(surface)));
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto input = stereo.input(i);
            if (stopped) signalRemaining = 0;
            else if (std::max(std::abs(input[0]), std::abs(input[1])) > signalThreshold) signalRemaining = signalHold;
            else if (signalRemaining > 0) --signalRemaining;
            const bool active = signalRemaining > 0;
            if (active)
            {
                untilNextPop -= eventsPerFrame;
                if (untilNextPop <= 0)
                {
                    addPop();
                    untilNextPop += nextInterval();
                }
                groovePosition += rotationStep;
                if (groovePosition >= 1.0)
                {
                    groovePosition -= 1.0;
                    if (scratch > 0.f) addPop(scratch, true);
                }
                if (++platterSamples == traceInterval)
                {
                    const auto phase = platterStep.load(std::memory_order_relaxed);
                    platterStep.store((phase + 1) % stepsPerTurn, std::memory_order_relaxed);
                    platterSamples = 0;
                }
            }

            activityGain.setTargetValue(active ? 1.f : 0.f);
            const bool wasAudible = activityGain.getCurrentValue() > 0.f;
            const auto gain = activityGain.getNextValue();
            const auto popLevel = popGain.getNextValue();
            const auto surfaceLevel = surfaceGain.getNextValue();
            if (gain > 0.f)
            {
                std::array<float, 2> output;
                const auto grooveNoise = bipolar(dust);
                bearing += bearingPole * (grooveNoise - bearing);
                const auto flutter = .87f + .26f * static_cast<float>(1.0 - std::abs(2.0 * groovePosition - 1.0));
                for (size_t side = 0; side < channels.size(); ++side)
                {
                    auto& voice = channels[side];
                    voice.filtered += tonePole * (voice.pulse + voice.thump - voice.filtered);
                    voice.pulse *= popFall;
                    voice.thump *= thumpFall;
                    voice.baseline += dcPole * (voice.filtered - voice.baseline);
                    const auto speck = .65f * grooveNoise + .35f * bipolar(dust);
                    voice.dust += tonePole * (speck - voice.dust);
                    voice.dustBody += dustBodyPole * (voice.dust - voice.dustBody);
                    const auto surfaceNoise = flutter * (.64f * voice.dust + .36f * voice.dustBody) + .34f * bearing;
                    const auto noise = gain * (popLevel * (voice.filtered - voice.baseline) + surfaceLevel * surfaceNoise);
                    tracePeak = std::max(tracePeak, std::abs(noise));
                    output[side] = input[side] + noise;
                }
                stereo.output(i, output[0], output[1]);
            }
            else
            {
                if (wasAudible)
                {
                    channels = {};
                    bearing = 0.f;
                }
                if (stereo.right && !stereo.readRight) stereo.right[i] = input[0];
            }
            if (++traceSamples >= traceInterval)
            {
                const auto traceIndex = tracePosition.load(std::memory_order_relaxed);
                trace[traceIndex % trace.size()].store(std::min(1.f, std::sqrt(tracePeak) * 2.8f), std::memory_order_relaxed);
                tracePosition.store(traceIndex + 1, std::memory_order_release);
                traceSamples = 0;
                tracePeak = 0;
            }
        }
    }

private:
    static constexpr float deckWidth = 278.f, deckHeight = 194.f;
    static constexpr float signalThreshold = .0001f; // -80 dBFS
    static constexpr int stepsPerTurn = 150;

    static void paintTurntable(juce::Graphics& g, juce::Rectangle<float> bounds, float rotation)
    {
        using Area = juce::Rectangle<float>;
        using Point = juce::Point<float>;
        g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff35473e), juce::Colour(0xff111d19), bounds));
        g.fillRoundedRectangle(bounds, 9.f);
        g.setColour(reverbLab::mint.withAlpha(.29f));
        g.drawRoundedRectangle(bounds.reduced(.5f), 9.f, 1.f);

        const auto scale = std::min(bounds.getWidth() / deckWidth, bounds.getHeight() / deckHeight);
        const auto deck = bounds.withSizeKeepingCentre(deckWidth * scale, deckHeight * scale);
        const juce::Graphics::ScopedSaveState state(g);
        g.addTransform(juce::AffineTransform::scale(scale).translated(deck.getX(), deck.getY()));

        const Point spindle {100.f, 97.f}, pivot {235.f, 36.f};
        const auto circle = [spindle](float radius) {
            return Area(radius * 2.f, radius * 2.f).withCentre(spindle);
        };
        g.setColour(juce::Colour(0xff69776b));
        g.fillEllipse(circle(83.f));
        const auto record = circle(80.f);
        auto vinyl = juce::ColourGradient(juce::Colour(0xff42564c), record.getTopRight(),
            juce::Colour(0xff121a18), record.getBottomLeft(), false);
        vinyl.addColour(.42, juce::Colour(0xff192521));
        vinyl.addColour(.63, juce::Colour(0xff314038));
        g.setGradientFill(vinyl);
        g.fillEllipse(record);
        g.setColour(reverbLab::mint.withAlpha(.18f));
        for (float radius = 32.f; radius < 80.f; radius += 4.f)
            g.drawEllipse(circle(radius), .65f);

        const auto label = circle(26.f);
        g.setGradientFill(juce::ColourGradient::vertical(reverbLab::amber.brighter(.12f),
                                                        reverbLab::amber.darker(.52f), label));
        g.fillEllipse(label);
        g.setColour(juce::Colour(0xff412d1f));
        g.drawEllipse(circle(23.f), .9f);
        juce::GlyphArrangement lettering;
        lettering.addLineOfText(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)), "uDAW", 0.f, 0.f);
        const auto textCentre = lettering.getBoundingBox(0, lettering.getNumGlyphs(), false).getCentreX();
        constexpr float labelBaselineRadius = 13.f, letterSpacingRadius = 15.f;
        for (const auto labelRotation : {rotation, rotation + juce::MathConstants<float>::pi})
        {
            for (const auto& glyph : lettering)
            {
                const auto glyphCentre = glyph.getBounds().getCentreX();
                const auto angle = labelRotation + (glyphCentre - textCentre) / letterSpacingRadius;
                const auto baseline = spindle.getPointOnCircumference(labelBaselineRadius, angle);
                glyph.draw(g, juce::AffineTransform::translation(-glyphCentre, 0.f)
                                  .rotated(angle).translated(baseline.x, baseline.y));
            }
        }
        g.setColour(juce::Colour(0xffdfd8b3));
        g.fillEllipse(circle(3.f));

        g.setColour(juce::Colour(0xff111b16));
        g.fillEllipse(Area{29.f, 29.f}.withCentre(pivot));
        g.setColour(juce::Colour(0xff829380));
        g.drawEllipse(Area{26.f, 26.f}.withCentre(pivot), 1.3f);
        const Point tip {158.f, 135.f};
        const auto headshell = tip.translated(5.f, -5.f);
        juce::Path arm;
        arm.startNewSubPath(pivot);
        arm.lineTo(tip.translated(18.f, -17.f));
        arm.lineTo(headshell);
        const juce::PathStrokeType tube(4.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour(juce::Colours::black.withAlpha(.57f));
        g.strokePath(arm, tube, juce::AffineTransform::translation(1.5f, 2.f));
        g.setColour(juce::Colour(0xffa6ae93));
        g.strokePath(arm, tube);
        g.setColour(juce::Colour(0xff17231c));
        g.fillEllipse(Area{8.f, 8.f}.withCentre(pivot));
        g.drawLine({headshell, tip}, 7.f);
        g.setColour(reverbLab::amber);
        g.fillEllipse(Area{3.5f, 3.5f}.withCentre(tip));
    }

    static float bipolar(juce::Random& source) { return 2.0f * source.nextFloat() - 1.0f; }

    // Exponential spacing keeps the dust pops irregular as density or sample rate changes.
    double nextInterval() { return -std::log(std::max(0.000001, static_cast<double>(pops.nextFloat()))); }

    void addPop(float scale = 1.f, bool repeatingScratch = false)
    {
        const auto draw = pops.nextFloat();
        const auto strength = scale * (.15f + .85f * draw * draw);
        const auto amplitude = pops.nextBool() ? strength : -strength;
        const auto spread = .34f * bipolar(pops);
        const auto body = repeatingScratch ? .78f : .12f + .52f * pops.nextFloat();
        for (size_t side = 0; side < channels.size(); ++side)
        {
            auto& voice = channels[side];
            const auto strike = amplitude * (.76f + (side == 0 ? -spread : spread));
            voice.pulse = std::clamp(voice.pulse + strike * (1.f - body * .50f), -1.f, 1.f);
            voice.thump = std::clamp(voice.thump + strike * body * .50f, -1.f, 1.f);
        }
    }

    static float popAmplitude(float db) { return juce::Decibels::decibelsToGain(db); }
    static float surfaceAmplitude(float percent) { return 0.012f * 0.01f * percent; }

    static constexpr std::array groups {"Subtle", "Worn", "Special effects"};
    static constexpr std::array factory {
        FactoryEffectPreset<4>{"First Spin", 0, {6, -42, 6800, 4}},
        FactoryEffectPreset<4>{"Room Tone Disc", 0, {5, -39, 3600, 16}},
        FactoryEffectPreset<4>{"Quiet Shelf", 0, {11, -44, 4900, 7}},
        FactoryEffectPreset<4>{"Faded Sleeve", 1, {19, -32, 4100, 24}},
        FactoryEffectPreset<4>{"Flea Market Forty-Five", 1, {28, -27, 2700, 31}},
        FactoryEffectPreset<4>{"Scuffed Groove", 1, {34, -22, 5600, 40}},
        FactoryEffectPreset<4>{"Needle Flecks", 2, {12, -20, 8800, 0}},
        FactoryEffectPreset<4>{"Soft Surface Bed", 2, {0, -48, 2200, 42}},
        FactoryEffectPreset<4>{"Faint Needle Dust", 0, {3, -49, 7500, 3}},
        FactoryEffectPreset<4>{"Rough Pressing", 1, {46, -25, 3500, 53}}
    };
    EffectPresetAudition<std::tuple_size_v<decltype(factory[0].values)>> audition;

    std::array<std::atomic<float>, 96> trace {};
    std::atomic<uint32_t> tracePosition {0};
    std::atomic<int> platterStep {0};
    int traceInterval = 1, traceSamples = 0;
    int platterSamples = 0, signalHold = 0, signalRemaining = 0;
    float tracePeak = 0;

    struct Channel
    {
        float pulse = 0, thump = 0, filtered = 0, baseline = 0, dust = 0, dustBody = 0;
    };
    std::array<Channel, 2> channels {};
    juce::Random pops {0x061fb483}, dust {0x023a1d7b};
    double rate = 0, untilNextPop = 0;
    double groovePosition = 0, rotationStep = 0;
    float popFall = 0, thumpFall = 0, dcPole = 0, dustBodyPole = 0, bearingPole = 0, bearing = 0;
    juce::SmoothedValue<float> popGain, surfaceGain, activityGain;
    juce::AudioParameterFloat *density = nullptr, *level = nullptr, *tone = nullptr, *surface = nullptr;
};
}
