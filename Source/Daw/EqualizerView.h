#pragma once

#include "TimelineControls.h"

namespace studio
{
class EqualizerView final : public juce::Component
{
public:
    static constexpr int preferredWidth = 352, minimumWidth = 294;

    explicit EqualizerView(bool master = false) : isMaster(master)
    {
        styleChannelTitle(title);
        title.setMinimumHorizontalScale(1.0f);
        addAndMakeVisible(title);
        enabled.onClick = [this] {
            auto next = settings;
            next.enabled = enabled.getToggleState();
            submit(next, true);
        };
        for (auto* toggle : {&enabled, &wave, &spectrum})
        {
            toggle->setClickingTogglesState(true);
            addAndMakeVisible(*toggle);
        }
        if (!isMaster)
            setUiTooltip(spectrum, "Show this track's spectrum during playback.");
        spectrum.onClick = [this] {
            if (!wantsSpectrum()) setSpectrum({});
        };
        for (size_t i = 0; i < presets.size(); ++i)
        {
            auto& preset = presets[i];
            preset.setToggleable(true);
            preset.onClick = [this, i] {
                auto next = settings;
                next.gains = presetCurves[i];
                submit(next, true);
            };
            addAndMakeVisible(preset);
        }
        setUiTitle(graph, "EQ curve");
        setUiTooltip(graph, "Drag across the graph to draw an EQ curve. Drag vertically to adjust one band.");
        graph.begin = [this] {
            graphStart = settings;
            graphTargets.fill(std::nullopt);
        };
        graph.change = [this](int previous, float from, int current, float gain, bool first) {
            for (int band = std::min(previous, current) + 1; band < std::max(previous, current); ++band)
            {
                const auto progress = static_cast<float>(band - previous) / (current - previous);
                graphTargets[static_cast<size_t>(band)] = juce::jmap(progress, from, gain);
            }
            graphTargets[static_cast<size_t>(current)] = gain;
            return submit(adjustedCurve(graphStart, graphTargets), first);
        };
        addAndMakeVisible(graph);
        for (size_t band = 0; band < faders.size(); ++band)
        {
            auto& fader = faders[band];
            fader.setTitle(juce::String(GraphicEq::frequencies[band]) + " Hz");
            fader.setLookAndFeel(&look);
            fader.setSliderStyle(juce::Slider::LinearVertical);
            fader.setRange(-GraphicEq::maxGain, GraphicEq::maxGain, 0.1);
            fader.setNumDecimalPlacesToDisplay(1);
            fader.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            fader.setTextValueSuffix(" dB");
            fader.setPopupDisplayEnabled(true, true, nullptr);
            fader.setDoubleClickReturnValue(true, 0);
            fader.setTooltip(fader.getTitle());
            fader.onDragStart = [this] { faderStart = settings; edited = false; };
            fader.onDragEnd = [this] { faderStart.reset(); };
            fader.onValueChange = [this, band] {
                BandTargets targets {};
                targets[band] = static_cast<float>(faders[band].getValue());
                const auto& start = faderStart ? *faderStart : settings;
                if (submit(adjustedCurve(start, targets), !faderStart || !edited) && faderStart)
                    edited = true;
            };
            addAndMakeVisible(fader);
            const auto hz = GraphicEq::frequencies[band];
            auto& label = frequencies[band];
            label.setText(hz < 1000 ? juce::String(hz) : juce::String(hz / 1000.0, hz % 1000 == 0 ? 0 : 1) + "k",
                          juce::dontSendNotification);
            label.setColour(juce::Label::textColourId, text);
            label.setFont(juce::FontOptions(10.0f));
            label.setBorderSize(juce::BorderSize<int>(0));
            label.setJustificationType(juce::Justification::centred);
            addAndMakeVisible(label);
        }
    }

    ~EqualizerView() override
    {
        for (auto& fader : faders)
            fader.setLookAndFeel(nullptr);
    }

