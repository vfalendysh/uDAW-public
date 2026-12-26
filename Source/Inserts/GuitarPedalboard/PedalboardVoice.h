#pragma once

#include "../../Shared/Dsp/DynamicsDSP.h"
#include "PedalboardAdditions.h"
#include "PedalboardDrive.h"
#include "PedalboardDriveCalibration.h"
#include "PedalboardFeedback.h"
#include "PedalboardTone.h"
#include "PedalboardClassics.h"
#include "PedalboardExtensions.h"
#include "PedalboardMotion.h"
#include "PedalboardNoiseGate.h"
#include "PedalboardPerformance.h"
#include "PedalboardPitch.h"
#include "PedalboardSquareSynth.h"
#include "PedalboardTexture.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <memory>
#include <optional>

namespace studio
{
class PedalboardVoice
{
public:
    using Values = PedalboardExtras::Values;

    void prepare(double sampleRate, int type, bool measuredVoicings = false)
    {
        rate = sampleRate;
        driveCalibration.prepare(sampleRate, measuredVoicings);
        if (type == -1 || type == 5 || type == static_cast<int>(PedalType::blueRelay) ||
            type == static_cast<int>(PedalType::signalDelay) || PedalboardClassics::usesDelayLine(static_cast<PedalType>(type)) ||
            PedalboardExtensions::usesDelay(static_cast<PedalType>(type)))
            for (auto& channel : echoes) channel.resize(static_cast<size_t>(std::ceil(rate * 1.7)) + 2);
        if (type == -1 || type == 6 || type == static_cast<int>(PedalType::compactReverb) ||
            type == static_cast<int>(PedalType::breakwaterReverb) || type == static_cast<int>(PedalType::blueRelay) ||
            type == static_cast<int>(PedalType::glimmerReverb))
        {
            for (auto& channel : ambience) channel.resize(static_cast<size_t>(rate * 0.21) + 2);
            // Set the gains before preparing the ramps. The board adds its own dry signal.
            juce::Reverb::Parameters wetOnly;
            wetOnly.dryLevel = 0;
            wetOnly.wetLevel = 1.0f / 3.0f;
            reverb.setParameters(wetOnly);
            reverb.setSampleRate(rate);
        }
        extras.prepare(rate, type);
        driveModels.prepare(rate);
        classics.prepare(rate);
        extensions.prepare(rate);
        performance.prepare(rate, type == -1 || type == static_cast<int>(PedalType::rotary) ||
                                  type == static_cast<int>(PedalType::cabinetSpin) || type == static_cast<int>(PedalType::midnightMotion));
        if (type == -1 || type == static_cast<int>(PedalType::polyPitch) || type == static_cast<int>(PedalType::keyHarmony) ||
            type == static_cast<int>(PedalType::expressionPitch) || type == static_cast<int>(PedalType::scaleHarmony)) pitch.prepare(rate);
        additions.prepare(rate);
        if (type == -1 || isDrive(static_cast<PedalType>(type)))
        {
            if (!fine) fine = std::make_unique<Oversampled>();
            fine->prepare(rate);
        }
        if (type == -1 || type == static_cast<int>(PedalType::chordHold)) hold.prepare(rate);
        if (type == -1 || type == static_cast<int>(PedalType::acousticSim)) acoustic.prepare(rate);
        if (type == -1 || type == static_cast<int>(PedalType::stereoDetune)) detune.prepare(rate);
        motion.prepare(rate, type == -1 || type == static_cast<int>(PedalType::pitchVibrato) ||
                             type == static_cast<int>(PedalType::midnightMotion));
        if (type == -1 || type == static_cast<int>(PedalType::octaveMixer) || type == static_cast<int>(PedalType::octaveOrgan) ||
            type == static_cast<int>(PedalType::dualPitch)) octaves.prepare(rate);
        if (type == -1 || type == static_cast<int>(PedalType::octaveOrgan))
        {
            organ = std::make_unique<PedalboardOctaves>();
            organ->prepare(rate);
        }
        if (type == -1 || type == static_cast<int>(PedalType::pitchEcho)) pitchEcho.prepare(rate);
        if (type == -1 || type == static_cast<int>(PedalType::biasFuzz)) biasFuzz.prepare(rate);
        if (type == -1 || type == static_cast<int>(PedalType::triChorus)) triChorus.prepare(rate);
        reset();
    }

    void reset()
    {
        delayAt = delayReady = ambientAt = ambientReady = 0;
        delayedTone = verbTone = verbLow = {};
        squareSynth = {};
        driveMemory = {};
        driveCalibration.reset();
        gate = {};
        noiseGate = {};
        compressor = {};
        phase = verbPhase = 0;
        relayTime = 0;
        reverb.reset();
        extras.reset();
        performance.reset();
        pitch.reset();
        manualPosition = -1;
        treadle.store(-1, std::memory_order_relaxed);
        bend = 0;
        driveModels.reset();
        hold.reset();
        acoustic.reset();
        detune.reset();
        motion.reset();
        octaves.reset();
        if (organ) organ->reset();
        organAttack = 0;
        organEnvelope = 0;
        pitchEcho.reset();
        biasFuzz.reset();
        triChorus.reset();
        graphicEq.reset();
        classics.reset();
        extensions.reset();
        additions.reset();
        if (fine) fine->reset();
    }

