#include "ClipLauncherView.h"
#include "TimelineControls.h"

namespace studio
{
namespace
{
constexpr auto dragType = "udaw-launcher-clip";
constexpr auto trackColumn = 1;
constexpr int cellWidth = 148;

// Scene columns follow project order. The header is descriptive, not a sort control.
struct LauncherHeaderLook final : juce::LookAndFeel_V4
{
    void drawTableHeaderBackground(juce::Graphics& g, juce::TableHeaderComponent& header) override
    {
        g.fillAll(panel);
        g.setColour(grid);
        g.fillRect(0, header.getHeight() - 1, header.getWidth(), 1);
    }

    void drawTableHeaderColumn(juce::Graphics& g, juce::TableHeaderComponent&, const juce::String& title,
                               int, int width, int height, bool, bool, int) override
    {
        g.setColour(grid);
        g.fillRect(width - 1, 0, 1, height);
        g.setColour(text);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(title, juce::Rectangle<int>(0, 0, width, height).reduced(SettingsPanel::padding, 0),
                   juce::Justification::centredLeft, true);
    }
};

void placeButtons(juce::Rectangle<int> area, std::initializer_list<juce::TextButton*> buttons, int width)
{
    for (auto* button : buttons)
    {
        button->setBounds(area.removeFromLeft(width));
        area.removeFromLeft(SettingsPanel::padding);
    }
}
}

class ClipLauncherView::CellButton final : public juce::TextButton, public juce::DragAndDropTarget
{
public:
    explicit CellButton(ClipLauncherView& view) : owner(view)
    {
        styleButton(*this);
        setWantsKeyboardFocus(true);
        onClick = [this] { owner.selectCell(scene, track); };
        setComponentID("launcher-cell");
    }

    void setCell(juce::Uuid sceneId, juce::Uuid trackId, const juce::String& caption, bool selected,
                 bool sourceUnavailable, bool playing, bool queued, const juce::String& tooltip)
    {
        scene = sceneId;
        track = trackId;
        setButtonText(caption);
        setTooltip(tooltip);
        pending = queued;
        unavailable = sourceUnavailable;
        setColour(juce::TextButton::buttonColourId, unavailable ? panel :
                  playing ? interfaceColours.active.brighter(0.18f) : selected ? interfaceColours.active : background.brighter(0.12f));
        setColour(juce::TextButton::textColourOffId, unavailable ? secondary : studio::text);
    }

    bool isInterestedInDragSource(const SourceDetails& details) override
    {
        return details.description.toString() == dragType && !scene.isNull() && !track.isNull();
    }

    void itemDragEnter(const SourceDetails&) override
    {
        hovering = true;
        repaint();
    }

    void itemDragExit(const SourceDetails&) override
    {
        hovering = false;
        repaint();
    }

    void itemDropped(const SourceDetails& details) override
    {
        hovering = false;
        repaint();
        auto* view = &owner;
        const auto sceneId = scene;
        const auto trackId = track;
        if (view->dropClip)
        {
            view->selectCell(sceneId, trackId);
            view->setStatus(view->dropClip(sceneId, trackId, details));
        }
    }

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        // Separate adjacent cells without reducing their click or drop targets.
        auto face = getLocalBounds().withTrimmedRight(1).withTrimmedBottom(1);
        auto fill = findColour(juce::TextButton::buttonColourId);
        if (hover || down) fill = fill.contrasting(down ? .17f : .08f);
        g.setColour(fill);
        g.fillRoundedRectangle(face.toFloat(), 4.f);
        if (unavailable)
        {
            g.setColour(studio::grid);
            g.drawRoundedRectangle(face.toFloat().reduced(.5f), 3.5f, 1.f);
        }
        g.setColour(findColour(juce::TextButton::textColourOffId));
        g.setFont(juce::FontOptions(13.f));
        g.drawText(getButtonText(), face.reduced(6, 0), juce::Justification::centred, true);
        if (hasKeyboardFocus(false))
        {
            g.setColour(studio::text);
            g.drawRoundedRectangle(face.toFloat().reduced(2.5f), 2.f, 1.f);
        }
        if (hovering || pending)
        {
            g.setColour(accent);
            g.drawRoundedRectangle(face.toFloat().reduced(1.f), 4.f, 1.5f);
        }
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        using Key = juce::KeyPress;
        const auto dx = (key == Key::rightKey) - (key == Key::leftKey);
        const auto dy = (key == Key::downKey) - (key == Key::upKey);
        if (dx == 0 && dy == 0) return juce::TextButton::keyPressed(key);

