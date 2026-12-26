#pragma once

#include "AmpHeadPresets.h"
#include "AmpCabinetArt.h"
#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/FavoriteIds.h"
#include "../../Shared/UserWorkspace.h"
#include <juce_dsp/juce_dsp.h>

namespace studio
{
class AmpHead : public ParameterEffect
{
public:
    static constexpr auto identifier = "udaw.amp-head";
    static constexpr auto collectionIdentifier = "udaw.amp-collection";
    static constexpr auto collectionName = "Guitar Amp Collection";
    static constexpr std::array collectionModels {"American Clean", "Tweed Bass", "Class A Chime", "80s Cascaded Lead", "Modern High Gain", "British Stack"};
    static constexpr std::array headModels {"Jazz Clean", "Blues Breakup Head", "British Crunch"};
    static constexpr std::array comboModels {"Stereo Jazz 2x12", "Small American 1x10", "Tweed Club 1x12", "Cascaded Lead Combo 1x12"};
    static constexpr int firstStudioExtension = static_cast<int>(collectionModels.size() + headModels.size() + comboModels.size());
    enum StudioExtension { ironcrest = firstStudioExtension, needlepoint, silverline, harborBass, sparkBass, foundryBass, compactJazz, amberCube, brassPractice, cedarAcoustic, chromeTriple, ironBass, goldRail, boardwalk, fairground, nightGrid, goldPocket, nickelPocket, metroJazz, redWheat };
    static constexpr int firstMeadowExtension = brassPractice;
    static constexpr int firstExpandedModel = redWheat + 1;
    static constexpr int firstBassExtension = sparkBass;
    static constexpr int firstVintageExtension = compactJazz;
    static constexpr size_t originalExtensionCount = firstBassExtension - firstStudioExtension;

    enum class Type { clean, crunch, highGain, bass };
    static constexpr std::array typeNames {"Clean", "Crunch", "High Gain", "Bass"};
    static constexpr Type studioAmpType(size_t model)
    {
        constexpr std::array types {Type::clean, Type::crunch, Type::crunch, Type::highGain, Type::highGain,
            Type::crunch, Type::clean, Type::crunch, Type::crunch, Type::clean, Type::clean, Type::crunch,
            Type::highGain, Type::highGain, Type::highGain, Type::clean, Type::bass, Type::bass, Type::bass,
            Type::clean, Type::clean,
            Type::crunch, Type::clean, Type::highGain, Type::bass, Type::highGain, Type::clean, Type::clean, Type::highGain, Type::crunch, Type::crunch, Type::clean, Type::clean};
        constexpr std::array expandedTypes {
            Type::crunch, Type::highGain, Type::highGain, Type::crunch, Type::clean, Type::highGain,
            Type::bass, Type::bass, Type::clean, Type::crunch, Type::crunch, Type::highGain,
            Type::clean, Type::crunch, Type::crunch, Type::clean, Type::crunch, Type::crunch,
            Type::highGain, Type::highGain, Type::crunch, Type::crunch, Type::crunch, Type::highGain,
            Type::crunch, Type::highGain, Type::highGain, Type::highGain, Type::crunch, Type::crunch,
            Type::clean, Type::clean, Type::crunch
        };
        static_assert(types.size() == firstExpandedModel);
        static_assert(firstExpandedModel + expandedTypes.size() == firstStudioExtension + studioExtensions.size());
        return model < firstExpandedModel ? types[model] : expandedTypes[model - firstExpandedModel];
    }