    void update(const juce::String& name, const MixSettings& mix, bool editable)
    {
        // A detached Master EQ can miss the theme change before it is opened.
        title.setColour(juce::Label::textColourId, text);
        for (auto& label : frequencies) label.setColour(juce::Label::textColourId, text);
        title.setText(isMaster ? tr("Master EQ") : name, juce::dontSendNotification);
        title.setTooltip(title.getText());
        settings = mix.graphicEq;
        enabled.setChannelEffect(settings.enabled, mix.effectsEnabled, tr("Use the graphic EQ in place of the Tone control."));
        enabled.setEnabled(editable);
        const auto adjust = editable && settings.enabled;
        for (size_t i = 0; i < presets.size(); ++i)
        {
            presets[i].setEnabled(adjust);
            presets[i].setToggleState(settings.enabled && settings.gains == presetCurves[i], juce::dontSendNotification);
        }
        wave.setEnabled(adjust);
        graph.setEnabled(adjust);
        graph.gains = settings.gains;
        graph.active = mix.effectsEnabled;
        graph.repaint();
        for (size_t band = 0; band < faders.size(); ++band)
        {
            faders[band].setEnabled(adjust);
            faders[band].setValue(settings.gains[band], juce::dontSendNotification);
        }
    }

    bool wantsSpectrum() const { return spectrum.getToggleState(); }
    void setCloseAction(std::function<void()> action)
    {
        closeButton.onClick = [action = std::move(action)] {
            const auto close = action;
            close();
        };
        addAndMakeVisible(closeButton);
    }

    void setSpectrumVisible(bool visible)
    {
        spectrum.setToggleState(visible, juce::dontSendNotification);
        if (!visible) setSpectrum({});
    }

    void setSpectrum(std::optional<MasterSpectrum::Trace> trace)
    {
        if (!trace && !graph.trace)
            return;
        if (graph.trace && trace)
            for (size_t i = 0; i < trace->size(); ++i)
                (*trace)[i] = std::max((*trace)[i], (*graph.trace)[i] - 3.0f);
        graph.trace = std::move(trace);
        graph.repaint();
    }

    void setSelected(bool selected)
    {
        if (std::exchange(highlighted, selected) != selected) repaint();
    }

    void paint(juce::Graphics& g) override
    {
        paintMixerChannelFrame(g, getLocalBounds(), panel, highlighted);
        TrackIcon::drawEffect(g, icon, TrackIcon::Kind::eq, settings.enabled, settings.enabled && !graph.active,
                              true, false, false, false);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(mixerPanelPadding);
        icon = layoutMixerPanelHeading(area, title);
        if (closeButton.getParentComponent() != nullptr)
        {
            closeButton.positionIn(getLocalBounds());
            title.setBounds(title.getBounds().withRight(closeButton.getX() - 2));
        }
        auto controls = area.removeFromTop(channelButtonSize);
        const auto place = [&](TrackIcon& button) {
            button.setBounds(controls.removeFromLeft(channelButtonSize));
            controls.removeFromLeft(channelButtonGap);
        };
        for (auto* toggle : {&enabled, &wave, &spectrum})
            if (toggle->isVisible())
                place(*toggle);
        for (auto& preset : presets)
            place(preset);
        area.removeFromTop(mixerPanelPadding);
        graph.setBounds(area.removeFromTop(juce::roundToInt(area.getHeight() * 0.59f)));
        area.removeFromTop(mixerPanelPadding - EqFaderLook::railInset);
        auto bands = area.withTrimmedLeft(Plot::scaleWidth);
        for (size_t i = 0; i < faders.size(); ++i)
        {
            auto column = bands.removeFromLeft(juce::roundToInt(bands.getWidth() / static_cast<double>(faders.size() - i)));
            frequencies[i].setBounds(column.removeFromBottom(13));
            faders[i].setBounds(column.reduced(1, 0));
        }
    }

