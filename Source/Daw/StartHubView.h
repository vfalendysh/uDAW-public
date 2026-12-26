#pragma once

#include "DawCommands.h"
#include "Session.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio::app::startHub
{
inline constexpr double practiceRate = 48000.0;
inline constexpr std::array lessonCommands {fileImport, transportPlay, editSplit, fileExport};

struct PracticeProject
{
    juce::TemporaryFile sample{".wav"}, mix{".wav"};
    Session project;
    size_t step = 0;

    juce::String run(int command, double splitTime, const std::function<bool(const Clip&)>& play)
    {
        if (step == lessonCommands.size() || command != lessonCommands[step])
            return tr("Finish the current step first.");

        juce::String error;
        switch (command)
        {
            case fileImport:
            {
                const auto loop = Session::renderRhythmLoop(0, 1, 120, {}, practiceRate);
                auto fileStream = sample.getFile().createOutputStream();
                if (!loop || !fileStream || !fileStream->setPosition(0) || fileStream->truncate().failed())
                    return tr("Could not create the practice audio.");
                std::unique_ptr<juce::OutputStream> stream = std::move(fileStream);
                auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions{}
                    .withSampleRate(practiceRate).withNumChannels(loop->samples.getNumChannels()).withBitsPerSample(24));
                if (!writer || !writer->writeFromAudioSampleBuffer(loop->samples, 0, loop->samples.getNumSamples()) || !writer->flush())
                    return tr("Could not create the practice audio.");
                writer.reset();
                error = project.importAudio(sample.getFile(), 0);
                break;
            }
            case transportPlay:
            {
                const auto clips = project.snapshot();
                if (clips.empty() || !play(clips.front()))
                    return tr("Stop other playback and check the output device, then try Play again.");
                break;
            }
            case editSplit:
                if (project.split(0, splitTime) < 0)
                    return tr("Move the playhead inside the clip and try again.");
                break;
            case fileExport:
                error = project.exportWav(mix.getFile());
                break;
            default: return {};
        }
        if (error.isNotEmpty()) return tr(error);
        ++step;
        return {};
    }
};

class StartHubView final : public juce::Component
{
    using Grid = SettingsPanel;
    static constexpr std::array hubCommands {fileProjectBrowser, fileNewProject, fileNewTemplate, appSettings, fileRecover};
    static constexpr std::array hubLabels {"Open recent", "New Project", "New from Template", "Playback", "Recover autosave"};
    static constexpr std::array lessonLabels {"Import Audio", "Play", "Split at playhead", "Export"};
    static constexpr std::array stepText {
        "Import the included one-bar drum loop.",
        "Play the imported loop through your current output.",
        "Move the playhead inside the clip, then split it.",
        "Two clips. Export the practice mix to a temporary WAV.",
        "Lesson complete. The practice WAV is removed when you leave."
    };
    static constexpr int projectHeight = Grid::heightForRows(2);
    static constexpr int lessonHeight = Grid::heightForRows(2);
    static constexpr int bodyHeight = projectHeight + Grid::padding + lessonHeight;

public:
    std::function<bool(int)> enabled;
    std::function<void(int)> open;
    std::function<bool(const Clip&)> play;
    std::function<void()> stop;

    StartHubView()
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(scroll);
        scroll.setViewedComponent(&content, false);
        scroll.setScrollBarsShown(true, false);
        content.addAndMakeVisible(projectPanel);
        content.addAndMakeVisible(lessonPanel);
        content.addChildComponent(practicePanel);
        page.layout = [this](juce::Rectangle<int> area) {
            layoutSettingsScroll(scroll, content, area, bodyHeight);
            layoutContent();
        };
        for (size_t i = 0; i < links.size(); ++i)
        {
            styleAction(projectPanel, links[i], hubLabels[i], static_cast<int>(i) + 1);
            links[i].onClick = [this, i] { if (open) open(hubCommands[i]); };
        }
        styleAction(lessonPanel, firstLesson, "First lesson", 1);
        firstLesson.onClick = [this] { startLesson(); };
        Grid::styleLabel(lessonSummary, "Import, play, split and export a practice clip.");
        lessonPanel.addAndMakeVisible(lessonSummary);
        Grid::styleLabel(instructions, "");
        practicePanel.addAndMakeVisible(instructions);
        Grid::styleLabel(playheadLabel, "Playhead");
        practicePanel.addAndMakeVisible(playheadLabel);
        setUiTitle(playhead, "Playhead");
        playhead.setSliderStyle(juce::Slider::LinearHorizontal);
        playhead.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        playhead.setWantsKeyboardFocus(true);
        playhead.setExplicitFocusOrder(3);
        practicePanel.addAndMakeVisible(playhead);
        for (size_t i = 0; i < steps.size(); ++i)
        {
            styleAction(practicePanel, steps[i], lessonLabels[i], static_cast<int>(i) + (i < 2 ? 1 : 2));
            steps[i].onClick = [this, i] { performStep(i); };
        }
        styleAction(practicePanel, restart, "Restart lesson", 6);
        restart.onClick = [this] { startLesson(); };
        styleAction(*this, close, "Close", 2);
        page.setExplicitFocusOrder(1);
        close.onClick = [this] {
            if (practice) showHub();
            else if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->closeButtonPressed();
        };
        setSize(630, 3 * Grid::padding + SettingsPage::headerHeight + bodyHeight + settingsFooterHeight);
    }

    ~StartHubView() override { if (practice && stop) stop(); }

    void refreshLinks()
    {
        for (size_t i = 0; i < links.size(); ++i)
            links[i].setEnabled(enabled && enabled(hubCommands[i]));
    }

    void focusFirstLink()
    {
        for (auto& link : links)
            if (link.isEnabled())
            {
                link.grabKeyboardFocus();
                return;
            }
        firstLesson.grabKeyboardFocus();
    }

    void resized() override
    {
        auto area = getLocalBounds().withTrimmedBottom(Grid::padding);
        auto footer = area.removeFromBottom(settingsFooterHeight).reduced(Grid::padding, 0);
        close.setBounds(footer.removeFromRight(settingsButtonWidth));
        page.setBounds(area);
    }