    struct StudioModel { const char* name; const char* description; };
    static constexpr std::array studioExtensions {
        StudioModel{"Ironcrest 100", "A wide high-gain stack with a deep low end and softer compression when pushed."},
        StudioModel{"Needlepoint Lead", "A tight cascaded head with focused lows and an upper-mid edge for picking and leads."},
        StudioModel{"Silverline Clean 2x12", "An open-back clean combo with bright attack and room for pedals."},
        StudioModel{"Harbor Bass 1x15", "A bass combo with extended lows, clear mids, and a deep 15-inch cabinet."},
        StudioModel{"Spark Bass 1x10", "A compact solid-state bass combo with quick attack and a bright, focused low end."},
        StudioModel{"Foundry Bass 2x10", "A warm bass combo with broad low mids and soft breakup as the input is pushed."},
        StudioModel{"Compact Jazz 2x10", "A tight solid-state stereo combo with clear attack and a shallow, quick chorus."},
        StudioModel{"Amber Cube 1x10", "A compact solid-state combo with a focused midrange and firmer breakup as you raise Drive."},
        StudioModel{"Brass Practice 1x8", "Solid-state practice combo with a compact, bright speaker and gritty upper-mid breakup."},
        StudioModel{"Cedar Acoustic 1x6.5", "Compact acoustic amp with a balanced high-headroom preamp and clear string detail."},
        StudioModel{"Chrome Triple", "High-gain valve head with compressed sustain, firm lows, and a broad midrange."},
        StudioModel{"Iron Bass 1x12", "Solid-state bass combo with a firm low end, quick transient response, and clear upper mids."},
        StudioModel{"Gold Rail 20", "Compact two-channel-style valve head voiced for focused crunch and saturated leads."},
        StudioModel{"Boardwalk 2x12", "Wide solid-state combo with bright clean headroom and crisp pick attack for pedal chains."},
        StudioModel{"Fairground 2x12", "A tight, clear twin-speaker combo with balanced mids and a touch of compression as Drive rises."},
        StudioModel{"Night Grid 160", "Wide hybrid head with a tube-style preamp, firm attack, and a dry, tight low end."},
        StudioModel{"Gold Pocket 1x8", "Small solid-state combo with a dark speaker, warm mids, and an edgy overdriven voice."},
        StudioModel{"Nickel Pocket 1x6", "Small practice combo with a narrow low end and a bright, dry attack."},
        StudioModel{"Metro Jazz 2x6.5", "Compact stereo solid-state combo with two small speakers and a quick, shallow split chorus."},
        StudioModel{"Red Wheat 1x12", "Open-back valve combo with a soft low end, clear upper mids, and touch-sensitive edge breakup."},
        StudioModel{"Crown Lead 100", "Power-stage crunch with a broad upper midrange and an open, percussive attack."},
        StudioModel{"Grindline 120", "Two-stage high gain with a firm pick attack, strong upper mids and tight palm mutes."},
        StudioModel{"Notch Lead", "Focused cascaded lead with a lean low end before distortion and a firm lower-mid punch afterward."},
        StudioModel{"Suede Overdrive", "Touch-sensitive overdrive with rounded treble, forward mids and a smooth transition from clean to lead."},
        StudioModel{"Granite Clean 100", "A stiff, high-headroom valve clean with bright attack and strong low-mid detail."},
        StudioModel{"Whitefire Lead 100", "Smooth, harmonically dense high gain with tight bass and a long, rounded lead sustain."},
        StudioModel{"Fliptop Studio Bass 1x15", "Round single-speaker studio bass with a soft transient and a thick, even low-mid sustain."},
        StudioModel{"Tower Bass 300", "Big valve bass headroom with strong lows, a firm midrange and gradual power-stage compression."},
        StudioModel{"Silver Four 4x10", "Open-back four-speaker clean with a wide attack, lively highs and firm low mids when pushed."},
        StudioModel{"Bell Club 1x12", "Compact chime with a lean bottom, clear upper mids and rounded output-stage breakup."},
        StudioModel{"Honeybreak 2x12", "Open twin speakers, soft valve sag and a woody crunch that follows the pick."},
        StudioModel{"Silver Crown 100", "Clipped upper mids and a chewy attack with more compression than an open non-master-volume stack."},
        StudioModel{"River Fifteen 1x15", "Big open 15-inch clean with broad lows and an easy transition into warm breakup."},
        StudioModel{"Ribbon Brown 2x12", "Warm twin-speaker valve breakup with smooth treble and a soft, rounded pick transient."},
        StudioModel{"Tweed Pocket 1x8", "Tiny single-ended tweed amp with early breakup, soft sag and a narrow open-back speaker bite."},
        StudioModel{"Sterling Clean 100", "Broad, high-headroom clean with controlled lows, a glassy top end and hard pick definition."},
        StudioModel{"Walnut Express 35", "Quick breakup and clear pick response that becomes bright, harmonically rich crunch as Drive rises."},
        StudioModel{"Twin Chime 2x12", "Dense EL84-style chime with chewy mids, crisp treble and an assertive twin-speaker attack."},
        StudioModel{"Velvet Stack 100", "Thick multistage overdrive with rounded highs, present mids and a soft attack under heavy gain."},
        StudioModel{"Iron Gate 100", "Dry, fast high gain with a compact low end and focused lower mids for tight riffing."},
        StudioModel{"Copperfield 120", "Thick, fuzzy vintage crunch with a broad lower-mid push and a softer low end at high Drive."},
        StudioModel{"Club Eighteen 1x12", "Small British combo with chewy mids, soft low-end sag and a gradual transition into crunch."},
        StudioModel{"Canyon Lead 1x12", "Early cascaded lead sound with rounded clipping, singing mids and a wider low end than later high-gain heads."},
        StudioModel{"Contour Lead 1x12", "Tight, layered gain with a strong EQ contour, firm bass after clipping and a controlled top end."},
        StudioModel{"Prairie Special 1x12", "Open-back combo with full cleans, soft output-stage compression and warm, rounded overdrive."},
        StudioModel{"Razor Stack 100", "Very tight modern gain with a sharp leading edge, dense sustain and bass firm enough for low tunings."},
        StudioModel{"High Plains 150", "Large, saturated drive with more low-end weight and power-stage headroom than the smaller rectifier-style head."},
        StudioModel{"Tectonic Lead", "Dark high gain with wide low mids, heavy sustain and a less sharp top end for down-tuned guitars."},
        StudioModel{"Cutline Eighteen 1x12", "Articulate small combo with a crisp cut, elastic mids and enough headroom for a drive pedal."},
        StudioModel{"Turquoise Club 1x12", "Vintage combo voice with a bright clean attack and soft tweed-like compression when driven."},
        StudioModel{"Clearwater Reverb Head", "Full, touch-sensitive clean with rounded highs, robust headroom and a smooth edge as Drive rises."},
        StudioModel{"Pine Room 1x12", "Dynamic clean and edge-of-breakup with a rounded top, clear mids and soft power-stage compression."},
        StudioModel{"Black Lantern 1x12", "Fast, harmonic-rich crunch with a clear top end and controlled bass as the combo saturates."}
    };
    static juce::PluginDescription description(bool collection = false)
    {
        return collection ? describe(collectionIdentifier, collectionName, 323) : describe(identifier, "Amp Head", 311);
    }