        // Selection can recycle this cell, so retain only the table and target coordinates.
        int row = 0, column = 2;
        while (const auto* item = owner.trackByRow(row))
        {
            if (item->id == track) break;
            ++row;
        }
        while (const auto* item = owner.sceneByColumn(column))
        {
            if (item->id == scene) break;
            ++column;
        }
        if (!owner.trackByRow(row) || !owner.sceneByColumn(column)) return true;
        row += dy;
        column += dx;
        const auto* destTrack = owner.trackByRow(row);
        const auto* destScene = owner.sceneByColumn(column);
        if (!destTrack || !destScene) return true;
        auto& table = owner.table;
        owner.selectCell(destScene->id, destTrack->id);
        table.scrollToEnsureRowIsOnscreen(row);
        table.scrollToEnsureColumnIsOnscreen(column);
        if (auto* target = table.getCellComponent(column, row)) target->grabKeyboardFocus();
        return true;
    }

    void mouseDoubleClick(const juce::MouseEvent&) override
    {
        owner.selectCell(scene, track);
        owner.runLaunch(track);
    }

private:
    ClipLauncherView& owner;
    juce::Uuid scene {juce::Uuid::null()}, track {juce::Uuid::null()};
    bool hovering = false, pending = false, unavailable = false;
};

ClipLauncherView::ClipLauncherView(const Arrangement& initial)
    : SoundToolView("Clip Launcher", "Launch audio and MIDI clips on individual tracks while the rest of the arrangement plays.", TrackBadge::waveform, "Scenes and clips")
{
    makeLive();
    done.setComponentID("launcher-close");
    Grid::styleChoice(sceneChoice, "Scene");
    Grid::styleChoice(mode, "Launch behavior");
    Grid::styleChoice(sectionChoice, "Named section");
    addRow(sectionLabel, sectionChoice, "Named section");
    sectionChoice.setComponentID("launcher-section-choice");
    Grid::styleLabel(captureLabel, "");
    captureLabel.setComponentID("launcher-capture-state");
    panelContent.addAndMakeVisible(captureLabel);
    configureChoice(mode, std::array{"Loop", "One shot"}, 0);
    addRow(sceneChoiceLabel, sceneChoice, "Scene");
    addRow(sceneNameLabel, sceneName, "Scene name");
    addRow(cellNameLabel, cellName, "Clip name");
    Grid::styleChoice(quantize, "Launch quantization");
    configureChoice(quantize, std::array{"Immediate", "Next beat", "Next bar"}, 2);
    addRow(quantizeLabel, quantize, "Launch quantization");
    quantize.setComponentID("launcher-quantize");
    panelContent.addAndMakeVisible(mode);
    sceneChoice.setComponentID("launcher-scene-choice");
    sceneName.setComponentID("launcher-scene-name");
    cellName.setComponentID("launcher-cell-name");
    mode.setComponentID("launcher-cell-mode");
    status.setComponentID("launcher-status");
    sceneName.setInputRestrictions(120);
    cellName.setInputRestrictions(120);
    sceneChoice.onChange = [this] {
        const auto index = sceneChoice.getSelectedId() - 1;
        if (juce::isPositiveAndBelow(index, static_cast<int>(grid().scenes.size())))
            selectScene(grid().scenes[static_cast<size_t>(index)].id);
    };
    sceneName.onReturnKey = [this] { runSceneEdit(Session::LauncherSceneEdit::rename, sceneName.getText()); };
    cellName.onReturnKey = [this] { runCellEdit(false); };

    for (auto* button : {&add, &earlier, &later, &remove, &rename, &use, &listen, &keep, &clear, &playClip, &playScene,
                         &returnTrack, &returnAll, &convert, &captureButton, &review, &discard})
    {
        setUiCaption(*button, button->getButtonText());
        setUiTitle(*button, button->getButtonText());
        styleButton(*button);
        button->setWantsKeyboardFocus(true);
        panelContent.addAndMakeVisible(*button);
    }
    for (auto* tab : {&clipTools, &sceneTools})
    {
        setUiCaption(*tab, tab->getButtonText());
        setUiTitle(*tab, tab->getButtonText());
        styleButton(*tab);
        tab->setToggleable(true);
        tab->setColour(juce::TextButton::textColourOnId, studio::text);
        tab->setWantsKeyboardFocus(true);
        panelContent.addAndMakeVisible(*tab);
    }
    emptyHint.setColour(juce::Label::textColourId, secondary);
    emptyHint.setBorderSize({});
    panelContent.addAndMakeVisible(emptyHint);
    for (auto* choice : {&sceneChoice, &quantize, &mode, &sectionChoice})
        choice->setColour(juce::ComboBox::arrowColourId, studio::text);
    clipTools.setComponentID("launcher-clip-tools");
    sceneTools.setComponentID("launcher-scene-tools");
    clipTools.onClick = [this] { showSceneTools(false); };
    sceneTools.onClick = [this] { showSceneTools(true); };
    for (auto* button : {&playClip, &playScene})
        button->setColour(juce::TextButton::buttonColourId, interfaceColours.active);
    sectionChoice.setTextWhenNothingSelected(tr("No named song sections"));
    add.setComponentID("launcher-add-scene");
    rename.setComponentID("launcher-rename-scene");
    use.setComponentID("launcher-use-selection");
    listen.setComponentID("launcher-preview");
    keep.setComponentID("launcher-save-cell");
    earlier.setComponentID("launcher-earlier");
    playClip.setComponentID("launcher-play-cell");
    playScene.setComponentID("launcher-play-scene");
    returnTrack.setComponentID("launcher-return-track");
    returnAll.setComponentID("launcher-return-arrangement");
    convert.setComponentID("launcher-section-convert");
    captureButton.setComponentID("launcher-capture-record");
    review.setComponentID("launcher-capture-review");
    discard.setComponentID("launcher-capture-clear");
    convert.onClick = [this] {
        const auto index = sectionChoice.getSelectedId() - 1;
        if (sectionToScene && juce::isPositiveAndBelow(index, static_cast<int>(namedSections.size())))
            sectionToScene(namedSections[static_cast<size_t>(index)]);
    };
    captureButton.onClick = [this] { if (recordCapture) setStatus(recordCapture(!capture.recording)); };
    review.onClick = [this] { if (reviewCapture) reviewCapture(); };
    discard.onClick = [this] { if (clearCapture) clearCapture(); };
    playClip.onClick = [this] { runLaunch(selectedTrack); };
    playScene.onClick = [this] { runLaunch(std::nullopt); };
    returnTrack.onClick = [this] { if (returnToArrangement) setStatus(returnToArrangement(selectedTrack, launchGrid())); };
    returnAll.onClick = [this] { if (returnToArrangement) setStatus(returnToArrangement(std::nullopt, launchGrid())); };
    add.onClick = [this] {
        if (addScene) setStatus(addScene(trf("Scene {0}", {juce::String(static_cast<int>(grid().scenes.size()) + 1)})));
    };
    earlier.onClick = [this] { runSceneEdit(Session::LauncherSceneEdit::earlier); };
    later.onClick = [this] { runSceneEdit(Session::LauncherSceneEdit::later); };
    remove.onClick = [this] { runSceneEdit(Session::LauncherSceneEdit::remove); };
    rename.onClick = [this] { runSceneEdit(Session::LauncherSceneEdit::rename, sceneName.getText()); };
    use.onClick = [this] { if (useSelection) setStatus(useSelection(selectedScene, selectedTrack)); };
    listen.onClick = [this] { if (preview) setStatus(preview(selectedScene, selectedTrack)); };
    keep.onClick = [this] { runCellEdit(false); };
    clear.onClick = [this] { runCellEdit(true); };

    table.setComponentID("launcher-grid");
    setUiTitle(table, "Launcher grid");
    table.setModel(this);
    table.setRowHeight(32);
    table.setColour(juce::ListBox::backgroundColourId, background);
    table.setColour(juce::ListBox::outlineColourId, studio::grid);
    table.setOutlineThickness(1);
    headerLook = std::make_unique<LauncherHeaderLook>();
    table.getHeader().setLookAndFeel(headerLook.get());
    table.getHeader().setPopupMenuActive(false);
    panelContent.addAndMakeVisible(table);
    layout = [this](juce::Rectangle<int> area) {
        area = withScrollGutter(area);
        auto row = Grid::fieldBounds(Grid::nextRow(area), sceneChoiceLabel);
        captureButton.setBounds(row.removeFromRight(144));
        row.removeFromRight(Grid::padding);
        add.setBounds(row.removeFromRight(132));
        sceneChoice.setBounds(row.withTrimmedRight(Grid::padding));

        row = Grid::fieldBounds(Grid::nextRow(area), quantizeLabel);
        returnAll.setBounds(row.removeFromRight(156));
        row.removeFromRight(Grid::padding);
        returnTrack.setBounds(row.removeFromRight(96));
        row.removeFromRight(Grid::padding);
        playScene.setBounds(row.removeFromRight(96));
        row.removeFromRight(Grid::padding);
        playClip.setBounds(row.removeFromRight(92));
        quantize.setBounds(row.withTrimmedRight(Grid::padding));

        auto details = area.removeFromBottom(3 * Grid::rowHeight + 2 * Grid::padding);
        table.setBounds(area.withTrimmedBottom(Grid::padding));
        auto tabs = Grid::nextRow(details);
        placeButtons(tabs.removeFromLeft(2 * (96 + Grid::padding)), {&clipTools, &sceneTools}, 96);
        discard.setBounds(tabs.removeFromRight(132));
        tabs.removeFromRight(Grid::padding);
        review.setBounds(tabs.removeFromRight(132));
        captureLabel.setBounds(tabs.withTrimmedRight(Grid::padding));

        const auto first = Grid::nextRow(details);
        row = Grid::fieldBounds(first, sceneNameLabel);
        placeButtons(row.removeFromRight(4 * 100 + 3 * Grid::padding), {&rename, &earlier, &later, &remove}, 100);
        sceneName.setBounds(row.withTrimmedRight(Grid::padding));
        row = Grid::fieldBounds(details, sectionLabel);
        convert.setBounds(row.removeFromRight(132));
        sectionChoice.setBounds(row.withTrimmedRight(Grid::padding));

        row = Grid::fieldBounds(first, cellNameLabel);
        emptyHint.setBounds(row);
        mode.setBounds(row.removeFromRight(144));
        cellName.setBounds(row.withTrimmedRight(Grid::padding));
        placeButtons(details.withTrimmedLeft(Grid::labelWidth + Grid::padding), {&use, &listen, &keep, &clear}, 132);
    };
    showSceneTools(false);
    update(initial);
    setPreferredContentSize(865, 483, 343);
}

