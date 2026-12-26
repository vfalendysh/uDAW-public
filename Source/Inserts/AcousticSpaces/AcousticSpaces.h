#pragma once

#include "../../Shared/Dsp/SpatialEffect.h"
#include "../../Shared/Ui/ReverbEditor.h"
#include "AcousticSpaceData.h"
#include "AcousticSpacePresets.h"
#include "AcousticSpaceWaveRoutes.h"
#include <atomic>

namespace studio
{
namespace acousticSpaces
{
inline void drawTile(juce::Graphics& g, juce::Rectangle<float> bounds, const juce::Image& atlas,
                     size_t index, int width, int height)
{
    constexpr int columns = 8;
    const int tile = static_cast<int>(index);
    const auto image = atlas.getClippedImage({tile % columns * width, tile / columns * height, width, height});
    g.setColour(juce::Colours::white);
    g.drawImage(image, bounds, juce::RectanglePlacement::centred);
}

inline void drawThumbnail(juce::Graphics& g, juce::Rectangle<float> bounds, size_t index)
{
    // Keep module-lifetime artwork in software memory so DLL unload never releases GPU resources.
    static const auto thumbnails = juce::SoftwareImageType{}.convert(
        juce::ImageFileFormat::loadFrom(AcousticSpaceData::AcousticSpaceThumbnails_png,
                                       AcousticSpaceData::AcousticSpaceThumbnails_pngSize));
    drawTile(g, bounds, thumbnails, index, 144, 54);
}

inline void drawDiagram(juce::Graphics& g, juce::Rectangle<float> bounds, size_t index, double elapsedSeconds)
{
    if (index >= presets.size() || bounds.isEmpty()) return;
    // Tiles follow the serialized order of AcousticSpacePresets.h.
    constexpr int tileWidth = 600, tileHeight = 204;
    static_assert(waveRoutes.size() == presets.size());
    static const auto atlas = juce::SoftwareImageType{}.convert(
        juce::ImageFileFormat::loadFrom(AcousticSpaceData::AcousticSpaceDiagrams_png,
                                       AcousticSpaceData::AcousticSpaceDiagrams_pngSize));
    drawTile(g, bounds, atlas, index, tileWidth, tileHeight);

    const auto scene = juce::RectanglePlacement(juce::RectanglePlacement::centred)
        .appliedTo(juce::Rectangle<float>(tileWidth, tileHeight), bounds);
    const juce::Graphics::ScopedSaveState save(g);
    g.reduceClipRegion(scene.getSmallestIntegerContainer());
    const auto& route = waveRoutes[index];
    juce::Path corners;
    for (size_t i = 0; i < route.size; ++i)
    {
        const auto point = scene.getPosition() + juce::Point<float>(route.points[i].x * scene.getWidth(),
                                                                  route.points[i].y * scene.getHeight());
        if (i == 0) corners.startNewSubPath(point);
        else corners.lineTo(point);
    }
    const auto track = corners.createPathWithRoundedCorners(7.f);
    const auto distance = track.getLength();
    if (distance < 1.f) return;

    // This illustrative movement follows the UI clock, independently of the audio signal.
    constexpr int packetCount = 9;
    constexpr int samplesPerPacket = 25;
    constexpr auto pi = juce::MathConstants<float>::pi;
    const auto cycle = static_cast<float>(std::fmod(elapsedSeconds * .45, 1.0));
    const auto colour = juce::Colour(presets[index].accent).interpolatedWith(juce::Colours::white, .22f);
    for (int packet = 0; packet < packetCount; ++packet)
    {
        const auto phase = std::fmod(cycle + static_cast<float>(packet) / packetCount, 1.f);
        const auto width = distance * (.09f + .012f * (packet % 3));
        const auto start = phase * (distance + width) - width;
        const auto amplitude = std::clamp(width * .22f, 2.4f, 7.2f);
        juce::Path wave;
        bool started = false;
        for (int sample = 0; sample <= samplesPerPacket; ++sample)
        {
            const auto t = static_cast<float>(sample) / samplesPerPacket;
            const auto along = start + t * width;
            if (along < 0.f || along > distance) continue;
            const auto center = track.getPointAlongPath(along);
            const auto tangent = track.getPointAlongPath(std::min(along + 1.f, distance))
                               - track.getPointAlongPath(std::max(along - 1.f, 0.f));
            const auto envelope = std::sin(pi * t);
            const auto offset = amplitude * envelope * std::sin(pi * (4.f + .6f * (packet % 3)) * t);
            const auto point = center + juce::Point<float>(-tangent.y, tangent.x)
                                      * (offset / std::max(.001f, tangent.getDistanceFromOrigin()));
            if (!started) wave.startNewSubPath(point);
            else wave.lineTo(point);
            started = true;
        }
        g.setColour(colour.withAlpha(.18f));
        g.strokePath(wave, juce::PathStrokeType(4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(colour.withAlpha(.9f - .12f * (packet % 3)));
        g.strokePath(wave, juce::PathStrokeType(1.45f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}
}

class AcousticSpaces : public SpatialEffect
{
public:
    AcousticSpaces()
    {
        juce::StringArray names;
        for (size_t i = 0; i < acousticSpaces::originalCount; ++i) names.add(tr(acousticSpaces::presets[i].name));
        environment = parameter<juce::AudioParameterChoice>("environment", "Environment", names, 0);
        size = amount("size", "Size", 50, 150, 1, 100, "%");
        absorption = amount("absorption", "Absorption", 0, 100, 1, 30, "%");
        mix = amount("mix", "Mix", 0, 100, 1, 42, "%");
        juce::StringArray more {tr("Use original environment")};
        for (size_t i = acousticSpaces::originalCount; i < acousticSpaces::presets.size(); ++i)
            more.add(tr(acousticSpaces::presets[i].name));
        additional = parameter<juce::AudioParameterChoice>("additional-space", "Additional space", more, 0);
    }

    const juce::String getName() const override { return "Acoustic Spaces"; }
    void fillInPluginDescription(juce::PluginDescription& info) const override
    {
        info = describe("udaw.acoustic-spaces", "Acoustic Spaces", 353);
    }
    double getTailLengthSeconds() const override { return 7.5; }
    juce::AudioProcessorEditor* createEditor() override;

    void setStateInformation(const void* data, int bytes) override
    {
        if (!data || bytes <= 0) return;
        constexpr auto originalBytes = sizeof(juce::int32) + 4 * sizeof(float);
        if (static_cast<size_t>(bytes) != originalBytes)
        {
            SpatialEffect::setStateInformation(data, bytes);
            return;
        }
        juce::MemoryInputStream stream(data, originalBytes, false);
        if (stream.readInt() != 1) return;
        for (auto* setting : getParameters())
        {
            const auto value = stream.isExhausted() ? setting->getDefaultValue() : stream.readFloat();
            if (std::isfinite(value)) setting->setValueNotifyingHost(std::clamp(value, 0.0f, 1.0f));
        }
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        if (!std::isfinite(rate) || rate < 1000) { rate = 0; return; }
        const auto bufferSize = [this](double seconds) { return static_cast<size_t>(std::ceil(rate * seconds)) + 3; };
        for (auto& channel : early) channel.assign(bufferSize(2.4), 0.0f);
        for (auto& line : late)
        {
            line.buffer.assign(bufferSize(0.7), 0.0f);
            line.delay.reset(rate, 0.075);
            line.feedback.reset(rate, 0.075);
        }
        for (auto& reflection : reflections)
        {
            reflection.delay.reset(rate, 0.075);
            for (auto& gain : reflection.gains) gain.reset(rate, 0.075);
        }
        earlyFilter.reset(rate, 0.03);
        lateFilter.reset(rate, 0.03);
        lateLevel.reset(rate, 0.05);
        wetMix.reset(rate, 0.025);
        reset();
    }

    void reset() override
    {
        if (rate == 0) return;
        earlyWrite = lateWrite = 0;
        earlyFiltered = {};
        for (auto& channel : early) std::fill(channel.begin(), channel.end(), 0.0f);
        for (auto& line : late)
        {
            std::fill(line.buffer.begin(), line.buffer.end(), 0.0f);
            line.filtered = 0;
        }
        updateTargets(true);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        StereoBlock stereo(audio, getTotalNumInputChannels() > 1);
        if (!stereo.left || rate == 0) return;
        updateTargets(false);

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto input = stereo.input(i);
            const auto inputFilter = earlyFilter.getNextValue();
            std::array<float, 2> wet {};
            for (size_t side = 0; side < wet.size(); ++side)
            {
                earlyFiltered[side] += inputFilter * (input[side] - earlyFiltered[side]);
                early[side][earlyWrite] = earlyFiltered[side];
            }
            for (auto& reflection : reflections)
            {
                const auto delay = reflection.delay.getNextValue();
                const auto left = readDelay(early[0], earlyWrite, delay);
                const auto right = readDelay(early[1], earlyWrite, delay);
                wet[0] += reflection.gains[0].getNextValue() * (0.65f * left + 0.35f * right);
                wet[1] += reflection.gains[1].getNextValue() * (0.65f * right + 0.35f * left);
            }

            const auto damping = lateFilter.getNextValue();
            float sum = 0;
            for (auto& line : late)
            {
                const auto delayed = readDelay(line.buffer, lateWrite, line.delay.getNextValue());
                line.filtered += damping * (delayed - line.filtered);
                sum += line.filtered;
            }
            // Reflect the delay outputs with an orthogonal Householder matrix.
            // The per-line decay gains keep the feedback network below unity.
            for (size_t j = 0; j < late.size(); ++j)
            {
                auto& line = late[j];
                line.buffer[lateWrite] = 0.17f * input[j % 2]
                    + line.feedback.getNextValue() * (line.filtered - 0.5f * sum);
            }
            const auto diffuse = lateLevel.getNextValue();
            wet[0] += diffuse * (late[0].filtered - late[1].filtered + late[2].filtered);
            wet[1] += diffuse * (late[1].filtered - late[0].filtered + late[3].filtered);
            const auto blend = wetMix.getNextValue();
            stereo.output(i, std::lerp(input[0], wet[0], blend), std::lerp(input[1], wet[1], blend));
            if (++earlyWrite == early.front().size()) earlyWrite = 0;
            if (++lateWrite == late.front().buffer.size()) lateWrite = 0;
        }
    }

private:
    size_t selectedSpace() const
    {
        const auto index = additional->getIndex();
        return index == 0 ? static_cast<size_t>(environment->getIndex())
                          : acousticSpaces::originalCount + static_cast<size_t>(index - 1);
    }

    size_t auditionSpace() const
    {
        const auto pending = pendingSpace.load(std::memory_order_relaxed);
        return pending >= 0 ? static_cast<size_t>(pending) : selectedSpace();
    }

    enum Knob { sizeKnob, absorptionKnob, mixKnob, knobCount };

    std::array<juce::AudioParameterFloat*, knobCount> knobParameters() const { return {size, absorption, mix}; }

    float knobValue(Knob knob, bool preview) const
    {
        const auto value = pendingKnobs[knob].load(std::memory_order_relaxed);
        return preview && value >= 0 ? value : knobParameters()[knob]->get();
    }

    struct ReflectionState
    {
        juce::SmoothedValue<float> delay;
        std::array<juce::SmoothedValue<float>, 2> gains;
    };
    struct Diffuser
    {
        std::vector<float> buffer;
        juce::SmoothedValue<float> delay, feedback;
        float filtered = 0;
    };

    void updateTargets(bool immediate)
    {
        const auto update = [immediate](auto& parameter, float value) {
            if (immediate) parameter.setCurrentAndTargetValue(value);
            else parameter.setTargetValue(value);
        };
        const bool preview = !isNonRealtime();
        update(wetMix, knobValue(mixKnob, preview) * .01f);
        const auto selected = static_cast<int>(preview ? auditionSpace() : selectedSpace());
        const auto scale = knobValue(sizeKnob, preview) * .01f;
        const auto absorb = knobValue(absorptionKnob, preview) * .01f;
        if (!immediate && selected == previousSpace && scale == previousScale && absorb == previousAbsorption) return;
        previousSpace = selected;
        previousScale = scale;
        previousAbsorption = absorb;

        const auto& space = acousticSpaces::presets[static_cast<size_t>(selected)];
        const auto samplesPerMs = static_cast<float>(rate * .001);
        update(earlyFilter, pole(rate, space.brightness * (1.35f - absorb)));
        update(lateFilter, pole(rate, space.brightness * (1.05f - .74f * absorb)));
        update(lateLevel, space.diffuseLevel);
        for (size_t i = 0; i < reflections.size(); ++i)
        {
            const auto& tap = space.reflections[i];
            update(reflections[i].delay, tap.ms * scale * samplesPerMs);
            update(reflections[i].gains[0], tap.level * std::sqrt(.5f * (1 - tap.pan)));
            update(reflections[i].gains[1], tap.level * std::sqrt(.5f * (1 + tap.pan)));
        }
        const auto decay = space.decaySeconds * (1.22f - .82f * absorb);
        for (size_t i = 0; i < late.size(); ++i)
        {
            const auto ms = space.lateMs[i] * scale;
            update(late[i].delay, ms * samplesPerMs);
            update(late[i].feedback, std::pow(.001f, ms * .001f / decay));
        }
    }

    class ReflectionView;
    bool presetPanelOpen = false;
    class Editor;
    juce::AudioParameterChoice *environment, *additional;
    juce::AudioParameterFloat *size, *absorption, *mix;
    std::array<std::vector<float>, 2> early;
    std::array<float, 2> earlyFiltered {};
    std::array<ReflectionState, 6> reflections;
    std::array<Diffuser, 4> late;
    juce::SmoothedValue<float> earlyFilter, lateFilter, lateLevel, wetMix;
    size_t earlyWrite = 0, lateWrite = 0;
    double rate = 0;
    std::atomic<int> pendingSpace {-1};
    std::array<std::atomic<float>, knobCount> pendingKnobs {{-1.f, -1.f, -1.f}};
    int previousSpace = -1;
    float previousScale = 0, previousAbsorption = 0;
};

class AcousticSpaces::ReflectionView final : public juce::Component, private juce::Timer
{
public:
    explicit ReflectionView(AcousticSpaces& owner) : effect(owner)
    {
        setComponentID("acoustic-spaces-reflections");
        setTitle(tr("Reflection timing"));
        startTimerHz(24);
    }

    void paint(juce::Graphics& g) override
    {
        const auto index = effect.auditionSpace();
        const auto& space = acousticSpaces::presets[index];
        const auto frame = getLocalBounds().toFloat();
        reverbLab::screen(g, frame);
        auto plot = frame.reduced(24, 15);
        auto legend = plot.removeFromBottom(16);
        auto timing = plot.removeFromBottom(46);
        const auto scale = effect.knobValue(sizeKnob, true) * .01f;
        const auto duration = 10.f * std::ceil(1.12f * scale * space.reflections.back().ms * .1f);
        const float absorptionRatio = effect.knobValue(absorptionKnob, true) * .01f;
        const float mixRatio = effect.knobValue(mixKnob, true) * .01f;
        acousticSpaces::drawDiagram(g, plot, index, (juce::Time::getMillisecondCounterHiRes() - openedAt) * .001);
        g.setColour(reverbLab::mint.withAlpha(.6f));
        g.drawHorizontalLine(juce::roundToInt(timing.getBottom()-2),timing.getX(),timing.getRight());
        for (const auto& tap : space.reflections)
        {
            const float t = tap.ms * scale / duration;
            const auto x = timing.getX() + t * timing.getWidth();
            const auto base = timing.getBottom()-2;
            const auto y = base - std::abs(tap.level) * (1.f-absorptionRatio*t*.65f) * (.5f+mixRatio*.5f) * timing.getHeight();
            g.setColour(reverbLab::mint.withAlpha(.16f));
            g.drawLine(x,base,x,y,5);
            g.setColour(reverbLab::mint);
            g.drawLine(x,base,x,y,1.5f);
            g.fillEllipse(x-2,y-2,4,4);
        }
        g.setColour(reverbLab::mint);
        g.setFont(juce::FontOptions(12.f));
        g.drawText("0 ms",legend,juce::Justification::centredLeft);
        g.drawText(tr(space.description),legend.reduced(52,0),juce::Justification::centred);
        g.drawText(juce::String(juce::roundToInt(duration))+" ms",legend,juce::Justification::centredRight);
    }

private:
    void timerCallback() override
    {
        if (isShowing()) repaint();
    }

    AcousticSpaces& effect;
    const double openedAt = juce::Time::getMillisecondCounterHiRes();
};

class AcousticSpaces::Editor final : public ReverbEditor
{
public:
    explicit Editor(AcousticSpaces& owner)
        : ReverbEditor(owner, owner.presetPanelOpen), effect(owner), reflections(owner),
          environment(*owner.environment, [this](float) { reflections.repaint(); }),
          additional(*owner.additional, [this](float) { reflections.repaint(); })
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(reflections);
        page.addAndMakeVisible(controls);
        controls.addAndMakeVisible(knobPlate);

        // A room corner with two expanding wavefronts.
        juce::Path room;
        room.startNewSubPath(3, 3);
        room.lineTo(3, 21);
        room.lineTo(21, 21);
        room.startNewSubPath(7, 12);
        room.quadraticTo(12, 12, 12, 17);
        room.startNewSubPath(7, 6);
        room.quadraticTo(18, 6, 18, 17);
        page.setBadgeGlyph(std::move(room));

        const auto parameters = effect.knobParameters();
        for (size_t i = 0; i < parameters.size(); ++i)
        {
            juce::RangedAudioParameter& parameter = *parameters[i];
            const auto caption = parameter.getName(128);
            auto& dial = dials[i];
            styleDial(dial, caption);
            const auto range = parameter.getNormalisableRange();
            dial.setNormalisableRange({range.start, range.end, range.interval, range.skew, range.symmetricSkew});
            dial.setDoubleClickReturnValue(true, parameter.convertFrom0to1(parameter.getDefaultValue()));
            dial.setTextValueSuffix(" " + parameter.getLabel());
            dial.setComponentID("acoustic-spaces-" + parameter.getParameterID());
            dial.onValueChange = [this, i] {
                const auto value = static_cast<float>(dials[i].getValue());
                effect.pendingKnobs[i].store(value == effect.knobParameters()[i]->get() ? -1.f : value);
                reflections.repaint();
            };
            SettingsPanel::styleLabel(labels[i], caption);
            labels[i].setJustificationType(juce::Justification::centred);
            knobPlate.addAndMakeVisible(labels[i]);
            knobPlate.addAndMakeVisible(dial);
            attachments[i] = std::make_unique<juce::ParameterAttachment>(parameter, [this, i](float value) {
                if (effect.pendingKnobs[i].load() < 0)
                    dials[i].setValue(value, juce::dontSendNotification);
                reflections.repaint();
            });
            attachments[i]->sendInitialUpdate();
        }

        for (auto* action : {&cancel, &ok})
        {
            styleButton(*action);
            setUiTitle(*action, action->getButtonText());
            addAndMakeVisible(*action);
        }
        ok.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        cancel.setComponentID("acoustic-spaces-cancel");
        instrumentPanel::useFooterIcon(cancel, instrumentPanel::FooterAction::cancel);
        instrumentPanel::useFooterIcon(ok, instrumentPanel::FooterAction::accept);
        ok.setComponentID("acoustic-spaces-ok");
        cancel.onClick = [this] { finishEdit(false); };
        ok.onClick = [this] { finishEdit(true); };

        page.layout = [this](juce::Rectangle<int> area) {
            layoutKnobPlate(area, reflections, controls, knobPlate, dials, labels, standardSpaceDialSize, PresetPosition::controlRow);
        };
        page.setInstrumentSubtitle("Indoor and outdoor reflections");
        createPresetPanel();
        setSpaceEditorSize();
    }

    ~Editor() override
    {
        effect.pendingSpace.store(-1);
        for (auto& value : effect.pendingKnobs) value.store(-1.f);
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }

    void resized() override
    {
        layoutSpaceFooter(page, cancel, ok);
    }


private:
    void finishEdit(bool commit)
    {
        const auto index = effect.pendingSpace.load();
        if (commit && index >= 0)
        {
            const auto originals = static_cast<int>(acousticSpaces::originalCount);
            if (index < originals)
            {
                environment.setValueAsCompleteGesture(static_cast<float>(index));
                additional.setValueAsCompleteGesture(0.f);
            }
            else
                additional.setValueAsCompleteGesture(static_cast<float>(index - originals + 1));
        }
        effect.pendingSpace.store(-1);
        for (size_t i = 0; i < dials.size(); ++i)
        {
            const auto pending = effect.pendingKnobs[i].load();
            if (commit && pending >= 0) attachments[i]->setValueAsCompleteGesture(pending);
            effect.pendingKnobs[i].store(-1.f);
            attachments[i]->sendInitialUpdate();
        }
        closeEditorWindow();
    }

    void createPresetPanel()
    {
        SoundPresetBrowser::Options options {"Acoustic Spaces presets", "Audition a space while audio plays.",
                                             TrackBadge::effects, "acoustic-space", {}, {}};
        options.drawThumbnail = acousticSpaces::drawThumbnail;
        for (const auto* name : acousticSpaces::groupNames)
            options.groups.push_back(tr(name));
        for (size_t i = 0; i < acousticSpaces::presets.size(); ++i)
        {
            const auto& preset = acousticSpaces::presets[i];
            const auto group = static_cast<size_t>(preset.group);
            options.factory.push_back({tr(preset.name), options.groups[group], {}, group, i});
        }
        addPresetPanel(page, std::move(options), "acoustic-spaces-preset", "acoustic-spaces-browser",
            [this](size_t index) {
                effect.pendingSpace.store(index == effect.selectedSpace() ? -1 : static_cast<int>(index));
                reflections.repaint();
            }, cancel.onClick, [this] { return effect.auditionSpace(); });
    }

    AcousticSpaces& effect;
    SettingsPage page {"Acoustic Spaces", "Shape the sound of indoor and outdoor reflections.", TrackBadge::effects, 0};
    juce::Component controls;
    KnobPlate knobPlate;
    ReflectionView reflections;
    std::array<ValueHintSlider, knobCount> dials;

    std::array<StampedLegend, knobCount> labels;
    std::array<std::unique_ptr<juce::ParameterAttachment>, knobCount> attachments;
    juce::ParameterAttachment environment, additional;
    instrumentPanel::SwitchButton cancel {tr("Cancel")}, ok {tr("OK")};
    juce::TooltipWindow tips {this, 550};
};

inline juce::AudioProcessorEditor* AcousticSpaces::createEditor()
{
    return new Editor(*this);
}
}