    explicit AmpHead(bool useCollection = false, bool useStudio = false, bool useMeadowVoicing = false)
        : collection(useCollection), meadowVoicing(useMeadowVoicing)
    {
        if (collection)
        {
            juce::StringArray names;
            for (const auto* name : collectionModels) names.add(tr(name));
            if (useStudio)
            {
                for (const auto* name : headModels) names.add(tr(name));
                for (const auto* name : comboModels) names.add(tr(name));
            }
            model = parameter<juce::AudioParameterChoice>("model", "Amp model", names, 0);
        }
        else model = options("model", "Amp model", {"Jazz Clean", "Blues Combo", "British Crunch"});
        drive = amount("drive", "Drive", 0, 10, 0.1f, 5, "");
        bass = amount("bass", "Bass", 0, 10, 0.1f, 5, "");
        middle = amount("middle", "Mid", 0, 10, 0.1f, 5, "");
        treble = amount("treble", "Treble", 0, 10, 0.1f, 5, "");
        presence = amount("presence", "Presence", 0, 10, 0.1f, 5, "");
        master = amount("master", "Master", -24, 6, 0.1f, -6, "dB");
        if (!collection)
        {
            juce::StringArray heads {tr("Classic amp model")};
            for (size_t i = headModels.size(); i < ampHeadLibrary::models.size(); ++i)
                heads.add(tr(ampHeadLibrary::models[i].name));
            expandedHead = parameter<juce::AudioParameterChoice>("expanded-head", "Expanded amp model", heads, 0);
        }
    }

    void fillInPluginDescription(juce::PluginDescription& target) const override { target = description(collection); }
    const juce::String getName() const override { return tr(collection ? collectionName : "Amp Head"); }
    bool usesCollection() const { return collection; }
    double getTailLengthSeconds() const override { return 0.04; }

    void setStateInformation(const void* data, int size) override
    {
        // Older Amp Head presets have the same seven normalized parameters without the expanded selector.
        constexpr auto legacyBytes = sizeof(int32_t) + originalControlCount * sizeof(float);
        if (!expandedHead || size != static_cast<int>(legacyBytes))
        {
            ParameterEffect::setStateInformation(data, size);
            return;
        }
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        if (stream.readInt() != 1) return;
        for (int i = 0; i < expandedHead->getParameterIndex(); ++i)
        {
            auto* control = getParameters()[i];
            const auto value = stream.readFloat();
            if (std::isfinite(value)) control->setValueNotifyingHost(std::clamp(value, 0.0f, 1.0f));
        }
        applySetting(*expandedHead, 0);
    }

