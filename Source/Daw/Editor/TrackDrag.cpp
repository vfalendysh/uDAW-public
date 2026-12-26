#include "Editor.h"

namespace studio::app
{
void Editor::setMasterLanePosition(const juce::Uuid& before)
{
    if (masterBefore == before) return;
    masterBefore = before;
    ++editingViewRevision;
    refreshDirty();
    resized();
    if (masterSelected && masterIsInline())
    {
        const auto top = timeline.masterRowTop();
        scrollTimelineRowsIntoView(top, top + masterHeader.getHeight());
    }
}

void Editor::moveSelectedTrack(int direction)
{
    if (masterSelected)
    {
        if (session.hasRecording() || !appPreferences.allowMasterLaneMove) return;
        if (const auto before = timeline.masterMoveAnchor(direction))
            setMasterLanePosition(*before);
        return;
    }
    if (timeline.hasMultipleTracksSelected())
    {
        if (session.moveTracks(timeline.trackSelection(), direction))
        {
            midiEdited();
            if (timeline.selectedTrack >= 0) scrollTrackIntoView(timeline.selectedTrack);
        }
        return;
    }
    const auto source = timeline.selectedTrack;
    const auto target = source + direction;
    if (!session.moveTrack(source, target))
        return;
    timeline.select(timeline.selected, target);
    refreshDirty();
    fitTimeline();
    scrollTrackIntoView(target);
}

void Editor::dropClipsOnNewTracks(const Session::ClipTrackDrop& drop, uint64_t revision)
{
    Session::ClipTrackDropResult result;
    if (const auto error = session.dropClipsOnNewTracks(drop, revision, result); error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    clearAudition();
    midiEdited();
    const auto row = trackIndex(result.tracks.front());
    timeline.selectClipSets(result.audio, std::move(result.midi), row);
    if (row >= 0) scrollTrackIntoView(row);
    setStatus(result.insertsPending ? "Added the tracks. Some inserts need to be loaded in Track Settings." :
              drop.copy ? "Copied the clips to matching tracks." : "Moved the clips to matching tracks.");
}

void Editor::selectProjectTracks(bool instrumentsOnly)
{
    std::vector<juce::Uuid> selected;
    for (int row = 0; row < timeline.trackCount(); ++row)
        if (!timeline.trackHidden(row) && (!instrumentsOnly || timeline.isMidiTrack(row)))
            selected.push_back(timeline.trackId(row));
    if (selected.empty()) return;
    timeline.selectTracks(selected);
    timeline.grabKeyboardFocus();
    updateControls();
}

void Editor::updateTrackMarquee()
{
    const auto current = trackMarquee->cursor.y + viewport.getViewPositionY();
    const auto [top, bottom] = std::minmax(current, trackMarquee->anchor.y);
    std::vector<juce::Uuid> selected;
    for (int row = 0; row < timeline.trackCount(); ++row)
    {
        if (timeline.trackHidden(row)) continue;
        const auto y = timeline.trackTop(row);
        if (y <= bottom && y + timeline.trackHeight(row) > top) selected.push_back(timeline.trackId(row));
    }
    if (!selected.empty() && selected != timeline.trackSelection()) timeline.selectTracks(selected);
    repaint(headers.getBounds());
}

void Editor::scrollTrackMarquee()
{
    if (!trackMarquee) return;
    if (session.hasRecording() || !juce::Desktop::getInstance().getMainMouseSource().isDragging())
    {
        trackMarquee.reset();
        repaint(headers.getBounds());
        return;
    }
    const auto y = trackMarquee->cursor.y;
    const auto top = viewport.getViewPositionY();
    const auto delta = y < 20 ? -14 : y >= headers.getHeight() - 20 ? 14 : 0;
    if (delta == 0) return;
    viewport.setViewPosition(viewport.getViewPositionX(), top + delta);
    if (viewport.getViewPositionY() != top) updateTrackMarquee();
}

juce::Rectangle<int> Editor::laneDropArea() const
{
    return headers.getBounds().withRight(viewport.getRight()).withHeight(viewport.getViewHeight());
}

std::optional<Editor::TrackLaneDrop> Editor::trackLaneDrop(const TrackLaneDrag& drag) const
{
    if (!laneDropArea().contains(drag.pointer) || projectOpenJob || session.hasRecording() ||
        drag.revision != session.revision()) return {};
    const auto isMaster = drag.track.isNull() && !drag.movingFolder;
    const auto source = isMaster ? -1 : trackIndex(drag.track);
    if (!drag.movingFolder && (isMaster ? !appPreferences.allowMasterLaneMove : source < 0)) return {};

    const auto y = drag.pointer.y - headers.getY() + viewport.getViewPositionY();
    if (!isMaster && !drag.movingFolder)
        for (const auto& placement : timeline.folderLayout())
            if (y >= placement.y && y < placement.y + placement.height)
            {
                const auto& folder = timeline.folders()[placement.index];
                const auto edge = std::min(8, placement.height / 4);
                if (y >= placement.y + edge && y < placement.y + placement.height - edge)
                {
                    if (folder.contains(drag.track)) return {};
                    TrackLaneDrop drop{placement.y};
                    drop.folder = folder.id;
                    return drop;
                }
                if (y < placement.y + edge)
                {
                    TrackLaneDrop drop{placement.y};
                    drop.beforeTopLevel = folder.id;
                    return drop;
                }
            }

    const auto* owner = timeline.folderAt(source);
    auto lanes = timeline.laneOrderRows(drag.movingFolder ? -1 : source);
    if (lanes.empty()) return {};
    const auto insideOwner = owner && y >= lanes.front().top && y < lanes.back().bottom;
    if (!isMaster && (drag.movingFolder || (!insideOwner && !timeline.folderLayout().empty())))
    {
        const auto roots = timeline.laneOrderRows(-1);
        const auto destination = std::find_if(roots.begin(), roots.end(), [&](const auto& lane) {
            const auto middle = lane.track < 0 ? lane.top + 4 : lane.top + (lane.bottom - lane.top) / 2;
            return y < middle;
        });
        if (destination != roots.end() && destination->id == drag.track) return {};
        TrackLaneDrop drop{destination == roots.end() ? roots.back().bottom : destination->top};
        drop.beforeTopLevel = destination == roots.end() ? juce::Uuid::null() : destination->id;
        return drop;
    }
    const auto slot = std::find_if(lanes.begin(), lanes.end(), [y](const auto& lane) {
        return y < lane.top + (lane.bottom - lane.top) / 2;
    });
    TrackLaneDrop drop{slot == lanes.end() ? lanes.back().bottom : slot->top};
    if (isMaster)
    {
        drop.beforeMaster = slot == lanes.end() ? juce::Uuid::null() : slot->id;
        return *drop.beforeMaster == timeline.masterRowAnchor() ? std::nullopt : std::optional{drop};
    }

    const auto from = std::find_if(lanes.begin(), lanes.end(), [source](const auto& lane) { return lane.track == source; });
    if (from == lanes.end() || slot == from || slot == std::next(from)) return {};
    const auto isTrack = [](const auto& lane) { return lane.track >= 0; };
    drop.changesTrackOrder = std::count_if(lanes.begin(), from, isTrack) !=
        std::count_if(lanes.begin(), slot, isTrack) - (slot > from ? 1 : 0);
    const auto last = std::find_if(lanes.rbegin(), lanes.rend(), isTrack)->track;
    const auto position = slot - lanes.begin() - (slot > from ? 1 : 0);
    const auto moved = *from;
    lanes.erase(from);
    const auto placed = lanes.insert(lanes.begin() + position, moved);
    if (drop.changesTrackOrder)
    {
        const auto nextTrack = std::find_if(std::next(placed), lanes.end(), isTrack);
        if (nextTrack != lanes.end()) drop.beforeTrack = nextTrack->id;
        else if (last + 1 < timeline.trackCount()) drop.beforeTrack = timeline.trackId(last + 1);
        if (!session.canMoveTrackBlock({drag.track}, drop.beforeTrack)) return {};
    }
    const auto master = std::find_if(lanes.begin(), lanes.end(), [](const auto& lane) { return lane.id.isNull(); });
    if (master != lanes.end())
        drop.beforeMaster = std::next(master) == lanes.end() ? juce::Uuid::null() : std::next(master)->id;
    return drop;
}

namespace
{
// Take one lightweight image at drag start. The pointer can then move without
// repainting controls into a new image or changing the project on each move.
juce::Image makeLanePreview(juce::Component& source, juce::Rectangle<int> badge,
                            const juce::String& title, juce::Colour tint)
{
    constexpr int pad = leftPanelPadding;
    constexpr int side = trackLaneBadgeSize;
    juce::Label label;
    styleChannelTitle(label);
    const auto font = label.getFont();
    const int width = std::clamp(juce::GlyphArrangement::getStringWidthInt(font, title) + 3 * pad + side,
                                 140, std::max(140, source.getWidth()));
    juce::Image image(juce::Image::ARGB, width, side + 2 * pad, true);
    juce::Graphics g(image);
    const auto face = image.getBounds().toFloat().reduced(1.0f);
    g.setColour(panel.interpolatedWith(tint, 0.16f));
    g.fillRoundedRectangle(face, 6.0f);
    g.setColour(accent);
    g.drawRoundedRectangle(face, 6.0f, 2.0f);
    auto row = image.getBounds().reduced(pad);
    auto icon = row.removeFromLeft(side);
    if (badge.getWidth() > 1)
        g.drawImage(source.createComponentSnapshot(badge), icon.toFloat());
    else
    {
        g.setColour(tint);
        g.fillRoundedRectangle(icon.toFloat(), 5.0f);
    }
    g.setFont(font);
    g.setColour(text);
    g.drawText(title, row.withTrimmedLeft(pad), juce::Justification::centredLeft, true);
    return image;
}
}

void Editor::paintTrackLaneDrag(juce::Graphics& g) const
{
    const auto& drag = *trackLaneDrag;
    const auto area = laneDropArea();
    const juce::Graphics::ScopedSaveState clip(g);
    if (area.isEmpty() || !g.reduceClipRegion(area)) return;
    const auto folderBounds = [&](const juce::Uuid& id) {
        for (const auto& header : folderHeaders)
            if (header->isVisible() && header->folderId == id)
                return getLocalArea(header.get(), header->getLocalBounds());
        return juce::Rectangle<int>{};
    };
    const auto offset = headers.getY() - viewport.getViewPositionY();
    auto source = drag.movingFolder ? folderBounds(drag.track) :
        drag.track.isNull() ? getLocalArea(&masterHeader, masterHeader.getLocalBounds()) :
        timeline.trackFamilyBounds(trackIndex(drag.track)).translated(headers.getX(), offset);
    if (!source.isEmpty())
    {
        g.setColour(background.withAlpha(0.52f));
        g.fillRect(source.withLeft(area.getX()).withRight(area.getRight()));
    }
    if (!area.contains(drag.pointer)) return;

    int anchor = drag.pointer.y;
    int top = anchor, bottom = anchor;
    if (drag.drop && drag.drop->folder)
    {
        const auto target = folderBounds(*drag.drop->folder);
        if (!target.isEmpty())
        {
            const auto frame = target.toFloat().reduced(0.5f);
            g.setColour(accent.withAlpha(0.30f));
            g.fillRoundedRectangle(frame, 4.0f);
            g.setColour(accent);
            g.drawRoundedRectangle(frame, 4.0f, 1.0f);
            top = target.getY();
            bottom = target.getBottom();
        }
    }
    else if (drag.drop && area.getHeight() >= 4)
    {
        const auto y = juce::jlimit(area.getY() + 2, area.getBottom() - 2, offset + drag.drop->y);
        const float x = static_cast<float>(area.getX()), end = static_cast<float>(area.getRight());
        const float mid = static_cast<float>(y);
        g.setColour(background);
        g.fillRect(area.getX(), y - 3, area.getWidth(), 6);
        g.setColour(accent);
        g.fillRect(area.getX(), y - 2, area.getWidth(), 4);
        juce::Path ends;
        ends.addTriangle(x, mid - 8, x + 12, mid, x, mid + 8);
        ends.addTriangle(end, mid - 8, end - 12, mid, end, mid + 8);
        g.fillPath(ends);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
    }

    if (!drag.preview.isValid()) return;
    const int width = drag.preview.getWidth(), height = drag.preview.getHeight();
    const int x = std::clamp(drag.pointer.x + leftPanelPadding, area.getX(), std::max(area.getX(), area.getRight() - width));
    int y = anchor + leftPanelPadding;
    if (y < bottom && y + height > top)
        y = top - leftPanelPadding - height;
    if (y < area.getY()) y = bottom + leftPanelPadding;
    if (y + height > area.getBottom()) y = top - leftPanelPadding - height;
    y = std::clamp(y, area.getY(), std::max(area.getY(), area.getBottom() - height));
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.fillRoundedRectangle(static_cast<float>(x), static_cast<float>(y + 3),
                           static_cast<float>(width), static_cast<float>(height), 6.0f);
    g.setOpacity(drag.drop ? 0.96f : 0.65f);
    g.drawImageAt(drag.preview, x, y);
}

void Editor::dragTrackLane(int index, const juce::MouseEvent& event, bool finished)
{
    const auto pointer = event.getEventRelativeTo(this).getPosition();
    if (!trackLaneDrag && !finished && !projectOpenJob && !session.hasRecording())
    {
        const auto project = session.arrangement();
        if (index < 0 ? appPreferences.allowMasterLaneMove :
            juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size())) &&
            project.tracks[static_cast<size_t>(index)].editLock == EditLock::none)
        {
            const auto track = index < 0 ? juce::Uuid::null() : project.tracks[static_cast<size_t>(index)].id;
            auto& header = index < 0 ? masterHeader : *trackHeaders[static_cast<size_t>(index)];
            auto preview = makeLanePreview(header, header.trackIconBounds(),
                                           index < 0 ? tr("Master") : header.getTitle(), header.childLaneTint());
            trackLaneDrag = TrackLaneDrag{track, project.revision, pointer, {}, false, std::move(preview)};
        }
    }
    updateTrackLaneDrag(pointer, finished);
}