    static bool isDrive(PedalType type)
    {
        switch (type)
        {
            case PedalType::blues: case PedalType::super: case PedalType::distortion: case PedalType::metal:
            case PedalType::fuzz: case PedalType::overdrive: case PedalType::hyperFuzz:
            case PedalType::transparentDrive: case PedalType::americanDrive: case PedalType::goldDrive:
            case PedalType::midDrive: case PedalType::hardClip: case PedalType::filteredClip:
            case PedalType::sustainFuzz: case PedalType::diodeDrive: case PedalType::bassDi:
            case PedalType::chainsaw: case PedalType::turboDrive: case PedalType::blendDrive: case PedalType::crunchLead:
            case PedalType::vintageFuzz: case PedalType::twinDrive: case PedalType::spectrumDrive: case PedalType::glassforgeDrive:
            case PedalType::lowlineDrive: case PedalType::relayDrive: case PedalType::ironwoodPreamp:
            case PedalType::openDrive: case PedalType::vintageBoost:
            case PedalType::overtone: case PedalType::octaveFuzz: case PedalType::resonantDistortion:
            case PedalType::amberSustain: case PedalType::parallelDrive: case PedalType::crimsonOverdrive:
            case PedalType::goldCascade: case PedalType::radioCut: case PedalType::graniteDrive: return true;
            default: return false;
        }
    }

    // A bypassed pedal keeps the same delay so switching it leaves the reported latency unchanged.
    void processFine(PedalType type, juce::AudioBuffer<float>& audio, const Values& settings, bool active, bool fuzz)
    {
        if (!active && type == PedalType::amberSustain) motion.reset();
        if (!fine) return;
        if (!active)
        {
            driveCalibration.reset();
            fine->process(type, audio, settings, false, fuzz);
            return;
        }
        driveCalibration.process(type, audio, [&] { fine->process(type, audio, settings, true, fuzz); });
    }
    int fineLatency() const { return fine ? fine->latency : 0; }

    void alignPhase(PedalType type, double cycles)
    {
        if (type == PedalType::aquaChorus) extras.alignPhase(PedalType::chorus, cycles);
        else if (type == PedalType::chorus || type == PedalType::tremolo || type == PedalType::flanger) extras.alignPhase(type, cycles);
        else if (type == PedalType::phaser || type == PedalType::vibe || type == PedalType::violetSweep) performance.alignPhase(cycles);
        else if (type == PedalType::deepChorus) classics.alignPhase(cycles);
        else motion.alignPhase(cycles);
    }

    void sustain(juce::AudioBuffer<float>& audio, float overtone, bool pressed)
    {
        motion.heldFeedback(audio, overtone * 0.01f, pressed);
    }