    void prepareToPlay(double sampleRate, int maximumBlockSize) override
    {
        blockCapacity = std::max(1, maximumBlockSize);
        oversampling.initProcessing(static_cast<size_t>(blockCapacity));
        setLatencySamples(juce::roundToInt(oversampling.getLatencyInSamples()));
        rate = sampleRate * oversampling.getOversamplingFactor();

        preampBassSplit = coefficient(145);
        bassSplit = coefficient(260);
        trebleSplit = coefficient(2100);
        presenceSplit = coefficient(4100);
        dcBlock = coefficient(32);
        sagAttack = coefficient(35);
        sagRelease = coefficient(4);
        if (meadowVoicing)
            for (size_t i = 0; i < meadowCalibrations.size(); ++i)
                meadowFilters[i] = makeMeadowFilter(sampleRate, meadowCalibrations[i]);
        AmpHead::reset();
    }

    void reset() override
    {
        oversampling.reset();
        channels = {};
        meadowFilterState = {};
        activeMeadowFilter = meadowCalibrations.size();
        for (auto& knob : values) knob.reset(rate, 0.018);
        const auto modelIndex = activeProfile({});
        updateTargets(true, selectedProfile(modelIndex), {}, meadowFilterFor(modelIndex));
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const auto controls = expandedHead ? audition.playback(*this) : EffectControlValues{};
        const auto modelIndex = activeProfile(controls);
        const auto profile = selectedProfile(modelIndex);
        const auto meadowFilter = meadowFilterFor(modelIndex);
        if (activeMeadowFilter != meadowFilter)
        {
            meadowFilterState = {};
            activeMeadowFilter = meadowFilter;
        }
        updateTargets(false, profile, controls, meadowFilter);
        const auto inputHighPass = coefficient(profile.lowCut);
        const auto cascaded = usesCascade(modelIndex);
        juce::dsp::AudioBlock<float> block(audio);
        for (int offset = 0; offset < audio.getNumSamples(); offset += blockCapacity)
        {
            auto output = block.getSubBlock(static_cast<size_t>(offset),
                static_cast<size_t>(std::min(blockCapacity, audio.getNumSamples() - offset)));
            auto upsampled = oversampling.processSamplesUp(output);
            for (size_t frame = 0; frame < upsampled.getNumSamples(); ++frame)
            {
                const auto preamp = values[0].getNextValue();
                const auto bias = values[1].getNextValue();
                const auto sag = values[2].getNextValue();
                const auto lowGain = values[3].getNextValue();
                const auto midGain = values[4].getNextValue();
                const auto highGain = values[5].getNextValue();
                const auto presenceGain = values[6].getNextValue();
                const auto level = values[7].getNextValue();
                const auto tighten = values[8].getNextValue();
                const auto cascade = values[9].getNextValue();
                const auto biasOffset = softClip(bias);
                for (size_t lane = 0; lane < channels.size(); ++lane)
                {
                    auto& state = channels[lane];
                    auto& sample = upsampled.getChannelPointer(lane)[frame];
                    auto input = sample - lowPass(state.input, sample, inputHighPass);
                    if (cascaded) input -= tighten * lowPass(state.preampBass, input, preampBassSplit);
                    auto driven = softClip(preamp * input + bias) - biasOffset;
                    if (cascaded) driven = softClip(cascade * driven);
                    const auto low = lowPass(state.bass, driven, bassSplit);
                    const auto upperMid = lowPass(state.treble, driven, trebleSplit);
                    const auto shaped = lowGain * low + midGain * (upperMid - low) + highGain * (driven - upperMid);
                    const auto loudness = std::abs(shaped);
                    const auto envelope = lowPass(state.envelope, loudness, loudness > state.envelope ? sagAttack : sagRelease);
                    const auto power = softClip(shaped / (1.0f + sag * envelope));
                    const auto bright = power - lowPass(state.presence, power, presenceSplit);
                    const auto signal = power + presenceGain * bright;
                    sample = level * (signal - lowPass(state.dc, signal, dcBlock));
                }
            }
            oversampling.processSamplesDown(output);
            if (meadowFilter < meadowCalibrations.size())
                applyMeadowFilter(output, meadowFilters[meadowFilter]);
        }
    }