    std::function<void(const GraphicEq&, bool)> changed;

private:
    class Plot final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        static constexpr int scaleWidth = 24;
        decltype(GraphicEq::gains) gains {};
        std::optional<MasterSpectrum::Trace> trace;
        bool active = true;
        std::function<void()> begin;
        std::function<bool(int, float, int, float, bool)> change;

        void paint(juce::Graphics& g) override
        {
            const auto content = chart();
            g.setColour(background);
            g.fillRoundedRectangle(getLocalBounds().toFloat(), 4);
            if (trace)
            {
                juce::Path spectrumPath;
                const auto left = xFor(0), right = xFor(gains.size() - 1);
                spectrumPath.startNewSubPath(left, content.getBottom());
                for (size_t i = 0; i < trace->size(); ++i)
                {
                    const auto x = juce::jmap(static_cast<float>(i) / (trace->size() - 1), left, right);
                    const auto db = juce::jlimit(-75.0f, 0.0f, (*trace)[i]);
                    spectrumPath.lineTo(x, content.getBottom() - (db + 75.0f) / 75.0f * content.getHeight());
                }
                spectrumPath.lineTo(right, content.getBottom());
                spectrumPath.closeSubPath();
                g.setColour(secondary.withAlpha(0.24f));
                g.fillPath(spectrumPath);
            }
            g.setFont(juce::FontOptions(10.0f));
            for (const auto db : {12, 6, 0, -6, -12})
            {
                const auto y = yFor(static_cast<float>(db));
                g.setColour(secondary);
                g.drawText(juce::String(db), 0, juce::roundToInt(y) - 6, scaleWidth - 4, 12, juce::Justification::centredRight);
                g.setColour(db == 0 ? grid.brighter(0.32f) : grid);
                g.drawHorizontalLine(juce::roundToInt(y), content.getX(), content.getRight());
            }
            juce::Path curve;
            for (size_t i = 0; i < gains.size(); ++i)
            {
                const auto x = xFor(i);
                g.setColour(grid);
                g.drawVerticalLine(juce::roundToInt(x), content.getY(), content.getBottom());
                if (i == 0)
                    curve.startNewSubPath(x, yFor(gains[i]));
                else
                    curve.lineTo(x, yFor(gains[i]));
            }
            const auto ink = active && isEnabled() ? accent : secondary;
            g.setColour(ink);
            g.strokePath(curve, juce::PathStrokeType(1.7f));
            for (size_t i = 0; i < gains.size(); ++i)
                g.fillEllipse(xFor(i) - 2.5f, yFor(gains[i]) - 2.5f, 5, 5);
        }

        void mouseDown(const juce::MouseEvent& event) override
        {
            if (!isEnabled() || !event.mods.isLeftButtonDown())
                return;
            previous = -1;
            edited = false;
            if (begin) begin();
            mouseDrag(event);
        }

        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (!isEnabled() || !event.mods.isLeftButtonDown() || chart().isEmpty())
                return;
            const auto content = chart();
            const auto band = juce::jlimit(0, static_cast<int>(gains.size()) - 1,
                static_cast<int>((event.position.x - content.getX()) / content.getWidth() * gains.size()));
            const auto position = juce::jlimit(0.0f, 1.0f, (event.position.y - content.getY()) / content.getHeight());
            const auto gain = std::round(juce::jmap(position, GraphicEq::maxGain, -GraphicEq::maxGain) * 10) / 10;
            if (change && change(previous < 0 ? band : previous, previousGain, band, gain, !edited))
                edited = true;
            previous = band;
            previousGain = gain;
        }