    void process(size_t type, juce::AudioBuffer<float>& audio, const Values& settings, PedalboardPitch::Quality quality)
    {
        driveCalibration.process(static_cast<PedalType>(type), audio,
            [&] { renderPedal(type, audio, settings, quality); });
    }

private:
    void renderPedal(size_t type, juce::AudioBuffer<float>& audio, Values settings, PedalboardPitch::Quality quality)
    {
        switch (static_cast<PedalType>(type))
        {
            case PedalType::dualPitch:
                octaves.process(audio, settings[0] * 0.01f, settings[2] * 0.01f, settings[4] * 0.01f,
                                1, quality, settings[1], settings[3]);
                return;
            case PedalType::triChorus: triChorus.process(audio, settings); return;
            case PedalType::graphicEq: return;
            case PedalType::pitchEcho: pitchEcho.process(audio, settings); return;
            case PedalType::biasFuzz: biasFuzz.process(audio, settings); return;
            case PedalType::octaveOrgan: processOrgan(audio, settings, quality); return;
            case PedalType::tuner: return;
            case PedalType::gate: processGate(audio, settings); return;
            case PedalType::blues: case PedalType::super: case PedalType::distortion:
                processDrive(audio, type, settings, rate, driveMemory); return;
            case PedalType::delay: processDelay(audio, settings); return;
            case PedalType::signalDelay:
            {
                const auto mode = static_cast<size_t>(settings[3]);
                processDelay(audio, {settings[0], settings[1] * (mode == 3 ? .34f : 1.f), settings[2],
                                     std::array{0.f, 6.f, 5.f, 3.f}[mode]});
                return;
            }
            case PedalType::blueRelay: processBlueRelay(audio, settings); return;
            case PedalType::reverb: processReverb(audio, settings); return;
            case PedalType::breakwaterReverb:
                processReverb(audio, {settings[0], 100 - settings[4], settings[1],
                                     std::array{0.0f, 2.0f, 3.0f}[static_cast<size_t>(settings[5])]}, settings[2], settings[3]);
                return;
            case PedalType::compactReverb:
                processReverb(audio, {settings[0], 58, 50, std::array{3.0f, 1.0f, 8.0f}[static_cast<size_t>(settings[1])]});
                return;
            case PedalType::glimmerReverb:
                processReverb(audio, {settings[0], 100 - settings[4], settings[1],
                                     std::array{2.f, 0.f, 3.f}[static_cast<size_t>(settings[5])]},
                              settings[3], 700 * std::pow(settings[2] * .01f, 2.f),
                              static_cast<int>(settings[7]), settings[5] * .01f);
                return;
            case PedalType::envelopeTremolo: performance.envelopeTremolo(audio, settings); return;
            case PedalType::hushGate: processGate(audio, {settings[0], settings[1]}); return;
            case PedalType::compressor: processCompressor(audio, settings); return;
            case PedalType::contourComp:
                processCompressor(audio, {settings[0], settings[1], settings[4] == 0 ? 9.f : 3.f, settings[3],
                                          settings[4] == 0 ? 1.f : 2.f}, settings[2] * .01f);
                return;
            case PedalType::envelopeFilter: performance.envelopeFilter(audio, settings); return;
            case PedalType::fetComp: performance.fetComp(audio, settings); return;
            case PedalType::opticalTrem: performance.opticalTrem(audio, settings); return;
            case PedalType::wah: performance.wah(audio, settings); return;
            case PedalType::phaser: performance.phaseShift(audio, settings, false); return;
            case PedalType::tideChorus: extras.tideChorus(audio, settings); return;
            case PedalType::prismFlange: extras.prismFlange(audio, settings); return;
            case PedalType::cascadePhase:
            {
                const auto mode = static_cast<size_t>(settings[3]);
                performance.phaseShift(audio, {settings[0], settings[1], settings[2], 100,
                                               mode == 1 ? 2.f : 0.f, std::array{0.f, 0.f, 2.f, 1.f}[mode]},
                                       false, mode == 1 ? 510 : 710);
                return;
            }
            case PedalType::violetSweep:
                performance.phaseShift(audio, {settings[0], settings[1], settings[2], 92, 0, 0}, false, 610); return;
            case PedalType::midnightMotion: processMidnightMotion(audio, settings); return;
            case PedalType::aquaChorus: extras.aquaChorus(audio, settings); return;
            case PedalType::booster: performance.boost(audio, settings); return;
            case PedalType::polyPitch:
                pitch.process(audio, settings[3] == 0 ? settings[0] : settings[3] == 1 ? -12.0f : 12.0f,
                              settings[1] * 0.01f, juce::Decibels::decibelsToGain(settings[2]), quality);
                return;
            case PedalType::swell: performance.volumeSwell(audio, settings); return;
            case PedalType::rotary: performance.rotarySpeaker(audio, settings); return;
            case PedalType::cabinetSpin:
                performance.rotarySpeaker(audio, {settings[0], 88, settings[1], settings[2], settings[5]},
                                          settings[3] * 0.01f, settings[4]);
                return;
            case PedalType::squarefoldSynth: squareSynth.process(audio, settings, rate); return;
            case PedalType::vibe: performance.phaseShift(audio, settings, true); return;
            case PedalType::vintageFuzz: driveModels.vintageFuzz(audio, settings); return;
            case PedalType::twinDrive: driveModels.twinDrive(audio, settings); return;
            case PedalType::glassforgeDrive: driveModels.glassforgeDrive(audio, settings); return;
            case PedalType::ironwoodPreamp: driveModels.ironwoodPreamp(audio, settings); return;
            case PedalType::lowlineDrive: driveModels.lowlineDrive(audio, settings); return;
            case PedalType::relayDrive: driveModels.relayDrive(audio, settings); return;
            case PedalType::railSweep: extras.railSweep(audio, settings); return;
            case PedalType::spectrumDrive: driveModels.spectrumDrive(audio, settings); return;
            case PedalType::openDrive: driveModels.openDrive(audio, settings); return;
            case PedalType::vintageBoost: driveModels.vintageBoost(audio, settings); return;
            case PedalType::transparentDrive: driveModels.transparent(audio, settings); return;
            case PedalType::americanDrive: driveModels.american(audio, settings); return;
            case PedalType::goldDrive: driveModels.gold(audio, settings); return;
            case PedalType::midDrive: driveModels.midDrive(audio, settings); return;
            case PedalType::parallelDrive: driveModels.midDrive(audio, settings, settings[3] * 0.01f, 1.35f); return;
            case PedalType::crimsonOverdrive: driveModels.crimsonOverdrive(audio, settings); return;
            case PedalType::goldCascade: driveModels.goldCascade(audio, settings); return;
            case PedalType::graniteDrive: driveModels.graniteDrive(audio, settings); return;
            case PedalType::radioCut: driveModels.radioCut(audio, settings); return;
            case PedalType::hardClip: driveModels.hardClip(audio, settings); return;
            case PedalType::amberSustain: driveModels.hardClip(audio, {settings[0], settings[2], settings[1]}); return;
            case PedalType::filteredClip: driveModels.filteredClip(audio, settings); return;
            case PedalType::resonantDistortion: driveModels.resonantDistortion(audio, settings); return;
            case PedalType::bassDi: driveModels.bassDi(audio, settings); return;
            case PedalType::acousticSim: acoustic.process(audio, settings); return;
            case PedalType::stereoDetune: detune.process(audio, settings); return;
            case PedalType::harmonicTremolo:
                motion.tremolo(audio, settings[0], settings[1] * 0.01f, settings[2], settings[3] > 0); return;
            case PedalType::pitchVibrato:
                motion.vibrato(audio, settings[0], settings[1], settings[2] * 0.01f); return;
            case PedalType::feedback:
                motion.feedback(audio, settings[0] * 0.01f, settings[1], settings[2], static_cast<int>(settings[3])); return;
            case PedalType::octaveMixer:
                octaves.process(audio, settings[0] * 0.01f, settings[1] * 0.01f, settings[2] * 0.01f,
                    juce::Decibels::decibelsToGain(settings[3]), quality); return;
            case PedalType::chordHold: return;
            case PedalType::sustainFuzz: case PedalType::diodeDrive:
                classics.drive(static_cast<PedalType>(type), audio, settings); return;
            case PedalType::deepChorus: settings = {42, settings[0], settings[1]}; [[fallthrough]];
            case PedalType::tapeHeads: case PedalType::bucketEcho: case PedalType::filterMatrix:
                classics.delay(static_cast<PedalType>(type), audio, settings, echoes, delayAt, delayReady); return;
            case PedalType::chainsaw: case PedalType::turboDrive: case PedalType::blendDrive: case PedalType::crunchLead:
                extensions.drive(static_cast<PedalType>(type), audio, settings); return;
            case PedalType::dimension: case PedalType::touchEcho: case PedalType::dualDigital:
            case PedalType::warpDelay: case PedalType::glitchDelay: case PedalType::bassChorus:
                extensions.delay(static_cast<PedalType>(type), audio, settings, echoes, delayAt, delayReady); return;
            case PedalType::overtone: case PedalType::bassLimit: case PedalType::bassSynth:
                extensions.shape(static_cast<PedalType>(type), audio, settings); return;
            case PedalType::keyHarmony:
                pitch.process(audio, extensions.harmonyShift(audio, settings), settings[0] * 0.01f, 1, quality); return;
            case PedalType::scaleHarmony:
                pitch.process(audio, extensions.scaleHarmonyShift(audio, settings), settings[0] * 0.01f,
                              juce::Decibels::decibelsToGain(settings[1]), quality);
                return;
            case PedalType::parametricEq: case PedalType::ringMod: case PedalType::loFi:
             case PedalType::centerlineBoost: case PedalType::twinCabinet: case PedalType::ivoryLift:
                additions.process(static_cast<PedalType>(type), audio, settings); return;
            case PedalType::looper: return;
            case PedalType::tailguardGate: noiseGate.tailguard(audio, settings, rate); return;
            case PedalType::keyedGate: case PedalType::clearpathGate: return;
            case PedalType::split: case PedalType::routeMix: return;
            case PedalType::equalizer: settings = {settings[0], 0, settings[1], settings[2], settings[3], 0}; break;
            default: break;
        }
        extras.process(static_cast<PedalType>(type), audio, settings);
    }

public:
    int pitchLatency(PedalboardPitch::Quality quality) const { return pitch.latency(quality); }
    float tapeHeadLevel(size_t head) const { return classics.headLevel(head); }
    float trailLevel() const { return extensions.trailLevel(); }
    void keyedGate(PedalType type, juce::AudioBuffer<float>& audio, std::span<const float> clean, const Values& settings)
    {
        if (type == PedalType::clearpathGate) noiseGate.clearpath(audio, clean, settings, rate);
        else if (!clean.empty()) extensions.keyedGate(audio, clean, settings);
    }
    void bypassPitch(juce::AudioBuffer<float>& audio, PedalboardPitch::Quality quality) { pitch.process(audio, 0, 0, 1, quality); }
    void octaveFuzz(juce::AudioBuffer<float>& audio, const Values& settings, bool fuzz)
    {
        driveModels.octaveFuzz(audio, settings, fuzz);
    }

