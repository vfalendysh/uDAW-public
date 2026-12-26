#pragma once

#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/Ui/DetectorTimingPanel.h"
#include <juce_dsp/juce_dsp.h>
#include <complex>

namespace studio
{
class InteractiveDynamicEq : public ParameterEffect
{
public:
    static constexpr auto id = "udaw.interactive-dynamic-eq";
    static constexpr size_t bands = 4, legacyControls = bands * 6, controls = legacyControls + 2;
    static constexpr int spectrumFrames = 2048;
    static juce::PluginDescription description() { return describe(id, "Interactive Dynamic EQ", 333); }

    struct Controls
    {
        juce::AudioParameterFloat *frequency, *gain, *quality, *range, *threshold;
        juce::AudioParameterChoice* route;
    };

    InteractiveDynamicEq()
    {
        constexpr std::array initial {100.0f, 450.0f, 1800.0f, 6500.0f};
        for (size_t i = 0; i < settings.size(); ++i)
        {
            auto& band = settings[i];
            const auto prefix = "band-" + juce::String(i + 1);
            const auto number = juce::String(i + 1);
            band.frequency = amount(prefix + "-frequency", trf("Band {0} frequency", {number}), 20, 20000, 1, initial[i], "Hz", 0.35f);
            band.gain = amount(prefix + "-gain", trf("Band {0} gain", {number}), -18, 18, 0.1f, 0, "dB");
            band.quality = amount(prefix + "-q", trf("Band {0} Q", {number}), 0.25f, 12, 0.05f, 1.0f, "", 0.5f);
            band.range = amount(prefix + "-range", trf("Band {0} dynamic range", {number}), -18, 12, 0.1f, 0, "dB");
            band.threshold = amount(prefix + "-threshold", trf("Band {0} threshold", {number}), -72, 0, 0.1f, -25, "dB");
            band.route = options((prefix + "-routing").toRawUTF8(), trf("Band {0} routing", {number}).toRawUTF8(), {"Stereo", "Mid", "Side"});
        }
        detectorAttack = amount("detector-attack", "Detector attack", 0.1f, 200, 0.1f, 8, "ms", .4f);
        detectorRelease = amount("detector-release", "Detector release", 1, 2000, 1, 110, "ms", .45f);
        for (int i = 0; i < spectrumFrames; ++i)
            window[i] = static_cast<float>(0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * i / spectrumFrames));
    }

    void fillInPluginDescription(juce::PluginDescription& output) const override { output = description(); }
    const juce::String getName() const override { return tr("Interactive Dynamic EQ"); }
    double getTailLengthSeconds() const override { return 0.08; }
    void prepareToPlay(double sampleRate, int) override { rate.store(sampleRate, std::memory_order_relaxed); reset(); }
    void reset() override
    {
        resetBands();
        captured = 0;
        for (auto& bin : spectrum) bin.store(0, std::memory_order_relaxed);
    }

    // Keep the original four bands in their exact order, including the routing parameters.
    void getStateInformation(juce::MemoryBlock& data) override
    {
        juce::MemoryOutputStream stream(data, false);
        const auto original = detectorAttack->get() == 8.f && detectorRelease->get() == 110.f;
        stream.writeInt(original ? 1 : 2);
        for (size_t i = 0; i < (original ? legacyControls : controls); ++i)
            stream.writeFloat(getParameters()[static_cast<int>(i)]->getValue());
    }

    void setStateInformation(const void* data, int size) override
    {
        if (!data || size < 4) return;
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        const int version = stream.readInt();
        const auto count = version == 1 ? legacyControls : controls;
        if ((version != 1 && version != 2) ||
            stream.getNumBytesRemaining() != static_cast<int64_t>(count * sizeof(float))) return;
        std::array<float, controls> values {};
        for (size_t i = 0; i < controls; ++i)
        {
            const auto value = i < count ? stream.readFloat()
                                         : getParameters()[static_cast<int>(i)]->getDefaultValue();
            if (!std::isfinite(value)) return;
            values[i] = std::clamp(value, 0.f, 1.f);
        }
        audition.stop();
        for (size_t i = 0; i < controls; ++i)
            getParameters()[static_cast<int>(i)]->setValueNotifyingHost(values[i]);
    }

