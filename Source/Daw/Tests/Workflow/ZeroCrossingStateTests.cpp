#include "WorkflowCases.h"
#include "../../AudioZeroCrossing.h"

namespace workflow_tests
{
int exerciseZeroCrossingState(const juce::File& root)
{
    Session session;
    auto source = std::make_shared<AudioSource>();
    source->name = "Crossing source";
    source->rate = rate;
    source->samples.setSize(1, 960);
    auto* samples = source->samples.getWritePointer(0);
    juce::FloatVectorOperations::fill(samples, -0.25f, 300);
    juce::FloatVectorOperations::fill(samples + 300, 0.25f, 660);
    Session::buildPeaks(*source);
    constexpr int requested = 240;
    std::vector<int> selection;
    if (session.pasteClips({{source, 0, 0, 600 / rate}, {source, 242 / rate, 0, 400 / rate}},
                           0, 0, selection).isNotEmpty())
        return 2930;
    const auto original = session.snapshot();
    std::optional<double> snapped;
    if (session.split(0, requested / rate, selection, true, &snapped) < 0 || snapped ||
        session.snapshot().size() != 3 || session.snapshot().back() != original.back() ||
        !session.undo() || session.snapshot() != original)
        return 2931;

    Clip looped {source, 0, 0, 1};
    looped.loop = AudioLoop{100 / rate, 500 / rate, 1};
    const auto loopSnap = studio::nearestClipZeroCrossing(looped, 0.25 + 0.001, {0.1, 0.4}, {120, {}, {}});
    if (!loopSnap || !near(*loopSnap, 0.25, 1.e-8)) return 2932;

    ProjectView view;
    view.snap = true;
    view.snapDivision = 8;
    const auto native = root.getChildFile("Zero crossing view").getChildFile("Project.mydaw");
    Session reopened;
    ProjectLoadInfo info;
    if (session.saveProject(native, true, view).isNotEmpty() || reopened.openProject(native, &info).isNotEmpty() ||
        info.view.zeroCrossingSnap)
        return 2933;
    view.zeroCrossingSnap = true;
    if (session.saveProject(native, true, view).isNotEmpty() || reopened.openProject(native, &info).isNotEmpty() ||
        !info.view.zeroCrossingSnap || !info.view.snap || info.view.snapDivision != 8)
        return 2934;
    return 0;
}
}