void Editor::dragFolderLane(const juce::Uuid& folder, const juce::MouseEvent& event, bool finished)
{
    const auto pointer = event.getEventRelativeTo(this).getPosition();
    if (!trackLaneDrag && !finished && !projectOpenJob && !session.hasRecording())
        for (const auto& header : folderHeaders)
            if (header->isVisible() && header->folderId == folder)
            {
                auto preview = makeLanePreview(*header, header->badgeBounds(), header->getButtonText(), accent);
                trackLaneDrag = TrackLaneDrag{folder, session.revision(), pointer, {}, true, std::move(preview)};
                break;
            }
    updateTrackLaneDrag(pointer, finished);
}

void Editor::updateTrackLaneDrag(juce::Point<int> pointer, bool finished)
{
    if (!trackLaneDrag) return;
    trackLaneDrag->pointer = pointer;
    trackLaneDrag->drop = trackLaneDrop(*trackLaneDrag);
    repaint(laneDropArea());
    if (!finished) return;

    const auto drag = std::exchange(trackLaneDrag, std::nullopt);
    if (!drag->drop) return;
    const auto& drop = *drag->drop;
    if (drop.folder)
    {
        moveTrackToFolder(drag->track, drop.folder);
        return;
    }
    if (drop.beforeTopLevel)
    {
        moveTopLevelLane(drag->track, drag->movingFolder, *drop.beforeTopLevel);
        return;
    }
    if (drop.changesTrackOrder && !session.moveTrackBlock({drag->track}, drop.beforeTrack)) return;
    if (drop.beforeMaster) setMasterLanePosition(*drop.beforeMaster);
    if (drop.changesTrackOrder)
    {
        clearAudition();
        midiEdited();
        const auto row = trackIndex(drag->track);
        if (row >= 0)
        {
            selectTrack(row);
            scrollTrackIntoView(row);
        }
    }
}