    private:
        juce::Rectangle<float> chart() const { return getLocalBounds().toFloat().reduced(0, 7).withTrimmedLeft(scaleWidth); }
        float xFor(size_t band) const { return chart().getX() + chart().getWidth() * (band + 0.5f) / gains.size(); }
        float yFor(float db) const { return chart().getCentreY() - db * chart().getHeight() / (2 * GraphicEq::maxGain); }
        int previous = -1;
        float previousGain = 0;
        bool edited = false;
    };

    class EqFaderLook final : public juce::LookAndFeel_V4
    {
        static constexpr int thumbInset = 7, railExtension = 1;

    public:
        static constexpr int railInset = thumbInset - railExtension;

    private:
        int getSliderThumbRadius(juce::Slider&) override { return thumbInset; }

        void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                              float, float, juce::Slider::SliderStyle, juce::Slider& slider) override;
    };

    using BandTargets = std::array<std::optional<float>, GraphicEq::frequencies.size()>;

    GraphicEq adjustedCurve(const GraphicEq& start, const BandTargets& targets) const
    {
        auto next = start;
        const auto spread = wave.getToggleState();
        for (size_t band = 0; band < targets.size(); ++band)
        {
            auto value = targets[band];
            if (!value && spread)
                for (const auto offset : {-1, 1, -2, 2})
                {
                    const auto neighbor = static_cast<int>(band) + offset;
                    if (!juce::isPositiveAndBelow(neighbor, static_cast<int>(targets.size())))
                        continue;
                    const auto index = static_cast<size_t>(neighbor);
                    if (!targets[index])
                        continue;
                    const auto weight = std::abs(offset) == 1 ? 0.2f : 0.1f;
                    const auto delta = *targets[index] - start.gains[index];
                    if (delta != 0.0f)
                        value = start.gains[band] + delta * weight;
                    break;
                }
            if (value)
                next.gains[band] = juce::jlimit(-GraphicEq::maxGain, GraphicEq::maxGain, std::round(*value * 10) / 10);
        }
        return next;
    }

    bool submit(const GraphicEq& next, bool undoable)
    {
        if (next == settings || !changed)
            return false;
        changed(next, undoable);
        return true;
    }

    const bool isMaster;
    EqFaderLook look;
    juce::Rectangle<int> icon;
    juce::Label title;
    MixerCornerButton closeButton {"Close EQ", MixerCornerButton::Glyph::close};
    TrackIcon enabled {TrackIcon::Kind::eq, "Use EQ", "Use the graphic EQ in place of the Tone control."},
        wave {TrackIcon::Kind::eqWave, "Wave", "Wave drag moves the two neighboring bands on either side."},
        spectrum {TrackIcon::Kind::eqSpectrum, "Spectrum", "Show the spectrum of the Master output during playback."};
    static constexpr std::array<decltype(GraphicEq::gains), 5> presetCurves {{
        {},
        {4, 5, 4, 3, 1.5f, 0.5f},
        {0, 0, 0, 0, -1, -2, -4, -4, -2, -1},
        {0, 0, 0, 0, 1, 2, 4, 4, 2, 1},
        {0, 0, 0, 0, 0, 0, 0, 0.5f, 1, 2.5f, 4, 4}
    }};
    std::array<TrackIcon, presetCurves.size()> presets {{
        {TrackIcon::Kind::eqFlat, "Flat", "Flat"},
        {TrackIcon::Kind::eqBassBoost, "Bass Boost", "Bass Boost"},
        {TrackIcon::Kind::eqMidCut, "Mid Cut", "Mid Cut"},
        {TrackIcon::Kind::eqMidBoost, "Mid Boost", "Mid Boost"},
        {TrackIcon::Kind::eqTrebleBoost, "Treble Boost", "Treble Boost"}
    }};
    Plot graph;
    std::array<ValueHintSlider, GraphicEq::frequencies.size()> faders;
    std::array<juce::Label, GraphicEq::frequencies.size()> frequencies;
    GraphicEq settings, graphStart;
    bool highlighted = false;
    BandTargets graphTargets {};
    std::optional<GraphicEq> faderStart;
    bool edited = false;
};
}