ClipLauncherView::~ClipLauncherView()
{
    table.getHeader().setLookAndFeel(nullptr);
    table.setModel(nullptr);
}

const ClipLauncherGrid& ClipLauncherView::grid() const
{
    static const ClipLauncherGrid empty;
    return project.clipLauncher ? *project.clipLauncher : empty;
}

const LauncherScene* ClipLauncherView::scene() const { return findLauncherScene(grid(), selectedScene); }

const LauncherCell* ClipLauncherView::cell() const
{
    const auto* current = scene();
    return current ? findLauncherCell(*current, selectedTrack) : nullptr;
}

void ClipLauncherView::update(const Arrangement& next)
{
    const auto scenesChanged = project.clipLauncher != next.clipLauncher;
    const auto tracksChanged = project.tracks.size() != next.tracks.size() ||
        !std::equal(project.tracks.begin(), project.tracks.end(), next.tracks.begin(), [](const auto& a, const auto& b) {
            return a.id == b.id && a.isMidi == b.isMidi && a.isGroup == b.isGroup && a.frozen == b.frozen && a.name == b.name;
        });
    if (!scenesChanged && !tracksChanged && project.revision == next.revision && table.getHeader().getNumColumns(false) != 0)
        return;
    const auto old = project.clipLauncher;
    const auto sectionsChanged = project.markers != next.markers || table.getHeader().getNumColumns(false) == 0;
    project = next;
    if (sectionsChanged) rebuildSections();
    trackRows.clear();
    for (size_t i = 0; i < project.tracks.size(); ++i)
        if (!project.tracks[i].isGroup) trackRows.push_back(static_cast<int>(i));
    if (!scene()) selectedScene = grid().scenes.empty() ? juce::Uuid::null() : grid().scenes.front().id;
    if (std::none_of(trackRows.begin(), trackRows.end(), [&](int row) { return project.tracks[static_cast<size_t>(row)].id == selectedTrack; }))
        selectedTrack = trackRows.empty() ? juce::Uuid::null() : project.tracks[static_cast<size_t>(trackRows.front())].id;
    const auto columnsChanged = !old || old->scenes.size() != grid().scenes.size() ||
        !std::equal(old->scenes.begin(), old->scenes.end(), grid().scenes.begin(), [](const auto& a, const auto& b) {
            return a.id == b.id && a.name == b.name;
        });
    if (columnsChanged || table.getHeader().getNumColumns(false) == 0) rebuildColumns();
    table.updateContent();
    updateControls();
}