#if defined(UDAW_ENABLE_TESTS)
    const PracticeProject* projectForTest() const { return practice.get(); }
#endif

private:
    static void styleAction(juce::Component& parent, juce::TextButton& button, const char* caption, int order)
    {
        styleButton(button);
        setUiCaption(button, caption);
        button.setWantsKeyboardFocus(true);
        button.setExplicitFocusOrder(order);
        parent.addAndMakeVisible(button);
    }

    void startLesson()
    {
        if (practice && stop) stop();
        practice = std::make_unique<PracticeProject>();
        showPractice(true);
        updateLesson();
    }

    void showHub()
    {
        if (stop) stop();
        practice.reset();
        showPractice(false);
        refreshLinks();
        firstLesson.grabKeyboardFocus();
    }

    void showPractice(bool showing)
    {
        projectPanel.setVisible(!showing);
        lessonPanel.setVisible(!showing);
        practicePanel.setVisible(showing);
        setUiCaption(close, showing ? "Cancel" : "Close");
        layoutContent();
    }

    void performStep(size_t index)
    {
        if (!practice || index != practice->step) return;
        if (index >= 2 && stop) stop();
        const auto error = practice->run(lessonCommands[index], playhead.getValue(), play);
        if (error.isEmpty() && index == 0)
        {
            const auto end = practice->project.snapshot().front().duration();
            playhead.setRange(0, end, 0.01);
            playhead.setValue(end * 0.5, juce::dontSendNotification);
        }
        updateLesson(error);
    }

    void updateLesson(const juce::String& error = {})
    {
        const auto step = practice->step;
        if (error.isNotEmpty()) setUiCaption(instructions, error);
        else setUiCaption(instructions, stepText[step]);
        instructions.setTitle(instructions.getText());
        playhead.setEnabled(step == 2);
        for (size_t i = 0; i < steps.size(); ++i)
            steps[i].setEnabled(i == step);
        if (step == lessonCommands.size())
        {
            setUiCaption(close, "Done");
            close.grabKeyboardFocus();
        }
        else if (step == 2 && error.isEmpty()) playhead.grabKeyboardFocus();
        else steps[step].grabKeyboardFocus();
    }

    void layoutContent()
    {
        auto body = content.getLocalBounds();
        if (practice)
        {
            practicePanel.setBounds(body.removeFromTop(Grid::heightForRows(4)));
            auto rows = practicePanel.contentBounds();
            instructions.setBounds(Grid::nextRow(rows));
            auto row = Grid::nextRow(rows);
            steps[0].setBounds(Grid::nextColumn(row, 2));
            steps[1].setBounds(row);
            row = Grid::nextRow(rows);
            steps[2].setBounds(Grid::nextColumn(row, 2));
            playheadLabel.setBounds(row.removeFromLeft(84));
            playhead.setBounds(row.withTrimmedLeft(Grid::padding));
            row = Grid::nextRow(rows);
            steps[3].setBounds(Grid::nextColumn(row, 2));
            restart.setBounds(row);
            return;
        }
        projectPanel.setBounds(body.removeFromTop(projectHeight));
        body.removeFromTop(Grid::padding);
        lessonPanel.setBounds(body.removeFromTop(lessonHeight));
        auto rows = projectPanel.contentBounds();
        auto row = Grid::nextRow(rows);
        for (size_t i = 0; i < 3; ++i)
            links[i].setBounds(Grid::nextColumn(row, 3 - static_cast<int>(i)));
        row = Grid::nextRow(rows);
        links[3].setBounds(Grid::nextColumn(row, 3));
        links[4].setBounds(Grid::nextColumn(row, 2));
        rows = lessonPanel.contentBounds();
        lessonSummary.setBounds(Grid::nextRow(rows));
        firstLesson.setBounds(Grid::nextRow(rows).removeFromLeft(188));
    }

    SettingsPage page {"Start Hub", "Open a project or practice with a sample.", TrackBadge::sample, 3};
    juce::Component content;
    juce::Viewport scroll;
    SettingsPanel projectPanel {"Projects"}, lessonPanel {"Learn uDAW"}, practicePanel {"First lesson"};
    juce::Label lessonSummary, instructions, playheadLabel;
    juce::Slider playhead;
    std::array<juce::TextButton, hubCommands.size()> links;
    std::array<juce::TextButton, lessonCommands.size()> steps;
    juce::TextButton firstLesson, restart, close;
    std::unique_ptr<PracticeProject> practice;
};
}