void Editor::moveTopLevelLane(const juce::Uuid& id, bool folder, const juce::Uuid& before)
{
    if (id == before) return;
    auto roots = timeline.laneOrderRows(-1);
    std::erase_if(roots, [&](const auto& lane) { return lane.id == id; });
    auto at = std::find_if(roots.begin(), roots.end(), [&](const auto& lane) { return lane.id == before; });
    if (!before.isNull() && at == roots.end()) return;
    const auto nextTrack = std::find_if(at, roots.end(), [](const auto& lane) { return lane.track >= 0; });
    auto folders = timeline.folders();
    if (!folder)
    {
        const auto source = trackIndex(id);
        if (source < 0) return;
        const auto next = nextTrack == roots.end() ? std::nullopt : std::optional{nextTrack->id};
        const auto currentFolder = timeline.folderAt(source);
        const auto oldNext = std::find_if(roots.begin(), roots.end(), [&](const auto& lane) {
            return lane.track >= 0 && lane.track > source;
        });
        if (oldNext != nextTrack && !session.moveTrackBlock({id}, next)) return;
        if (currentFolder)
            for (auto& entry : folders)
                if (entry.id == currentFolder->id) std::erase(entry.members, id);
    }
    roots.insert(at, {folder ? -1 : 0, 0, 0, id});
    std::vector<TrackFolder> ordered;
    auto anchor = juce::Uuid::null();
    for (auto lane = roots.rbegin(); lane != roots.rend(); ++lane)
    {
        if (lane->track >= 0) anchor = lane->id;
        else if (auto entry = std::find_if(folders.begin(), folders.end(), [&](const auto& item) { return item.id == lane->id; });
                 entry != folders.end())
        {
            entry->beforeTrack = anchor;
            ordered.push_back(std::move(*entry));
        }
    }
    std::reverse(ordered.begin(), ordered.end());
    if (ordered != timeline.folders())
    {
        ++editingViewRevision;
        applyTrackFolders(std::move(ordered));
        refreshDirty();
    }
    else if (!folder) midiEdited();
    if (!folder)
        if (const auto row = trackIndex(id); row >= 0)
        {
            selectTrack(row);
            scrollTrackIntoView(row);
        }
}

void Editor::scrollTrackLaneDrag()
{
    if (!trackLaneDrag) return;
    if (session.hasRecording() || projectOpenJob || trackLaneDrag->revision != session.revision() ||
        !juce::Desktop::getInstance().getMainMouseSource().isDragging())
    {
        trackLaneDrag.reset();
        repaint(laneDropArea());
        return;
    }
    const auto area = laneDropArea();
    if (!area.contains(trackLaneDrag->pointer)) return;
    const auto y = trackLaneDrag->pointer.y;
    const auto delta = y < area.getY() + 20 ? -14 : y >= area.getBottom() - 20 ? 14 : 0;
    if (delta == 0) return;
    const auto before = viewport.getViewPositionY();
    viewport.setViewPosition(viewport.getViewPositionX(), before + delta);
    if (viewport.getViewPositionY() == before) return;
    trackLaneDrag->drop = trackLaneDrop(*trackLaneDrag);
    repaint(area);
}
}