    Controls& band(size_t i) { return settings[i]; }
    float dynamicGain(size_t i) const { return movement[i].load(std::memory_order_relaxed); }
    void setListening(int i) { listening.store(i, std::memory_order_relaxed); }
    void setAnalyzer(bool active) { analyzer.store(active, std::memory_order_relaxed); }
    float spectrumAt(double frequency) const
    {
        const auto index = static_cast<size_t>(std::clamp(juce::roundToInt(frequency * spectrumFrames / rate.load(std::memory_order_relaxed)),
                                                         1, spectrumFrames / 2));
        return spectrum[index].load(std::memory_order_relaxed);
    }

    double response(double frequency, int route, EffectControlValues sound = {}) const
    {
        const auto sampleRate = rate.load(std::memory_order_relaxed);
        const auto warped = prewarp(std::clamp(frequency, 0.0, sampleRate * 0.499999), sampleRate);
        double result = 1;
        for (size_t i = 0; i < settings.size(); ++i)
        {
            const auto& band = settings[i];
            const auto placement = sound.get(band.route);
            if (placement != 0 && placement != route) continue;
            const auto normalized = warped / bandTuning(sound.get(band.frequency), sampleRate);
            const auto inQuadrature = normalized / sound.get(band.quality);
            const auto equivalent = std::complex<double>(0, inQuadrature) /
                std::complex<double>(1 - normalized * normalized, inQuadrature);
            const auto multiplier = juce::Decibels::decibelsToGain(sound.get(band.gain) + dynamicGain(i)) - 1;
            result *= std::abs(1.0 + static_cast<double>(multiplier) * equivalent);
        }
        return juce::Decibels::gainToDecibels(result, -36.0);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        const auto sampleRate = rate.load(std::memory_order_relaxed);
        const auto solo = isNonRealtime() ? -1 : listening.load(std::memory_order_relaxed);
        const auto sound = audition.playback(*this);
        if (std::exchange(lastListening, solo) != solo) resetBands();
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        if (analyzer.load(std::memory_order_relaxed)) analyze(left, right, audio.getNumSamples());
        const auto responseRate = [sampleRate](float ms) {
            return static_cast<float>(-std::expm1(-1.0 / ((ms / 1000.) * sampleRate)));
        };
        const auto attack = responseRate(sound.get(detectorAttack));
        const auto release = responseRate(sound.get(detectorRelease));
        for (size_t i = 0; i < settings.size(); ++i)
        {
            if (solo >= 0 && solo != static_cast<int>(i)) continue;
            const auto& band = settings[i];
            auto& memory = state[i];
            const auto range = sound.get(band.range);
            const auto base = sound.get(band.gain);
            if (solo < 0 && range == 0 && base == 0)
            {
                if (memory.route >= 0) memory = {};
                movement[i].store(0, std::memory_order_relaxed);
                continue;
            }
            const auto route = sound.get(band.route);
            if (memory.route != route)
            {
                memory = {};
                memory.route = route;
            }
            const auto tune = static_cast<float>(bandTuning(sound.get(band.frequency), sampleRate));
            const auto decay = 1.0f / sound.get(band.quality);
            const auto a = 1.0f / (1.0f + tune * (tune + decay));
            const auto minimum = juce::Decibels::decibelsToGain(sound.get(band.threshold));
            const auto fixed = juce::Decibels::decibelsToGain(base) - 1;
            float applied = 0;
            for (int frame = 0; frame < audio.getNumSamples(); ++frame)
            {
                auto& l = left[frame];
                auto& r = right[frame];
                const auto input = route == 0 ? l : route == 1 ? 0.5f * (l + r) : 0.5f * (l - r);
                const auto first = memory.filters[0].tick(input, tune, a, decay);
                const auto second = route == 0 ? memory.filters[1].tick(r, tune, a, decay) : 0.0f;
                const auto peak = std::max(std::abs(first), std::abs(second));
                memory.envelope += (peak - memory.envelope) * (peak > memory.envelope ? attack : release);
                applied = range * std::clamp((memory.envelope - minimum) / std::max(memory.envelope, 1e-8f), 0.0f, 1.0f);
                if (solo >= 0)
                {
                    l = first;
                    r = route == 0 ? second : route == 2 ? -first : first;
                    continue;
                }
                const auto change = range == 0 ? fixed : juce::Decibels::decibelsToGain(base + applied) - 1;
                l += first * change;
                r += (route == 0 ? second : route == 2 ? -first : first) * change;
            }
            movement[i].store(applied, std::memory_order_relaxed);
        }
    }

