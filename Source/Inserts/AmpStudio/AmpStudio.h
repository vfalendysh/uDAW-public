#pragma once

#include "AmpCabinetArt.h"

#include "AmpHead.h"
#include "AmpStudioPresets.h"
#include "../../Shared/Ui/PluginPresetPanel.h"
#include "../../Shared/Ui/PluginValueButton.h"
#include "../CabinetIR/CabinetIR.h"
#include <optional>

namespace studio
{
class AmpStudioEditor;

class AmpStudio : public AmpHead
{
public:
    static constexpr auto id = "udaw.amp-studio";
    static constexpr auto name = "Amp Studio";
    static constexpr auto presetExtension = ".udawamp";
    static constexpr int firstExtensionRig = 12;
    static constexpr int firstVintageRig = 32;
    static constexpr int firstMeadowRig = 36;
    static constexpr int firstCombo = static_cast<int>(collectionModels.size() + headModels.size());
    static juce::PluginDescription description() { return describe(id, name, 334); }

    explicit AmpStudio(bool meadowEdition = false) : AmpHead(true, true, meadowEdition), meadowRig(meadowEdition), custom(cabinetWork)
    {
        juce::StringArray voices {tr("Cabinet bypass")};
        for (size_t i = 0; i < CabinetIR::legacyFactoryCount; ++i) voices.add(tr(CabinetIR::factoryNames[i]));
        voices.add(tr("Custom WAV IR"));
        cabinet = parameter<juce::AudioParameterChoice>("cabinet", "Cabinet", voices, cabinetChoice(Factory::twin));
        microphone = options("microphone", "Microphone", {"Dynamic", "Ribbon", "Condenser"});
        position = amount("position", "Speaker position", 0, 100, 1, 32, "%");
        distance = amount("distance", "Mic distance", 2, 60, 1, 8, "cm");
        angle = amount("angle", "Mic angle", 0, 60, 1, 0, "Â°");
        modulation = options("modulation", "Stereo effect", {"Off", "Chorus", "Vibrato"}, 1);
        micProfile = options("micProfile", "Mic profile", {"Generic", "Cardioid Dynamic", "Studio Condenser",
            "Flat Dynamic", "Figure-8 Ribbon", "Focused Ribbon"});
        previousParameterCount = getParameters().size();
        micX[0] = amount("mic-x", "Mic 1 horizontal offset", -125, 125, 0.25f, 0, "%");
        micY[0] = amount("mic-y", "Mic 1 vertical offset", -125, 125, 0.25f, 0, "%");
        secondMic = parameter<juce::AudioParameterBool>("mic2", "Second microphone", false);
        secondProfile = options("mic2Profile", "Mic 2 profile", {"Dynamic", "Cardioid Dynamic", "Studio Condenser",
            "Flat Dynamic", "Figure-8 Ribbon", "Focused Ribbon"}, 4);
        micX[1] = amount("mic2-x", "Mic 2 horizontal offset", -125, 125, 0.25f, 40, "%");
        micY[1] = amount("mic2-y", "Mic 2 vertical offset", -125, 125, 0.25f, -12, "%");
        secondDistance = amount("mic2Distance", "Mic 2 distance", 2, 60, 1, 22, "cm");
        secondAngle = amount("mic2Angle", "Mic 2 angle", 0, 60, 1, 16, "Â°");
        micBlend = amount("micBlend", "Mic 2 blend", 0, 100, 1, 40, "%");
        roomType = options("roomType", "Room", {"Off", "Small room", "Studio", "Hall", "Arena"});
        roomLevel = amount("roomLevel", "Room mix", 0, 100, 1, 23, "%");
        versionThreeParameterCount = getParameters().size();
        juce::StringArray models {tr("Classic selection")};
        for (size_t i = 0; i < originalExtensionCount; ++i) models.add(tr(studioExtensions[i].name));
        modelExtension = parameter<juce::AudioParameterChoice>("studio-model", "Additional amp model", models, 0);
        versionFourParameterCount = getParameters().size();
        juce::StringArray bassModels {tr("Use other amp selection")};
        for (size_t i = originalExtensionCount; i < firstVintageExtension - firstStudioExtension; ++i)
            bassModels.add(tr(studioExtensions[i].name));
        bassExtension = parameter<juce::AudioParameterChoice>("bass-amp-model", "Bass amp model", bassModels, 0);
        juce::StringArray vintageModels {tr("Use other amp selection")};
        for (size_t i = firstVintageExtension - firstStudioExtension; i < firstMeadowExtension - firstStudioExtension; ++i)
            vintageModels.add(tr(studioExtensions[i].name));
        vintageExtension = parameter<juce::AudioParameterChoice>("vintage-combo-model", "Vintage combo model", vintageModels, 0);
        baseParameterCount = getParameters().size();
        if (meadowRig)
        {
            firstMic = parameter<juce::AudioParameterBool>("mic1-enabled", "Mic 1 enabled", true);
            micLevel[0] = amount("mic1-level", "Mic 1 level", 0, 100, 1, 100, "%");
            micLevel[1] = amount("mic2-level", "Mic 2 level", 0, 100, 1, 40, "%");
            secondGeneric = options("mic2-generic", "Mic 2 generic profile", {"Dynamic", "Ribbon", "Condenser"});
            for (size_t i = 0; i < micPlacement.size(); ++i)
            {
                const auto number = juce::String(i + 1);
                micPlacement[i] = parameter<juce::AudioParameterChoice>("mic" + number + "-placement",
                    "Mic " + number + " placement", juce::StringArray{tr("Front"), tr("Overhead"), tr("Room Corner")}, 0);
            }
            for (size_t i = 0; i < roomMic.size(); ++i)
            {
                const auto number = juce::String(i + 1);
                const auto prefix = "mic" + number + "-room-";
                const auto title = "Mic " + number + " room ";
                roomMic[i] = {amount(prefix + "across", title + "horizontal position", -150, 150, .25f, 24, "cm"),
                              amount(prefix + "height", title + "height relative to cabinet center", -115, 115, .25f, 15, "cm"),
                              amount(prefix + "depth", title + "distance from cabinet face", 8, 135, .25f, 30, "cm")};
            }
            juce::StringArray meadowModels {tr("Use other amp selection")};
            // Keep the original parameter's range stable for saved sessions and host automation.
            for (size_t i = firstMeadowExtension; i < firstExpandedModel; ++i)
                meadowModels.add(tr(studioExtensions[i - firstStudioExtension].name));
            meadowExtension = parameter<juce::AudioParameterChoice>("meadow-amp-model", "Sound Meadow amp model", meadowModels, 0);
            juce::StringArray expandedModels {tr("Use other amp selection")};
            for (size_t i = firstExpandedModel - firstStudioExtension; i < studioExtensions.size(); ++i)
                expandedModels.add(tr(studioExtensions[i].name));
            expandedExtension = parameter<juce::AudioParameterChoice>("meadow-classic-model", "Sound Meadow classic amp model",
                expandedModels, 0);
            micStereoPair = parameter<juce::AudioParameterBool>("mic-stereo-pair", "Stereo Pair", false);
            micPan[0] = amount("mic1-pan", "Mic 1 pan", -100, 100, 1, 0, "%");
            micPan[1] = amount("mic2-pan", "Mic 2 pan", -100, 100, 1, 0, "%");
        }
    }

    void fillInPluginDescription(juce::PluginDescription& target) const override { target = description(); }
    const juce::String getName() const override { return tr(name); }
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        const auto input = layout.getMainInputChannelSet();
        const auto output = layout.getMainOutputChannelSet();
        return (input == juce::AudioChannelSet::mono() &&
                (output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo())) ||
               (input == juce::AudioChannelSet::stereo() && output == input);
    }
    double getTailLengthSeconds() const override
    {
        constexpr std::array lengths {0.52, 1.1, 1.7, 3.2, 5.5};
        // Hosts can cache a VST3's tail at instantiation, before a room is selected.
        if (wrapperType == wrapperType_VST3) return lengths.back();
        return roomLevel->get() > 0 ? lengths[static_cast<size_t>(roomType->getIndex())] : lengths.front();
    }