    juce::AudioProcessorEditor* createEditor() override;

protected:
    friend class AmpHeadEditor;
    juce::AudioParameterChoice& ampModel() const { return *model; }
    virtual size_t effectiveModelIndex() const { return static_cast<size_t>(model->getIndex()); }

    void applyAmpSettings(int selected, const std::array<float, 6>& settings)
    {
        const std::array controls {drive, bass, middle, treble, presence, master};
        for (size_t i = 0; i < controls.size(); ++i) applySetting(*controls[i], settings[i]);
        applySetting(*model, static_cast<float>(selected));
    }

    static void applySetting(juce::RangedAudioParameter& control, float value)
    {
        const auto normalized = control.convertTo0to1(value);
        if (normalized == control.getValue()) return;
        control.setValueNotifyingHost(normalized);
    }

private:
    friend class AmpHeadIvoryEditor;
    static constexpr size_t originalControlCount = 7;
    using Audition = EffectPresetAudition<originalControlCount + 1>;
    static constexpr size_t headSelection(int original, int expanded)
    {
        return static_cast<size_t>(expanded > 0 ? expanded + static_cast<int>(headModels.size()) - 1 : original);
    }

    size_t activeProfile(EffectControlValues controls) const
    {
        return expandedHead ? ampHeadLibrary::models[headSelection(controls.get(model), controls.get(expandedHead))].profile
                            : effectiveModelIndex();
    }

    static constexpr bool usesCascade(size_t profile)
    {
        return profile < collectionModels.size() || profile >= collectionModels.size() + headModels.size();
    }

    struct Profile { float input, bias, sag, bass, middle, treble, tighten = 0, cascade = 1, lowCut = 45; };
    static constexpr std::array profiles {
        Profile{0.85f, 0.02f, 0.07f, 0.6f, -0.7f, 1.2f},
        Profile{3.1f, 0.19f, 0.29f, 1.0f, 0.7f, -0.6f},
        Profile{7.0f, 0.11f, 0.13f, -1.5f, 1.8f, 1.0f}
    };
    static constexpr std::array collectionProfiles {
        Profile{1.20f, 0.04f, 0.08f, 1.0f, -2.6f, 2.0f, 0.16f, 1.05f},
        Profile{3.40f, 0.17f, 0.35f, 1.9f, 0.9f, -1.6f, 0.14f, 1.10f},
        Profile{2.95f, 0.10f, 0.20f, -1.2f, 1.6f, 2.9f, 0.30f, 1.35f},
        Profile{7.50f, 0.13f, 0.06f, 0.8f, 2.5f, 0.4f, 0.84f, 3.15f},
        Profile{8.80f, 0.07f, 0.26f, 3.3f, -2.0f, 2.2f, 0.48f, 3.8f},
        Profile{5.90f, 0.16f, 0.14f, -0.8f, 2.9f, 1.7f, 0.53f, 1.95f}
    };
    static constexpr std::array comboProfiles {
        Profile{0.72f, 0.00f, 0.00f, 0.1f, -1.3f, 1.5f, 0.05f},
        Profile{1.51f, 0.08f, 0.15f, 0.6f, -1.8f, 1.2f, 0.21f, 1.05f},
        Profile{2.65f, 0.18f, 0.37f, 1.4f, 1.0f, -1.1f, 0.08f, 1.14f},
        collectionProfiles[3]
    };

