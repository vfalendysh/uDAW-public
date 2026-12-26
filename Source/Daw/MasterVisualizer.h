#pragma once

#include "../Shared/Ui/VisualizationButton.h"
#include "../Shared/Ui/VintageMeterFace.h"

#include "MasterSpectrum.h"
#include "MeterDisplay.h"
#include "ProjectView.h"
#include "MasterVisualScenes.h"
#include "PhaseScope.h"
#include "AnalyzerRender.h"
#include "../Shared/Ui/SettingsPanel.h"
#include "TransportControls.h"
#include <initializer_list>
#include <memory>

namespace studio
{
class MasterVisualizer final : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Mode { levels, vu, peaks, spectrum, spectrogram, scope, stereoField, correlation, history, radial, loudness,
                     compare, stereoMap, transients, harmony, sectionLoudness, tidalRibbons, prismLattice };
    static constexpr std::array modes {"Stereo levels", "Analog VU", "Peak hold", "Spectrum", "Spectrogram",
                                       "Oscilloscope", "Stereo field", "Stereo correlation", "Level history", "Radial spectrum", "Loudness",
                                       "Compare spectra", "Stereo frequency map", "Transients", "Pitch and harmony", "Section loudness",
                                       "Tidal Ribbons", "Prism Lattice"};
    static constexpr auto mixerModeCount = modes.size();
    static constexpr int analysisModeCount = static_cast<int>(Mode::sectionLoudness) + 1;
    static constexpr bool isReactiveScene(Mode value) { return value == Mode::tidalRibbons || value == Mode::prismLattice; }
    static constexpr bool usesMasterOutput(Mode value) { return value < Mode::loudness || isReactiveScene(value); }
    static constexpr int passageMask = (1 << static_cast<int>(Mode::transients)) | (1 << static_cast<int>(Mode::harmony));
    static constexpr int sectionMask = 1 << static_cast<int>(Mode::sectionLoudness);
    static constexpr int bit(Mode mode) { return 1 << static_cast<int>(mode); }

    // Fixed panels in track analysis share the mixer plots.
    explicit MasterVisualizer(Mode fixedMode);
    MasterVisualizer();
    void refreshLanguage();
    void configure(int selected, bool active) { apply(selected, active, false); }
    bool wantsSignal() const { return enabled && isShowing() && hasPlot(); }
    bool wantsSpectrum() const;
    Mode currentMode() const { return mode; }
    int modeMask() const { return enabled ? bit(mode) : 0; }

    PhaseScope* phaseScope() const { return phase.get(); }

    void setComparison(std::optional<MasterSpectrum::Trace> values, const juce::String& name, const juce::String& source = {});

    void setRendered(std::shared_ptr<const AnalyzerRender> value, TimeRange view, double time, bool pending, const juce::String& status,
                     std::shared_ptr<const std::vector<double>> gridTimes = {});

    std::function<void(juce::Component&)> chooseReference;
    std::function<void(double)> auditionBand, auditionAttack;
    std::function<void(const TimelineMarker&)> auditionSection;
    std::function<void()> selectOwner, openMenu;
    void resetReadings();
    void pauseReadings();
#if defined(UDAW_ENABLE_TESTS)
    auto loudnessReadings() const { return loudness; }
    const AnalyzerRender* completedAnalysis() const { return loading ? nullptr : rendered.get(); }
#endif

    void update(const MasterSpectrum::Snapshot& input, const MasterSpectrum::Trace* frequencies,
                const MasterSpectrum::Detail* detail = nullptr);
    void setSmallTrackIcon(bool enabled);
    void resized() override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

    std::function<void(int, bool)> changed;
    std::function<void()> resetPeakSignal;

private:
    void drawHeading(juce::Graphics& g, juce::Rectangle<int>& area) const;

    static constexpr auto threshold = 0.0001f;
    static constexpr int spectrogramColumns = 112, spectrogramBins = static_cast<int>(MasterSpectrum::points / 2);
    static inline const juce::Colour warm {0xffffbc64}, cool {0xff6cb7ff}, mint {0xff43edc1}, orchid {0xffcb8cff};
    static inline const std::array modeColours {mint, warm, juce::Colour(0xffff7b76), cool, orchid,
        juce::Colour(0xff85f5a4), juce::Colour(0xfffa8cd7), juce::Colour(0xffffca77), juce::Colour(0xff93a8ff), orchid, mint,
        cool, orchid, warm, mint, juce::Colour(0xffe6bc75), juce::Colour(0xff70e9cf), juce::Colour(0xffa98ef2)};
    static_assert(modeColours.size() == modes.size());
    static constexpr std::array units {"dBFS", "0 VU = -18 dBFS", "dBFS", "Hz / dBFS", "Hz / dBFS",
        "L / R", "M / S / dBFS", "-1 / +1", "dBFS", "Hz", "", "Hz / dBFS", "L / R / Hz", "", "", "", "", ""};
    static_assert(units.size() == modes.size());

public:
    class ModeButton final : public juce::Button
    {
    public:
        explicit ModeButton(size_t visual = modes.size());
        void paintButton(juce::Graphics& g, bool hovered, bool down) override;

