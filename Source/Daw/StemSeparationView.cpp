#include "StemSeparationView.h"

namespace studio::stemSeparation
{
View::View(const Clip& clip, bool canMute, bool canAddSix)
    : SoundToolView("Separate stems", "Choose how to split the selected clip into instrument and vocal tracks.",
                    TrackBadge::waveform, "Stem separation")
{
    addRow(sourceLabel, source, "Source clip");
    source.setText(clip.displayName() + "  /  " + juce::String(clip.duration(), 2) + " s", juce::dontSendNotification);
    addRow(pythonLabel, python, "Python executable");
    addRow(packagesLabel, importStatus, "Required packages");
    SettingsPanel::styleChoice(output, "Separate into");
    addRow(outputLabel, output, "Separate into");
    output.setComponentID("stem-model-choice");
    output.addItem(tr("4 stems (vocals, drums, bass, other)"), 1);
    output.addItem(tr("6 stems (adds guitar and piano)"), 2);
    output.setSelectedId(1, juce::dontSendNotification);
    output.setItemEnabled(2, canAddSix);
    setUiTooltip(output, canAddSix ? "Six stems add guitar and piano and can take longer." :
        "Make room for six stem tracks and their group to enable six stems.");
    output.onChange = [this] {
        resetSetup();
        if (modelChanged) modelChanged();
        if (launch) launch(Job::check, selectedModel());
    };
    addRow(modelLabel, model, "Hybrid Demucs model");
    SettingsPanel::styleChoice(policy, "On Apply");
    addRow(commitLabel, policy, "On Apply");
    policy.setComponentID("stem-policy");
    policy.addItem(tr("Keep source clip as-is"), 1);
    policy.addItem(tr("Use stems and mute source clip"), 2);
    policy.setItemEnabled(2, canMute);
    policy.setSelectedId(1, juce::dontSendNotification);
    SettingsPanel::styleLabel(auditionLabel, "Audition");
    panelContent.addAndMakeVisible(auditionLabel);
    for (auto* label : {&source, &python, &importStatus, &model, &details})
    {
        label->setColour(juce::Label::textColourId, secondary);
        label->setBorderSize({});
    }
    details.setJustificationType(juce::Justification::topLeft);
    panelContent.addAndMakeVisible(details);
    const auto button = [this](juce::TextButton& action, const char* id) {
        styleButton(action);
        setUiTitle(action, action.getButtonText());
        action.setComponentID(id);
        panelContent.addAndMakeVisible(action);
    };
    button(browse, "stem-browse");
    button(check, "stem-check");
    button(download, "stem-download");
    button(separate, "stem-separate");
    button(stopJob, "stem-stop");
    button(backgroundJob, "stem-background");
    backgroundJob.setWantsKeyboardFocus(true);
    styleButton(progress);
    progress.setWantsKeyboardFocus(true);
    progress.setComponentID("stem-install-progress");
    setUiTitle(progress, "Show stem installation");
    setUiTooltip(progress, "Show stem installation");
    backgroundJob.onClick = [this] { if (active == Job::install && runInBackground) runInBackground(); };
    button(original, "stem-audition-original");
    button(stems, "stem-audition-stems");
    button(stopListening, "stem-audition-stop");
    cancel.setComponentID("stem-cancel");
    done.setComponentID("stem-apply");
    python.setComponentID("stem-python");
    importStatus.setComponentID("stem-packages");
    model.setComponentID("stem-model");
    details.setComponentID("stem-outcome");
    browse.onClick = [this] { if (choosePython) choosePython(); };
    check.onClick = [this] { if (launch) launch(Job::check, selectedModel()); };
    download.onClick = [this] {
       #if JUCE_WINDOWS
        if (modelStatus == Outcome::missingPython)
        {
            juce::URL("https://www.python.org/downloads/release/python-31210/").launchInDefaultBrowser();
            return;
        }
        if (modelStatus == Outcome::dependencies || modelStatus == Outcome::installFailed)
        {
            if (launch) launch(Job::install, selectedModel());
            return;
        }
       #endif
        if (launch) launch(Job::download, selectedModel());
    };
    separate.onClick = [this] { if (launch) launch(Job::separate, selectedModel()); };
    stopJob.onClick = [this] {
        if (stop) stop();
        if (active == Job::install)
        {
            stopTimer();
            stopJob.setEnabled(false);
            backgroundJob.setEnabled(false);
        }
        setStatus("Stopping stem separation...");
    };
    original.onClick = [this] { if (listen) listen(1); };
    stems.onClick = [this] { if (listen) listen(2); };
    stopListening.onClick = [this] { if (listen) listen(0); };
    apply = [this] {
        if (!commit || !separated || stale) return false;
        const auto warning = commit(policy.getSelectedId() == 2);
        if (warning.isEmpty()) return true;
        setStatus(warning);
        return false;
    };
    layout = [this](juce::Rectangle<int> area) {
        using Grid = SettingsPanel;
        placeRow(area, sourceLabel, source);
        auto path = Grid::fieldBounds(Grid::nextRow(area), pythonLabel);
        browse.setBounds(path.removeFromRight(92));
        python.setBounds(path.withTrimmedRight(Grid::padding));
        placeRow(area, packagesLabel, importStatus);
        placeRow(area, outputLabel, output);
        placeRow(area, modelLabel, model);
        auto actions = Grid::nextRow(area).withTrimmedLeft(Grid::labelWidth + Grid::padding);
        check.setBounds(actions.removeFromLeft(104));
        actions.removeFromLeft(Grid::padding);
        download.setBounds(actions.removeFromLeft(128));
        actions.removeFromLeft(Grid::padding);
        separate.setBounds(actions.removeFromLeft(84));
        actions.removeFromLeft(Grid::padding);
        stopJob.setBounds(actions.removeFromLeft(64));
        backgroundJob.setBounds(check.getBounds().getUnion(separate.getBounds()));
        auto audition = Grid::fieldBounds(Grid::nextRow(area), auditionLabel);
        for (auto* choice : {&original, &stems, &stopListening})
        {
            choice->setBounds(audition.removeFromLeft(104));
            audition.removeFromLeft(Grid::padding);
        }
        placeRow(area, commitLabel, policy);
        details.setBounds(area.removeFromTop(52));
    };
    constexpr auto height = 8 * (SettingsPanel::rowHeight + SettingsPanel::padding) + 52;
    setPreferredContentSize(680, height, height);
    setPython({});
}

View::~View()
{
    stopTimer();
    if (stop) stop();
    if (closing) closing();
}

void View::setPython(const juce::File& file)
{
    interpreter = file.getFullPathName();
    python.setText(interpreter.isEmpty() ? tr("Choose Python") : interpreter, juce::dontSendNotification);
    setUiTooltip(python, interpreter);
    resetSetup();
}

Model View::selectedModel() const { return output.getSelectedId() == 2 ? Model::six : Model::four; }

void View::resetSetup()
{
    // JUCE ignores toggle changes once the audition buttons are disabled.
    setAudition(0);
    separated = false;
    modelStatus = Outcome::missingPython;
    importStatus.setText("Demucs / PyTorch / torchaudio / SoundFile", juce::dontSendNotification);
    model.setText(tr("Not checked"), juce::dontSendNotification);
    setUiCaption(details, "Check for Python, required packages and the selected model.");
    updateControls();
}

void View::start(Job job)
{
    active = job;
    if (job == Job::separate) separated = false;
    setStatus(job == Job::check ? "Checking Python and the model cache..." :
        job == Job::install ? "Installing stem separation packages..." :
        job == Job::download ? "Downloading the selected stem model..." : "Separating the selected clip...");
    updateControls();
}

void View::monitorInstall(const juce::File& file)
{
    progressFile = file;
    stage = "Preparing Python environment";
    started = juce::Time::getMillisecondCounterHiRes();
    timerCallback();
    startTimerHz(2);
}

void View::timerCallback()
{
    const auto token = progressFile.loadFileAsString().trim();
    if (token == "torch") stage = "Installing PyTorch and torchaudio";
    if (token == "demucs") stage = "Installing Demucs and SoundFile";
    if (token == "verify") stage = "Checking installed packages";
    const auto seconds = static_cast<int>((juce::Time::getMillisecondCounterHiRes() - started) / 1000.0);
    const auto message = tr(stage) + "  " + juce::String(seconds / 60) + ":" + juce::String(seconds % 60).paddedLeft('0', 2);
    progress.setButtonText(message);
    progress.setDescription(message);
    if (stopJob.isEnabled()) details.setText(message, juce::dontSendNotification);
}

void View::formatReport(const Report& report)
{
    details.setTooltip({});
    juce::StringArray values;
    for (size_t i = 0; i < packages.size(); ++i)
        values.add(juce::String(packages[i]) + " " + tr(report.imports[i] ? "Ready" : "Missing"));
    importStatus.setText(values.joinIntoString(" / "), juce::dontSendNotification);
    setUiTooltip(details, {});
    const char* summary = "";
    switch (report.outcome)
    {
        case Outcome::ready:
            summary = "Cached and ready"; break;
        case Outcome::missingPython: case Outcome::dependencies: case Outcome::installFailed:
            summary = "Setup needs attention"; break;
        case Outcome::missingModel:
            summary = "Model download required"; break;
        case Outcome::downloadFailed:
            summary = "Model download failed"; break;
        case Outcome::processing:
            summary = "Could not check the model"; break;
        case Outcome::cancelled:
            summary = "Check stopped"; break;
    }
    model.setText(tr(summary), juce::dontSendNotification);
    if (report.outcome == Outcome::ready)
        setUiCaption(details, "The selected model is cached. Separation runs locally.");
    else if (report.outcome == Outcome::missingModel)
        setUiCaption(details, "Download this model once before separating. Python packages are unchanged.");
   #if JUCE_WINDOWS
    else if (report.outcome == Outcome::missingPython)
        setUiCaption(details, "Install 64-bit Python 3.11, 3.12 or 3.13, then check setup again.");
    else if (report.outcome == Outcome::dependencies)
    {
        setUiCaption(details, "Install packages downloads the required tools into a private uDAW environment.");
        setUiTooltip(details, report.detail);
    }
   #endif
    else
        details.setText(tr(report.detail), juce::dontSendNotification);
}

void View::finish(Report report, bool haveStems)
{
    stopTimer();
    const auto job = std::exchange(active, std::nullopt);
    if (report.outcome == Outcome::cancelled)
        setStatus(job == Job::download ? "Model download stopped." :
                  job == Job::install ? "Package setup stopped." :
                  job == Job::check ? "Setup check stopped." : "Stem separation stopped.");
    else if (haveStems)
    {
        separated = true;
        setUiCaption(details, "Preview pauses playback. Compare up to 30 seconds of the original and the stems.");
        setStatus(selectedModel() == Model::six ? "Six stems ready." : "Four stems ready.");
    }
    else if (job == Job::separate)
    {
        details.setText(tr(report.detail), juce::dontSendNotification);
        setStatus("Stem processing failed.");
    }
    else
    {
        modelStatus = report.outcome;
        formatReport(report);
        setStatus(report.outcome == Outcome::ready ? "Setup ready." :
                  report.outcome == Outcome::dependencies ? "Python packages are missing or could not load." : "");
    }
    updateControls();
}

void View::invalidate(const juce::String& reason)
{
    stopTimer();
    active.reset();
    stale = true;
    separated = false;
    details.setText(tr(reason), juce::dontSendNotification);
    setStatus("The project changed.");
    updateControls();
}

void View::setAudition(int side)
{
    original.setToggleState(side == 1, juce::dontSendNotification);
    stems.setToggleState(side == 2, juce::dontSendNotification);
    stopListening.setEnabled(side != 0);
}

void View::updateControls()
{
    const auto editable = !stale && !active;
    browse.setEnabled(editable);
    output.setEnabled(editable);
    for (auto* action : {&check, &download, &separate}) action->setVisible(active != Job::install);
    backgroundJob.setVisible(active == Job::install);
    backgroundJob.setEnabled(active == Job::install);
    check.setEnabled(editable);
    auto canDownload = modelStatus == Outcome::missingModel || modelStatus == Outcome::downloadFailed;
    const char* setupAction = "Download model";
   #if JUCE_WINDOWS
    if (modelStatus == Outcome::missingPython)
    {
        setupAction = "Get Python...";
        canDownload = true;
    }
    else if (modelStatus == Outcome::dependencies || modelStatus == Outcome::installFailed)
    {
        setupAction = "Install packages";
        canDownload = true;
    }
   #endif
    download.setButtonText(tr(setupAction));
    setUiTitle(download, setupAction);
    download.setEnabled(editable && canDownload);
    separate.setEnabled(editable && modelStatus == Outcome::ready);
    stopJob.setEnabled(active.has_value());
    original.setEnabled(editable && separated);
    stems.setEnabled(editable && separated);
    stopListening.setEnabled(editable && (original.getToggleState() || stems.getToggleState()));
    policy.setEnabled(editable && separated);
    done.setEnabled(editable && separated);
}
}