    static constexpr std::array extensionProfiles {
        Profile{8.5f, 0.10f, 0.46f, 4.0f, -1.7f, 1.5f, 0.25f, 3.40f, 34},
        Profile{9.4f, 0.15f, 0.07f, -1.6f, 2.8f, 1.7f, 0.82f, 3.40f, 58},
        Profile{0.93f, 0.025f, 0.035f, 0.35f, -2.2f, 2.0f, 0.10f, 1.02f, 43},
        Profile{1.60f, 0.025f, 0.08f, 2.0f, 1.2f, -1.0f, 0.06f, 1.02f, 22},
        Profile{0.87f, 0.0f, 0.0f, 0.25f, -1.7f, 2.35f, 0.12f, 1.0f, 36},
        Profile{2.25f, 0.16f, 0.21f, 1.5f, 2.8f, -1.7f, 0.04f, 1.34f, 25},
        Profile{0.88f, 0.005f, 0.01f, -0.65f, -0.45f, 1.7f, 0.11f, 1.0f, 55},
        Profile{1.46f, 0.025f, 0.03f, -0.15f, 1.9f, -0.35f, 0.06f, 1.12f, 66},
        Profile{2.72f, .035f, .045f, -1.2f, 1.4f, .9f, .29f, 1.48f, 90},
        Profile{.64f, 0, 0, -.3f, -.7f, 1.2f, .02f, 1.f, 68},
        Profile{9.85f, .12f, .21f, 1.4f, -.7f, 2.6f, .61f, 3.72f, 56},
        Profile{1.23f, .008f, .035f, 1.3f, .15f, .5f, .09f, 1.03f, 32},
        Profile{6.85f, .11f, .18f, -.9f, 2.15f, 1.25f, .61f, 2.64f, 67},
        Profile{.84f, .005f, .018f, .48f, -1.95f, 2.32f, .065f, 1.f, 51},
        Profile{1.12f, .018f, .028f, .5f, -.9f, 1.3f, .12f, 1.04f, 48},
        Profile{7.45f, .085f, .055f, -.6f, .9f, 2.9f, .8f, 2.95f, 80},
        Profile{2.18f, .07f, .095f, -.55f, 1.9f, -.65f, .19f, 1.3f, 93},
        Profile{1.79f, .026f, .023f, -1.75f, 1.05f, 2.25f, .23f, 1.19f, 115},
        Profile{.76f, .003f, .005f, -1.55f, .15f, 2.35f, .13f, 1.f, 74},
        Profile{1.53f, .065f, .17f, .45f, -1.6f, 1.9f, .12f, 1.09f, 57},
        Profile{4.35f, 0.14f, 0.18f, 0.3f, 2.15f, 1.25f, 0.37f, 1.63f, 45.0f},
        Profile{10.9f, 0.085f, 0.08f, -1.6f, 2.7f, 1.3f, 0.83f, 3.6f, 65.0f},
        Profile{9.6f, 0.115f, 0.1f, 0.6f, 1.9f, 1.9f, 0.93f, 3.36f, 83.0f},
        Profile{4.12f, 0.195f, 0.17f, 0.15f, 2.0f, -0.52f, 0.43f, 1.76f, 43.0f},
        Profile{1.07f, 0.014f, 0.036f, 0.6f, -0.15f, 1.8f, 0.11f, 1.035f, 41.0f},
        Profile{9.0f, 0.138f, 0.1f, -0.7f, 2.65f, 0.35f, 0.7f, 3.05f, 58.0f},
        Profile{1.42f, 0.06f, 0.24f, 2.0f, 1.25f, -2.0f, 0.035f, 1.0f, 22.0f},
        Profile{2.0f, 0.055f, 0.15f, 2.45f, 1.75f, -0.35f, 0.065f, 1.09f, 21.0f},
        Profile{1.25f, 0.026f, 0.16f, 0.28f, -1.4f, 2.15f, 0.09f, 1.035f, 51.0f},
        Profile{2.43f, 0.108f, 0.225f, -1.15f, 0.75f, 2.5f, 0.22f, 1.27f, 61.0f},
        Profile{3.0f, 0.155f, 0.38f, 0.54f, 1.82f, -0.07f, 0.19f, 1.18f, 41.0f},
        Profile{6.8f, 0.12f, 0.12f, -0.45f, 2.45f, 1.1f, 0.66f, 2.3f, 62.0f},
        Profile{1.55f, 0.045f, 0.2f, 1.15f, -1.0f, 1.15f, 0.12f, 1.09f, 38.0f},
        Profile{2.13f, 0.124f, 0.27f, 0.64f, 0.86f, -0.43f, 0.1f, 1.14f, 47.0f},
        Profile{2.81f, 0.26f, 0.47f, -1.15f, 2.35f, -0.65f, 0.09f, 1.16f, 96.0f},
        Profile{0.92f, 0.019f, 0.029f, 1.0f, -0.4f, 1.63f, 0.11f, 1.03f, 36.0f},
        Profile{4.25f, 0.215f, 0.23f, -0.72f, 1.4f, 2.35f, 0.42f, 1.54f, 50.0f},
        Profile{3.1f, 0.115f, 0.255f, -0.62f, 1.25f, 2.16f, 0.26f, 1.36f, 48.0f},
        Profile{7.1f, 0.155f, 0.26f, 0.55f, 2.05f, -0.25f, 0.52f, 2.77f, 52.0f},
        Profile{10.1f, 0.07f, 0.09f, 0.15f, 1.6f, 0.6f, 0.93f, 3.56f, 72.0f},
        Profile{4.85f, 0.225f, 0.345f, 1.6f, 1.6f, -1.4f, 0.21f, 1.46f, 39.0f},
        Profile{3.3f, 0.175f, 0.34f, -0.12f, 1.95f, 0.62f, 0.22f, 1.23f, 59.0f},
        Profile{5.2f, 0.18f, 0.205f, 0.6f, 2.3f, -0.32f, 0.45f, 2.03f, 47.0f},
        Profile{8.5f, 0.1f, 0.13f, 0.55f, 1.65f, 0.85f, 0.89f, 3.24f, 75.0f},
        Profile{2.55f, 0.146f, 0.31f, 0.74f, 0.85f, 0.26f, 0.2f, 1.39f, 43.0f},
        Profile{11.0f, 0.075f, 0.075f, 1.1f, 0.22f, 1.35f, 0.96f, 3.76f, 76.0f},
        Profile{9.85f, 0.09f, 0.14f, 3.65f, -1.9f, 1.8f, 0.63f, 3.65f, 58.0f},
        Profile{9.7f, 0.13f, 0.26f, 3.0f, 1.12f, -0.85f, 0.69f, 3.44f, 56.0f},
        Profile{2.22f, 0.105f, 0.19f, -0.3f, 1.33f, 1.52f, 0.265f, 1.16f, 57.0f},
        Profile{2.05f, 0.15f, 0.275f, 0.72f, 0.46f, 1.05f, 0.18f, 1.2f, 48.0f},
        Profile{1.08f, 0.038f, 0.09f, 1.4f, -0.2f, 0.9f, 0.09f, 1.035f, 37.0f},
        Profile{1.48f, 0.074f, 0.21f, 0.84f, 0.4f, 0.56f, 0.1f, 1.07f, 42.0f},
        Profile{3.04f, 0.143f, 0.2f, -0.67f, 1.65f, 1.74f, 0.33f, 1.43f, 61.0f}
    };
    static_assert(extensionProfiles.size() == studioExtensions.size());
    static_assert(firstStudioExtension == collectionProfiles.size() + profiles.size() + comboProfiles.size());
    static_assert(ampHeadLibrary::models.size() == firstVintageExtension);