    private:
        static void line(juce::Graphics& g, std::initializer_list<juce::Point<float>> points);
        void paintIcon(juce::Graphics& g) const;

        size_t index;
    };

private:
    bool hasPlot() const;

    bool headingVisible() const { return !fixed || plot.getHeight() >= 112; }
    juce::Rectangle<int> panelInterior() const;
    juce::Rectangle<int> contentBounds() const;
    static juce::Rectangle<int> comparisonBounds(juce::Rectangle<int> area);
    static juce::Rectangle<int> passageBounds(juce::Rectangle<int> area);
    static juce::Rectangle<int> sectionBounds(juce::Rectangle<int> area);
    double xForTime(double time, juce::Rectangle<int> graph) const;
    static constexpr int sectionRowHeight = 27;
    int sectionRowCount(juce::Rectangle<int> graph) const;
    int sectionOffset(juce::Rectangle<int> graph) const;
    void drawComparison(juce::Graphics& g, juce::Rectangle<int> area) const;
    void drawStereoMap(juce::Graphics& g, juce::Rectangle<int> area) const;
    void drawPassage(juce::Graphics& g, juce::Rectangle<int> area) const;
    void drawAnalyzerStatus(juce::Graphics& g, juce::Rectangle<int> area, const char* empty) const;
    void drawSections(juce::Graphics& g, juce::Rectangle<int> area) const;
    void apply(int index, bool active, bool notify);

    static float sample(float value) { return std::isfinite(value) ? std::clamp(value, -2.0f, 2.0f) : 0.0f; }
    static float db(float value) { return juce::Decibels::gainToDecibels(value, -90.0f); }
    static float unit(float value, float floor = -60.0f) { return std::clamp(1.0f - value / floor, 0.0f, 1.0f); }
    static float yAt(juce::Rectangle<int> area, float value, float floor);
    void measure(const MasterSpectrum::Snapshot& input);

    static void caption(juce::Graphics& g, const juce::String& value, juce::Rectangle<int> bounds,
                        juce::Colour colour = secondary, float size = 11.0f);
    static void glass(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour tint);
    static void glow(juce::Graphics& g, const juce::Path& path, juce::Colour colour);
    static juce::Colour meterColour(float fraction);
    static void ledStrip(juce::Graphics& g, juce::Rectangle<float> track, float level, int count, float previous);
    static void led(juce::Graphics& g, juce::Point<float> position, juce::Colour colour, bool lit);
    void drawLevels(juce::Graphics& g, juce::Rectangle<int> area) const;
    void drawVu(juce::Graphics& g, juce::Rectangle<int> area) const;
    static juce::String levelText(float gain);
    void drawPeaks(juce::Graphics& g, juce::Rectangle<int> area) const;
    static float frequencyPosition(int frequency);
    static juce::ColourGradient spectrumColours(juce::Rectangle<int> area);
    static void levelGrid(juce::Graphics& g, juce::Rectangle<int> area, const juce::Rectangle<int>& scale);
    void drawSpectrum(juce::Graphics& g, juce::Rectangle<int> area) const;
    static juce::Colour heat(float value);
    void appendSpectrogram();
    void drawSpectrogram(juce::Graphics& g, juce::Rectangle<int> area) const;
    void drawScope(juce::Graphics& g, juce::Rectangle<int> area) const;
    void drawStereoField(juce::Graphics& g, juce::Rectangle<int> area) const;
    void drawCorrelation(juce::Graphics& g, juce::Rectangle<int> area) const;
    void drawHistory(juce::Graphics& g, juce::Rectangle<int> area) const;
    void drawRadial(juce::Graphics& g, juce::Rectangle<int> area) const;
    void drawLoudness(juce::Graphics& g, juce::Rectangle<int> area) const;

    std::array<std::unique_ptr<ModeButton>, mixerModeCount> selectors;
    ModeButton power;
    TrackIcon reset {TrackIcon::Kind::trash, "Reset peaks", "Clear the peak hold readings."};
    juce::Rectangle<int> plot;
    Mode mode = Mode::spectrum;
    const bool fixed = false;
    bool smallTrackIcon = false;
    bool enabled = false;
    MeterTrail trail;
    std::array<float, 2> peak {}, rms {}, vu {}, held {};
    std::array<std::optional<double>, 3> loudness {};
    float correlation = 0;
    MasterSpectrum::Snapshot waveform {};
    MasterSpectrum::Trace trace {};
    MasterSpectrum::Detail spatial;
    masterVisuals::Frame scene;
    std::unique_ptr<PhaseScope> phase;
    std::optional<MasterSpectrum::Trace> reference;
    juce::String referenceName, sourceName, analyzerStatus;
    std::shared_ptr<const AnalyzerRender> rendered;
    std::shared_ptr<const std::vector<double>> beats;
    TimeRange visibleTime;
    double cursor = 0;
    int sectionScroll = 0;
    bool loading = false;
    std::array<float, 128> peakHistory {}, rmsHistory {};
    size_t historyNext = 0;
    juce::Image spectrogram {juce::Image::RGB, spectrogramColumns, spectrogramBins, true};
    int spectrogramNext = 0;
};
}