    juce::AudioProcessorEditor* createEditor() override;

private:
    static double prewarp(double frequency, double sampleRate)
    {
        return std::tan(juce::MathConstants<double>::pi * frequency / sampleRate);
    }

    friend class InteractiveEqView;
    static double bandTuning(float frequency, double sampleRate)
    {
        return prewarp(std::min<double>(frequency, sampleRate * 0.44), sampleRate);
    }

    void resetBands()
    {
        state = {};
        for (auto& value : movement) value.store(0, std::memory_order_relaxed);
    }

    struct Filter
    {
        float one = 0, two = 0;
        float tick(float sample, float tune, float a, float decay)
        {
            const auto band = a * (one + tune * (sample - two));
            const auto low = two + tune * band;
            one = 2 * band - one;
            two = 2 * low - two;
            return decay * band;
        }
    };
    struct Memory { std::array<Filter, 2> filters {}; float envelope = 0; int route = -1; };

    void analyze(const float* left, const float* right, int frames)
    {
        for (int i = 0; i < frames; ++i)
        {
            const auto weight = window[captured];
            fftInput[0][captured] = left[i] * weight;
            fftInput[1][captured] = right[i] * weight;
            if (++captured != spectrumFrames) continue;
            captured = 0;
            for (auto& input : fftInput) fft.performFrequencyOnlyForwardTransform(input.data(), true);
            for (size_t bin = 0; bin < spectrum.size(); ++bin)
            {
                const auto level = 4.0f * std::max(fftInput[0][bin], fftInput[1][bin]) / spectrumFrames;
                spectrum[bin].store(std::max(level, spectrum[bin].load(std::memory_order_relaxed) * 0.79f), std::memory_order_relaxed);
            }
        }
    }

    juce::AudioParameterFloat *detectorAttack, *detectorRelease;
    EffectPresetAudition<controls> audition;
    std::array<Controls, bands> settings;
    std::array<Memory, bands> state;
    std::array<std::atomic<float>, bands> movement {};
    std::array<std::atomic<float>, spectrumFrames / 2 + 1> spectrum {};
    std::array<float, spectrumFrames> window {};
    std::array<std::array<float, 2 * spectrumFrames>, 2> fftInput {};
    juce::dsp::FFT fft {11};
    std::atomic<double> rate {48000};
    std::atomic<int> listening {-1};
    std::atomic<bool> analyzer {false};
    int captured = 0, lastListening = -1;
};

class InteractiveEqView final : public juce::AudioProcessorEditor
{
    using Controls = instrumentPanel::SpaceControls;
    using Sound = std::array<float, InteractiveDynamicEq::controls>;
    using Draft = PluginParameterDraft<Sound>;
    class Plot final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
    {
    public:
        explicit Plot(InteractiveDynamicEq& processor, Draft& parameters) : effect(processor), draft(parameters)
        {
            setTitle(tr("EQ spectrum"));
            setTooltip(tr("Drag a band to change its frequency and gain."));
            startTimerHz(24);
        }
        ~Plot() override { endGesture(); }

