#pragma once

#include "AudioFileFormats.h"
#include "TimelineControls.h"

namespace studio
{
class AudioPreviewPane final : public juce::FilePreviewComponent, private juce::Timer
{
public:
    AudioPreviewPane(juce::ThreadPool& worker, double rate) : pool(worker), playbackRate(rate)
    {
        description.setColour(juce::Label::textColourId, text);
        description.setJustificationType(juce::Justification::centred);
        description.setText(tr("Select an audio file to preview."), juce::dontSendNotification);
        styleButton(play);
        play.setEnabled(false);
        play.onClick = [this] {
            if (pending || playing)
            {
                stop();
                return;
            }
            pending = true;
            updateButton();
            const auto request = ++generation;
            pool.addJob([safe = juce::Component::SafePointer<AudioPreviewPane>(this), file = selected, request, rate = playbackRate] {
                auto source = std::make_shared<AudioSource>();
                juce::String error;
                try { error = AudioFileFormats::readPreview(file, rate, *source); }
                catch (const std::exception&) { error = "Could not load the audio preview."; }
                juce::MessageManager::callAsync([safe, request, source = std::move(source), error] {
                    if (auto* pane = safe.getComponent(); pane && pane->generation == request)
                        pane->startPreview(source, error);
                });
            });
        };
        addAndMakeVisible(description);
        addAndMakeVisible(play);
        setSize(208, 160);
        startTimerHz(10);
    }

    ~AudioPreviewPane() override { stop(); }

    void selectedFileChanged(const juce::File& file) override
    {
        if (file == selected) return;
        stop();
        selected = file;
        play.setEnabled(AudioFileFormats::canImport(file) && file.existsAsFile());
        const auto name = play.isEnabled() ? file.getFileName() : tr("Select an audio file to preview.");
        description.setText(name, juce::dontSendNotification);
        description.setTooltip(name);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds().reduced(12);
        description.setBounds(area.removeFromTop(55));
        play.setBounds(area.removeFromTop(32).reduced(16, 2));
    }

    std::function<bool(std::shared_ptr<const AudioSource>)> audition;
    std::function<bool()> isPlaying;

private:
    void startPreview(const std::shared_ptr<const AudioSource>& source, const juce::String& error)
    {
        pending = false;
        playing = error.isEmpty() && audition && audition(source);
        if (!playing)
            description.setText(tr(error.isNotEmpty() ? error : juce::String("Could not play the preview.")),
                                juce::dontSendNotification);
        updateButton();
    }

    void stop()
    {
        ++generation;
        pending = false;
        if (std::exchange(playing, false) && audition) audition({});
        updateButton();
    }

    void updateButton() { play.setButtonText(tr(pending ? "Cancel Preview" : playing ? "Stop Preview" : "Preview")); }
    void timerCallback() override
    {
        if (playing && isPlaying && !isPlaying())
        {
            playing = false;
            updateButton();
        }
    }

    juce::ThreadPool& pool;
    const double playbackRate;
    juce::File selected;
    uint64_t generation = 0;
    bool pending = false, playing = false;
    juce::Label description;
    juce::TextButton play {tr("Preview")};
};
}