void ClipLauncherView::rebuildColumns()
{
    sceneChoice.clear(juce::dontSendNotification);
    auto& header = table.getHeader();
    header.removeAllColumns();
    constexpr auto columnFlags = juce::TableHeaderComponent::visible;
    header.addColumn(tr("Track"), trackColumn, 148, 148, 148, columnFlags);
    for (size_t i = 0; i < grid().scenes.size(); ++i)
    {
        const auto& item = grid().scenes[i];
        sceneChoice.addItem(item.name, 1 + static_cast<int>(i));
        header.addColumn(item.name, 2 + static_cast<int>(i), cellWidth, cellWidth, cellWidth, columnFlags);
    }
}

void ClipLauncherView::selectScene(const juce::Uuid& id)
{
    selectedScene = id;
    updateControls();
    table.updateContent();
}

void ClipLauncherView::selectCell(const juce::Uuid& sceneId, const juce::Uuid& trackId)
{
    selectedTrack = trackId;
    selectScene(sceneId);
    showSceneTools(false);
}

void ClipLauncherView::showSceneTools(bool scenes)
{
    sceneTools.setToggleState(scenes, juce::dontSendNotification);
    clipTools.setToggleState(!scenes, juce::dontSendNotification);
    for (auto* item : std::array<juce::Component*, 9>{&sceneNameLabel, &sceneName, &rename, &earlier, &later,
                                                       &remove, &sectionLabel, &sectionChoice, &convert})
        item->setVisible(scenes);
    const auto* selected = cell();
    const auto filled = selected && findLauncherSource(grid(), *selected);
    const auto hasScene = !grid().scenes.empty();
    use.setVisible(!scenes && hasScene);
    emptyHint.setVisible(!scenes && !filled);
    if (emptyHint.isVisible())
        emptyHint.setText(hasScene ? tr("Select a timeline clip, then choose Use selected clip.")
                                   : add.getButtonText(),
                          juce::dontSendNotification);
    for (auto* item : std::array<juce::Component*, 6>{&cellNameLabel, &cellName, &mode, &listen, &keep, &clear})
        item->setVisible(!scenes && filled);
    playClip.setVisible(hasScene);
    playScene.setVisible(hasScene);
}

