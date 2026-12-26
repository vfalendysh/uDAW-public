#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../../Inserts/GuitarPedalboard/GuitarPedalboard.h"
#include <cmath>
#include <cstdio>

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef near
#undef far
#undef small
#endif

namespace plugin_tests
{
int PluginCases::testPedalboardRouting()
{
    {
        using Board = studio::GuitarPedalboard;
        using Pedal = studio::PedalType;
        const auto board = std::make_unique<Board>();
        constexpr double rate = 48000;
        constexpr int block = 512;
        constexpr int frames = 65536;
        board->prepareToPlay(rate, block);
        for (size_t slot = 0; slot < Board::slotCount; ++slot)
            if (!board->setPedal(slot, Board::emptySlot)) return 1530;
        juce::MidiBuffer midi;
        constexpr auto cycle = juce::MathConstants<double>::twoPi;
        const auto guitar = [cycle](int frame) {
            const auto phase = cycle * 196 * frame / rate;
            return static_cast<float>(0.19 * std::sin(phase) + 0.035 * std::sin(phase * 3));
        };
        constexpr std::array classics {Pedal::sustainFuzz, Pedal::tapeHeads, Pedal::bucketEcho,
                                       Pedal::filterMatrix, Pedal::diodeDrive, Pedal::deepChorus, Pedal::bassDi};
        constexpr std::array additions {Pedal::chainsaw, Pedal::dimension, Pedal::touchEcho, Pedal::dualDigital, Pedal::overtone,
            Pedal::turboDrive, Pedal::blendDrive, Pedal::crunchLead, Pedal::warpDelay, Pedal::glitchDelay, Pedal::keyHarmony,
            Pedal::keyedGate, Pedal::bassChorus, Pedal::bassLimit, Pedal::bassSynth};
        auto tested = std::vector{Pedal::harmonicTremolo, Pedal::pitchVibrato, Pedal::slicer, Pedal::feedback, Pedal::octaveMixer};
        tested.insert(tested.end(), classics.begin(), classics.end());
        tested.insert(tested.end(), additions.begin(), additions.end());
        for (const auto pedal : tested)
        {
            if (!board->setPedal(0, static_cast<int>(pedal))) return 1530;
            if (pedal == Pedal::keyedGate)
                board->controls(board->layout()[0]).knobs[0]->setValueNotifyingHost(1.0f);
            board->reset();
            const auto latency = board->getLatencySamples();
            juce::AudioBuffer<float> audio(2, block);
            double difference = 0, lowerReal = 0, lowerImag = 0, upperReal = 0, upperImag = 0;
            for (int start = 0; start < frames; start += block)
            {
                for (int frame = 0; frame < block; ++frame)
                    audio.setSample(0, frame, guitar(start + frame));
                audio.copyFrom(1, 0, audio, 0, 0, block);
                board->processBlock(audio, midi);
                if (start < 16384) continue;
                for (int frame = 0; frame < block; ++frame)
                {
                    const auto signal = audio.getSample(0, frame);
                    const auto time = (start + frame) / rate;
                    difference += std::abs(signal - guitar(start + frame - latency));
                    lowerReal += signal * std::cos(cycle * 98 * time);
                    lowerImag += signal * std::sin(cycle * 98 * time);
                    upperReal += signal * std::cos(cycle * 392 * time);
                    upperImag += signal * std::sin(cycle * 392 * time);
                }
            }
            if (!std::isfinite(difference) || difference / (frames - 16384) < 0.003)
            {
                std::fprintf(stderr, "New pedal did not change the output: %s\n", Board::names[static_cast<size_t>(pedal)]);
                return 1531;
            }
            if (pedal == Pedal::octaveMixer &&
                (latency <= 0 || std::hypot(lowerReal, lowerImag) < 130 || std::hypot(upperReal, upperImag) < 130)) return 1532;
        }
        if (!board->setPedal(0, static_cast<int>(Pedal::booster)) ||
            !board->setPedal(1, static_cast<int>(Pedal::keyedGate))) return 1530;
        const auto keyedBoard = board->layout();
        board->controls(keyedBoard[0]).knobs[0]->setValueNotifyingHost(1.0f);
        board->controls(keyedBoard[1]).knobs[0]->setValueNotifyingHost(
            board->controls(keyedBoard[1]).knobs[0]->convertTo0to1(-38.0f));
        const auto gateOutput = [&](bool enabled, float amplitude) {
            board->controls(keyedBoard[1]).on->setValueNotifyingHost(enabled ? 1.0f : 0.0f);
            board->reset();
            juce::AudioBuffer<float> audio(2, block);
            for (int at = 0; at < 24576; at += block)
            {
                for (int frame = 0; frame < block; ++frame)
                    audio.setSample(0, frame, amplitude * static_cast<float>(std::sin(cycle * 196 * (at + frame) / rate)));
                audio.copyFrom(1, 0, audio, 0, 0, block);
                board->processBlock(audio, midi);
            }
            return audio.getMagnitude(0, 0, block);
        };
        const auto driveNoise = gateOutput(false, 0.005f);
        if (driveNoise < 0.009f || gateOutput(true, 0.005f) > driveNoise * 0.12f ||
            gateOutput(true, 0.095f) < 0.12f || !board->setPedal(1, Board::emptySlot)) return 1534;
        constexpr auto compressor = static_cast<int>(Pedal::compressor);
        if (!board->setPedal(0, compressor) || !board->setPedal(5, compressor)) return 1533;
        const auto original = board->layout();
        board->controls(original[5]).knobs[2]->setValueNotifyingHost(0.73f);
        const auto checkLegacyState = [&](int version, int pedalTypes, const juce::String& firstNewParameter)
        {
            juce::MemoryBlock state;
            juce::MemoryOutputStream stream(state, false);
            stream.writeInt(version);
            for (int i = 0; i < board->getParameters().size(); ++i)
            {
                auto* parameter = board->getHostedParameter(i);
                if (parameter->getParameterID() == firstNewParameter) break;
                stream.writeFloat(parameter->getValue());
            }
            const auto newTypes = static_cast<int>(Board::pedalCount) - pedalTypes;
            for (const auto base : {size_t{0}, Board::slotCount})
                for (size_t col = 0; col < 10; ++col)
                {
                    const auto& pedal = original[base + col];
                    stream.writeInt(pedal.type);
                    stream.writeInt(pedal.bank >= static_cast<int>(Board::pedalCount) ? pedal.bank - newTypes : pedal.bank);
                }
            stream.flush();
            const auto reopened = std::make_unique<Board>();
            reopened->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
            const auto restored = reopened->layout();
            return restored[5].type == compressor && restored[5].bank == original[5].bank &&
                std::abs(reopened->controls(restored[5]).knobs[2]->getValue() - 0.73f) <= 1e-5f;
        };
        if (!checkLegacyState(8, 36, "36-on") || !checkLegacyState(10, 47, "47-on")) return 1533;
        const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_SCREENSHOT", {});
        if (juce::File::isAbsolutePath(screenshot))
        {
            for (size_t i = 0; i < classics.size(); ++i)
                if (!board->setPedal(i, static_cast<int>(classics[i]))) return 1534;
            const auto editor = std::unique_ptr<juce::AudioProcessorEditor>(board->createEditor());
            auto stream = juce::File(screenshot).getSiblingFile("Classic Pedals.png").createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream))
                return 1534;
            for (size_t first : {0u, 8u})
            {
                for (size_t row = 0; row < Board::slotCount; ++row)
                    if (!board->setPedal(row, row < 8 && first + row < additions.size()
                        ? static_cast<int>(additions[first + row]) : Board::emptySlot)) return 1534;
                const auto preview = std::unique_ptr<juce::AudioProcessorEditor>(board->createEditor());
                auto output = juce::File(screenshot).getSiblingFile(first == 0 ? "New Guitar Pedals.png" : "New Pitch and Bass Pedals.png").createOutputStream();
                if (!output || !output->setPosition(0) || output->truncate().failed() ||
                    !juce::PNGImageFormat().writeImageToStream(preview->createComponentSnapshot(preview->getLocalBounds()), *output))
                    return 1534;
            }
        }
    }
    {
        using Type = studio::PedalType;
        using Board = studio::GuitarPedalboard;
        auto board = std::make_unique<Board>();
        for (size_t slot = 0; slot < Board::slotCount; ++slot)
            if (!board->setPedal(slot, Board::emptySlot)) return 1606;
        if (!board->setPedal(0, static_cast<int>(Type::tapeHeads))) return 1606;
        const auto& controls = board->controls(board->layout()[0]);
        controls.knobs[0]->setValueNotifyingHost(0); // Echo level
        controls.knobs[5]->setValueNotifyingHost(1); // Spring
        if (board->getTailLengthSeconds() < 0.24) return 1606;
        auto state = std::make_shared<juce::MemoryBlock>();
        board->getStateInformation(*state);
        const auto description = Board::description();
        PluginSlot insert {description.name, description.createXml()->toString(), std::move(state)};
        juce::String problem;
        insert.live = PluginRuntime::load(insert, 48000, false, problem);
        auto song = std::make_unique<Session>();
        const Files files;
        if (!insert.live || !makeSource(files.original.getFile()) || song->importAudio(files.original.getFile(), 0).isNotEmpty())
            return 1606;
        auto track = song->arrangement().tracks.front();
        track.plugins.push_back(std::move(insert));
        if (!song->setTrackSettings(0, track) || song->exportWav(files.wet.getFile()).isNotEmpty()) return 1606;
        juce::WavAudioFormat wav;
        const std::unique_ptr<juce::AudioFormatReader> rendered(wav.createReaderFor(files.wet.getFile().createInputStream().release(), true));
        juce::AudioBuffer<float> tail(2, 14400);
        if (!rendered || rendered->lengthInSamples < 19200 ||
            !rendered->read(&tail, 0, tail.getNumSamples(), 4800, true, true) ||
            tail.getMagnitude(0, 0, tail.getNumSamples()) < 0.01f)
            return 1606;
    }
    for (const auto type : {studio::PedalType::dimension, studio::PedalType::bassChorus})
    {
        auto board = std::make_unique<studio::GuitarPedalboard>();
        for (size_t i = 0; i < board->slotCount; ++i) board->setPedal(i, board->emptySlot);
        if (!board->setPedal(0, static_cast<int>(type))) return 1606;
        auto state = std::make_shared<juce::MemoryBlock>();
        board->getStateInformation(*state);
        const auto description = board->description();
        PluginSlot slot {description.name, description.createXml()->toString(), std::move(state)};
        juce::String error;
        slot.live = PluginRuntime::load(slot, 48000, false, error);
        auto song = std::make_unique<Session>();
        auto source = std::make_shared<AudioSource>();
        source->rate = 48000;
        source->name = "Chorus tail impulse";
        source->samples.setSize(1, 480);
        source->samples.clear();
        source->samples.setSample(0, 479, 0.8f);
        int placed = -1;
        if (!slot.live || song->addTrack() != 0 ||
            song->pasteClip({source, 0, 0, source->duration()}, 0, 0, placed).isNotEmpty()) return 1606;
        auto track = song->arrangement().tracks.front();
        track.plugins.push_back(std::move(slot));
        const Files files;
        if (!song->setTrackSettings(0, track) || song->exportWav(files.wet.getFile()).isNotEmpty()) return 1606;
        juce::WavAudioFormat wav;
        const std::unique_ptr<juce::AudioFormatReader> rendered(wav.createReaderFor(files.wet.getFile().createInputStream().release(), true));
        juce::AudioBuffer<float> afterClip(2, 960);
        if (!rendered || rendered->lengthInSamples < 1440 ||
            !rendered->read(&afterClip, 0, 960, 480, true, true) || afterClip.getMagnitude(0, 0, 960) < 0.01f) return 1606;
    }
    {
        using Type = studio::PedalType;
        constexpr int blockSize = 384;
        for (const auto rate : {44100.0, 48000.0, 96000.0})
        {
            const auto processor = std::make_unique<studio::GuitarPedalboard>();
            auto& board = *processor;
            for (size_t i = 0; i < board.slotCount; ++i) board.setPedal(i, -1);
            board.prepareToPlay(rate, blockSize);
            juce::AudioBuffer<float> audio(2, blockSize);
            juce::MidiBuffer midi;
            int offset = 0;
            const auto chord = [&](int sample) {
                const auto t = juce::MathConstants<double>::twoPi * sample / rate;
                return static_cast<float>(0.14 * std::sin(164.81 * t) + 0.10 * std::sin(246.94 * t) + 0.07 * std::sin(329.63 * t));
            };
            const auto play = [&] {
                for (int i = 0; i < blockSize; ++i)
                {
                    const auto sample = chord(offset + i);
                    audio.setSample(0, i, sample);
                    audio.setSample(1, i, sample);
                }
                board.processBlock(audio, midi);
                offset += blockSize;
            };
            const auto silence = [&](double seconds) {
                for (int start = 0; start < rate * seconds; start += blockSize)
                {
                    audio.clear();
                    board.processBlock(audio, midi);
                }
            };
            const auto set = [&](size_t index, float value) {
                const auto slot = board.layout()[0];
                const auto* prototype = board.pedals[static_cast<size_t>(slot.type)].knobs[index];
                board.controls(slot).knobs[index]->setValueNotifyingHost(prototype->convertTo0to1(value));
            };
            if (!board.setPedal(0, static_cast<int>(Type::chordHold))) return 1370;
            auto hold = board.controls(board.layout()[0]).on;
            if (hold->get()) return 1370;
            for (int start = 0; start < rate * 0.24; start += blockSize) play();
            if (audio.getSample(0, 0) != chord(offset - blockSize)) return 1370;
            hold->setValueNotifyingHost(1.0f);
            play();
            silence(0.35);
            if (audio.getRMSLevel(0, 0, blockSize) < 0.02f || audio.getMagnitude(0, 0, blockSize) > 0.5f) return 1371;
            hold->setValueNotifyingHost(0.0f);
            silence(0.44);
            if (audio.getMagnitude(0, 0, blockSize) != 0.0f) return 1372;
            hold->setValueNotifyingHost(1.0f);
            silence(0.15);
            if (audio.getMagnitude(0, 0, blockSize) != 0.0f) return 1372;
            for (int start = 0; start < rate * 0.22; start += blockSize) play();
            silence(0.25);
            if (audio.getRMSLevel(0, 0, blockSize) < 0.02f) return 1379;

            if (!board.setPedal(0, static_cast<int>(Type::acousticSim))) return 1373;
            set(2, 0);
            play();
            if (audio.getSample(0, 0) != chord(offset - blockSize)) return 1373;
            set(2, 100);
            const auto tone = [&] {
                board.reset();
                offset = 0;
                for (int i = 0; i < 16; ++i) play();
                return audio.getRMSLevel(0, 0, blockSize);
            };
            const auto small = tone();
            set(4, 1);
            const auto jumbo = tone();
            set(4, 2);
            const auto piezo = tone();
            if (!std::isfinite(small) || !std::isfinite(jumbo) || !std::isfinite(piezo) ||
                std::abs(small - jumbo) < 0.004f || std::abs(jumbo - piezo) < 0.004f) return 1374;

            if (!board.setPedal(0, static_cast<int>(Type::stereoDetune))) return 1375;
            for (int i = 0; i < 27; ++i) play();
            float difference = 0;
            for (int i = 0; i < blockSize; ++i) difference += std::abs(audio.getSample(0, i) - audio.getSample(1, i));
            if (!std::isfinite(difference) || difference / blockSize < 0.008f || board.getLatencySamples() != 0) return 1375;
            set(3, 0);
            for (int i = 0; i < 16; ++i) play();
            for (int i = 0; i < blockSize; ++i)
                if (audio.getSample(0, i) != audio.getSample(1, i)) return 1376;
        }

        const auto processor = std::make_unique<studio::GuitarPedalboard>();
        auto& board = *processor;
        constexpr auto hold = static_cast<int>(Type::chordHold);
        constexpr auto acoustic = static_cast<int>(Type::acousticSim);
        constexpr auto detune = static_cast<int>(Type::stereoDetune);
        if (!board.setPedal(0, hold) || !board.setPedal(1, static_cast<int>(Type::split)) ||
            !board.setPedal(2, acoustic) || !board.setPedal(3, detune) ||
            !board.setPedal(studio::GuitarPedalboard::slotCount + 3, detune)) return 1377;
        const auto layout = board.layout();
        board.controls(layout[0]).on->setValueNotifyingHost(1);
        board.controls(layout[studio::GuitarPedalboard::slotCount + 3]).knobs[3]->setValueNotifyingHost(0.37f);
        juce::MemoryBlock saved;
        board.getStateInformation(saved);
        const auto reopened = std::make_unique<studio::GuitarPedalboard>();
        reopened->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        juce::MemoryBlock restored;
        reopened->getStateInformation(restored);
        if (saved != restored) return 1378;
    }
    {
        constexpr auto split = static_cast<int>(studio::PedalType::split);
        constexpr auto mixer = static_cast<int>(studio::PedalType::routeMix);
        constexpr auto boost = static_cast<int>(studio::PedalType::booster);
        constexpr auto pitch = static_cast<int>(studio::PedalType::polyPitch);
        constexpr auto lower = studio::GuitarPedalboard::slotCount;
        auto slot = dspFixture(std::make_unique<studio::GuitarPedalboard>(), 48000);
        if (!slot.live) return 1360;
        auto& board = static_cast<studio::GuitarPedalboard&>(*slot.live->instance);
        for (size_t i = 0; i < board.slotCount; ++i) board.setPedal(i, -1);
        if (board.setPedal(lower + 3, boost) || !board.setPedal(1, split) || !board.setPedal(7, mixer) ||
            !board.setPedal(3, boost) || !board.setPedal(lower + 4, boost)) return 1361;
        auto layout = board.layout();
        const auto& splitControls = board.controls(layout[1]);
        const auto& mix = board.controls(layout[7]);
        const auto set = [](juce::RangedAudioParameter* parameter, float value) {
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
        };
        auto& laneB = board.controls(layout[lower + 4]);
        laneB.knobs[0]->setValueNotifyingHost(board.pedals[static_cast<size_t>(boost)].knobs[0]->convertTo0to1(-6));
        const auto up = juce::Decibels::decibelsToGain(6.0f);
        const auto down = juce::Decibels::decibelsToGain(-6.0f);
        const auto render = [&](float expectedL, float expectedR) {
            slot.live->reset();
            std::array<float, 512> left, right;
            left.fill(0.1f);
            right.fill(0.2f);
            slot.live->process(left.data(), right.data(), 512, 0, 48000, {120, {}, {}});
            const auto correct = std::abs(left.back() - expectedL) < 0.0001f && std::abs(right.back() - expectedR) < 0.0001f;
            if (!correct)
                std::fprintf(stderr, "Pedalboard split produced %.5f / %.5f, expected %.5f / %.5f.\n",
                             left.back(), right.back(), expectedL, expectedR);
            return correct;
        };
        if (!render(0.05f * (up + down), 0.1f * (up + down))) return 1362;
        set(mix.knobs[3], 1);
        set(mix.knobs[0], -6);
        if (!render(0.05f, 0.1f)) return 1362;
        set(mix.knobs[0], 0);
        set(mix.knobs[3], 0);
        set(splitControls.knobs[0], 1);
        if (!render(0.1f * up, 0.2f * down)) return 1363;
        if (board.movePedal(lower + 4, lower + 9) || board.movePedal(7, 4)) return 1363;
        if (!board.movePedal(lower + 4, lower + 5) || board.layout()[lower + 5].bank != layout[lower + 4].bank) return 1363;
        slot.savedState = std::make_shared<const juce::MemoryBlock>(slot.live->captureState());
        juce::String error;
        const auto reopened = PluginRuntime::load(slot, 48000, false, error);
        if (!reopened || !containsComponentState(reopened->captureState(), *slot.savedState)) return 1364;
        {
            const juce::TemporaryFile savedPatch(studio::GuitarPedalboard::patchExtension);
            const auto restored = std::make_unique<studio::GuitarPedalboard>();
            juce::MemoryBlock actual;
            if (board.savePatch(savedPatch.getFile()).isNotEmpty() || restored->openPatch(savedPatch.getFile()).isNotEmpty())
                return 1380;
            restored->getStateInformation(actual);
            if (actual != *slot.savedState || restored->layout()[lower + 5].type != boost) return 1380;

            // A malformed patch must not replace any part of the current board.
            if (!restored->setPedal(9, boost)) return 1381;
            juce::MemoryBlock original, corrupt;
            restored->getStateInformation(original);
            if (!savedPatch.getFile().loadFileAsData(corrupt) || corrupt.getSize() <= slot.savedState->getSize()) return 1381;
            const auto payload = corrupt.getSize() - slot.savedState->getSize();
            {
                juce::MemoryOutputStream writer(corrupt, true);
                writer.setPosition(static_cast<int64_t>(payload + sizeof(int)));
                writer.writeFloat(std::numeric_limits<float>::quiet_NaN());
                writer.flush();
            }
            const juce::TemporaryFile damagedPatch(studio::GuitarPedalboard::patchExtension);
            if (!damagedPatch.getFile().replaceWithData(corrupt.getData(), corrupt.getSize()) ||
                restored->openPatch(damagedPatch.getFile()).isEmpty()) return 1381;
            restored->getStateInformation(actual);
            if (actual != original) return 1381;
        }
        set(splitControls.knobs[0], 0);
        if (!board.setPedal(3, -1) || !board.setPedal(lower + 5, pitch)) return 1365;
        board.controls(board.layout()[lower + 5]).on->setValueNotifyingHost(0);
        const auto latency = slot.live->latencySamples();
        if (latency <= 0 || latency >= 4096) return 1365;
        slot.live->reset();
        for (int start = 0; start < 4096; start += 512)
        {
            std::array<float, 512> left {}, right {};
            if (start == 0) { left.front() = 0.4f; right.front() = 0.2f; }
            slot.live->process(left.data(), right.data(), 512, start, 48000, {120, {}, {}});
            for (int i = 0; i < 512; ++i)
            {
                const auto impulse = start + i == latency;
                if (left[static_cast<size_t>(i)] != (impulse ? 0.4f : 0.0f) ||
                    right[static_cast<size_t>(i)] != (impulse ? 0.2f : 0.0f)) return 1365;
            }
        }
        if (!board.setPedal(1, -1) || board.layout()[1].type != pitch || board.layout()[lower + 5].type >= 0) return 1366;
        if (!board.setPedal(9, mixer) || !board.setPedal(6, split)) return 1366;
        for (const auto cell : {size_t{7}, size_t{8}, lower + 7, lower + 8})
            if (!board.setPedal(cell, boost)) return 1366;
        const auto full = board.layout();
        if (board.setPedal(6, -1) || board.layout() != full) return 1366;
    }
    {
        constexpr auto compressor = static_cast<int>(studio::PedalType::compressor);
        auto slot = dspFixture(std::make_unique<studio::GuitarPedalboard>(), 48000);
        if (!slot.live) return 1351;
        auto& board = static_cast<studio::GuitarPedalboard&>(*slot.live->instance);
        board.setPedal(0, compressor);
        board.setPedal(7, compressor);
        const auto layout = board.layout();
        const auto& pedal = board.controls(layout[0]);
        const auto& copy = board.controls(layout[7]);
        copy.on->setValueNotifyingHost(0);
        copy.knobs[4]->setValueNotifyingHost(1);
        if (board.value(layout[0], 4) != 0 || board.value(layout[7], 4) != 3) return 1351;
        pedal.knobs[1]->setValueNotifyingHost(0.8f);
        const auto measure = [&](float input) {
            slot.live->reset();
            std::array<float, 512> left {}, right {};
            for (int block = 0; block < 32; ++block)
            {
                for (size_t i = 0; i < left.size(); ++i)
                {
                    left[i] = input * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * i / 128));
                    right[i] = left[i] * 0.5f;
                }
                slot.live->process(left.data(), right.data(), 512, 512 * block, 48000, {120, {}, {}});
            }
            auto peak = 0.0f;
            for (size_t i = 0; i < left.size(); ++i)
            {
                if (!std::isfinite(left[i]) || std::abs(left[i] * 0.5f - right[i]) > 1.0e-5f) return -1.0f;
                peak = std::max(peak, std::abs(left[i]));
            }
            return peak;
        };
        std::array<float, 4> peaks {};
        for (size_t mode = 0; mode < peaks.size(); ++mode)
        {
            pedal.knobs[4]->setValueNotifyingHost(pedal.knobs[4]->convertTo0to1(static_cast<float>(mode)));
            if (std::abs(measure(0.005f) - 0.005f) > 1.0e-5f) return 1352;
            peaks[mode] = measure(0.6f);
            if (peaks[mode] < 0.04f || peaks[mode] > 0.45f) return 1352;
            for (size_t previous = 0; previous < mode; ++previous)
                if (std::abs(peaks[mode] - peaks[previous]) < 0.002f) return 1353;
        }
        const auto state = slot.live->captureState();
        slot.savedState = std::make_shared<const juce::MemoryBlock>(state);
        juce::String error;
        const auto restored = PluginRuntime::load(slot, 48000, false, error);
        if (!restored || !containsComponentState(restored->captureState(), state)) return 1354;
        pedal.on->setValueNotifyingHost(0);
        if (std::abs(measure(0.6f) - 0.6f) > 1.0e-5f) return 1354;
    }
    return 0;
}
}