    void expression(juce::AudioBuffer<float>& audio, const Values& settings, PedalboardPitch::Quality quality,
                    std::optional<float> controller)
    {
        const auto manual = settings[0] * 0.01f;
        const auto external = controller.value_or(manual == manualPosition ? treadlePosition() : -1.0f);
        const auto position = external >= 0 ? external : manual;
        treadle.store(external, std::memory_order_relaxed);
        manualPosition = manual;
        const auto target = std::array{-24.0f, -12.0f, -7.0f, 7.0f, 12.0f, 24.0f}[static_cast<size_t>(settings[1])] * position;
        for (int start = 0; start < audio.getNumSamples(); start += 32)
        {
            const auto count = std::min(32, audio.getNumSamples() - start);
            bend = std::lerp(bend, target, static_cast<float>(-std::expm1(-count / (rate * 0.008))));
            if (std::abs(bend - target) < 0.001f) bend = target;
            juce::AudioBuffer<float> block(audio.getArrayOfWritePointers(), 2, start, count);
            pitch.process(block, bend, settings[2] * 0.01f, 1, quality);
        }
    }

    float treadlePosition() const { return treadle.load(std::memory_order_relaxed); }
    float echoInputLevel() const { return classics.inputLevel(); }
    void graphicEqualizer(juce::AudioBuffer<float>& audio, const std::array<float, 8>& bands)
    {
        graphicEq.process(audio, bands, rate);
    }
    void bypassOrgan(juce::AudioBuffer<float>& audio, PedalboardPitch::Quality quality)
    {
        processOrgan(audio, {100, 0, 0, 0, 0, 0}, quality);
    }
    void bypassOctaves(juce::AudioBuffer<float>& audio, PedalboardPitch::Quality quality) { octaves.process(audio, 1, 0, 0, 1, quality); }
    void processSlicer(juce::AudioBuffer<float>& audio, const Values& v, double bpm, std::optional<double> quarter)
    {
        motion.slicer(audio, static_cast<int>(v[4]), static_cast<int>(v[0]), v[1] * 0.01f, v[2] * 0.01f,
                      quarter ? std::clamp(bpm, 20.0, 400.0) : v[3], quarter);
    }
    void processHold(juce::AudioBuffer<float>& audio, bool enabled, float level, float releaseMs)
    {
        hold.process(audio, enabled, level * 0.01f, releaseMs);
    }

private:
    void processOrgan(juce::AudioBuffer<float>& audio, const Values& v, PedalboardPitch::Quality quality)
    {
        if (!organ) return;
        constexpr int block = 256;
        std::array<std::array<float, block>, 2> scratch;
        std::array<float*, 2> pointers {scratch[0].data(), scratch[1].data()};
        const auto release = static_cast<float>(std::exp(-1.0 / (0.012 * rate)));
        const auto attackStep = static_cast<float>(1.0 / std::max(1.0, rate * v[5] * 0.001));
        for (int start = 0; start < audio.getNumSamples(); start += block)
        {
            const int count = std::min(block, audio.getNumSamples() - start);
            juce::AudioBuffer<float> first(audio.getArrayOfWritePointers(), 2, start, count);
            juce::AudioBuffer<float> second(pointers.data(), 2, count);
            for (int ch = 0; ch < 2; ++ch) second.copyFrom(ch, 0, first, ch, 0, count);
            octaves.process(first, v[0] * 0.01f, v[2] * 0.01f, v[3] * 0.01f, 1, quality);
            organ->process(second, 0, v[1] * 0.01f, v[4] * 0.01f, 1, quality, -24, 24);
            for (int i = 0; i < count; ++i)
            {
                const float left = first.getSample(0, i) + second.getSample(0, i);
                const float right = first.getSample(1, i) + second.getSample(1, i);
                organEnvelope = std::max({std::abs(left), std::abs(right), organEnvelope * release});
                organAttack = v[5] <= 0 ? 1 : organEnvelope < 0.0008f ? 0 : std::min(1.0f, organAttack + attackStep);
                first.setSample(0, i, left * organAttack);
                first.setSample(1, i, right * organAttack);
            }
        }
    }

