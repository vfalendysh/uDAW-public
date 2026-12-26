#include "Muse.h"

namespace studio
{
void MuseLane::connectWheel()
{
    addChildComponent(wheelToggle);
    addChildComponent(wheel);
    wheelToggle.onClick = [this] {
        wheelOpen = !wheelOpen;
        if (!wheelOpen && wheelPreview && stopAudition) stopAudition();
        if (wheelOpen && selectedDegree < 0) chooseChord(0);
        updateWheel();
        resized();
        if (wheelOpen && wheel.isShowing()) wheel.grabKeyboardFocus();
        if (viewChanged) viewChanged();
    };
    wheel.selectDegree = [this](int index) { chooseChord(index); };
    wheel.transposeScale = [this](int steps) { transposeWheel(steps); };
    wheel.play = [this] {
        wheelPreview = true;
        auditionSelection(1);
    };
    wheel.stop = [this] {
        if (stopAudition) stopAudition();
        auditionEnded();
    };
}

void MuseLane::updateWheel()
{
    const bool available = !matches.empty();
    wheelToggle.setVisible(available);
    wheelToggle.setToggleState(wheelOpen, juce::dontSendNotification);
    wheel.setVisible(available && wheelOpen);
    if (wheel.isVisible()) wheel.update(chords, selectedDegree, previewedDegree, chart);
}

void MuseLane::transposeWheel(int steps)
{
    const int current = scale.getSelectedItemIndex();
    if (!juce::isPositiveAndBelow(current, static_cast<int>(matches.size()))) return;
    auto key = matches[static_cast<size_t>(current)].key;
    key.root = (key.root + steps + 12) % 12;
    // Preserve the ranked suggestions. Reuse just one extra entry for a key
    // outside the detected set, and compute its coverage from the same notes.
    int index = 0;
    for (; index < detectedCount; ++index)
        if (matches[static_cast<size_t>(index)].key == key) break;
    if (index == detectedCount)
    {
        if (!coverageProfile) coverageProfile = musePitchProfile(sourceNotesByBeat, 0, std::numeric_limits<double>::max());
        double total = 0, included = 0;
        for (int i = 0; i < 12; ++i)
        {
            const auto weight = (*coverageProfile)[static_cast<size_t>(i)];
            total += weight;
            if (key.contains(i)) included += weight;
        }
        const int coverage = total > 0 ? juce::roundToInt(100 * included / total) : 0;
        const auto caption = juce::String(ChordEvent::roots[static_cast<size_t>(key.root)]) + " " +
            tr(MusicalKey::names[static_cast<size_t>(key.scale)]) + "  " + juce::String(coverage) + "%";
        if (static_cast<int>(matches.size()) == detectedCount)
        {
            matches.push_back({key, coverage});
            scale.addItem(caption, index + 1);
        }
        else
        {
            matches.back() = {key, coverage};
            scale.changeItemText(index + 1, caption);
        }
    }
    scale.setSelectedId(index + 1, juce::dontSendNotification);
    updateChords(true);
}
}
