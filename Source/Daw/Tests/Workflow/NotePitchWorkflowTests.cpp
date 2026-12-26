#include "WorkflowCases.h"
#include "../../ClipProcessRender.h"
#include "../NotePitchFixture.h"

namespace workflow_tests
{
namespace
{
double frequency(const juce::AudioBuffer<float>& samples, int channel, int first, int last)
{
    int crossings = 0;
    const auto* values = samples.getReadPointer(channel);
    for (int frame = first + 1; frame < last; ++frame)
        if (values[frame - 1] <= 0 && values[frame] > 0) ++crossings;
    return crossings * note_pitch_tests::rate / static_cast<double>(last - first);
}

bool untouched(const AudioSource& actual, const AudioSource& dry, int first, int last)
{
    if (actual.frameCount() != dry.frameCount() || actual.channels() != dry.channels() || actual.rate != dry.rate) return false;
    for (int channel = 0; channel < actual.channels(); ++channel)
        for (int i = 0; i < actual.frameCount(); ++i)
            if ((i < first || i >= last) && actual.samples.getSample(channel, i) != dry.samples.getSample(channel, i))
                return false;
    return true;
}
}

int exerciseDetailedNotePitch(const juce::File& root)
{
    using namespace studio;
    const auto dry = note_pitch_tests::phrase();
    const Clip opening{dry, 1.25, 0.10, 1.90};
    std::vector<EditablePitchNote> notes;
    const auto diagnostic = detectEditablePitchNotes(opening, notes);
    if (diagnostic.isNotEmpty() || notes.size() != 2 || notes[0].midi != 57 || notes[1].midi != 64 ||
        std::abs(notes[0].first - 0.10) > 0.045 || std::abs(notes[0].last - 0.75) > 0.045 ||
        std::abs(notes[1].first - 1.00) > 0.045 || std::abs(notes[1].last - 1.65) > 0.045)
        return 3210;

    auto silence = note_pitch_tests::phrase();
    silence->samples.clear();
    notes.clear();
    if (!detectEditablePitchNotes({silence, 0, 0, 1}, notes).contains("No stable single notes") || !notes.empty())
        return 3211;
    auto chord = note_pitch_tests::phrase();
    for (int i = 0; i < note_pitch_tests::rate; ++i)
    {
        const auto t = i / static_cast<double>(note_pitch_tests::rate);
        const auto value = static_cast<float>(0.20 * std::sin(220 * juce::MathConstants<double>::twoPi * t) +
                                              0.20 * std::sin(277.18 * juce::MathConstants<double>::twoPi * t) +
                                              0.20 * std::sin(329.63 * juce::MathConstants<double>::twoPi * t));
        chord->samples.setSample(0, i, value);
        chord->samples.setSample(1, i, value);
    }
    const auto ambiguous = detectEditablePitchNotes({chord, 0, 0, 1}, notes);
    if (ambiguous.isEmpty() || !notes.empty()) return 3212;

    constexpr int64_t budget = 32LL << 20;
    constexpr auto start = 0.31, end = 0.73;
    constexpr int first = static_cast<int>(start * note_pitch_tests::rate + 0.5);
    constexpr int last = static_cast<int>(end * note_pitch_tests::rate + 0.5);
    const ClipProcessStep step{ClipProcessKind::notePitch, true, start, end, 7, {},
                               NotePitchDetail{57, 25, 0.85f, 0.63f, 0.73f, true}};
    auto edited = opening;
    if (renderClipProcesses(edited, {step}, budget, true).isNotEmpty() ||
        edited.in != opening.in || edited.out != opening.out || edited.start != opening.start ||
        !edited.hasProcessHistory() || edited.processHistory->original != dry ||
        !untouched(*edited.source, *dry, first, last))
        return 3213;
    const auto hz = frequency(edited.source->samples, 0, first + 3600, first + 13200);
    if (hz < 320 || hz > 350 || edited.source->samples.getSample(0, first) != dry->samples.getSample(0, first) ||
        edited.source->samples.getSample(0, last - 1) != dry->samples.getSample(0, last - 1))
        return 3214;

    auto narrower = step;
    narrower.noteDetail->preserveTransitions = false;
    auto fast = opening;
    if (renderClipProcesses(fast, {narrower}, budget, true).isNotEmpty() || !untouched(*fast.source, *dry, first, last))
        return 3215;
    double widerError = 0, narrowerError = 0;
    for (int offset = 300; offset < 550; ++offset)
        for (const auto i : {first + offset, last - offset - 1})
        {
            const auto a = edited.source->samples.getSample(0, i) - dry->samples.getSample(0, i);
            const auto b = fast.source->samples.getSample(0, i) - dry->samples.getSample(0, i);
            widerError += a * a;
            narrowerError += b * b;
        }
    if (narrowerError < 0.01 || widerError >= narrowerError * 0.5) return 3216;

    auto manual = step;
    manual.noteDetail->strength = manual.noteDetail->drift = manual.noteDetail->vibrato = 0;
    auto manualOnly = opening;
    if (renderClipProcesses(manualOnly, {manual}, budget, true).isNotEmpty()) return 3217;
    double difference = 0;
    for (int i = first + 1600; i < last - 1600; ++i)
        difference += std::abs(edited.source->samples.getSample(0, i) - manualOnly.source->samples.getSample(0, i));
    if (difference < 0.1) return 3218;

    auto session = std::make_unique<Session>();
    if (session->addTrack("Pitch phrase") != 0) return 3219;
    int index = -1;
    if (session->pasteClip(opening, 0, opening.start, index).isNotEmpty() ||
        !session->installRenderedClips({{index, edited}}, session->revision()) ||
        !session->undo() || session->snapshot().front().source != dry ||
        !session->redo() || session->snapshot().front().source != edited.source)
        return 3220;
    const auto project = root.getChildFile("Detailed note pitch").getChildFile("Project.udaw");
    if (session->saveProject(project).isNotEmpty()) return 3221;
    session = std::make_unique<Session>();
    if (session->openProject(project).isNotEmpty()) return 3222;
    const auto reopened = session->snapshot().front();
    const auto history = reopened.processHistory;
    if (!reopened.hasProcessHistory() || history->original->id != dry->id || history->steps != std::vector{step} ||
        !untouched(*reopened.source, *history->original, first, last))
        return 3223;
    auto stepEdit = history->steps;
    stepEdit[0].noteDetail->cents = -25;
    auto retuned = reopened;
    if (renderClipProcesses(retuned, stepEdit, budget).isNotEmpty() || retuned.processHistory->steps != stepEdit ||
        retuned.source->id == reopened.source->id || !untouched(*retuned.source, *history->original, first, last) ||
        !session->installRenderedClips({{0, retuned}}, session->revision()))
        return 3224;
    stepEdit[0].enabled = false;
    auto bypassed = retuned;
    if (renderClipProcesses(bypassed, stepEdit, budget).isNotEmpty() || bypassed.source->id != history->original->id ||
        !session->installRenderedClips({{0, bypassed}}, session->revision()) || !session->undo() ||
        session->snapshot().front().source->id != retuned.source->id)
        return 3225;

    juce::File output;
    const auto track = session->arrangement().tracks.front().id;
    if (session->exportStems(project.getParentDirectory(), track, {opening.start, opening.end()},
                             note_pitch_tests::rate, 32, output).isNotEmpty())
        return 3226;
    const auto files = output.findChildFiles(juce::File::findFiles, false, "*.wav");
    if (files.size() != 1) return 3227;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(files[0].createInputStream().release(), true));
    const auto frames = juce::roundToInt(opening.duration() * note_pitch_tests::rate);
    if (!reader || reader->lengthInSamples != frames || reader->sampleRate != note_pitch_tests::rate) return 3228;
    juce::AudioBuffer<float> result(2, frames);
    if (!reader->read(&result, 0, frames, 0, true, true)) return 3229;
    const auto sourceFirst = juce::roundToInt(opening.in * note_pitch_tests::rate);
    for (const auto position : {first + 2000, first + 4000, last + 18000, last + 21000})
        if (!near(result.getSample(0, position - sourceFirst), retuned.source->samples.getSample(0, position), 0.0001))
            return 3230;
    return 0;
}
}