        void paint(juce::Graphics& g) override
        {
            reverbLab::screen(g, getLocalBounds().toFloat());
            const auto area = graph();
            const auto preview = effect.audition.displayValues();
            const EffectControlValues sound {preview ? preview->data() : nullptr};
            for (const auto hz : {20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000})
            {
                const auto x = horizontal(area, hz);
                g.setColour(reverbLab::mint.withAlpha(.22f));
                g.drawVerticalLine(juce::roundToInt(x), area.getY(), area.getBottom());
                g.setColour(reverbLab::mint.withAlpha(.75f));
                if (hz < 20000)
                    g.drawText(hz >= 1000 ? juce::String(hz / 1000) + "k" : juce::String(hz),
                        juce::Rectangle<int>{juce::roundToInt(x) + 3, juce::roundToInt(area.getBottom()) + 2, 36, 15},
                        juce::Justification::centredLeft);
            }
            for (int db = -18; db <= 18; db += 6)
            {
                const auto y = vertical(area, db);
                g.setColour(reverbLab::mint.withAlpha(db == 0 ? .44f : .22f));
                g.drawHorizontalLine(juce::roundToInt(y), area.getX(), area.getRight());
                g.setColour(reverbLab::mint.withAlpha(.75f));
                g.drawText(juce::String(db), juce::Rectangle<int>{1, juce::roundToInt(y) - 7, 30, 14}, juce::Justification::centred);
            }
            juce::Path analyzer, curve;
            const auto placement = sound.get(effect.band(selected).route);
            for (int i = 0; i <= 250; ++i)
            {
                const auto proportion = i / 250.0;
                const auto hz = 20 * std::pow(1000.0, proportion);
                const auto x = area.getX() + area.getWidth() * static_cast<float>(proportion);
                const auto peak = juce::Decibels::gainToDecibels(effect.spectrumAt(hz), -78.0f);
                const auto traceY = area.getBottom() - area.getHeight() * std::clamp((peak + 78) / 78, 0.0f, 1.0f);
                const auto eqY = vertical(area, effect.response(hz, placement, sound));
                if (i == 0)
                {
                    analyzer.startNewSubPath(x, area.getBottom());
                    curve.startNewSubPath(x, eqY);
                }
                else curve.lineTo(x, eqY);
                analyzer.lineTo(x, traceY);
            }
            analyzer.lineTo(area.getRight(), area.getBottom());
            analyzer.closeSubPath();
            g.setColour(reverbLab::mint.withAlpha(0.15f));
            g.fillPath(analyzer);
            g.setColour(reverbLab::mint);
            g.strokePath(curve, juce::PathStrokeType(2));
            for (size_t i = 0; i < InteractiveDynamicEq::bands; ++i)
            {
                const auto point = handle(i);
                const auto rect = juce::Rectangle<float>(21, 21).withCentre(point);
                g.setColour(i == selected ? reverbLab::amber : juce::Colour(0xff385760));
                g.fillEllipse(rect);
                g.setColour(i == selected ? reverbLab::glass : reverbLab::mint);
                g.drawText(juce::String(i + 1), rect.toNearestInt(), juce::Justification::centred);
            }
        }

        void mouseDown(const juce::MouseEvent& event) override
        {
            if (!graph().expanded(10).contains(event.position)) return;
            auto chosen = selected;
            float best = 26;
            for (size_t i = 0; i < InteractiveDynamicEq::bands; ++i)
                if (const auto distance = event.position.getDistanceFrom(handle(i)); distance < best)
                {
                    best = distance;
                    chosen = i;
                }
            if (select) select(chosen);
            auto& band = effect.band(selected);
            mouseAnchor = event.position - handle(selected);
            if (best >= 26) mouseAnchor = {};
            grabbed = true;
            draft.parameter(*band.frequency).beginChangeGesture();
            draft.parameter(*band.gain).beginChangeGesture();
            if (best >= 26) mouseDrag(event);
        }
        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (!grabbed) return;
            const auto area = graph();
            const auto point = event.position - mouseAnchor;
            const auto proportion = std::clamp((point.x - area.getX()) / area.getWidth(), 0.0f, 1.0f);
            const auto hz = 20 * std::pow(1000.0f, proportion);
            const auto gain = std::clamp(18 - 36 * (point.y - area.getY()) / area.getHeight(), -18.0f, 18.0f);
            auto& band = effect.band(selected);
            draft.parameter(*band.frequency).setValueNotifyingHost(band.frequency->convertTo0to1(hz));
            draft.parameter(*band.gain).setValueNotifyingHost(band.gain->convertTo0to1(gain));
            repaint();
        }
        void mouseUp(const juce::MouseEvent&) override { endGesture(); }
        size_t selected = 0;
        std::function<void(size_t)> select;

    private:
        juce::Rectangle<float> graph() const { return getLocalBounds().toFloat().withTrimmedLeft(32).withTrimmedRight(14)
                                                     .withTrimmedTop(47).withTrimmedBottom(30); }
        static float horizontal(juce::Rectangle<float> area, double hz)
        {
            return area.getX() + area.getWidth() * static_cast<float>(std::log(hz / 20) / std::log(1000.0));
        }
        static float vertical(juce::Rectangle<float> area, double db)
        {
            return area.getBottom() - area.getHeight() * static_cast<float>(std::clamp((db + 18) / 36, 0.0, 1.0));
        }
        juce::Point<float> handle(size_t i) const
        {
            const auto& band = effect.band(i);
            const auto area = graph();
            return {horizontal(area, band.frequency->convertFrom0to1(draft.parameter(*band.frequency).getValue())),
                    vertical(area, band.gain->convertFrom0to1(draft.parameter(*band.gain).getValue()))};
        }
        void endGesture()
        {
            if (!std::exchange(grabbed, false)) return;
            draft.parameter(*effect.band(selected).gain).endChangeGesture();
            draft.parameter(*effect.band(selected).frequency).endChangeGesture();
        }
        void timerCallback() override { if (isShowing()) repaint(); }
        InteractiveDynamicEq& effect;
        Draft& draft;
        juce::Point<float> mouseAnchor;
        bool grabbed = false;
    };