void ClipLauncherView::updateControls()
{
    const auto found = std::find_if(grid().scenes.begin(), grid().scenes.end(), [&](const auto& item) {
        return item.id == selectedScene;
    });
    const auto hasScene = found != grid().scenes.end();
    sceneChoice.setSelectedId(hasScene ? 1 + static_cast<int>(found - grid().scenes.begin()) : 0, juce::dontSendNotification);
    sceneChoice.setEnabled(hasScene);
    sceneName.setText(hasScene ? found->name : juce::String{}, false);
    sceneName.setEnabled(hasScene);
    add.setEnabled(grid().scenes.size() < ClipLauncherGrid::maxScenes);
    earlier.setEnabled(hasScene && found != grid().scenes.begin());
    later.setEnabled(hasScene && std::next(found) != grid().scenes.end());
    rename.setEnabled(hasScene);
    remove.setEnabled(hasScene);
    const auto* selected = cell();
    const auto* source = selected ? findLauncherSource(grid(), *selected) : nullptr;
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& item) {
        return item.id == selectedTrack;
    });
    const auto playable = track != project.tracks.end() && !track->frozen;
    const auto editable = track != project.tracks.end() && track->editLock == EditLock::none;
    use.setEnabled(hasScene && playable && editable);
    listen.setEnabled(playable && source && launcherSourceAvailable(*source));
    clear.setEnabled(source && editable);
    keep.setEnabled(source && editable);
    mode.setEnabled(source && editable);
    cellName.setEnabled(source && editable);
    showSceneTools(sceneTools.getToggleState());
    cellName.setText(source ? selected->name : juce::String{}, false);
    mode.setSelectedId(selected && !selected->loop ? 2 : 1, juce::dontSendNotification);
    updatePlaybackControls();
    updateCaptureControls();
    table.repaint();
}

