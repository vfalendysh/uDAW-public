#pragma once

#include "ClipLauncher.h"
#include "SoundToolViews.h"

namespace studio
{
class ClipLauncherView final : public SoundToolView, private juce::TableListBoxModel
{
public:
    explicit ClipLauncherView(const Arrangement&);
    ~ClipLauncherView() override;
    void update(const Arrangement&);
    void updatePlayback(std::vector<Session::LauncherTrackState>);
    void updateCapture(Session::LauncherCaptureState, bool playing);
    void setPreparing(bool);
    void selectScene(const juce::Uuid&);

    std::function<juce::String(juce::String)> addScene;
    std::function<void(TimelineMarker)> sectionToScene;
    std::function<juce::String(bool)> recordCapture;
    std::function<void()> reviewCapture, clearCapture;
    std::function<juce::String(juce::Uuid, Session::LauncherSceneEdit, juce::String)> editScene;
    std::function<juce::String(juce::Uuid, juce::Uuid, juce::String, bool, bool)> editCell;
    std::function<juce::String(juce::Uuid, juce::Uuid)> useSelection, preview;
    std::function<juce::String(juce::Uuid, std::optional<juce::Uuid>, Session::SceneQuantize)> launch;
    std::function<juce::String(std::optional<juce::Uuid>, Session::SceneQuantize)> returnToArrangement;
    std::function<juce::String(juce::Uuid, juce::Uuid, const juce::DragAndDropTarget::SourceDetails&)> dropClip;

private:
    using Grid = SettingsPanel;
    class CellButton;
    const ClipLauncherGrid& grid() const;
    const LauncherScene* scene() const;
    const LauncherCell* cell() const;
    const Track* trackByRow(int) const;
    const LauncherScene* sceneByColumn(int) const;
    void updateControls();
    void showSceneTools(bool);
    void updatePlaybackControls();
    void updateCaptureControls();
    void rebuildSections();
    void runLaunch(std::optional<juce::Uuid> track);
    Session::SceneQuantize launchGrid() const;
    const Session::LauncherTrackState* playbackFor(const juce::Uuid&) const;
    void rebuildColumns();
    void selectCell(const juce::Uuid&, const juce::Uuid&);
    void runSceneEdit(Session::LauncherSceneEdit, juce::String = {});
    void runCellEdit(bool clear);
    int getNumRows() override;
    void paintRowBackground(juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell(juce::Graphics&, int row, int column, int width, int height, bool selected) override;
    juce::Component* refreshComponentForCell(int row, int column, bool selected, juce::Component* existing) override;

    Arrangement project;
    std::vector<int> trackRows;
    juce::Uuid selectedScene {juce::Uuid::null()}, selectedTrack {juce::Uuid::null()};
    std::unique_ptr<juce::LookAndFeel> headerLook;
    juce::TableListBox table;
    juce::ComboBox sceneChoice, mode, quantize, sectionChoice;
    std::vector<TimelineMarker> namedSections;
    Session::LauncherCaptureState capture;
    bool transportPlaying = false, preparing = false;
    std::vector<Session::LauncherTrackState> playback;
    SettingsTextEditor sceneName, cellName;
    juce::TextButton clipTools {"Clip"}, sceneTools {"Scene"};
    juce::Label emptyHint, sceneChoiceLabel, sceneNameLabel, cellNameLabel, quantizeLabel, sectionLabel, captureLabel;
    juce::TextButton convert {"Section to scene"}, captureButton {"Start capture"}, review {"Review capture"}, discard {"Clear capture"};
    juce::TextButton playClip {"Launch clip"}, playScene {"Launch scene"}, returnTrack {"Return track"},
                     returnAll {"Return to arrangement"};
    juce::TextButton add {"New scene"}, earlier {"Earlier"}, later {"Later"}, remove {"Remove scene"}, rename {"Rename"};
    juce::TextButton use {"Use selected clip"}, listen {"Preview"}, keep {"Save cell"}, clear {"Clear cell"};
};
}
