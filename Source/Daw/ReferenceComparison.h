#pragma once

#include "AudioFileFormats.h"
#include "ExportLoudness.h"
#include "SoundToolViews.h"

namespace studio
{
struct ReferenceComparison
{
    std::shared_ptr<AudioSource> mix, reference;
    double mixLufs = 0, referenceLufs = 0, matchedLufs = 0;
};

inline juce::String prepareReferenceComparison(Session::ExportRequest request, const juce::File& referenceFile,
                                               const std::atomic<bool>& cancelled, ReferenceComparison& result)
{
    if (const auto error = request.run([&](double, ExportPhase) { return !cancelled.load(std::memory_order_relaxed); });
        error.isNotEmpty()) return error;
    auto mix = std::make_shared<AudioSource>();
    auto reference = std::make_shared<AudioSource>();
    if (const auto error = AudioFileFormats::readPreview(request.destination, request.rate, *mix); error.isNotEmpty())
        return error;
    if (const auto error = AudioFileFormats::readPreview(referenceFile, request.rate, *reference); error.isNotEmpty())
        return error;
    const auto frames = std::min(mix->frameCount(), reference->frameCount());
    juce::ScopedNoDenormals noDenormals;
    const auto measure = [&](AudioSource& source) {
        StereoLoudnessMeter meter(source.rate);
        juce::AudioBuffer<float> block(2, StereoLoudnessMeter::blockSize);
        for (int start = 0; start < frames; start += block.getNumSamples())
        {
            const auto count = std::min(block.getNumSamples(), frames - start);
            for (int lane = 0; lane < 2; ++lane)
                block.copyFrom(lane, 0, source.samples, lane, start, count);
            meter.add(block, count);
        }
        source.samples.setSize(2, frames, true, false, true);
        return meter.finish();
    };
    const auto mixReading = measure(*mix), referenceReading = measure(*reference);
    if (!mixReading.integrated || !referenceReading.integrated)
        return "Choose a mix selection and reference with audible audio.";
    const auto mixLufs = *mixReading.integrated, referenceLufs = *referenceReading.integrated;
    const auto target = std::min(mixLufs - std::max(0.0, mixReading.truePeak),
                                 referenceLufs - std::max(0.0, referenceReading.truePeak));
    mix->samples.applyGain(static_cast<float>(juce::Decibels::decibelsToGain(target - mixLufs, -120.0)));
    reference->samples.applyGain(static_cast<float>(juce::Decibels::decibelsToGain(target - referenceLufs, -120.0)));
    result = {std::move(mix), std::move(reference), mixLufs, referenceLufs, target};
    return {};
}

class ReferenceComparisonView final : public SoundToolView
{
public:
    ReferenceComparisonView() :
        SoundToolView("Reference track comparison", "Compare a 20-second mix excerpt with the start of a reference file.",
                      TrackBadge::headphones, "Loudness-matched playback")
    {
        makeLive();
        setUiCaption(choose, "Choose reference...");
        setUiCaption(mix, "Play mix");
        setUiCaption(reference, "Play reference");
        setUiTitle(reference, "Play reference");
        setUiCaption(stop, "Stop");
        for (auto* button : {&choose, &mix, &reference, &stop})
        {
            styleButton(*button);
            panelContent.addAndMakeVisible(*button);
        }
        SettingsPanel::styleLabel(file, "Reference file");
        SettingsPanel::styleLabel(match, "Matched loudness");
        panelContent.addAndMakeVisible(file);
        panelContent.addAndMakeVisible(match);
        choose.onClick = [this] { if (chooseFile) chooseFile(); };
        mix.onClick = [this] { if (play) play(preview.mix); };
        reference.onClick = [this] { if (play) play(preview.reference); };
        stop.onClick = [this] { if (stopPlayback) stopPlayback(); };
        layout = [this](auto area) {
            auto row = SettingsPanel::nextRow(area);
            choose.setBounds(row.removeFromRight(143));
            file.setBounds(row.withTrimmedRight(SettingsPanel::padding));
            match.setBounds(SettingsPanel::nextRow(area));
            row = SettingsPanel::nextRow(area);
            const auto width = (row.getWidth() - 2 * SettingsPanel::padding) / 3;
            mix.setBounds(row.removeFromLeft(width));
            row.removeFromLeft(SettingsPanel::padding);
            reference.setBounds(row.removeFromLeft(width));
            row.removeFromLeft(SettingsPanel::padding);
            stop.setBounds(row);
        };
        setPreferredContentSize(590, 108, 108);
        clear();
    }

    ~ReferenceComparisonView() override
    {
        cancelled->store(true, std::memory_order_relaxed);
        if (stopPlayback) stopPlayback();
    }

    void clear()
    {
        file.setText(tr("Choose reference..."), juce::dontSendNotification);
        match.setText({}, juce::dontSendNotification);
        preview = {};
        mix.setEnabled(false);
        reference.setEnabled(false);
        stop.setEnabled(false);
    }

    void ready(ReferenceComparison result, const juce::File& selected)
    {
        preview = std::move(result);
        file.setText(selected.getFileName(), juce::dontSendNotification);
        match.setText(tr("Matched loudness") + "  " + juce::String(preview.matchedLufs, 1) + " LUFS",
                      juce::dontSendNotification);
        for (auto* button : {&mix, &reference, &stop}) button->setEnabled(true);
    }

    std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);
    std::function<void()> chooseFile, stopPlayback;
    std::function<void(std::shared_ptr<const AudioSource>)> play;
private:
    ReferenceComparison preview;
    juce::Label file, match;
    juce::TextButton choose, mix, reference, stop;
};
}
