#pragma once

#include "StemSeparation.h"
#include "SoundToolViews.h"

namespace studio::stemSeparation
{
class View final : public SoundToolView, private juce::Timer
{
public:
    enum class Job { check, install, download, separate };
    View(const Clip&, bool canMute, bool canAddSix);
    ~View() override;

    void setPython(const juce::File&);
    Model selectedModel() const;
    void start(Job);
    void finish(Report, bool haveStems = false);
    void invalidate(const juce::String&);
    void setAudition(int side);
    void monitorInstall(const juce::File&);
    juce::TextButton progress;

    std::function<void()> choosePython, modelChanged, stop, closing, runInBackground;
    std::function<bool(Job, Model)> launch;
    std::function<void(int)> listen;
    std::function<juce::String(bool)> commit;

private:
    void timerCallback() override;
    juce::File progressFile;
    juce::String stage;
    double started = 0;
    void resetSetup();
    void updateControls();
    void formatReport(const Report&);

    juce::Label sourceLabel, source, pythonLabel, python, packagesLabel, importStatus, outputLabel, modelLabel, model,
                auditionLabel, commitLabel, details;
    juce::TextButton browse {tr("Browse...")}, check {tr("Check setup")}, download {tr("Download model")},
                     separate {tr("Separate")}, stopJob {tr("Stop")},
                     backgroundJob {tr("Run in background")};
    juce::TextButton original {tr("Original")}, stems {tr("Stems")}, stopListening {tr("Stop audition")};
    juce::ComboBox output, policy;
    juce::String interpreter;
    Outcome modelStatus = Outcome::missingPython;
    std::optional<Job> active;
    bool separated = false, stale = false;
};
}
