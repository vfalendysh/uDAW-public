#include "WorkflowCases.h"
#include "../../ClipProcessRender.h"
#include "../../ProjectFiles.h"
#include <cstdio>

namespace workflow_tests
{
namespace
{
double pitch(const AudioSource& audio, double first, double last)
{
    const auto begin = juce::roundToInt(first * audio.rate);
    const auto end = std::min(audio.frameCount(), juce::roundToInt(last * audio.rate));
    const auto* samples = audio.samples.getReadPointer(0);
    size_t crossings = 0;
    for (int i = begin + 1; i < end; ++i)
        if (samples[i - 1] <= 0 && samples[i] > 0) ++crossings;
    return crossings * audio.rate / (end - begin);
}

bool equalSamples(const AudioSource& a, const AudioSource& b, int from, int to)
{
    const auto count = to - from;
    for (int channel = 0; channel < a.channels(); ++channel)
    {
        const auto* first = a.samples.getReadPointer(channel, from);
        if (!std::equal(first, first + count, b.samples.getReadPointer(channel, from))) return false;
    }
    return true;
}
}

int exerciseClipPitchEnvelope(const juce::File& root)
{
    using namespace studio;
    const auto fail = [](const char* check) { std::fprintf(stderr, "Clip transposition envelope: %s\n", check); return 3230; };
    auto dry = std::make_shared<AudioSource>();
    dry->rate = rate;
    dry->name = "Envelope tone";
    dry->samples.setSize(2, static_cast<int>(rate * 2.8));
    for (int i = 0; i < dry->frameCount(); ++i)
        for (int channel = 0; channel < dry->channels(); ++channel)
            dry->samples.setSample(channel, i, static_cast<float>(0.2 * std::sin(i * juce::MathConstants<double>::twoPi * 200 / rate + channel * .4)));
    Session::buildPeaks(*dry);
    constexpr int64_t budget = 32LL << 20;
    const Clip original{dry, 1.375, .4, 2.4};
    const ClipPitchEnvelope curve{{0, -6}, {.5, 0}, {1, 12}};
    auto noChange = original;
    if (updateClipPitchEnvelope(noChange, {}, budget).isNotEmpty() ||
        updateClipPitchEnvelope(noChange, {{0, 0}, {.5, 0}, {1, 0}}, budget).isNotEmpty() || noChange != original ||
        updateClipPitchEnvelope(noChange, {{.5, 5}, {.5, 7}}, budget).isEmpty() || noChange != original)
        return fail("empty, flat zero or invalid curve was not a no-op");

    auto edited = original;
    if (const auto error = updateClipPitchEnvelope(edited, curve, budget); error.isNotEmpty())
    {
        std::fprintf(stderr, "%s\n", error.toRawUTF8());
        return fail("three-point curve did not render");
    }
    const auto first = juce::roundToInt(original.in * rate), last = juce::roundToInt(original.out * rate);
    if (edited.start != original.start || edited.in != original.in || edited.out != original.out || edited.end() != original.end() ||
        !edited.hasProcessHistory() || edited.processHistory->original != dry || edited.source->frameCount() != dry->frameCount() ||
        visibleClipPitchEnvelope(edited) != curve || !equalSamples(*edited.source, *dry, 0, first) ||
        !equalSamples(*edited.source, *dry, last, dry->frameCount())) return fail("placement, curve, or original source edges changed");
    const auto low = pitch(*edited.source, .57, .93);
    const auto high = pitch(*edited.source, 1.87, 2.23);
    if (low < 135 || low > 177 || high < 280 || high > 334) return fail("the curve did not produce distinct expected pitches");
    auto reset = edited;
    if (updateClipPitchEnvelope(reset, {}, budget).isNotEmpty() || reset != original)
        return fail("resetting a whole envelope did not recover the original source");

    auto session = std::make_unique<Session>();
    if (session->addTrack("Envelope tone") != 0) return fail("could not create an audio channel");
    int index = -1;
    if (session->pasteClip(original, 0, original.start, index).isNotEmpty() ||
        !session->installRenderedClips({{index, edited}}, session->revision()) ||
        !session->undo() || session->snapshot().front().source != dry ||
        !session->redo() || session->snapshot().front().source != edited.source)
        return fail("install and undo / redo did not preserve source identities");

    const auto rightIndex = session->split(index, original.start + 1);
    if (rightIndex < 0) return fail("could not split the processed clip");
    const auto split = session->snapshot();
    if (split.size() != 2 || split[0].source != split[1].source || split[0].processHistory != split[1].processHistory ||
        !near(clipPitchAt(visibleClipPitchEnvelope(split[0]), 1), 0) ||
        !near(clipPitchAt(visibleClipPitchEnvelope(split[1]), 0), 0) ||
        !near(clipPitchAt(visibleClipPitchEnvelope(split[1]), .5), 6))
        return fail("split regions did not share the source-time envelope");
    const auto trimmed = split[1].section(split[1].start + .2, split[1].end() - .2);
    if (!session->editClips({{rightIndex, trimmed}}) || !near(clipPitchAt(visibleClipPitchEnvelope(trimmed), 0), 2.4, .001) ||
        !near(clipPitchAt(visibleClipPitchEnvelope(trimmed), 1), 9.6, .001))
        return fail("trimming did not interpolate both visible envelope edges");
    auto partial = trimmed;
    if (updateClipPitchEnvelope(partial, {}, budget).isNotEmpty()) return fail("could not reset a trimmed region");
    const int cutFrom = juce::roundToInt(partial.in * rate), cutTo = juce::roundToInt(partial.out * rate);
    if (!equalSamples(*partial.source, *edited.source, 0, cutFrom) || !equalSamples(*partial.source, *edited.source, cutTo, dry->frameCount()) ||
        !equalSamples(*partial.source, *dry, cutFrom + 480, cutTo - 480) ||
        changesClipPitch(visibleClipPitchEnvelope(partial))) return fail("partial reset changed audio outside the edited region");

    auto stretched = edited;
    if (Session::renderStretchedClip(stretched, 3, budget).isNotEmpty() || !near(stretched.duration(), 3) ||
        stretched.start != edited.start || visibleClipPitchEnvelope(stretched) != curve ||
        !stretched.hasProcessHistory() || !near(stretched.processHistory->original->duration(), 3) ||
        !near(pitch(*stretched.processHistory->original, 1.2, 1.7), 200, 5))
        return fail("time stretch did not scale envelope points and preserve the stretched dry signal");

    const auto folder = root.getChildFile("Clip Transposition Envelope");
    const auto file = folder.getChildFile("Project").getChildFile(projectFiles::manifest);
    auto reopened = std::make_unique<Session>();
    if (session->saveProject(file).isNotEmpty() || reopened->openProject(file).isNotEmpty())
        return fail("could not save or reopen the envelope project");
    const auto restored = reopened->snapshot();
    if (restored.size() != 2 || !restored[0].hasProcessHistory() || !restored[1].hasProcessHistory() ||
        restored[1].processHistory->steps != edited.processHistory->steps ||
        restored[1].processHistory->original->id != dry->id || restored[1].in != trimmed.in || restored[1].out != trimmed.out ||
        !near(clipPitchAt(visibleClipPitchEnvelope(restored[1]), 1), 9.6, .001)) return fail("saved curve or visible bounds were lost");
    auto bypassed = restored[1];
    auto steps = bypassed.processHistory->steps;
    steps.back().enabled = false;
    if (renderClipProcesses(bypassed, steps, budget).isNotEmpty() || bypassed.source != restored[1].processHistory->original ||
        !bypassed.hasProcessHistory() || bypassed.processHistory->steps != steps)
        return fail("the reopened processing history could not bypass the curve");
    const auto exportFile = folder.getChildFile("Envelope mix.wav");
    SampleInstrument exported;
    const auto offset = original.start - original.in;
    if (reopened->exportWav(exportFile, static_cast<int>(rate), 32).isNotEmpty() ||
        Session::readSampleInstrument(exportFile, budget, exported).isNotEmpty() ||
        !near(pitch(*exported.source, offset + .57, offset + .93), low, 4) ||
        !near(pitch(*exported.source, offset + 1.87, offset + 2.15), pitch(*edited.source, 1.87, 2.15), 4))
        return fail("export did not preserve the split or trimmed rendered curve");
    return 0;
}
}