    struct MeadowCalibration
    {
        size_t model;
        float inputTrim, lowShelf, midPeak, highShelf, outputTrim;
    };

    // Amp-only measurements at the factory settings. The analog-style controls still shape the signal.
    static constexpr std::array meadowCalibrations {
        MeadowCalibration{silverline, -8.5f, -0.6f, 2.5f, 18.0f, 7.5f},
        MeadowCalibration{chromeTriple, 14.0f, 1.3f, 7.5f, 14.2f, -6.1f},
        MeadowCalibration{firstExpandedModel + 1, 14.0f, 9.0f, 4.0f, 14.8f, -6.2f},
        MeadowCalibration{firstExpandedModel + 9, 11.8f, 7.5f, 2.6f, 14.5f, -8.0f},
        MeadowCalibration{firstExpandedModel + 23, 14.0f, 3.3f, 4.3f, 18.0f, -6.1f},
    };

    struct MeadowFilter
    {
        // Normalized biquad coefficients in b0, b1, b2, a1, a2 order.
        std::array<std::array<float, 5>, 3> coefficients {};
        float outputGain = 1.0f;
    };

    static MeadowFilter makeMeadowFilter(double sampleRate, const MeadowCalibration& calibration)
    {
        using IIR = juce::dsp::IIR::ArrayCoefficients<double>;
        const auto at = [sampleRate](double hz) { return std::min(hz, sampleRate * 0.45); };
        const auto gain = [](float db) { return juce::Decibels::decibelsToGain(static_cast<double>(db)); };
        const std::array sections {
            IIR::makeLowShelf(sampleRate, at(290), 0.70710678, gain(calibration.lowShelf)),
            IIR::makePeakFilter(sampleRate, at(1250), 0.85, gain(calibration.midPeak)),
            IIR::makeHighShelf(sampleRate, at(2900), 0.70710678, gain(calibration.highShelf))
        };
        MeadowFilter result;
        for (size_t i = 0; i < sections.size(); ++i)
        {
            const auto& c = sections[i];
            result.coefficients[i] = {static_cast<float>(c[0] / c[3]), static_cast<float>(c[1] / c[3]),
                static_cast<float>(c[2] / c[3]), static_cast<float>(c[4] / c[3]), static_cast<float>(c[5] / c[3])};
        }
        result.outputGain = static_cast<float>(gain(calibration.outputTrim));
        return result;
    }