void ClipLauncherView::rebuildSections()
{
    const auto previous = sectionChoice.getText();
    namedSections.clear();
    sectionChoice.clear(juce::dontSendNotification);
    int selected = 1;
    for (const auto& marker : project.markers)
    {
        if (!marker.end || marker.name.trim().isEmpty()) continue;
        namedSections.push_back(marker);
        const auto id = static_cast<int>(namedSections.size());
        sectionChoice.addItem(marker.name, id);
        if (marker.name == previous) selected = id;
    }
    sectionChoice.setSelectedId(namedSections.empty() ? 0 : selected, juce::dontSendNotification);
}

void ClipLauncherView::setPreparing(bool busy)
{
    preparing = busy;
    updateCaptureControls();
}

void ClipLauncherView::updateCapture(Session::LauncherCaptureState next, bool playing)
{
    if (capture == next && transportPlaying == playing) return;
    capture = next;
    transportPlaying = playing;
    updateCaptureControls();
}

void ClipLauncherView::updateCaptureControls()
{
    sectionChoice.setEnabled(!namedSections.empty() && !preparing);
    convert.setEnabled(!namedSections.empty() && !preparing && !capture.recording &&
                       grid().scenes.size() < ClipLauncherGrid::maxScenes);
    captureButton.setEnabled(!preparing && (capture.recording || capture.runs == 0));
    const auto caption = capture.recording ? "Finish capture" : "Start capture";
    setUiCaption(captureButton, caption);
    setUiTitle(captureButton, caption);
    review.setVisible(!capture.recording && capture.runs > 0);
    discard.setVisible(review.isVisible());
    review.setEnabled(!preparing && !capture.recording && !transportPlaying && capture.runs > 0);
    discard.setEnabled(!preparing && !capture.recording && capture.runs > 0);
    captureLabel.setText(capture.full ? tr("Capture limit reached") : capture.recording ? tr("Recording performance") :
                         capture.runs > 0 ? tr(transportPlaying ? "Stop playback to review" : "Capture ready") : juce::String{},
                         juce::dontSendNotification);
}

void ClipLauncherView::updatePlayback(std::vector<Session::LauncherTrackState> next)
{
    if (playback == next) return;
    playback = std::move(next);
    updatePlaybackControls();
    table.updateContent();
    table.repaint();
}

const Session::LauncherTrackState* ClipLauncherView::playbackFor(const juce::Uuid& track) const
{
    const auto it = std::find_if(playback.begin(), playback.end(), [&](const auto& item) { return item.track == track; });
    return it == playback.end() ? nullptr : &*it;
}

void ClipLauncherView::updatePlaybackControls()
{
    const auto playable = [&](const LauncherCell& item) {
        const auto* source = findLauncherSource(grid(), item);
        return source && launcherSourceAvailable(*source) &&
            std::any_of(project.tracks.begin(), project.tracks.end(), [&](const auto& track) {
                return track.id == item.track && launcherTrackAccepts(track, std::holds_alternative<MidiClip>(*source));
            });
    };
    const auto* currentCell = cell();
    const auto* currentScene = scene();
    playClip.setEnabled(currentCell && playable(*currentCell));
    playScene.setEnabled(currentScene && std::any_of(currentScene->cells.begin(), currentScene->cells.end(), playable));
    returnTrack.setEnabled(playbackFor(selectedTrack) != nullptr);
    returnAll.setEnabled(!playback.empty());
    returnAll.setVisible(!playback.empty());
    returnTrack.setVisible(!playback.empty());
}