    float filterCoefficient(double frequency) const
    {
        return static_cast<float>(1 - std::exp(-juce::MathConstants<double>::twoPi * std::min(frequency, rate * 0.45) / rate));
    }

    void processGate(juce::AudioBuffer<float>& audio, const Values& settings)
    {
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        const auto threshold = juce::Decibels::decibelsToGain(settings[0]);
        const auto release = DynamicsProcessorState::coefficient(settings[1], rate);
        const auto attack = DynamicsProcessorState::coefficient(1.5f, rate);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto peak = std::max(std::abs(left[i]), std::abs(right[i]));
            const auto gain = gate.gain(DynamicsProcessor::gate, peak, threshold, 0, 1, attack, release);
            left[i] *= gain;
            right[i] *= gain;
        }
    }

    struct CompressorState
    {
        float envelope = 0, gain = 1;
        std::array<float, 2> low {};
    };

    void processCompressor(juce::AudioBuffer<float>& audio, const Values& settings, float blend = -1.f)
    {
        const juce::ScopedNoDenormals noDenormals;
        struct Profile { float attackScale, releaseMs, tailMs, ratio, kneeDb, wet; };
        static constexpr std::array profiles {
            Profile{0.45f, 70, 70, 8.0f, 4, 1.0f},     // Fast clamp
            Profile{1.00f, 135, 135, 4.0f, 9, 0.72f},  // Parallel
            Profile{1.65f, 105, 105, 6.0f, 5, 1.0f},   // Snap Comp
            Profile{2.60f, 190, 470, 3.2f, 15, 1.0f}   // Optical
        };
        const auto& profile = profiles[static_cast<size_t>(settings[4])];
        const auto sustain = settings[1] * 0.01f;
        const auto threshold = -15.0f - 18.0f * sustain;
        const auto kneeStart = threshold - profile.kneeDb * 0.5f;
        const auto kneeGain = juce::Decibels::decibelsToGain(kneeStart);
        const auto slope = 1.0f / std::lerp(1.0f, profile.ratio, sustain) - 1.0f;
        const auto attack = DynamicsProcessorState::coefficient(settings[2] * profile.attackScale, rate);
        const auto release = DynamicsProcessorState::coefficient(profile.releaseMs, rate);
        const auto tail = DynamicsProcessorState::coefficient(profile.tailMs, rate);
        const auto smooth = DynamicsProcessorState::coefficient(1.5f, rate);
        const auto level = juce::Decibels::decibelsToGain(settings[0]);
        const auto tilt = (settings[3] - 50.0f) * 0.008f;
        const auto wet = blend < 0.f ? profile.wet : blend;
        const auto wetTilt = blend < 0.f ? tilt : tilt * wet;
        const auto crossover = filterCoefficient(1500);
        auto& state = compressor;
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto peak = std::max(std::abs(left[i]), std::abs(right[i]));
            const auto recovery = std::lerp(tail, release, std::min(state.envelope / kneeGain, 1.0f));
            state.envelope = peak + (state.envelope - peak) * (peak > state.envelope ? attack : recovery);
            auto reduction = 1.0f;
            if (state.envelope > kneeGain && slope < 0)
            {
                const auto aboveKnee = juce::Decibels::gainToDecibels(state.envelope) - kneeStart;
                const auto over = aboveKnee < profile.kneeDb ? aboveKnee * aboveKnee / (2.0f * profile.kneeDb)
                                                            : aboveKnee - profile.kneeDb * 0.5f;
                reduction = juce::Decibels::decibelsToGain(over * slope);
            }
            const auto target = level * std::lerp(1.0f, reduction, wet);
            state.gain = target + (state.gain - target) * smooth;
            for (size_t channel = 0; channel < state.low.size(); ++channel)
            {
                auto& sample = channel == 0 ? left[i] : right[i];
                state.low[channel] += crossover * (sample - state.low[channel]);
                sample = (sample + wetTilt * (sample - 2.0f * state.low[channel])) * state.gain;
            }
        }
    }

    struct DriveMemory { std::array<float, 2> bass {}, dc {}, tone {}, previous {}; };
    PedalboardDriveCalibration driveCalibration;

    static void processDrive(juce::AudioBuffer<float>& audio, size_t pedal, const Values& settings, double sampleRate, DriveMemory& memory)
    {
        const auto pole = [sampleRate](double hz) {
            return static_cast<float>(1 - std::exp(-juce::MathConstants<double>::twoPi * std::min(hz, sampleRate * 0.45) / sampleRate));
        };
        const auto model = pedal - 2;
        const auto drive = settings[2] / 100;
        const auto tone = settings[1] / 100;
        const auto level = settings[0] / 50;
        const auto gain = std::array{2.0f, 4.0f, 7.0f}[model] + drive * std::array{24.0f, 39.0f, 64.0f}[model];
        const auto bass = pole(std::array{75.0, 185.0, 130.0}[model]);
        const auto treble = pole(900 + tone * tone * std::array{8500.0, 5800.0, 10700.0}[model]);
        const auto dc = pole(18);
        const auto clip = [model](float input) {
            if (model == 0) return std::tanh(input);
            if (model == 1) return std::tanh(input * (input >= 0 ? 1.0f : 0.58f));
            return std::clamp(input, -0.82f, 0.82f);
        };
        for (size_t lane = 0; lane < 2; ++lane)
        {
            auto* channel = audio.getWritePointer(static_cast<int>(lane));
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                memory.bass[lane] += bass * (channel[i] - memory.bass[lane]);
                const auto driven = (channel[i] - memory.bass[lane] * (model == 1 ? 0.90f : 0.65f)) * gain;
                const auto shaped = 0.5f * (clip((memory.previous[lane] + driven) * 0.5f) + clip(driven));
                memory.previous[lane] = driven;
                memory.dc[lane] += dc * (shaped - memory.dc[lane]);
                memory.tone[lane] += treble * (shaped - memory.dc[lane] - memory.tone[lane]);
                channel[i] = 0.42f * level * memory.tone[lane];
            }
        }
    }

    struct Oversampled
    {
        static constexpr int blockSize = 512;

        void prepare(double baseRate)
        {
            filters.initProcessing(blockSize);
            latency = std::min(static_cast<int>(dry[0].size()), juce::roundToInt(filters.getLatencyInSamples()));
            rate = baseRate * static_cast<double>(filters.getOversamplingFactor());
            models.prepare(rate);
            classics.prepare(rate);
            extensions.prepare(rate);
            extras.prepare(rate, static_cast<int>(PedalType::tuner));
            reset();
        }

        void reset()
        {
            resetWet();
            dry = {};
            cursor = 0;
            wetActive = false;
        }

        void resetWet()
        {
            filters.reset();
            models.reset();
            classics.reset();
            extensions.reset();
            extras.reset();
            memory = {};
        }

        void process(PedalType type, juce::AudioBuffer<float>& audio, const Values& settings, bool active, bool fuzz)
        {
            // Keep the latency-matched dry path running while discarding stale wet history.
            if (std::exchange(wetActive, active) && !active) resetWet();
            for (int start = 0; start < audio.getNumSamples(); start += blockSize)
            {
                juce::AudioBuffer<float> part(audio.getArrayOfWritePointers(), 2, start, std::min(blockSize, audio.getNumSamples() - start));
                for (int i = 0; i < part.getNumSamples(); ++i)
                {
                    for (int lane = 0; lane < 2; ++lane)
                    {
                        auto& previous = dry[static_cast<size_t>(lane)][static_cast<size_t>(cursor)];
                        const auto input = part.getSample(lane, i);
                        if (!active && latency > 0) part.setSample(lane, i, previous);
                        previous = input;
                    }
                    if (++cursor >= latency) cursor = 0;
                }
                if (!active) continue;
                juce::dsp::AudioBlock<float> block(part);
                auto raised = filters.processSamplesUp(block);
                std::array pointers {raised.getChannelPointer(0), raised.getChannelPointer(1)};
                juce::AudioBuffer<float> fast(pointers.data(), 2, static_cast<int>(raised.getNumSamples()));
                render(type, fast, settings, fuzz);
                filters.processSamplesDown(block);
            }
        }

        void render(PedalType type, juce::AudioBuffer<float>& audio, const Values& v, bool fuzz)
        {
            switch (type)
            {
                case PedalType::blues: case PedalType::super: case PedalType::distortion:
                    processDrive(audio, static_cast<size_t>(type), v, rate, memory); return;
                case PedalType::vintageFuzz: models.vintageFuzz(audio, v); return;
                case PedalType::twinDrive: models.twinDrive(audio, v); return;
                case PedalType::glassforgeDrive: models.glassforgeDrive(audio, v); return;
                case PedalType::ironwoodPreamp: models.ironwoodPreamp(audio, v); return;
                case PedalType::lowlineDrive: models.lowlineDrive(audio, v); return;
                case PedalType::relayDrive: models.relayDrive(audio, v); return;
                case PedalType::spectrumDrive: models.spectrumDrive(audio, v); return;
                case PedalType::openDrive: models.openDrive(audio, v); return;
                case PedalType::vintageBoost: models.vintageBoost(audio, v); return;
                case PedalType::transparentDrive: models.transparent(audio, v); return;
                case PedalType::americanDrive: models.american(audio, v); return;
                case PedalType::goldDrive: models.gold(audio, v); return;
                case PedalType::midDrive: models.midDrive(audio, v); return;
                case PedalType::parallelDrive: models.midDrive(audio, v, v[3] * 0.01f, 1.35f); return;
                case PedalType::crimsonOverdrive: models.crimsonOverdrive(audio, v); return;
                case PedalType::goldCascade: models.goldCascade(audio, v); return;
                case PedalType::graniteDrive: models.graniteDrive(audio, v); return;
                case PedalType::radioCut: models.radioCut(audio, v); return;
                case PedalType::hardClip: models.hardClip(audio, v); return;
                case PedalType::amberSustain: models.hardClip(audio, {v[0], v[2], v[1]}); return;
                case PedalType::filteredClip: models.filteredClip(audio, v); return;
                case PedalType::resonantDistortion: models.resonantDistortion(audio, v); return;
                case PedalType::octaveFuzz: models.octaveFuzz(audio, v, fuzz); return;
                case PedalType::bassDi: models.bassDi(audio, v); return;
                case PedalType::sustainFuzz: case PedalType::diodeDrive: classics.drive(type, audio, v); return;
                case PedalType::overtone: extensions.shape(type, audio, v); return;
                case PedalType::chainsaw: case PedalType::turboDrive: case PedalType::blendDrive: case PedalType::crunchLead:
                    extensions.drive(type, audio, v); return;
                default: extras.process(type, audio, v); return;
            }
        }

        juce::dsp::Oversampling<float> filters {2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true};
        PedalboardDrive models;
        PedalboardClassics classics;
        PedalboardExtensions extensions;
        PedalboardExtras extras;
        DriveMemory memory;
        std::array<std::array<float, 64>, 2> dry {};
        double rate = 192000;
        int latency = 0, cursor = 0;
        bool wetActive = false;
    };

    float tap(const std::vector<float>& line, int cursor, int ready, double samples) const
    {
        const auto offset = static_cast<int>(samples);
        if (offset < 1 || ready < offset) return 0;
        const auto length = static_cast<int>(line.size());
        const auto first = (cursor + length - offset) % length;
        const auto previous = ready > offset ? line[static_cast<size_t>((first + length - 1) % length)] : 0.0f;
        return std::lerp(line[static_cast<size_t>(first)], previous, static_cast<float>(samples - offset));
    }

    void processDelay(juce::AudioBuffer<float>& audio, const Values& settings)
    {
        const auto mix = settings[0] / 100, feedback = settings[1] / 100;
        const auto time = static_cast<double>(settings[2]) * rate / 1000;
        const auto mode = static_cast<size_t>(settings[3]);
        const auto colour = filterCoefficient(std::array{18000.0, 2800.0, 4400.0, 6200.0, 12000.0, 18000.0, 1700.0}[mode]);
        const auto length = static_cast<int>(echoes[0].size());
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        const auto reverseSpan = std::max(1, static_cast<int>(time / 2));
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            std::array<float, 2> delayed {};
            for (size_t side = 0; side < 2; ++side)
            {
                auto offset = time;
                float window = 1;
                if (mode == 2 || mode == 3)
                    offset += std::sin(phase + side * 1.6) * rate * (mode == 2 ? 0.0012 : 0.0038);
                if (mode == 4)
                {
                    const auto position = (delayAt % reverseSpan) / static_cast<double>(reverseSpan);
                    offset = time * (0.35 + position);
                    window = static_cast<float>(std::sin(juce::MathConstants<double>::pi * position));
                }
                if (mode == 5 && side == 1) offset *= 0.75;
                const auto sample = tap(echoes[side], delayAt, delayReady, std::clamp(offset, 1.0, length - 2.0));
                delayedTone[side] += colour * (sample * window - delayedTone[side]);
                delayed[side] = delayedTone[side];
            }
            echoes[0][static_cast<size_t>(delayAt)] = left[i] + feedback * delayed[mode == 5 ? 1 : 0];
            echoes[1][static_cast<size_t>(delayAt)] = right[i] + feedback * delayed[mode == 5 ? 0 : 1];
            left[i] += mix * delayed[0];
            right[i] += mix * delayed[1];
            if (++delayAt == length) delayAt = 0;
            delayReady = std::min(delayReady + 1, length);
            phase += 4.0 / rate;
            if (phase >= juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
        }
    }

    void processBlueRelay(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto mix = v[0] * 0.01f, space = v[2] * 0.01f, feedback = v[3] * 0.01f;
        const auto target = rate * v[1] * 0.001;
        const auto glide = -std::expm1(-1 / (0.024 * rate));
        const auto repeatColour = filterCoefficient(5400);
        const auto verbColour = filterCoefficient(4200);
        if (relayTime == 0) relayTime = target;
        juce::Reverb::Parameters room;
        room.roomSize = 0.35f + space * 0.43f;
        room.damping = 0.45f;
        room.width = 0.93f;
        room.dryLevel = 0;
        room.wetLevel = 1.0f / 3.0f;
        reverb.setParameters(room);
        const auto length = static_cast<int>(echoes[0].size());
        std::array samples {audio.getWritePointer(0), audio.getWritePointer(1)};
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            relayTime += glide * (target - relayTime);
            std::array<float, 2> wet {};
            for (size_t lane = 0; lane < samples.size(); ++lane)
            {
                const auto delayed = tap(echoes[lane], delayAt, delayReady, relayTime);
                delayedTone[lane] += repeatColour * (delayed - delayedTone[lane]);
                const auto dry = samples[lane][i];
                echoes[lane][static_cast<size_t>(delayAt)] = dry + feedback * delayedTone[lane];
                wet[lane] = 0.55f * dry + 0.75f * delayedTone[lane];
            }
            reverb.processStereo(&wet[0], &wet[1], 1);
            for (size_t lane = 0; lane < samples.size(); ++lane)
            {
                verbTone[lane] += verbColour * (wet[lane] - verbTone[lane]);
                auto& sample = samples[lane][i];
                sample = std::lerp(sample, 0.65f * delayedTone[lane] + 0.9f * space * verbTone[lane], mix);
            }
            if (++delayAt == length) delayAt = 0;
            delayReady = std::min(delayReady + 1, length);
        }
    }

    void processMidnightMotion(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto speed = v[0], depth = v[1];
        switch (static_cast<int>(v[3]))
        {
            case 0: extras.process(PedalType::chorus, audio, {speed, depth, 0.53f * depth, 1}); break;
            case 1: performance.phaseShift(audio, {speed, depth, 24, depth, 1, 0}, false); break;
            case 2: performance.opticalTrem(audio, {speed, depth, 43}); break;
            case 3: motion.vibrato(audio, speed, 0.044f * depth, depth * 0.01f); break;
            case 4: performance.rotarySpeaker(audio, {speed * 18, depth, depth, 56, 1}, 0.15f); break;
            case 5: motion.sweptFilter(audio, speed, depth * 0.01f); break;
            default: break;
        }
        additions.modulationLoFi(audio, v[2]);
    }

    void processReverb(juce::AudioBuffer<float>& audio, const Values& settings, float preDelayMs = -1, float lowCut = 0,
                       int texture = 0, float shimmerMix = .42f)
    {
        const auto mode = static_cast<size_t>(settings[3]);
        const auto mix = settings[0] / 100, tone = settings[1] / 100, time = settings[2] / 100;
        const auto modulated = mode == 8 || texture == 1;
        const auto shimmer = mode == 6 || texture == 2;
        const auto colour = filterCoefficient(1000 + 14000 * tone);
        const auto bassCut = filterCoefficient(lowCut);
        const auto length = static_cast<int>(ambience[0].size());
        juce::Reverb::Parameters params;
        params.roomSize = std::clamp(std::array{0.21f, 0.52f, 0.42f, 0.30f, 0.54f, 0.50f, 0.70f, 0.42f, 0.55f}[mode] + 0.25f * time, 0.0f, 0.96f);
        params.damping = 0.79f - 0.65f * tone;
        params.width = mode == 3 ? 0.4f : 0.95f;
        params.dryLevel = 0;
        params.wetLevel = 1.0f / 3.0f;
        reverb.setParameters(params);
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        const auto shaped = preDelayMs >= 0;
        const auto preDelay = rate * (shaped ? preDelayMs * 0.001 :
            std::array{0.006, 0.029, 0.014, 0.012, 0.023, 0.019, 0.038, 0.15, 0.016}[mode]);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const std::array dry {left[i], right[i]};
            std::array<float, 2> wet {};
            for (size_t side = 0; side < 2; ++side)
            {
                const auto sway = mode == 4 ? std::sin(verbPhase * 2 + side) * rate * 0.0018 : 0;
                const auto echo = shaped && preDelay < 1.0 ? dry[side] :
                    tap(ambience[side], ambientAt, ambientReady, std::max(1.0, preDelay + sway));
                ambience[side][static_cast<size_t>(ambientAt)] = dry[side] + (mode == 7 ? 0.30f * echo : 0.0f);
                auto excited = echo;
                if (mode == 3)
                    excited = 0.7f * echo + 0.3f * tapeSpring(ambience[side], shaped ? 0.012 * rate : preDelay,
                                                              shaped ? preDelay : 0);
                if (modulated)
                {
                    const auto sweep = rate * (0.0036 + 0.0032 * std::sin(verbPhase + side * 1.6));
                    excited = 0.70f * excited + 0.60f * tap(ambience[side], ambientAt, ambientReady, preDelay + sweep);
                }
                if (shimmer)
                {
                    const auto window = [this, side, preDelay](double phase) {
                        const auto grain = rate * 0.045;
                        const auto input = tap(ambience[side], ambientAt, ambientReady, preDelay + (1 - phase) * grain);
                        return static_cast<float>(0.5 - 0.5 * std::cos(phase * juce::MathConstants<double>::twoPi)) * input;
                    };
                    const auto first = verbPhase / juce::MathConstants<double>::twoPi;
                    excited = std::lerp(excited, window(first) + window(std::fmod(first + 0.5, 1.0)), shimmerMix);
                }
                wet[side] = excited;
            }
            if (++ambientAt == length) ambientAt = 0;
            ambientReady = std::min(ambientReady + 1, length);
            verbPhase += juce::MathConstants<double>::twoPi * (modulated ? 0.37 : 1.0 / 0.045) / rate;
            if (verbPhase >= juce::MathConstants<double>::twoPi) verbPhase -= juce::MathConstants<double>::twoPi;
            reverb.processStereo(&wet[0], &wet[1], 1);
            for (size_t side = 0; side < 2; ++side)
            {
                verbTone[side] += colour * (wet[side] - verbTone[side]);
                verbLow[side] += bassCut * (verbTone[side] - verbLow[side]);
            }
            const auto duck = mode == 5 ? 1 / (1 + 9 * std::max(std::abs(dry[0]), std::abs(dry[1]))) : 1.0f;
            left[i] += mix * duck * (verbTone[0] - verbLow[0]);
            right[i] += mix * duck * (verbTone[1] - verbLow[1]);
        }
    }

    float tapeSpring(const std::vector<float>& line, double spacing, double offset) const
    {
        return tap(line, ambientAt, ambientReady, offset + spacing * 1.43) -
               tap(line, ambientAt, ambientReady, offset + spacing * 2.26);
    }

    double rate = 48000, phase = 0, verbPhase = 0, relayTime = 0;
    DynamicsProcessorState gate;
    PedalboardNoiseGate noiseGate;
    CompressorState compressor;
    DriveMemory driveMemory;
    std::array<float, 2> delayedTone {}, verbTone {}, verbLow {};
    PedalboardSquareSynth squareSynth;
    std::array<std::vector<float>, 2> echoes, ambience;
    int delayAt = 0, delayReady = 0, ambientAt = 0, ambientReady = 0;
    juce::Reverb reverb;
    PedalboardExtras extras;
    PedalboardPerformance performance;
    PedalboardPitch pitch;
    std::atomic<float> treadle {-1};
    float manualPosition = -1, bend = 0;
    PedalboardDrive driveModels;
    PedalboardHold hold;
    PedalboardAcoustic acoustic;
    PedalboardDetune detune;
    PedalboardMotion motion;
    PedalboardClassics classics;
    PedalboardExtensions extensions;
    PedalboardOctaves octaves;
    std::unique_ptr<PedalboardOctaves> organ;
    float organEnvelope = 0, organAttack = 0;
    PitchEcho pitchEcho;
    BiasFuzz biasFuzz;
    TriChorus triChorus;
    GraphicEqualizer graphicEq;
    PedalboardAdditions additions;
    std::unique_ptr<Oversampled> fine;
};
}