    size_t meadowFilterFor(size_t modelIndex) const
    {
        if (meadowVoicing)
            for (size_t i = 0; i < meadowCalibrations.size(); ++i)
                if (meadowCalibrations[i].model == modelIndex) return i;
        return meadowCalibrations.size();
    }

    void applyMeadowFilter(juce::dsp::AudioBlock<float> block, const MeadowFilter& filter)
    {
        const juce::ScopedNoDenormals noDenormals;
        for (size_t lane = 0; lane < block.getNumChannels(); ++lane)
        {
            auto* samples = block.getChannelPointer(lane);
            auto& state = meadowFilterState[lane];
            for (size_t frame = 0; frame < block.getNumSamples(); ++frame)
            {
                auto value = samples[frame];
                for (size_t band = 0; band < filter.coefficients.size(); ++band)
                {
                    const auto& c = filter.coefficients[band];
                    auto& z = state[band];
                    const auto filtered = value * c[0] + z[0];
                    z[0] = value * c[1] - filtered * c[3] + z[1];
                    z[1] = value * c[2] - filtered * c[4];
                    value = filtered;
                }
                samples[frame] = value * filter.outputGain;
            }
        }
    }

    void updateTargets(bool immediate, const Profile& profile, EffectControlValues controls, size_t meadowFilter)
    {
        const auto driveValue = controls.get(drive);
        const auto inputTrim = meadowFilter < meadowCalibrations.size()
            ? meadowCalibrations[meadowFilter].inputTrim * std::min(driveValue / 5.0f, 1.0f) : 0.0f;
        const std::array targets {
            profile.input * juce::Decibels::decibelsToGain((driveValue - 5) * 3.0f + inputTrim),
            profile.bias, profile.sag,
            juce::Decibels::decibelsToGain(profile.bass + (controls.get(bass) - 5) * 1.8f),
            juce::Decibels::decibelsToGain(profile.middle + (controls.get(middle) - 5) * 1.8f),
            juce::Decibels::decibelsToGain(profile.treble + (controls.get(treble) - 5) * 1.8f),
            juce::Decibels::decibelsToGain((controls.get(presence) - 5) * 1.25f) - 1.0f,
            juce::Decibels::decibelsToGain(controls.get(master)), profile.tighten, profile.cascade
        };
        for (size_t i = 0; i < values.size(); ++i)
            if (immediate) values[i].setCurrentAndTargetValue(targets[i]);
            else values[i].setTargetValue(targets[i]);
    }

    static Profile selectedProfile(size_t index)
    {
        if (index >= firstStudioExtension) return extensionProfiles[index - firstStudioExtension];
        if (index < collectionProfiles.size()) return collectionProfiles[index];
        index -= collectionProfiles.size();
        if (index < profiles.size()) return profiles[index];
        return comboProfiles[index - profiles.size()];
    }

    static float softClip(float value) { return value / std::sqrt(1.0f + value * value); }
    static float lowPass(float& history, float value, float coefficient)
    {
        history += coefficient * (value - history);
        return history;
    }
    float coefficient(double hz) const
    {
        return static_cast<float>(-std::expm1(-juce::MathConstants<double>::twoPi * hz / rate));
    }

    struct Channel { float input = 0, preampBass = 0, bass = 0, treble = 0, presence = 0, dc = 0, envelope = 0; };
    const bool collection, meadowVoicing;
    std::array<Channel, 2> channels {};
    std::array<MeadowFilter, meadowCalibrations.size()> meadowFilters {};
    std::array<std::array<std::array<float, 2>, 3>, 2> meadowFilterState {};
    size_t activeMeadowFilter = meadowCalibrations.size();
    juce::dsp::Oversampling<float> oversampling {2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true};
    std::array<juce::SmoothedValue<float>, 10> values;
    juce::AudioParameterChoice* model;
    juce::AudioParameterChoice* expandedHead = nullptr;
    juce::AudioParameterFloat *drive, *bass, *middle, *treble, *presence, *master;
    int blockCapacity = 1;
    double rate = 192000;
    float preampBassSplit = 0, bassSplit = 0, trebleSplit = 0, presenceSplit = 0, dcBlock = 0, sagAttack = 0, sagRelease = 0;
    Audition audition;
};
}