Session::SceneQuantize ClipLauncherView::launchGrid() const
{
    return static_cast<Session::SceneQuantize>(std::clamp(quantize.getSelectedId() - 1, 0, 2));
}

void ClipLauncherView::runLaunch(std::optional<juce::Uuid> track)
{
    if (launch && scene()) setStatus(launch(selectedScene, track, launchGrid()));
}

void ClipLauncherView::runSceneEdit(Session::LauncherSceneEdit edit, juce::String name)
{
    if (scene() && editScene) setStatus(editScene(selectedScene, edit, std::move(name)));
}

void ClipLauncherView::runCellEdit(bool removeClip)
{
    if (cell() && editCell)
        setStatus(editCell(selectedScene, selectedTrack, cellName.getText(), mode.getSelectedId() == 1, removeClip));
}

const Track* ClipLauncherView::trackByRow(int row) const
{
    return juce::isPositiveAndBelow(row, static_cast<int>(trackRows.size()))
        ? &project.tracks[static_cast<size_t>(trackRows[static_cast<size_t>(row)])] : nullptr;
}

const LauncherScene* ClipLauncherView::sceneByColumn(int column) const
{
    const auto index = column - 2;
    return juce::isPositiveAndBelow(index, static_cast<int>(grid().scenes.size())) ? &grid().scenes[static_cast<size_t>(index)] : nullptr;
}

int ClipLauncherView::getNumRows() { return static_cast<int>(trackRows.size()); }

void ClipLauncherView::paintRowBackground(juce::Graphics& g, int row, int width, int height, bool)
{
    g.setColour(row % 2 == 0 ? background : panel);
    g.fillRect(0, 0, width, height);
}

void ClipLauncherView::paintCell(juce::Graphics& g, int row, int column, int width, int height, bool)
{
    const auto* track = trackByRow(row);
    if (column != trackColumn || !track) return;
    auto bounds = juce::Rectangle<int>(0, 0, width, height).reduced(8, 4);
    g.setColour(trackColour(*track));
    g.fillRoundedRectangle(bounds.removeFromLeft(3).toFloat(), 1.f);
    bounds.removeFromLeft(6);
    g.setColour(track->frozen ? secondary : text);
    g.setFont(juce::FontOptions(13.f));
    g.drawFittedText(track->name, bounds, juce::Justification::centredLeft, 1);
}

juce::Component* ClipLauncherView::refreshComponentForCell(int row, int column, bool, juce::Component* existing)
{
    const auto* track = trackByRow(row);
    const auto* current = sceneByColumn(column);
    if (!track || !current)
    {
        delete existing;
        return nullptr;
    }
    auto* button = static_cast<CellButton*>(existing);
    if (!button) button = new CellButton(*this);
    const auto* item = findLauncherCell(*current, track->id);
    const auto* media = item ? findLauncherSource(grid(), *item) : nullptr;
    const auto ready = media && launcherSourceAvailable(*media);
    const auto selected = selectedScene == current->id && selectedTrack == track->id;
    const auto* live = playbackFor(track->id);
    const auto playing = live && live->activeScene == current->id;
    const auto returning = playing && live->returning;
    const auto queued = live && (returning || live->queuedScene == current->id);
    auto caption = !media ? tr("Empty") : !ready ? trf("{0} (missing)", {item->name}) : item->name;
    if (ready && returning) caption = trf("Returning: {0}", {caption});
    else if (ready && playing && queued) caption = trf("Retrigger queued: {0}", {caption});
    else if (ready && queued) caption = trf("Queued: {0}", {caption});
    else if (ready && playing) caption = trf("Playing: {0}", {caption});
    const auto tooltip = media ? caption + " / " + (item->loop ? tr("Loop") : tr("One shot")) :
                         tr("Drop a matching timeline clip or use the selected clip.");
    button->setCell(current->id, track->id, caption, selected, !ready || track->frozen, playing, queued, tooltip);
    // Include coordinates as names can repeat. Rebind on table cell recycling.
    const auto title = juce::String(row + 1) + " " + track->name + ", " +
        juce::String(column - 1) + " " + current->name + ", " + caption +
        (selected ? ", " + tr("Selected") : juce::String{});
    if (button->getTitle() != title)
    {
        button->setTitle(title);
        if (auto* handler = button->getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
    }
    return button;
}
}