    void loadFactoryRig(int index)
    {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(factoryRigCount()))) return;
        const auto& rig = factoryRigs[static_cast<size_t>(index)];
        const auto extra = rig.model >= firstStudioExtension;
        applyAmpSettings(extra ? ampModel().getIndex() : rig.model, rig.amp);
        if (static_cast<size_t>(rig.speaker) < CabinetIR::legacyFactoryCount)
            applySetting(*cabinet, static_cast<float>(cabinetChoice(rig.speaker)));
        applySetting(*microphone, static_cast<float>(rig.mic));
        applySetting(*micProfile, 0);
        applySetting(*position, rig.speakerPosition);
        applySetting(*distance, rig.micDistance);
        applySetting(*angle, rig.micAngle);
        applySetting(*modulation, static_cast<float>(rig.stereoEffect));
        for (int i = previousParameterCount; i < versionThreeParameterCount; ++i)
            getParameters()[i]->setValueNotifyingHost(getParameters()[i]->getDefaultValue());
        for (int i = baseParameterCount; i < getParameters().size(); ++i)
            getParameters()[i]->setValueNotifyingHost(getParameters()[i]->getDefaultValue());
        applySetting(*roomType, static_cast<float>(rig.room));
        applySetting(*roomLevel, rig.roomMix);
        const auto vintage = rig.model >= firstVintageExtension && rig.model < firstMeadowExtension;
        const auto bassModel = rig.model >= firstBassExtension && rig.model < firstVintageExtension;
        applySetting(*modelExtension, extra && rig.model < firstBassExtension ? static_cast<float>(rig.model - firstStudioExtension + 1) : 0);
        applySetting(*bassExtension, bassModel ? static_cast<float>(rig.model - firstBassExtension + 1) : 0);
        applySetting(*vintageExtension, vintage ? static_cast<float>(rig.model - firstVintageExtension + 1) : 0);
        if (expandedExtension && rig.model >= firstExpandedModel)
            applySetting(*expandedExtension, static_cast<float>(rig.model - firstExpandedModel + 1));
        else if (meadowExtension && rig.model >= firstMeadowExtension)
            applySetting(*meadowExtension, static_cast<float>(rig.model - firstMeadowExtension + 1));
    }

    juce::MemoryBlock captureRig()
    {
        const juce::ScopedLock lock(getCallbackLock());
        juce::MemoryBlock state;
        getStateInformation(state);
        return state;
    }

    size_t factoryRigCount() const { return meadowRig ? factoryRigs.size() : firstMeadowRig; }

    static Type factoryRigType(size_t index) { return studioAmpType(static_cast<size_t>(factoryRigs[index].model)); }

    juce::String savePreset(const juce::File& file)
    {
        if (!file.hasFileExtension(presetExtension)) return "Use the .udawamp extension for Amp Studio presets.";
        const auto state = captureRig();
        const juce::TemporaryFile temporary(file);
        auto stream = temporary.getFile().createOutputStream();
        if (!stream || !stream->writeInt(presetMagic) || !stream->writeInt(1) ||
            !stream->write(state.getData(), state.getSize())) return "Could not save the amp preset.";
        stream->flush();
        if (stream->getStatus().failed()) return "Could not save the amp preset.";
        stream.reset();
        return temporary.overwriteTargetFileWithTemporary() ? juce::String{} : "Could not save the amp preset.";
    }

    juce::String openPreset(const juce::File& file)
    {
        juce::MemoryBlock state;
        if (const auto error = readPreset(file, state); error.isNotEmpty()) return error;
        {
            const juce::ScopedLock lock(getCallbackLock());
            if (!restoreRig(state.getData(), static_cast<int>(state.getSize()), true)) return invalidPreset;
        }
        notifyRigChange();
        return {};
    }

    juce::String previewPreset(const SoundPresetBrowser::Patch& patch)
    {
        auto next = std::make_unique<AmpStudio>(meadowRig);
        if (patch.isFactory())
        {
            if (patch.preset >= factoryRigCount()) return invalidPreset;
            const auto original = captureRig();
            next->setStateInformation(original.getData(), static_cast<int>(original.getSize()));
            next->loadFactoryRig(static_cast<int>(patch.preset));
        }
        else
        {
            juce::MemoryBlock state;
            if (const auto error = readPreset(patch.file, state); error.isNotEmpty()) return error;
            if (!next->restoreRig(state.getData(), static_cast<int>(state.getSize()), true)) return invalidPreset;
        }
        prepareAudition(*next);
        {
            const juce::ScopedLock lock(getCallbackLock());
            if (next->capacity != capacity || next->rate != rate) next->prepareToPlay(rate, capacity);
            presetPreview.swap(next);
        }
        return {};
    }

    void finishPresetPreview(bool use)
    {
        std::unique_ptr<AmpStudio> preview;
        {
            const juce::ScopedLock lock(getCallbackLock());
            presetPreview.swap(preview);
            if (use && preview)
            {
                const auto state = preview->captureRig();
                setStateInformation(state.getData(), static_cast<int>(state.getSize()));
                auditionPower = {};
                auditionGain.setCurrentAndTargetValue(1);
            }
        }
        if (use && preview) notifyRigChange();
    }

    void restoreEditorRig(const juce::MemoryBlock& state)
    {
        {
            const juce::ScopedLock lock(getCallbackLock());
            setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        }
        notifyRigChange();
    }

    void auditionRig(const juce::MemoryBlock* rig, const juce::MemoryBlock* referenceRig)
    {
        std::unique_ptr<AmpStudio> next;
        if (referenceRig)
        {
            next = std::make_unique<AmpStudio>(meadowRig);
            next->setStateInformation(referenceRig->getData(), static_cast<int>(referenceRig->getSize()));
            prepareAudition(*next);
        }
        {
            const juce::ScopedLock lock(getCallbackLock());
            if (rig) setStateInformation(rig->getData(), static_cast<int>(rig->getSize()));
            if (next && (next->capacity != capacity || next->rate != rate)) next->prepareToPlay(rate, capacity);
            if (reference && next && rig) std::swap(auditionPower[0], auditionPower[1]);
            else auditionPower = {};
            reference.swap(next);
        }
        if (rig) notifyRigChange();
    }

    void prepareToPlay(double sampleRate, int frames) override
    {
        AmpHead::prepareToPlay(sampleRate, frames);
        capacity = std::max(1, frames);
        alternate.setSize(2, capacity);
        monoWork.setSize(2, capacity);
        referenceBuffer.setSize(2, capacity);
        roomBuffer.setSize(2, capacity);
        bypassDelay.setMaximumDelayInSamples(getLatencySamples());
        bypassDelay.prepare({sampleRate, static_cast<juce::uint32>(capacity), 2});
        bypassDelay.setDelay(static_cast<float>(getLatencySamples()));
        rate = sampleRate;
        room.setSampleRate(rate);
        roomDelay.setMaximumDelayInSamples(juce::roundToInt(rate * 0.08) + 4);
        roomDelay.prepare({rate, static_cast<juce::uint32>(capacity), 2});
        for (auto& mic : micHistory)
            for (auto& channel : mic) channel.resize(static_cast<size_t>(std::ceil(rate * (meadowRig ? 0.022 : 0.003))) + 3);
        for (size_t i = 0; i < cabinets.size(); ++i)
        {
            const auto speaker = static_cast<Factory>(i);
            if (i >= CabinetIR::legacyFactoryCount && speaker != compactJazzSpeaker &&
                std::find(bassSpeakers.begin(), bassSpeakers.end(), speaker) == bassSpeakers.end() &&
                (!meadowRig || std::none_of(factoryRigs.begin() + firstMeadowRig, factoryRigs.end(),
                    [speaker](const auto& rig) { return rig.speaker == speaker; }))) continue;
            if (!cabinets[i])
            {
                cabinets[i] = std::make_unique<CabinetIR>(cabinetWork);
                cabinets[i]->loadFactory(static_cast<Factory>(i));
            }
            cabinets[i]->prepareToPlay(rate, capacity);
        }

        custom.prepareToPlay(rate, capacity);
        chorus.setMaximumDelayInSamples(juce::roundToInt(rate * 0.018) + 4);
        chorus.prepare({rate, static_cast<juce::uint32>(capacity), 2});
        if (reference) reference->prepareToPlay(rate, capacity);
        if (presetPreview) presetPreview->prepareToPlay(rate, capacity);
        auditionPower = {};
        auditionGain.reset(rate, 0.045);
        auditionGain.setCurrentAndTargetValue(1);
        reset();
    }

    void reset() override
    {
        AmpHead::reset();
        bypassDelay.reset();
        if (reference) reference->reset();
        if (presetPreview) presetPreview->reset();
        custom.reset();
        for (auto& voice : cabinets)
            if (voice) voice->reset();
        chorus.reset();
        chorusPhase = 0;
        micState = {};
        micCursor = 0;
        for (auto& mic : micHistory)
            for (auto& channel : mic) std::fill(channel.begin(), channel.end(), 0.0f);
        room.reset();
        roomDelay.reset();
        activeRoom = -1;
        roomWet.reset(rate, 0.03);
        roomWet.setCurrentAndTargetValue(0);
        activeCabinet = selectedCabinet();
        for (auto* value : {&leftWet, &rightWet, &micBalance, &micGain[0], &micGain[1]})
            value->reset(rate, 0.015);
        for (auto& filter : micFilters)
            for (auto& value : filter) value.reset(rate, 0.015);
        for (auto& weight : micSpeakerMix) weight.reset(rate, 0.015);
        for (auto& pan : micOutputPan) pan.reset(rate, 0.015);
        updateMic(true, effectiveModelIndex(), activeCabinet);
        updateChorus(true);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        const juce::ScopedNoDenormals noDenormals;
        if (audio.getNumChannels() == 0 || audio.getNumSamples() == 0 || monoWork.getNumSamples() == 0) return;
        trackBypassInput(audio, 0, audio.getNumSamples(), false);
        if (audio.getNumChannels() == 1)
        {
            for (int start = 0; start < audio.getNumSamples(); start += capacity)
            {
                const auto frames = std::min(capacity, audio.getNumSamples() - start);
                for (int side = 0; side < 2; ++side) monoWork.copyFrom(side, 0, audio, 0, start, frames);
                juce::AudioBuffer<float> stereo(monoWork.getArrayOfWritePointers(), 2, frames);
                processStereo(stereo, midi, true);
                audio.copyFrom(0, start, stereo.getReadPointer(0), frames, 0.5f);
                audio.addFrom(0, start, stereo, 1, 0, frames, 0.5f);
            }
            return;
        }
        if (getTotalNumInputChannels() == 1)
            audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
        processStereo(audio, midi, false);
    }

    void processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        const juce::ScopedNoDenormals noDenormals;
        if (audio.getNumChannels() == 0 || monoWork.getNumSamples() == 0) return;
        const bool monoOutput = audio.getNumChannels() == 1;
        const auto rightInput = !monoOutput && getMainBusNumInputChannels() > 1 ? 1 : 0;
        for (int offset = 0; offset < audio.getNumSamples(); offset += capacity)
        {
            const auto frames = std::min(capacity, audio.getNumSamples() - offset);
            monoWork.copyFrom(0, 0, audio, 0, offset, frames);
            monoWork.copyFrom(1, 0, audio, rightInput, offset, frames);
            juce::AudioBuffer<float> wet(monoWork.getArrayOfWritePointers(), 2, frames);
            processStereo(wet, midi, monoOutput);
            trackBypassInput(audio, offset, frames, true);
        }
    }

