#pragma once

#include "TimelineControls.h"
#include "EqualizerView.h"
#include <map>
#include <set>

namespace studio
{
class MixerView final : public juce::Component
{
public:
    static constexpr int preferredHeight = 302;
    static constexpr int effectKnobGap = 7;
    MixerView();
    void update(const Arrangement& project, bool taking, std::optional<int> selected, bool faderWrite = false);

    static constexpr int backgroundChannel = -2;
    bool showKeyboardMenu();
    bool allStripsCompact(bool compact) const;
    void setAllStripWidths(bool compact);
    bool isStripCompact(int index) const;
    void setStripWidth(int index, bool compact);
    void restoreLayout(const ProjectView& view);
    void saveLayout(ProjectView& view, std::span<const juce::Uuid> tracks) const;

    bool isChannelSelected(int channel) const { return selection == channel; }
    bool hasAlignedButtons() const;
    int channelStripHeight() const;
    bool isMasterEqualizerOpen() const { return masterEq.isVisible(); }
    bool isMasterSpectrumEnabled() const { return masterEq.wantsSpectrum(); }
    void setMasterSpectrumEnabled(bool enabled) { masterEq.setSpectrumVisible(enabled); }
    int scrollPosition() const { return viewport.getViewPositionX(); }
    void restoreScrollPosition(int position) { viewport.setViewPosition(std::max(0, position), 0); }
    bool wantsSpectrum() const { return isVisible() && masterEq.isVisible() && masterEq.wantsSpectrum(); }
    void setSpectrum(std::optional<MasterSpectrum::Trace> trace) { masterEq.setSpectrum(std::move(trace)); }

    template <typename Visitor>
    void forEachVisibleTrackSpectrum(Visitor visit)
    {
        if (!isVisible()) return;
        const auto visibleRows = viewport.getViewArea();
        for (const auto& [id, equalizer] : trackEqualizers)
            if (equalizer->wantsSpectrum() && visibleRows.intersects(equalizer->getBounds()))
                visit(id, *equalizer);
    }

    void toggleTrackEqualizer(int index, const Track& track);
    void setMasterEqualizerOpen(bool open);
    void revealMasterEqualizer();
    void updateMeters(const Meters& meters);

#if defined(UDAW_ENABLE_TESTS)
    static bool testPeakHold() { return Strip::testPeakHold(); }
    juce::Component& testFaderStrip(int index) { return index < 0 ? *strips.back() : *strips.at(static_cast<size_t>(index)); }
#endif

    void paint(juce::Graphics& g) override { g.fillAll(mixerBackgroundColour()); }

    void mouseDown(const juce::MouseEvent& event) override;
    void lookAndFeelChanged() override;
    void resized() override;

    std::function<void(int, const MixSettings&, bool)> changed;
    std::function<void(int, MixSettings::Fader, float, bool)> adjusted;
    void showFaders(int index, const MixSettings&);
    std::function<bool(int, float, bool)> writeGain;
    std::function<void(int)> settings;
    std::function<void(int)> channelSelected;
    std::function<void(int)> contextMenu;
    std::function<void(int)> openEqualizer;
    std::function<void(const std::optional<juce::Uuid>&, const GraphicEq&, bool)> equalizerChanged;
    std::function<void()> widthsChanged;

private:
    class ChannelRow final : public juce::Component
    {
    public:
        void paintOverChildren(juce::Graphics& g) override;

        std::vector<juce::Rectangle<int>> equalizerLinks;
    };

    friend class ConsoleChannel;
    class Strip final : public juce::Component
    {
        using Fader = TrackHeader::Fader;

    public:
        explicit Strip(int slot, bool fixedWidth = false);
        void setEqualizerOpen(bool open) { eqButton.setPanelOpen(open); }
        ~Strip() override;
        void update(const Track& track, bool taking, bool isSelected, bool faderWrite = false, const juce::String& groups = {});

        const juce::Uuid& trackId() const { return id; }
        bool isCompact() const { return compact; }
        void focusFromEqualizer();
        bool setCompact(bool enabled);
        void setLevels(const TrackLevels& updated, double now);

#if defined(UDAW_ENABLE_TESTS)
        static bool testPeakHold()
        {
            Strip sample(-1);
            sample.setLevels({{1.0f, 0.1f}, true}, 1000.0);
            const auto first = sample.peakMarkers();
            sample.setLevels({{}, true}, 2199.0);
            if (first[0] != 1.0f || first[1] <= 0.0f || first[1] >= first[0] || sample.peakMarkers() != first)
                return false;
            sample.setLevels({{}, true}, 2700.0);
            const auto falling = sample.peakMarkers();
            if (falling[0] >= first[0] || falling[1] >= first[1] || falling[1] <= 0.0f)
                return false;
            sample.setLevels({{0.5f, 0.0f}, false}, 2710.0);
            return sample.peakMarkers() == std::array{meterFraction(0.5f), 0.0f};
        }
#endif

        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& event) override;
        void mouseDoubleClick(const juce::MouseEvent& event) override;
        bool keyPressed(const juce::KeyPress& key) override;
        void resized() override;