public:
    explicit InteractiveEqView(InteractiveDynamicEq& effect)
        : AudioProcessorEditor(effect), processor(effect), draft(effect), plot(effect, draft),
          timing(draft.parameter(*effect.detectorAttack), draft.parameter(*effect.detectorRelease), tr("All bands")),
          routing(*processor.band(0).route, drawRoute)
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(plot);
        page.addChildComponent(timing);
        page.addAndMakeVisible(presetName);
        page.addAndMakeVisible(routing);
        plot.select = [this](size_t i) { select(i); };
        for (size_t i = 0; i < bands.size(); ++i)
        {
            auto& button = bands[i];
            const auto name = trf("Band {0}", {juce::String(i + 1)});
            button.setTitle(name);
            button.setTooltip(name);
            button.setComponentID("eq-band-" + juce::String(i));
            button.setToggleable(true);
            button.icon = [](juce::Graphics& g, int index) {
                g.drawLine(-10.f, 6.f, 10.f, 6.f, 1.2f);
                for (int band = 0; band < static_cast<int>(InteractiveDynamicEq::bands); ++band)
                {
                    const auto x = -9.f + 6.f * band;
                    if (band == index)
                    {
                        g.drawVerticalLine(static_cast<int>(x), -6.f, 6.f);
                        g.fillEllipse(x - 2.5f, -8.5f, 5.f, 5.f);
                    }
                    else g.fillEllipse(x - 1.f, 2.f, 2.f, 2.f);
                }
            };
            button.choice = static_cast<int>(i);
            button.onClick = [this, i] { select(i); };
            page.addAndMakeVisible(button);
        }
        setUiTitle(listen, "Audition band");
        setUiTooltip(listen, "Listen to the selected band while the editor is open.");
        listen.setClickingTogglesState(true);
        listen.icon = [](juce::Graphics& g, int) {
            g.drawRoundedRectangle(-9.f, -7.f, 18.f, 13.f, 6.f, 1.5f);
            g.fillRoundedRectangle(-10.f, -1.f, 4.f, 10.f, 1.5f);
            g.fillRoundedRectangle(6.f, -1.f, 4.f, 10.f, 1.5f);
        };
        listen.onClick = [this] { updateListening(); };
        page.addAndMakeVisible(listen);
        instrumentPanel::styleSelectorCaption(bandCaption, "Band");
        instrumentPanel::styleSelectorCaption(listenCaption, "Audition band");
        page.addAndMakeVisible(bandCaption);
        page.addAndMakeVisible(listenCaption);
        const auto initial = dialParameters(0);
        constexpr std::array captions {"Frequency", "Gain", "Q", "Dynamic range", "Threshold"};
        for (size_t i = 0; i < dials.size(); ++i)
        {
            instrumentPanel::styleHardwareDial(dials[i], labels[i], look, *initial[i]);
            labels[i].setText(tr(captions[i]), juce::dontSendNotification);
            page.addAndMakeVisible(labels[i]);
            page.addAndMakeVisible(dials[i]);
        }
        page.layout = [this](juce::Rectangle<int> area) {
            if (timing.isVisible())
            {
                timing.setBounds(area);
                presetName.placeOnScreen(timing.screenBounds().translated(area.getX(), area.getY()).toFloat());
                return;
            }
            const auto rack = Controls::reserve(area);
            plot.setBounds(area);
            presetName.placeOnScreen(area.toFloat());
            auto row = Controls::selectorRow(rack);
            auto bandGroup = row.removeFromLeft(reverbLab::selectorRowWidth(static_cast<int>(bands.size())));
            bandCaption.setBounds(bandGroup.withTrimmedTop(reverbLab::selectorSize));
            auto keys = bandGroup.removeFromTop(reverbLab::selectorSize);
            for (auto& button : bands)
            {
                button.setBounds(keys.removeFromLeft(reverbLab::selectorSize));
                keys.removeFromLeft(Controls::padding);
            }
            row.removeFromLeft(Controls::groupGap);
            auto audition = row.removeFromLeft(reverbLab::selectorSize);
            listen.setBounds(audition.removeFromTop(reverbLab::selectorSize));
            listenCaption.setBounds(audition.expanded(Controls::padding, 0));
            row.removeFromLeft(Controls::groupGap);
            routing.setBounds(row.removeFromLeft(routing.preferredWidth()));
            Controls::placeDials(rack, dials, labels);
        };
        draft.onPreview = [this](const Sound&) { processor.audition.preview(draft.denormalizedEdits()); };
        auto [browser, names] = makeEffectPresetBrowser(processor.audition.browserState,
            "Interactive Dynamic EQ presets", stockPresets, factoryGroups);
        presetName.names = std::move(names);
        const auto current = [this] { return currentPreset(); };
        presetName.current = current;
        presetName.refresh();
        browser->onPreview = [this](const SoundPresetBrowser::Patch& preset) {
            draft.select(presetSound(preset.preset));
            select(stockPresets[preset.preset].first.band);
            presetName.refresh();
            return juce::String{};
        };
        select(0);
        processor.setAnalyzer(true);
        setSize(Controls::width, Controls::height - instrumentPanel::footerHeight - 2 * reverbLab::faceplateInset);
        presets = std::make_unique<PluginPresetPanel>(*this, page, processor.audition.panelOpen, std::move(browser),
            "dynamic-eq-preset-toggle", "dynamic-eq-preset-browser");
        auto button = std::make_unique<AdvancedSettingsButton>();
        button->onPageChange = [this](bool advanced) {
            for (auto& band : bands) band.setVisible(!advanced);
            for (auto& dial : dials) dial.setVisible(!advanced);
            for (auto& label : labels) label.setVisible(!advanced);
            for (juce::Component* child : std::array<juce::Component*, 5>{
                     &plot, &routing, &listen, &bandCaption, &listenCaption})
                child->setVisible(!advanced);
            timing.setVisible(advanced);
            processor.setAnalyzer(!advanced);
            updateListening();
            page.resized();
        };
        page.addHeaderAction(std::move(button));
        presets->current = current;
        presets->usePresetFooter("dynamic-eq-preset", [this] { finish(false); }, [this] { finish(true); });
    }

    ~InteractiveEqView() override
    {
        finish(false);
        processor.setAnalyzer(false);
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }

    void resized() override { if (presets) presets->layoutFooter(); }
    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }

private:
    static constexpr std::array factoryGroups {"Voice", "Instruments", "Mix"};
    struct BandSetting { size_t band; std::array<float, 6> values; };
    struct Preset { const char* name; size_t group; BandSetting first, second; };
    static constexpr std::array stockPresets {
        Preset{"Lead Vocal Focus", 0, {1, {290, -2, 1.1f, -3, -30, 1}}, {2, {2800, 2, 0.9f, 0, -24, 1}}},
        Preset{"Soft Sibilance", 0, {2, {5400, 0, 1.5f, -3, -28, 0}}, {3, {8300, 0, 2.5f, -5, -33, 0}}},
        Preset{"Kick and Bass Room", 1, {0, {78, 0, 2.1f, -6, -26, 1}}, {1, {185, 0, 1.1f, -2, -30, 1}}},
        Preset{"Acoustic Body Control", 1, {0, {116, 0, 1.7f, -4, -29, 0}}, {1, {344, -1, 1.1f, -3, -32, 0}}},
        Preset{"Drum Room Shine", 1, {1, {350, -2, 0.8f, -2, -24, 0}}, {3, {7700, 2, 0.65f, 2, -28, 2}}},
        Preset{"Narrow Ring Control", 2, {1, {720, 0, 7.5f, -6, -34, 0}}, {2, {3100, 0, 7.0f, -5, -31, 0}}},
        Preset{"Stereo Air", 2, {1, {235, -1, 0.9f, -2, -26, 2}}, {3, {10600, 2, 0.6f, 1, -32, 2}}},
        Preset{"Bright Guitar Tamer", 1, {2, {2100, 0, 1.1f, -3, -26, 0}}, {3, {4200, -1, 2.6f, -5, -31, 0}}},
        Preset{"Speech Cleanup", 0, {0, {90, -3, 0.65f, -3, -29, 0}}, {1, {510, -2, 1.8f, -3, -25, 0}}},
        Preset{"Bus Balance", 2, {0, {122, 1, 0.75f, -2, -24, 1}}, {3, {8200, 1, 0.65f, -2, -25, 0}}}
    };

    static void drawRoute(juce::Graphics& g, int choice)
    {
        if (choice == 0)
        {
            g.drawEllipse(-9.f, -5.f, 10.f, 10.f, 1.5f);
            g.drawEllipse(-1.f, -5.f, 10.f, 10.f, 1.5f);
        }
        else if (choice == 1) g.drawEllipse(-6.f, -6.f, 12.f, 12.f, 1.5f);
        else
        {
            g.drawArrow(juce::Line<float>(-1.f, 0.f, -10.f, 0.f), 1.5f, 4.f, 4.f);
            g.drawArrow(juce::Line<float>(1.f, 0.f, 10.f, 0.f), 1.5f, 4.f, 4.f);
        }
    }

    std::array<juce::AudioParameterFloat*, 5> dialParameters(size_t bandIndex)
    {
        const auto& band = processor.band(bandIndex);
        return {band.frequency, band.gain, band.quality, band.range, band.threshold};
    }

    Sound presetSound(size_t index) const
    {
        const auto& preset = stockPresets[index];
        Sound values {};
        const auto& parameters = processor.getParameters();
        for (size_t i = 0; i < values.size(); ++i)
            values[i] = parameters[static_cast<int>(i)]->getDefaultValue();
        for (const auto* setting : {&preset.first, &preset.second})
            for (size_t i = 0; i < setting->values.size(); ++i)
            {
                const auto slot = setting->band * setting->values.size() + i;
                auto& parameter = static_cast<juce::RangedAudioParameter&>(*parameters[static_cast<int>(slot)]);
                values[slot] = parameter.convertTo0to1(setting->values[i]);
            }
        return values;
    }

    std::optional<size_t> currentPreset()
    {
        const auto values = draft.values();
        for (size_t i = 0; i < stockPresets.size(); ++i)
        {
            const auto candidate = presetSound(i);
            if (std::equal(values.begin(), values.end(), candidate.begin(),
                           [](float a, float b) { return std::abs(a - b) < .00001f; })) return i;
        }
        return {};
    }

    void finish(bool keep)
    {
        draft.finish(keep);
        processor.audition.stop();
        processor.setListening(-1);
    }

    void updateListening() { processor.setListening(!timing.isVisible() && listen.getToggleState() ? static_cast<int>(plot.selected) : -1); }

    void select(size_t index)
    {
        plot.selected = index;
        for (size_t i = 0; i < bands.size(); ++i)
            bands[i].setToggleState(index == i, juce::dontSendNotification);
        const auto parameters = dialParameters(index);
        for (size_t i = 0; i < dials.size(); ++i)
        {
            links[i].reset();
            links[i] = std::make_unique<juce::SliderParameterAttachment>(draft.parameter(*parameters[i]), dials[i], nullptr);
        }
        routing.setTitle(processor.band(index).route->getName(128));
        routing.bind(draft.parameter(*processor.band(index).route));
        updateListening();
        plot.repaint();
    }

    InteractiveDynamicEq& processor;
    Draft draft;
    SettingsPage page {"Interactive Dynamic EQ", "Shape moving or fixed bands on the spectrum and audition each one.",
                       TrackBadge::effects, 0};
    Plot plot;
    DetectorTimingPanel timing;
    instrumentPanel::PresetName presetName {"dynamic-eq-current-preset"};
    std::array<instrumentPanel::SwitchButton, InteractiveDynamicEq::bands> bands;
    instrumentPanel::SwitchButton listen;
    juce::Label bandCaption, listenCaption;
    reverbLab::HardwareLook look;
    std::array<ValueHintSlider, 5> dials;
    std::array<juce::Label, 5> labels;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 5> links;
    instrumentPanel::Selector routing;
    std::unique_ptr<PluginPresetPanel> presets;
    juce::TooltipWindow tooltips {this, 600};
};

inline juce::AudioProcessorEditor* InteractiveDynamicEq::createEditor() { return new InteractiveEqView(*this); }
}