private:
    void trackBypassInput(juce::AudioBuffer<float>& audio, int offset, int frames, bool bypassed)
    {
        auto* left = audio.getWritePointer(0, offset);
        auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1, offset) : nullptr;
        const bool stereoInput = right && getMainBusNumInputChannels() > 1;
        for (int i = 0; i < frames; ++i)
        {
            bypassDelay.pushSample(0, left[i]);
            bypassDelay.pushSample(1, stereoInput ? right[i] : left[i]);
            const auto leftDry = bypassDelay.popSample(0);
            const auto rightDry = bypassDelay.popSample(1);
            if (bypassed)
            {
                left[i] = leftDry;
                if (right) right[i] = rightDry;
            }
        }
    }

    void processStereo(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, bool monoOutput)
    {
        if (presetPreview && !isNonRealtime())
        {
            presetPreview->processRig(audio, midi, monoOutput);
            return;
        }
        if (!reference)
        {
            processRig(audio, midi, monoOutput);
            auditionGain.setTargetValue(1);
            auditionGain.applyGain(audio, audio.getNumSamples());
            return;
        }
        for (int start = 0; start < audio.getNumSamples(); start += capacity)
        {
            const auto frames = std::min(capacity, audio.getNumSamples() - start);
            std::array out {audio.getWritePointer(0, start), audio.getWritePointer(1, start)};
            std::array ref {referenceBuffer.getWritePointer(0), referenceBuffer.getWritePointer(1)};
            for (size_t channel = 0; channel < out.size(); ++channel)
                juce::FloatVectorOperations::copy(ref[channel], out[channel], frames);
            juce::AudioBuffer<float> primary(out.data(), 2, frames), secondary(ref.data(), 2, frames);
            processRig(primary, midi, monoOutput);
            reference->processRig(secondary, midi, monoOutput);
            const auto weight = -std::expm1(-frames / (rate * 0.32));
            for (size_t side = 0; side < auditionPower.size(); ++side)
            {
                const auto& block = side == 0 ? primary : secondary;
                const auto left = block.getRMSLevel(0, 0, frames);
                const auto right = block.getRMSLevel(1, 0, frames);
                const auto power = 0.5 * (static_cast<double>(left) * left + static_cast<double>(right) * right);
                auditionPower[side] += weight * (power - auditionPower[side]);
            }
            // Match both rigs to the quieter one, without boosting the input noise floor.
            constexpr double gate = 1e-9;
            if (auditionPower[0] > gate && auditionPower[1] > gate)
                auditionGain.setTargetValue(static_cast<float>(std::clamp(std::sqrt(auditionPower[1] / auditionPower[0]), 0.0631, 1.0)));
            auditionGain.applyGain(primary, frames);
        }
    }

    void processRig(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, bool monoOutput)
    {
        AmpHead::processBlock(audio, midi);
        if (alternate.getNumSamples() == 0) return;
        const auto model = effectiveModelIndex();
        const auto next = selectedCabinet(model);
        updateMic(false, model, next);
        updateChorus(false);
        for (int start = 0; start < audio.getNumSamples(); start += capacity)
        {
            std::array output {audio.getWritePointer(0, start), audio.getWritePointer(1, start)};
            const auto frames = std::min(capacity, audio.getNumSamples() - start);
            juce::AudioBuffer<float> block(output.data(), 2, frames);
            processChorus(block);
            if (next != activeCabinet)
            {
                std::array other {alternate.getWritePointer(0), alternate.getWritePointer(1)};
                juce::AudioBuffer<float> prior(other.data(), 2, frames);
                for (int channel = 0; channel < 2; ++channel) prior.copyFrom(channel, 0, block, channel, 0, frames);
                processCabinet(activeCabinet, prior, midi);
                if (auto* target = cabinetFor(next)) target->reset();
                processCabinet(next, block, midi);
                const auto fade = std::min(64, frames);
                for (int channel = 0; channel < 2; ++channel)
                    for (int i = 0; i < fade; ++i)
                        output[static_cast<size_t>(channel)][i] = std::lerp(other[static_cast<size_t>(channel)][i],
                            output[static_cast<size_t>(channel)][i], static_cast<float>(i + 1) / static_cast<float>(fade));
                activeCabinet = next;
            }
            else processCabinet(next, block, midi);
            if (next != 0) processMic(block, monoOutput);
            processRoom(block);
        }
    }

public:
    size_t effectiveModelIndex() const override
    {
        if (const auto expanded = expandedExtension ? expandedExtension->getIndex() : 0; expanded != 0)
            return static_cast<size_t>(firstExpandedModel + expanded - 1);
        if (const auto meadow = meadowExtension ? meadowExtension->getIndex() : 0; meadow != 0)
            return static_cast<size_t>(firstMeadowExtension + meadow - 1);
        if (const auto vintage = vintageExtension->getIndex(); vintage != 0)
            return static_cast<size_t>(firstVintageExtension + vintage - 1);
        if (const auto bassChoice = bassExtension->getIndex(); bassChoice != 0)
            return static_cast<size_t>(firstBassExtension + bassChoice - 1);
        const auto extra = modelExtension->getIndex();
        return extra == 0 ? AmpHead::effectiveModelIndex() : static_cast<size_t>(firstStudioExtension + extra - 1);
    }

    bool isCombo() const { return comboCabinet(effectiveModelIndex()).has_value(); }
    bool isStereoJazz() const
    {
        const auto selected = effectiveModelIndex();
        return selected == firstCombo || selected == compactJazz || selected == metroJazz;
    }
    juce::String comboSpeaker() const
    {
        const auto speaker = comboCabinet(effectiveModelIndex());
        if (!speaker) return {};
        return tr(CabinetIR::factoryNames[static_cast<size_t>(*speaker)]);
    }

    juce::String customName()
    {
        const juce::ScopedLock lock(getCallbackLock());
        return custom.loadedName();
    }

    juce::String loadCustomIR(const juce::File& file)
    {
        juce::AudioBuffer<float> response;
        double responseRate = 0;
        if (const auto error = CabinetIR::readWav(file, response, responseRate); error.isNotEmpty()) return error;
        {
            const juce::ScopedLock lock(getCallbackLock());
            if (const auto error = custom.setResponse(std::move(response), responseRate, file.getFileName()); error.isNotEmpty())
                return error;
            customReady.store(true, std::memory_order_relaxed);
        }
        cabinet->beginChangeGesture();
        cabinet->setValueNotifyingHost(cabinet->convertTo0to1(static_cast<float>(customChoice)));
        cabinet->endChangeGesture();
        updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
        return {};
    }

    void getStateInformation(juce::MemoryBlock& result) override
    {
        juce::MemoryBlock impulse;
        custom.getStateInformation(impulse);
        juce::MemoryOutputStream stream(result, false);
        stream.writeInt(meadowRig ? 13 : 6);
        writeParameters(stream);
        stream.write(impulse.getData(), impulse.getSize());
    }

    void setStateInformation(const void* data, int size) override { restoreRig(data, size, false); }