        std::function<void(const MixSettings&, bool)> changed;
        std::function<void(Fader, float, bool)> adjusted;
        void showFaders(const MixSettings&);
        std::function<bool(float, bool)> writeGain;
        std::function<void()> settings, selected, contextMenu, equalizer;
        std::function<void(bool)> changeWidth;
        bool hasAlignedButtons() const;

    private:
        static constexpr int frameWidth = 1;
        static constexpr int knobShift = (mixerBadgeSize - channelButtonSize) / 2 - frameWidth;
        void updateBadgeHint();

        std::array<TrackIcon*, 5> buttons() { return {&mute, &solo, &fx, &eqButton, &gear}; }

        void configure(juce::Slider& slider, const juce::String& title, juce::Slider::SliderStyle style,
                       double low, double high, double step, const juce::String& suffix, Fader field);
        void send(bool undoable) { if (changed) changed(mix, undoable); }

        const int index;
        juce::Uuid id = juce::Uuid::null();
        MixSettings mix;
        TrackBadgeButton badge;
        MixerCornerButton collapse {"Compact mixer strip"};
        juce::Label name, balanceLabel, toneLabel {{}, "Tone"},
            reverbLabel {{}, "Reverb"}, compressionLabel {{}, "Comp."};
        FaderLook faderLook {FaderLook::RotaryScale::channel, juce::Colour(0xff55c6ff)};
        ValueHintSlider gain, balance, tone, reverb, compression;
        TrackIcon mute {TrackIcon::Kind::mute, "Mute", "Mute channel"},
            solo {TrackIcon::Kind::solo, "Solo", "Solo channel"},
            fx {TrackIcon::Kind::fx, "FX", "Enable channel effects"},
            eqButton {TrackIcon::Kind::eq, "Track EQ", "Open the track equalizer"},
            gear {TrackIcon::Kind::settings, "Track settings", "Track settings"};
        juce::Rectangle<int> meter;
        MeterTrail trail;
        TrackLevels levels {{}, index < 0};
        struct HeldPeak
        {
            float position = 0.0f;
            double releaseAt = 0.0, updatedAt = 0.0;

            void update(float level, double now)
            {
                constexpr double holdMs = 1200.0, fallPerMs = 18.0 / (60.0 * 1000.0);
                const auto elapsed = std::max(0.0, now - std::max(releaseAt, updatedAt));
                position = std::max(0.0f, position - static_cast<float>(elapsed * fallPerMs));
                if (level >= position)
                {
                    position = level;
                    releaseAt = now + holdMs;
                }
                updatedAt = now;
            }
        };
        std::array<HeldPeak, 2> heldPeaks;
        std::array<float, 2> peakMarkers() const { return {heldPeaks[0].position, heldPeaks[1].position}; }
        bool dragging = false, edited = false, highlighted = false, compact = false;
    };

    static constexpr int stripGap = mixerPanelPadding, viewportInset = mixerPanelPadding;
    static constexpr int expandedControlInset = mixerPanelPadding + (mixerBadgeSize - channelButtonSize) / 2;
    static constexpr int stripWidth = 2 * expandedControlInset + 5 * channelButtonSize + 4 * channelButtonGap;
    static constexpr int compactStripWidth = 2 * mixerPanelPadding + mixerBadgeSize;
    static constexpr int minimumStripHeight = 274;

    static int widthOf(const Strip& strip) { return strip.isCompact() ? compactStripWidth : stripWidth; }

    bool applyStripWidths(bool forceLayout = false);
    void revealStrip(int index);
    EqualizerView& addTrackEqualizer(const juce::Uuid& id);
    void focusChannel(int index);
    EqualizerView* equalizerFor(const Strip& strip);

    ChannelRow rows;
    EqualizerView masterEq {true};
    ScrollView viewport;
    std::vector<std::unique_ptr<Strip>> strips;
    std::map<juce::Uuid, std::unique_ptr<EqualizerView>> trackEqualizers;
    std::set<juce::Uuid> compactTracks;
    bool compactMaster = false;
    std::optional<int> selection;
    bool selectingFromMixer = false;
};

}