private:
    static constexpr int maxRigBytes = 2 * 1024 * 1024;
    static constexpr int presetMagic = 0x504d4155; // UAMP
    static constexpr auto invalidPreset = "This amp preset is invalid or uses an unsupported version.";

    bool restoreRig(const void* data, int size, bool validate)
    {
        if (size <= 4 || size > maxRigBytes) return false;
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        const auto version = stream.readInt();
        if (version < 1 || version > 13) return false;
        const auto throughPlacement = baseParameterCount + meadowParameters + static_cast<int>(micPlacement.size());
        const auto throughRoom = throughPlacement + static_cast<int>(roomMic.size() * 3);
        const auto count = version == 13 ? throughRoom + 3 + static_cast<int>(micPan.size()) :
                           version == 12 ? throughRoom + 2 :
                           version == 11 ? throughRoom + 1 :
                           version == 10 ? throughRoom :
                           version == 9 ? throughPlacement + 4 :
                           version == 8 ? throughPlacement :
                           version == 7 ? baseParameterCount + meadowParameters :
                           version == 6 ? baseParameterCount : version == 5 ? vintageExtension->getParameterIndex() :
                           version == 4 ? versionFourParameterCount :
                           version == 3 ? versionThreeParameterCount :
                           previousParameterCount - (version == 1 ? 1 : 0);
        const auto parameterEnd = stream.getPosition() + count * static_cast<int>(sizeof(float));
        if (parameterEnd >= size) return false;
        const auto* impulse = static_cast<const uint8_t*>(data) + parameterEnd;
        const auto impulseBytes = size - static_cast<int>(parameterEnd);
        if (validate)
        {
            for (int i = 0; i < count; ++i)
                if (const auto value = stream.readFloat(); !std::isfinite(value) || value < 0 || value > 1)
                    return false;
            if (!custom.restoreResponseState(impulse, impulseBytes)) return false;
            stream.setPosition(sizeof(int32_t));
        }
        const auto commonCount = version == 9 ? throughPlacement : count;
        for (int i = 0; i < std::min(commonCount, getParameters().size()); ++i)
            if (const auto value = stream.readFloat(); std::isfinite(value))
                getParameters()[i]->setValueNotifyingHost(std::clamp(value, 0.0f, 1.0f));
        for (int i = commonCount; i < getParameters().size(); ++i)
            getParameters()[i]->setValueNotifyingHost(getParameters()[i]->getDefaultValue());
        if (meadowRig && version < 7 && secondMic->get())
        {
            applySetting(*micLevel[0], 100.f - micBlend->get());
            applySetting(*micLevel[1], micBlend->get());
        }
        if (!validate) custom.setStateInformation(impulse, impulseBytes);
        customReady.store(custom.loadedName().isNotEmpty(), std::memory_order_relaxed);
        if (meadowRig && version == 9)
        {
            const auto shape = cabinetShape();
            for (size_t mic = 0; mic < micPlacement.size(); ++mic)
            {
                const auto across = stream.readFloat(), height = stream.readFloat();
                if (placementOf(mic) != MicPlacement::overhead || !std::isfinite(across) || !std::isfinite(height))
                    continue;
                const auto x = juce::jmap(juce::jlimit(0.f, 1.f, across), -85.f, 85.f) / 30.f;
                applySetting(*micX[mic], aimOffset(x, micOrigin(mic, shape).x, shape.width()));
                applySetting(micDistance(mic), std::clamp(juce::jmap(juce::jlimit(0.f, 1.f, height), 3.f, 90.f),
                                                          2.f, 60.f));
            }
        }
        return true;
    }

    static juce::String readPreset(const juce::File& file, juce::MemoryBlock& state)
    {
        if (!file.hasFileExtension(presetExtension)) return "Use the .udawamp extension for Amp Studio presets.";
        const auto stream = file.createInputStream();
        if (!stream || stream->getTotalLength() > maxRigBytes + 2 * static_cast<int>(sizeof(int32_t)))
            return "Could not open the amp preset.";
        if (stream->readInt() != presetMagic || stream->readInt() != 1) return invalidPreset;
        const auto bytes = stream->getNumBytesRemaining();
        if (bytes <= 0 || stream->readIntoMemoryBlock(state, maxRigBytes) != static_cast<size_t>(bytes))
            return "Could not open the amp preset.";
        return {};
    }

    void prepareAudition(AmpStudio& target)
    {
        double sampleRate;
        int frames;
        {
            const juce::ScopedLock lock(getCallbackLock());
            sampleRate = rate;
            frames = capacity;
        }
        target.prepareToPlay(sampleRate, frames);
    }

    void notifyRigChange()
    {
        updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
    }
    friend class AmpStudioEditor;
    using Factory = CabinetIR::Factory;
    struct Rig
    {
        int model;
        std::array<float, 6> amp;
        Factory speaker;
        int mic;
        float speakerPosition, micDistance, micAngle;
        int stereoEffect = 0;
        int room = 0;
        float roomMix = 23;
    };
    static constexpr std::array factoryRigs {
        Rig{firstCombo, {4.8f, 5.0f, 5.1f, 5.8f, 4.8f, 2.0f}, Factory::silverCone, 0, 30, 14, 10, 1},
        Rig{firstCombo + 1, {3.8f, 5.7f, 5.5f, 4.8f, 4.1f, 2.4f}, Factory::princeton, 1, 58, 11, 24},
        Rig{firstCombo + 2, {5.3f, 5.1f, 5.8f, 4.9f, 4.7f, -3.2f}, Factory::studioClean, 2, 34, 18, 12},
        Rig{3, {5.8f, 3.8f, 4.5f, 5.8f, 5.1f, -9.0f}, Factory::british, 0, 33, 4, 17},
        Rig{0, {3.8f, 5.1f, 4.3f, 6.4f, 5.2f, 0.0f}, Factory::silverCone, 2, 20, 7, 9},
        Rig{firstCombo + 1, {3.5f, 5.3f, 5.7f, 3.9f, 4.0f, 2.0f}, Factory::princeton, 1, 66, 15, 18, 0, 1, 19},
        Rig{7, {5.2f, 4.4f, 6.6f, 5.2f, 4.5f, -4.0f}, Factory::openCombo, 0, 43, 5, 20},
        Rig{8, {5.7f, 4.7f, 6.2f, 5.0f, 4.4f, -7.5f}, Factory::british, 0, 45, 14, 17, 0, 2, 22},
        Rig{2, {4.3f, 4.8f, 4.9f, 6.1f, 4.8f, -2.0f}, Factory::chime, 2, 30, 12, 8, 2},
        Rig{3, {5.5f, 4.6f, 6.6f, 4.5f, 3.7f, -8.0f}, Factory::deluxe, 1, 62, 21, 32, 0, 2, 25},
        Rig{4, {6.2f, 4.0f, 5.0f, 5.7f, 4.9f, -10.0f}, Factory::rectifier, 0, 36, 4, 12},
        Rig{5, {6.2f, 5.0f, 6.5f, 5.3f, 4.3f, -9.0f}, Factory::british, 1, 50, 29, 19, 0, 4, 20},
        Rig{ironcrest, {6.1f, 4.5f, 5.1f, 5.4f, 5.0f, -11.0f}, Factory::rectifier, 0, 36, 5, 14},
        Rig{ironcrest, {5.5f, 5.5f, 5.7f, 4.7f, 4.1f, -10.0f}, Factory::rectifier, 1, 57, 24, 21, 0, 2, 18},
        Rig{needlepoint, {6.4f, 4.0f, 6.0f, 5.1f, 5.2f, -11.0f}, Factory::british, 0, 31, 5, 12},
        Rig{needlepoint, {5.9f, 4.6f, 6.7f, 4.8f, 4.6f, -9.0f}, Factory::british, 1, 55, 16, 19, 0, 2, 16},
        Rig{silverline, {4.0f, 5.2f, 4.4f, 5.8f, 5.1f, 1.0f}, Factory::twin, 2, 38, 11, 7},
        Rig{silverline, {4.6f, 5.5f, 5.0f, 5.3f, 4.5f, 0.5f}, Factory::twin, 1, 53, 24, 19, 0, 1, 29},
        Rig{harborBass, {4.4f, 5.6f, 5.4f, 4.4f, 4.3f, -2.0f}, Factory::bassman, 0, 43, 8, 9},
        Rig{harborBass, {5.6f, 5.4f, 6.5f, 5.7f, 5.1f, -4.0f}, Factory::bassman, 2, 30, 13, 10, 0, 1, 12},
        Rig{sparkBass, {3.9f, 5.5f, 4.9f, 5.2f, 4.8f, 0.0f}, Factory::bassman, 0, 45, 8, 13},
        Rig{sparkBass, {4.5f, 5.8f, 4.3f, 6.0f, 5.7f, -1.5f}, Factory::bassman, 2, 25, 7, 6},
        Rig{foundryBass, {4.8f, 5.4f, 5.9f, 4.6f, 4.4f, -3.5f}, Factory::bassman, 1, 60, 15, 22},
        Rig{foundryBass, {6.9f, 4.8f, 6.1f, 4.8f, 5.0f, -7.0f}, Factory::bassman, 0, 29, 6, 10},
        Rig{1, {4.4f, 4.7f, 6.0f, 4.9f, 4.2f, -3.6f}, Factory::bassman, 0, 47, 12, 19},
        Rig{6, {3.8f, 5.1f, 5.6f, 4.8f, 3.8f, 2.0f}, Factory::studioClean, 1, 55, 13, 23},
        Rig{firstCombo + 3, {5.9f, 4.6f, 5.8f, 4.4f, 4.2f, -8.0f}, Factory::openCombo, 1, 54, 16, 20, 0, 1, 17},
        Rig{5, {5.5f, 4.4f, 6.3f, 5.3f, 4.7f, -7.8f}, Factory::british, 0, 33, 6, 13},
        Rig{2, {3.5f, 5.7f, 4.6f, 6.0f, 4.8f, -0.7f}, Factory::chime, 2, 42, 14, 17, 0, 1, 13},
        Rig{ironcrest, {6.0f, 3.8f, 5.8f, 5.0f, 4.5f, -10.0f}, Factory::rectifier, 0, 40, 5, 16},
        Rig{harborBass, {3.8f, 5.9f, 5.1f, 4.0f, 4.1f, -1.5f}, Factory::bassman, 1, 65, 9, 22},
        Rig{foundryBass, {3.9f, 5.2f, 5.6f, 5.4f, 5.1f, -1.6f}, Factory::bassman, 2, 40, 10, 10},
        Rig{compactJazz, {4.0f, 5.2f, 4.9f, 5.8f, 4.6f, 0.5f}, Factory::silverCone, 0, 38, 10, 12, 1},
        Rig{compactJazz, {3.7f, 5.5f, 5.3f, 4.6f, 4.0f, 0.5f}, Factory::silverCone, 1, 55, 14, 18},
        Rig{amberCube, {3.5f, 5.7f, 4.7f, 5.7f, 4.8f, -0.5f}, Factory::princeton, 2, 37, 9, 7},
        Rig{amberCube, {6.5f, 5.1f, 5.8f, 5.3f, 4.7f, -6.0f}, Factory::princeton, 0, 41, 8, 13, 0, 1, 12},
        Rig{brassPractice, {5.4f, 4.9f, 5.8f, 4.7f, 4.8f, -6.f}, Factory::brightPractice, 0, 38, 10, 14},
        Rig{cedarAcoustic, {3.8f, 5.1f, 4.6f, 5.5f, 4.9f, 0.f}, Factory::acousticCompact, 0, 38, 10, 14},
        Rig{chromeTriple, {5.7f, 4.6f, 5.3f, 5.4f, 5.1f, -11.f}, Factory::rectifier, 0, 38, 10, 14},
        Rig{ironBass, {4.1f, 5.8f, 5.1f, 5.2f, 4.4f, -2.f}, Factory::ironBass, 0, 38, 10, 14},
        Rig{goldRail, {5.3f, 4.2f, 5.6f, 5.5f, 5.0f, -9.f}, Factory::british, 0, 38, 10, 14},
        Rig{boardwalk, {4.0f, 5.5f, 4.8f, 5.6f, 4.8f, 0.f}, Factory::twin, 0, 38, 10, 14},
        Rig{fairground, {4.5f, 5.f, 5.2f, 5.5f, 4.7f, -1.f}, Factory::silverCone, 0, 38, 10, 14},
        Rig{nightGrid, {5.8f, 4.6f, 5.5f, 5.4f, 5.0f, -10.f}, Factory::british, 0, 38, 10, 14},
        Rig{goldPocket, {5.1f, 5.4f, 5.2f, 5.1f, 4.7f, -4.f}, Factory::softAlnico, 0, 38, 10, 14},
        Rig{nickelPocket, {5.0f, 5.6f, 5.4f, 4.6f, 4.4f, -4.f}, Factory::paperPocket, 0, 38, 10, 14},
        Rig{metroJazz, {3.9f, 5.6f, 5.1f, 5.3f, 4.7f, 0.f}, Factory::compactStereo, 2, 36, 10, 9, 1},
        Rig{redWheat, {4.1f, 5.3f, 4.8f, 5.6f, 4.7f, -1.f}, Factory::deluxe, 0, 38, 10, 14},
        Rig{firstExpandedModel + 0, {6.0f, 4.4f, 6.2f, 5.4f, 5.1f, -8.0f}, Factory::british, 1, 46, 11, 16},
        Rig{firstExpandedModel + 1, {5.8f, 4.4f, 5.8f, 5.2f, 5.0f, -10.0f}, Factory::rectifier, 0, 39, 7, 13},
        Rig{firstExpandedModel + 2, {6.1f, 4.3f, 6.1f, 5.2f, 4.7f, -10.0f}, Factory::rectifier, 0, 39, 7, 13},
        Rig{firstExpandedModel + 3, {5.4f, 4.7f, 6.1f, 5.0f, 4.6f, -6.0f}, Factory::deluxe, 1, 46, 11, 16},
        Rig{firstExpandedModel + 4, {4.1f, 5.2f, 5.2f, 5.6f, 5.4f, 0.0f}, Factory::british, 2, 38, 15, 14},
        Rig{firstExpandedModel + 5, {5.8f, 4.5f, 6.2f, 5.1f, 4.8f, -9.0f}, Factory::british, 0, 39, 7, 13},
        Rig{firstExpandedModel + 6, {4.9f, 5.1f, 5.8f, 4.7f, 4.1f, -3.0f}, Factory::fliptopBass, 1, 48, 13, 13},
        Rig{firstExpandedModel + 7, {4.8f, 5.8f, 6.2f, 4.7f, 4.8f, -4.0f}, Factory::bassman, 1, 48, 13, 13},
        Rig{firstExpandedModel + 8, {4.4f, 5.3f, 4.6f, 5.6f, 4.6f, 0.0f}, Factory::silverFour, 2, 38, 15, 14},
        Rig{firstExpandedModel + 9, {5.2f, 4.6f, 5.7f, 5.8f, 4.9f, -4.0f}, Factory::alnicoSolo, 1, 46, 11, 16},
        Rig{firstExpandedModel + 10, {5.5f, 4.8f, 6.1f, 5.0f, 4.6f, -6.0f}, Factory::openBritishPair, 1, 46, 11, 16},
        Rig{firstExpandedModel + 11, {5.9f, 4.5f, 6.3f, 5.2f, 4.9f, -8.0f}, Factory::british, 0, 39, 7, 13},
        Rig{firstExpandedModel + 12, {4.6f, 5.4f, 4.7f, 5.6f, 4.1f, -1.0f}, Factory::openFifteen, 2, 38, 15, 14},
        Rig{firstExpandedModel + 13, {4.6f, 5.0f, 5.9f, 4.7f, 4.7f, -4.0f}, Factory::openBritishPair, 1, 46, 11, 16},
        Rig{firstExpandedModel + 14, {5.2f, 4.8f, 6.0f, 5.2f, 4.3f, -5.0f}, Factory::softAlnico, 1, 46, 11, 16},
        Rig{firstExpandedModel + 15, {3.7f, 5.5f, 5.1f, 5.7f, 5.2f, 0.0f}, Factory::twin, 2, 38, 15, 14},
        Rig{firstExpandedModel + 16, {5.4f, 4.7f, 6.1f, 5.3f, 5.0f, -7.0f}, Factory::british, 1, 46, 11, 16},
        Rig{firstExpandedModel + 17, {5.4f, 4.7f, 5.8f, 5.6f, 5.2f, -5.0f}, Factory::chime, 1, 46, 11, 16},
        Rig{firstExpandedModel + 18, {5.7f, 4.7f, 6.1f, 5.4f, 4.7f, -9.0f}, Factory::british, 0, 39, 7, 13},
        Rig{firstExpandedModel + 19, {5.5f, 4.7f, 5.9f, 5.1f, 4.7f, -10.0f}, Factory::rectifier, 0, 39, 7, 13},
        Rig{firstExpandedModel + 20, {5.8f, 5.0f, 6.0f, 5.5f, 4.6f, -8.0f}, Factory::british, 1, 46, 11, 16},
        Rig{firstExpandedModel + 21, {5.4f, 4.8f, 6.0f, 5.2f, 4.7f, -6.0f}, Factory::alnicoSolo, 1, 46, 11, 16},
        Rig{firstExpandedModel + 22, {5.5f, 4.9f, 6.1f, 5.4f, 4.6f, -7.0f}, Factory::compactCeramic, 1, 46, 11, 16},
        Rig{firstExpandedModel + 23, {5.8f, 4.7f, 5.9f, 5.4f, 4.8f, -9.0f}, Factory::compactCeramic, 0, 39, 7, 13},
        Rig{firstExpandedModel + 24, {4.8f, 5.4f, 5.7f, 5.4f, 4.6f, -5.0f}, Factory::openCombo, 1, 46, 11, 16},
        Rig{firstExpandedModel + 25, {5.35f, 5.1f, 5.7f, 5.1f, 4.9f, -11.0f}, Factory::rectifier, 0, 39, 7, 13},
        Rig{firstExpandedModel + 26, {5.25f, 4.1f, 5.4f, 5.15f, 4.7f, -10.0f}, Factory::rectifier, 0, 39, 7, 13},
        Rig{firstExpandedModel + 27, {5.5f, 4.3f, 5.9f, 5.7f, 4.8f, -10.0f}, Factory::rectifier, 0, 39, 7, 13},
        Rig{firstExpandedModel + 28, {4.45f, 5.15f, 5.9f, 5.4f, 5.1f, -3.0f}, Factory::alnicoSolo, 1, 46, 11, 16},
        Rig{firstExpandedModel + 29, {4.7f, 5.3f, 5.1f, 5.6f, 4.7f, -4.0f}, Factory::deluxe, 1, 46, 11, 16},
        Rig{firstExpandedModel + 30, {4.2f, 5.2f, 5.3f, 5.4f, 4.8f, 0.0f}, Factory::twin, 2, 38, 15, 14},
        Rig{firstExpandedModel + 31, {4.65f, 5.4f, 5.65f, 5.1f, 4.4f, -2.0f}, Factory::deluxe, 2, 38, 15, 14},
        Rig{firstExpandedModel + 32, {5.15f, 4.9f, 5.9f, 5.6f, 5.0f, -5.0f}, Factory::alnicoSolo, 1, 46, 11, 16}
    };
    static_assert(factoryRigs.size() == ampStudioPresets.size());
    static constexpr int cabinetChoice(Factory voice) { return static_cast<int>(voice) + 1; }
    static constexpr int customChoice = static_cast<int>(CabinetIR::legacyFactoryCount) + 1;
    // Keep the saved dropdown index and the DSP's cabinet key in separate namespaces.
    static constexpr int customResponse = static_cast<int>(CabinetIR::factoryNames.size()) + 1;
    static constexpr std::array bassSpeakers {Factory::deepBass, Factory::compactBass, Factory::warmBassPair};
    static constexpr auto compactJazzSpeaker = Factory::ceramicPair;
    static_assert(factoryRigs[firstVintageRig].model == compactJazz);

    static std::optional<Factory> comboCabinet(size_t model)
    {
        constexpr std::array speakers {Factory::silverCone, Factory::princeton, Factory::studioClean, Factory::openCombo};
        static_assert(speakers.size() == comboModels.size());
        if (model >= firstMeadowExtension && ampHardware::models[model].speakers > 0)
            return factoryRigs[firstMeadowRig + model - firstMeadowExtension].speaker;
        if (model == compactJazz) return compactJazzSpeaker;
        if (model == amberCube) return Factory::princeton;
        if (model == silverline) return Factory::twin;
        if (model >= harborBass && model < harborBass + bassSpeakers.size()) return bassSpeakers[model - harborBass];
        if (model >= firstCombo && model < firstStudioExtension) return speakers[model - firstCombo];
        return {};
    }

    int selectedCabinet() const { return selectedCabinet(effectiveModelIndex()); }

    int selectedCabinet(size_t model) const
    {
        if (const auto speaker = comboCabinet(model)) return cabinetChoice(*speaker);
        const auto selected = cabinet->getIndex();
        if (selected == customChoice)
            return customReady.load(std::memory_order_relaxed) ? customResponse : 0;
        return selected;
    }

    CabinetIR* cabinetFor(int choice)
    {
        if (choice == 0) return nullptr;
        if (choice == customResponse) return &custom;
        return cabinets[static_cast<size_t>(choice - 1)].get();
    }

    void processCabinet(int choice, juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
    {
        if (auto* response = cabinetFor(choice)) response->processBlock(audio, midi);
    }

    static void target(juce::SmoothedValue<float>& value, float next, bool immediate)
    {
        if (immediate) value.setCurrentAndTargetValue(next);
        else value.setTargetValue(next);
    }

    void updateChorus(bool immediate)
    {
        const auto mode = isStereoJazz() ? modulation->getIndex() : 0;
        target(leftWet, mode == 2 ? 1.0f : 0.0f, immediate);
        target(rightWet, mode != 0 ? 1.0f : 0.0f, immediate);
    }

    void processChorus(juce::AudioBuffer<float>& audio)
    {
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        const auto model = effectiveModelIndex();
        const auto compact = model == compactJazz;
        const auto metro = model == metroJazz;
        const auto phaseStep = (metro ? 1.3 : compact ? 1.15 : 0.8) / rate;
        const auto delay = metro ? 0.0041 : compact ? 0.0048 : 0.0065;
        const auto depth = metro ? 0.0009 : compact ? 0.00115 : 0.0018;
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto seconds = delay + depth * std::sin(juce::MathConstants<double>::twoPi * chorusPhase);
            const auto delaySamples = static_cast<float>(seconds * rate);
            chorus.pushSample(0, left[i]);
            chorus.pushSample(1, right[i]);
            left[i] = std::lerp(left[i], chorus.popSample(0, delaySamples), leftWet.getNextValue());
            right[i] = std::lerp(right[i], chorus.popSample(1, delaySamples), rightWet.getNextValue());
            chorusPhase += phaseStep;
            if (chorusPhase >= 1.0) chorusPhase -= 1.0;
        }
    }

    CabinetShape cabinetShape() const
    {
        const auto model = effectiveModelIndex();
        return cabinetShape(model, selectedCabinet(model));
    }

    CabinetShape cabinetShape(size_t model, int selected) const
    {
        if (meadowRig && model >= firstMeadowExtension && ampHardware::models[model].speakers > 0)
        {
            const auto finish = cabinetShapeFor(selected - 1).finish;
            if (model == brassPractice) return cabinetShapeFor(static_cast<int>(Factory::brightPractice));
            if (model == ironBass) return cabinetShapeFor(static_cast<int>(Factory::ironBass));
            if (model == goldPocket) return {1, 34.f, 36.f, 19.f, 20.32f, finish};
            return ampHardware::comboCabinet(model, finish).enclosure;
        }
        if (model == amberCube) return {1, 31, 37, 21, 25.4f, 0xffbf6533};
        return cabinetShapeFor(selected - 1);
    }

    juce::AudioParameterFloat& micDistance(size_t index) const { return index == 0 ? *distance : *secondDistance; }
    juce::AudioParameterFloat& micAngle(size_t index) const { return index == 0 ? *angle : *secondAngle; }
    juce::AudioParameterChoice& micModel(size_t index) const { return index == 0 ? *micProfile : *secondProfile; }

    static bool hasComboArtwork(size_t model, int selected)
    {
        return comboCabinet(model).has_value() || (model == 1 && selected == cabinetChoice(Factory::bassman));
    }

    static ampHardware::Cabinet visualCabinet(CabinetShape shape, size_t model, int selected)
    {
        if (hasComboArtwork(model, selected)) return ampHardware::comboCabinet(model, shape.finish);
        return ampHardware::cabinet(selected - 1);
    }

    juce::Point<float> micOrigin(size_t index, CabinetShape shape, juce::Point<float> firstCone) const
    {
        return index == 0 ? firstCone + juce::Point<float>(position->get() * shape.radius() * 0.01f, 0)
                          : juce::Point<float>();
    }

    juce::Point<float> micOrigin(size_t index, CabinetShape shape) const
    {
        const auto model = effectiveModelIndex();
        return micOrigin(index, shape, speakerCenter(0, shape, model, visualCabinet(shape, model, selectedCabinet(model))));
    }

    juce::Point<float> speakerCenter(int index, CabinetShape shape, size_t model, const ampHardware::Cabinet& artwork) const
    {
        if (!meadowRig) return shape.cone(index, comboCabinet(model).has_value());
        const auto point = artwork.speaker(index);
        return {point.x * shape.width() / artwork.enclosure.width(),
                point.y * shape.height() / artwork.enclosure.height()};
    }

    juce::Point<float> micTarget(size_t index, CabinetShape shape) const
    {
        return micTargetFromOrigin(index, shape, micOrigin(index, shape));
    }

    juce::Point<float> micTargetFromOrigin(size_t index, CabinetShape shape, juce::Point<float> origin) const
    {
        const auto point = origin + juce::Point<float>(micX[index]->get() * shape.width() * 0.02f,
                                                        micY[index]->get() * shape.height() * 0.02f);
        return {std::clamp(point.x, -shape.width(), shape.width()), std::clamp(point.y, -shape.height(), shape.height())};
    }

    static float aimOffset(float value, float origin, float extent)
    {
        return (std::clamp(value, -extent, extent) - origin) / (extent * 0.02f);
    }

    enum class MicPlacement { front, overhead, corner };

    MicPlacement placementOf(size_t index) const
    {
        return meadowRig ? static_cast<MicPlacement>(micPlacement[index]->getIndex()) : MicPlacement::front;
    }

    float captureDistance(size_t index, MicPlacement mode) const
    {
        switch (mode)
        {
            case MicPlacement::front:
            case MicPlacement::overhead: return micDistance(index).get();
            case MicPlacement::corner:
            {
                const auto& mic = roomMic[index];
                return std::hypot(mic.x->get(), mic.y->get(), mic.depth->get());
            }
        }
        return micDistance(index).get();
    }

    void updateMic(bool immediate, size_t model, int cabinetChoice)
    {
        struct Response { float cutoff, presence, proximity, axis; };
        constexpr std::array generic {Response{10600, 0.20f, 0.30f, 0.23f}, Response{7400, -0.10f, 0.49f, 0.23f},
                                      Response{14700, 0.10f, 0.17f, 0.23f}};
        constexpr std::array profiles {Response{11900, 0.36f, 0.29f, 0.37f}, Response{16200, 0.13f, 0.24f, 0.19f},
            Response{11200, 0.25f, 0.20f, 0.32f}, Response{7200, -0.14f, 0.52f, 0.31f}, Response{9000, -0.03f, 0.38f, 0.27f}};
        const auto shape = cabinetShape(model, cabinetChoice);
        const auto artwork = visualCabinet(shape, model, cabinetChoice);
        const auto firstCone = speakerCenter(0, shape, model, artwork);
        const auto two = secondMic->get();
        const auto blended = two ? micBlend->get() * 0.01f : 0.0f;
        target(micBalance, blended, immediate);
        if (meadowRig)
        {
            target(micGain[0], firstMic->get() ? micLevel[0]->get() * 0.01f : 0.f, immediate);
            target(micGain[1], two ? micLevel[1]->get() * 0.01f : 0.f, immediate);
        }
        const std::array placement {placementOf(0), placementOf(1)};
        const std::array distances {captureDistance(0, placement[0]), captureDistance(1, placement[1])};
        const auto bothAudible = meadowRig ? firstMic->get() && two && micLevel[0]->get() > 0 && micLevel[1]->get() > 0
                                           : blended > 0 && blended < 1;
        const auto nearest = std::min(distances[0], distances[1]);
        const auto speakerCount = meadowRig ? artwork.enclosure.speakers : shape.speakers;
        const auto stereoSpeakers = meadowRig && isStereoJazz() && speakerCount == 2;
        const auto paired = meadowRig && bothAudible && micStereoPair->get();
        for (size_t index = 0; index < micFilters.size(); ++index)
        {
            const auto selected = micModel(index).getIndex();
            const auto genericType = index == 0 ? microphone->getIndex() : secondGeneric ? secondGeneric->getIndex() : 0;
            const auto response = selected == 0 ? generic[static_cast<size_t>(genericType)]
                                               : profiles[static_cast<size_t>(selected - 1)];
            const auto point = micTargetFromOrigin(index, shape, micOrigin(index, shape, firstCone));
            auto edge = index == 0 && micX[0]->get() == 0 && micY[0]->get() == 0 ? position->get() * 0.01f : 2.0f;
            if (index != 0 || micX[0]->get() != 0 || micY[0]->get() != 0)
                for (int speaker = 0; speaker < speakerCount; ++speaker)
                    edge = std::min(edge, point.getDistanceFrom(speakerCenter(speaker, shape, model, artwork)) / shape.radius());
            const auto mode = placement[index];
            const auto front = mode == MicPlacement::front;
            const auto corner = mode == MicPlacement::corner;
            const auto cm = distances[index];
            const auto closeness = std::exp(-(cm - 2.0f) / 16.0f);
            if (meadowRig)
            {
                auto rightShare = 0.5f;
                if (stereoSpeakers)
                {
                    constexpr float centimetresPerUnit = 30.f;
                    const auto listener = corner ? juce::Point<float>(roomMic[index].x->get(), -roomMic[index].y->get()) / centimetresPerUnit : point;
                    const auto depth = corner ? roomMic[index].depth->get() : cm;
                    const auto distanceTo = [&](int speaker) {
                        return std::hypot(depth + 6.f, centimetresPerUnit * listener.getDistanceFrom(speakerCenter(speaker, shape, model, artwork)));
                    };
                    const auto left = distanceTo(0), right = distanceTo(1);
                    rightShare = left / (left + right);
                }
                target(micSpeakerMix[index], rightShare, immediate);
                // Stereo Pair offsets each pan from its own starting point, keeping both endpoints reachable.
                const auto pan = micPan[index]->get() * 0.01f;
                const auto center = paired ? (index == 0 ? -0.5f : 0.5f) : 0.f;
                target(micOutputPan[index], std::lerp(center, pan < 0.f ? -1.f : 1.f, std::abs(pan)), immediate);
            }
            auto focus = front
                ? std::max(0.14f, 1.0f - 0.47f * std::min(edge, 1.5f) - response.axis * micAngle(index).get() / 60.0f)
                : std::max(0.23f, 0.62f - 0.19f * std::min(edge, 1.5f) - 0.16f * cm / 65.f);
            auto reflectionMix = front ? 0.f : 0.20f;
            auto reflectionTime = front ? 0.f : 0.005f;
            auto directLevel = 1.f;
            if (corner)
            {
                const auto& room = roomMic[index];
                const auto forward = std::clamp(room.depth->get() / std::max(cm, 8.f), 0.f, 1.f);
                const auto distanceBlend = std::min(cm / 180.f, 1.f);
                focus = 0.23f + 0.55f * forward;
                reflectionMix = 0.18f + 0.30f * distanceBlend;
                reflectionTime = 0.004f + 0.008f * distanceBlend;
                directLevel = 1.f / (1.f + std::max(0.f, cm - 8.f) * .009f);
            }
            if (meadowRig && !corner)
            {
                const auto radial = std::min(edge, 1.6f);
                const auto offAxis = front ? micAngle(index).get() / 60.f : 0.6f;
                // The offset represents the speaker's finite radiating area at close range.
                const auto distanceGain = std::pow((2.f + 7.f) / (cm + 7.f), 0.82f);
                directLevel = distanceGain / (1.f + 0.38f * radial * radial + 0.4f * offAxis * offAxis);
                focus = (0.24f + 0.76f * std::exp(-0.85f * radial * radial - 1.05f * offAxis * offAxis)) *
                        (0.57f + 0.43f * std::exp(-(cm - 2.f) / 28.f));
                reflectionMix = (front ? 0.16f : 0.26f) * (1.f - closeness) + (front ? 0.f : 0.06f);
                reflectionTime = 0.0025f + cm * 0.000085f;
            }
            auto& controls = micFilters[index];
            target(controls[0], pole(response.cutoff * focus * (0.78f + 0.22f * closeness)), immediate);
            target(controls[1], response.presence * focus, immediate);
            target(controls[2], response.proximity * closeness * (meadowRig ? 1.7f : 1.f), immediate);
            const auto baseline = bothAudible ? nearest : corner ? std::min(cm, 8.f) : cm;
            target(controls[3], static_cast<float>((cm - baseline) * rate / 34300.0), immediate);
            target(controls[4], reflectionMix, immediate);
            target(controls[5], static_cast<float>(rate * reflectionTime), immediate);
            target(controls[6], directLevel, immediate);
            target(controls[7], meadowRig && !corner ? directLevel : 1.f, immediate);
        }
    }

    float pole(float hz) const { return static_cast<float>(-std::expm1(-juce::MathConstants<double>::twoPi * hz / rate)); }

    void processMic(juce::AudioBuffer<float>& audio, bool monoOutput)
    {
        const auto body = pole(235);
        const auto presenceBand = pole(2300);
        std::array output {audio.getWritePointer(0), audio.getWritePointer(1)};
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto blend = micBalance.getNextValue();
            const std::array gains {micGain[0].getNextValue(), micGain[1].getNextValue()};
            std::array<std::array<float, 8>, 2> values;
            for (size_t mic = 0; mic < values.size(); ++mic)
                for (size_t parameter = 0; parameter < values[mic].size(); ++parameter)
                    values[mic][parameter] = micFilters[mic][parameter].getNextValue();
            const auto length = micHistory[0][0].size();
            std::array<std::array<float, 2>, 2> captures;
            for (size_t channel = 0; channel < output.size(); ++channel)
            {
                auto& sample = output[channel][i];
                std::array<float, 2> captured;
                for (size_t mic = 0; mic < captured.size(); ++mic)
                {
                    auto& state = micState[mic][channel];
                    const auto [air, boost, proximity, delay, reflections, reflectionDelay, directLevel, reflectionLevel] = values[mic];
                    state.top += air * (sample - state.top);
                    state.mid += presenceBand * (state.top - state.mid);
                    state.low += body * (state.top - state.low);
                    auto& history = micHistory[mic][channel];
                    history[micCursor] = state.top + boost * (state.top - state.mid) + proximity * state.low;
                    const auto readDelay = [&](float offset) {
                        offset = std::clamp(offset, 0.f, static_cast<float>(length - 2));
                        const auto whole = static_cast<size_t>(offset);
                        const auto read = micCursor >= whole ? micCursor - whole : micCursor + length - whole;
                        return std::lerp(history[read], history[read > 0 ? read - 1 : length - 1],
                                         offset - static_cast<float>(whole));
                    };
                    captured[mic] = readDelay(delay) * directLevel;
                    if (reflections > 0.f)
                        captured[mic] = std::lerp(captured[mic], readDelay(delay + reflectionDelay) * reflectionLevel, reflections);
                }
                captures[channel] = captured;
            }
            if (meadowRig)
            {
                const auto first = std::lerp(captures[0][0], captures[1][0], micSpeakerMix[0].getNextValue());
                const auto second = std::lerp(captures[0][1], captures[1][1], micSpeakerMix[1].getNextValue());
                const std::array dry {first * gains[0], second * gains[1]};
                const std::array pan {micOutputPan[0].getNextValue(), micOutputPan[1].getNextValue()};
                if (monoOutput)
                    output[0][i] = output[1][i] = dry[0] + dry[1];
                else
                {
                    output[0][i] = dry[0] * (1.f - std::max(0.f, pan[0])) + dry[1] * (1.f - std::max(0.f, pan[1]));
                    output[1][i] = dry[0] * (1.f + std::min(0.f, pan[0])) + dry[1] * (1.f + std::min(0.f, pan[1]));
                }
            }
            else
                for (size_t channel = 0; channel < output.size(); ++channel)
                    output[channel][i] = std::lerp(captures[channel][0], captures[channel][1], blend);
            if (++micCursor == micHistory[0][0].size()) micCursor = 0;
        }
    }

    void processRoom(juce::AudioBuffer<float>& audio)
    {
        const auto type = roomType->getIndex();
        if (type != activeRoom)
        {
            if (type != 0)
            {
                if (activeRoom == 0)
                {
                    room.reset();
                    roomDelay.reset();
                }
                constexpr std::array sizes {0.0f, 0.23f, 0.40f, 0.68f, 0.89f};
                constexpr std::array damping {0.0f, 0.67f, 0.64f, 0.49f, 0.42f};
                constexpr std::array width {0.0f, 0.49f, 0.78f, 0.92f, 1.0f};
                constexpr std::array predelay {0.0f, 5.0f, 12.0f, 28.0f, 59.0f};
                const auto row = static_cast<size_t>(type);
                room.setParameters({sizes[row], damping[row], 0.40f, 0.0f, width[row], 0.0f});
                roomDelay.setDelay(static_cast<float>(rate * predelay[row] * 0.001));
            }
            activeRoom = type;
        }
        roomWet.setTargetValue(type == 0 ? 0.0f : roomLevel->get() * 0.01f);
        if (roomWet.getCurrentValue() == 0 && roomWet.getTargetValue() == 0) return;
        const auto frames = audio.getNumSamples();
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < frames; ++i)
            {
                roomDelay.pushSample(channel, type == 0 ? 0.0f : audio.getSample(channel, i));
                roomBuffer.setSample(channel, i, roomDelay.popSample(channel));
            }
        room.processStereo(roomBuffer.getWritePointer(0), roomBuffer.getWritePointer(1), frames);
        for (int i = 0; i < frames; ++i)
        {
            const auto mix = roomWet.getNextValue();
            for (int channel = 0; channel < 2; ++channel)
                audio.addSample(channel, i, roomBuffer.getSample(channel, i) * mix);
        }
    }

    juce::AudioParameterChoice *cabinet = nullptr, *microphone = nullptr, *modulation = nullptr;
    juce::AudioParameterChoice* micProfile = nullptr;
    juce::AudioParameterFloat *position = nullptr, *distance = nullptr, *angle = nullptr;
    std::array<juce::AudioParameterFloat*, 2> micX {}, micY {};
    juce::AudioParameterBool* secondMic = nullptr;
    juce::AudioParameterChoice *secondProfile = nullptr, *roomType = nullptr;
    juce::AudioParameterFloat *secondDistance = nullptr, *secondAngle = nullptr, *micBlend = nullptr, *roomLevel = nullptr;
    static constexpr int meadowParameters = 4;
    const bool meadowRig;
    juce::AudioParameterBool *firstMic = nullptr, *micStereoPair = nullptr;
    std::array<juce::AudioParameterFloat*, 2> micLevel {}, micPan {};
    juce::AudioParameterChoice* secondGeneric = nullptr;
    std::array<juce::AudioParameterChoice*, 2> micPlacement {};
    struct RoomMic { juce::AudioParameterFloat *x = nullptr, *y = nullptr, *depth = nullptr; };
    std::array<RoomMic, 2> roomMic {};
    int previousParameterCount = 0, baseParameterCount = 0;
    juce::dsp::ConvolutionMessageQueue cabinetWork {32};
    std::array<std::unique_ptr<CabinetIR>, CabinetIR::factoryNames.size()> cabinets;
    CabinetIR custom;
    juce::AudioParameterChoice *modelExtension = nullptr, *bassExtension = nullptr, *vintageExtension = nullptr, *meadowExtension = nullptr, *expandedExtension = nullptr;
    int versionThreeParameterCount = 0, versionFourParameterCount = 0;
    std::atomic<bool> customReady {false};
    juce::AudioBuffer<float> alternate, monoWork;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> bypassDelay;
    juce::AudioBuffer<float> referenceBuffer;
    std::unique_ptr<AmpStudio> reference, presetPreview;
    PresetLibraryScanner presetScanner;
    SoundPresetBrowser::ViewState presetBrowserState;
    juce::File lastPreset;
    std::array<double, 2> auditionPower {};
    juce::SmoothedValue<float> auditionGain {1};
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> chorus;
    juce::SmoothedValue<float> leftWet, rightWet, micBalance, roomWet;
    std::array<juce::SmoothedValue<float>, 2> micGain, micSpeakerMix, micOutputPan;
    std::array<std::array<juce::SmoothedValue<float>, 8>, 2> micFilters;
    std::array<std::array<std::vector<float>, 2>, 2> micHistory;
    size_t micCursor = 0;
    struct MicState { float low = 0, mid = 0, top = 0; };
    std::array<std::array<MicState, 2>, 2> micState {};
    juce::AudioBuffer<float> roomBuffer;
    juce::Reverb room;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> roomDelay;
    int activeRoom = -1;
    double rate = 48000, chorusPhase = 0;
    int capacity = 1, activeCabinet = 0;
};

class SoundMeadowAmpStudio : public AmpStudio
{
public:
    static constexpr auto id = "udaw.sound-meadow-amp-studio";
    static constexpr auto name = "Sound Meadow Amp Studio";
    static constexpr auto product = "uDAW Sound Meadow Amp Studio";

    SoundMeadowAmpStudio() : AmpStudio(true) {}
    static juce::PluginDescription description() { return describe(id, name, juce::String(id).hashCode()); }

    const juce::String getName() const override { return tr(name); }
    void fillInPluginDescription(juce::PluginDescription& target) const override { target = description(); }

    juce::AudioProcessorEditor* createEditor() override;
};
}
