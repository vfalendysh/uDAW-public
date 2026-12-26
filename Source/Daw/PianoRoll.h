#pragma once

#include "TimelineControls.h"
#include "ContextMenu.h"
#include "DrumDesign.h"
#include "MidiNoteEdits.h"
#include <set>

namespace studio
{
class PianoRoll final : public juce::Component, public juce::TooltipClient
{
public:
    static constexpr int height = 220, minimumHeight = 112, maximumHeight = 720;

    PianoRoll()
    {
        setOpaque(true);
        setWantsKeyboardFocus(true);
        title.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        title.setColour(juce::Label::textColourId, text);
        title.setBorderSize(juce::BorderSize<int>(0));
        title.setTitle("Pattern name");
        names.addAndMakeVisible(title);
        setNoteDivision(16);
        snap.onClick = [this] { chooseNoteDivision(); };
        for (auto* button : {&snap, &quantize, &noteTools, &remove})
        {
            button->setWantsKeyboardFocus(false);
            names.addAndMakeVisible(*button);
        }
        quantize.onClick = [this] {
            quantizeMidiNotes(pattern, selected, step, 1.0, MidiQuantize::starts);
            commit();
        };
        noteTools.onClick = [this] { showNoteTools(); };
        remove.onClick = [this] { deleteSelection(); };
        close.onClick = [this] { if (closing) closing(); };
        names.addAndMakeVisible(close);
        velocityLabel.setColour(juce::Label::textColourId, secondary);
        setUiCaption(velocityLabel, "Velocity");
        velocityLabel.setFont(juce::FontOptions(12.0f));
        velocityLabel.setBorderSize(juce::BorderSize<int>(0));
        names.addAndMakeVisible(velocityLabel);
        velocity.setTitle("Selected note velocity");
        velocity.setSliderStyle(juce::Slider::LinearHorizontal);
        velocity.setLookAndFeel(&faderLook);
        velocity.setRange(1, 127, 1);
        velocity.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        velocity.onDragStart = [this] { adjustingVelocity = true; };
        velocity.onDragEnd = [this] { adjustingVelocity = false; commit(); };
        velocity.onValueChange = [this] {
            if (!hasSelection())
                return;
            for (auto index : selected)
                pattern.notes[static_cast<size_t>(index)].velocity = juce::roundToInt(velocity.getValue());
            repaint();
            if (!adjustingVelocity) commit();
        };
        velocity.setPopupDisplayEnabled(true, true, nullptr);
        names.addAndMakeVisible(velocity);
        setUiCaption(noteLengthHint, "Drag a note grip to change length.");
        noteLengthHint.setFont(juce::FontOptions(12.f));
        noteLengthHint.setColour(juce::Label::textColourId, secondary);
        noteLengthHint.setBorderSize({});
        noteLengthHint.setInterceptsMouseClicks(false, false);
        names.addChildComponent(noteLengthHint);
        names.addAndMakeVisible(drumView);
        names.addChildComponent(drumTools);
        drumView.onClick = [this] { setDrumView(!isDrums); };
        drumTools.onClick = [this] { showDrumTools(); };
        pitches.setTitle("MIDI note names");
        pitches.setViewedComponent(&keys, false);
        pitches.setScrollBarsShown(true, false);
        pitches.setScrollBarPosition(false, true);
        pitches.changed = [this](juce::Rectangle<int>) { repaint(); };
        names.addAndMakeVisible(pitches);
        setUiTooltip(grip, "Drag to resize the piano roll");
        grip.begin = [this] { startingHeight = getHeight(); };
        grip.resize = [this](int delta) { if (resizeHeight) resizeHeight(startingHeight + delta); };
        names.addAndMakeVisible(grip);
    }

    ~PianoRoll() override { velocity.setLookAndFeel(nullptr); }

    juce::Component& noteNames() { return names; }

    void showKeyboardMenu(juce::Point<int> position, bool fromSidebar)
    {
        showContextMenu(position, !active.isNull(), fromSidebar);
    }

    void setTrackAttachment(juce::Colour tint, bool hasFollowingLane)
    {
        if (trackTint == tint && attachmentContinues == hasFollowingLane) return;
        trackTint = tint;
        attachmentContinues = hasFollowingLane;
        names.repaint();
        keys.repaint();
        repaint();
    }
    void setSmallTrackIcon(bool enabled)
    {
        if (std::exchange(smallTrackIcon, enabled) == enabled) return;
        names.resized();
        names.repaint();
    }

    int pitchScroll() const { return pitches.getViewPositionY(); }
    int noteDivision() const { return juce::roundToInt(4.0 / step); }
    bool isDrumGrid() const { return isDrums; }
    int noteChannel() const { return isDrums || hasDrumKit ? 10 : 1; }

    void restoreView(int division, int scroll, std::optional<bool> drumGrid)
    {
        if (std::find(noteDivisions.begin(), noteDivisions.end(), division) != noteDivisions.end())
            setNoteDivision(division);
        if (drumGrid && isVisible() && *drumGrid != isDrums) setDrumView(*drumGrid);
        if (scroll >= 0)
            pitches.setViewPosition(0, scroll);
    }

    void showEditor(bool show)
    {
        if (!show)
        {
            keys.release();
            ownerTrack = juce::Uuid::null();
            active = juce::Uuid::null();
            selected.clear();
            boxAnchor.reset();
            box = {};
            dragNotes.clear();
            dragging = dirty = adjustingVelocity = false;
        }
        names.setVisible(show);
        setVisible(show);
    }

    void update(const Track& track, std::vector<MidiClip> trackClips, const std::optional<juce::Uuid>& selectedClip,
                bool editable, double resizeLimit)
    {
        const bool differentTrack = track.id != ownerTrack;
        const bool kitChanged = hasDrumKit != track.drumKit;
        const bool drumSourcesChanged = isDrums &&
            !std::equal(clips.begin(), clips.end(), trackClips.begin(), trackClips.end(),
                        [](const auto& a, const auto& b) { return a.pattern == b.pattern; });
        if (differentTrack || kitChanged || !editable) keys.release();
        ownerTrack = track.id;
        clips = std::move(trackClips);
        const auto clip = std::find_if(clips.begin(), clips.end(), [&](const MidiClip& candidate) {
            return selectedClip && candidate.id == *selectedClip;
        });
        const auto clipId = clip == clips.end() ? juce::Uuid::null() : clip->id;
        const bool different = clipId != active;
        active = clipId;
        hasDrumKit = track.drumKit;
        scaleLock = track.midiScaleLock;
        drumTools.setVisible(hasDrumKit || isDrums);
        drumTools.setEnabled(editable);
        title.setText(track.name, juce::dontSendNotification);
        title.setTooltip(clip == clips.end() ? track.name : track.name + " - " + clip->name);
        canEdit = editable;
        noteResizeLimit = resizeLimit;
        noteLengthHint.setVisible(canEdit && !active.isNull() && !noteLengthHint.getBounds().isEmpty());
        snap.setEnabled(editable);
        quantize.setEnabled(editable && clip != clips.end());
        noteTools.setEnabled(editable && clip != clips.end());
        const auto newSource = clip == clips.end() ? nullptr : clip->pattern;
        if (different || source != newSource)
        {
            if (different || !newSource || *newSource != pattern)
            {
                selected.clear();
                dragging = dirty = false;
            }
            source = newSource;
            pattern = source ? *source : MidiPattern{};
        }
        const auto previousStart = std::exchange(clipStart, clip == clips.end() ? 0 : clip->beat);
        clipEnd = clip == clips.end() ? 0 : clip->end();
        if (different)
        {
            noteInsertionBeat = 0;
            noteInsertionCycle = clipStart;
            boxAnchor.reset();
            box = {};
        }
        else
            noteInsertionCycle += clipStart - previousStart;
        if (differentTrack || (kitChanged && hasDrumKit))
            setDrumView(hasDrumKit);
        else if (drumSourcesChanged)
            updateDrumRows();
        syncSelection();
        keys.repaint();
        repaint();
    }

    void setTimeline(TempoMap tempo, double scale)
    {
        timing.update(tempo);
        pixelsPerSecond = scale;
        repaint();
    }

    int xAtBeat(double beat) const { return juce::roundToInt(timing.map().timeAtQuarter(beat) * pixelsPerSecond); }

    void paint(juce::Graphics& g) override
    {
        const auto visible = g.getClipBounds();
        const auto fill = trackLaneBodyColour(trackTint);
        const auto dark = fill.darker(0.16f);
        g.fillAll(dark);
        drawPitchRows(g, visible, dark, fill);
        for (const auto& clip : clips)
            if (clip.id != active)
                paintPattern(g, clip, *clip.pattern, false);
        if (const auto selectedClip = std::find_if(clips.begin(), clips.end(), [&](const MidiClip& clip) {
                return clip.id == active;
            }); selectedClip != clips.end())
            paintPattern(g, *selectedClip, pattern, true);
        drawBeatGrid(g, timing.map(), pixelsPerSecond, 0, getHeight(), false);
        if (isDrums && clips.empty() && canEdit)
        {
            g.setColour(secondary);
            g.setFont(juce::FontOptions(13.0f));
            g.drawText(tr("Double-click to create a drum pattern"), visible.getX() + 12, 5,
                       std::max(0, visible.getWidth() - 24), 24, juce::Justification::centredLeft);
        }
        g.setColour(trackLaneBorderColour(trackTint));
        g.drawHorizontalLine(0, 0, static_cast<float>(getWidth()));
        g.drawHorizontalLine(getHeight() - 1, 0, static_cast<float>(getWidth()));
        if (!box.isEmpty())
        {
            g.setColour(accent.withAlpha(0.18f));
            g.fillRect(box);
            g.setColour(accent);
            g.drawRect(box);
        }
    }

    void drawPitchRows(juce::Graphics& g, juce::Rectangle<int> visible, juce::Colour dark, juce::Colour light) const
    {
        for (int row = rowAt(visible.getY() + pitches.getViewPositionY());
             row <= rowAt(visible.getBottom() + pitches.getViewPositionY()); ++row)
        {
            g.setColour((isDrums ? row % 2 != 0 : blackKey(keyForRow(row))) ? dark : light);
            g.fillRect(visible.getX(), row * rowHeight() - pitches.getViewPositionY(), visible.getWidth(), rowHeight() - 1);
        }
        if (isDrums) return;
        const auto map = timing.map();
        for (size_t i = 0; i < map.changes.size(); ++i)
        {
            const auto& change = map.changes[i];
            const auto section = map.quarterAtBar(change.bar);
            const auto signature = map.keyAtQuarter(section);
            if (signature.root < 0) continue;
            const auto left = std::max(visible.getX(), xAtBeat(section));
            const auto right = i + 1 < map.changes.size() ?
                std::min(visible.getRight(), xAtBeat(map.quarterAtBar(map.changes[i + 1].bar))) : visible.getRight();
            if (left >= right) continue;
            for (int note = keyAt(visible.getBottom()); note <= keyAt(visible.getY()); ++note)
                if (signature.contains(note))
                {
                    g.setColour(accent.withAlpha(note % 12 == signature.root ? 0.26f : 0.12f));
                    g.fillRect(left, noteY(note), right - left, keyHeight - 1);
                }
        }
    }

    void paintPattern(juce::Graphics& g, const MidiClip& clip, const MidiPattern& notes, bool focused) const
    {
        const auto clipFinish = focused && dragging && resizing
            ? std::max(clip.end(), clip.beat + notes.beats) : clip.end();
        const auto leftEdge = xAtBeat(clip.beat), rightEdge = xAtBeat(clipFinish);
        const auto area = juce::Rectangle<int>(leftEdge, 0, rightEdge - leftEdge, getHeight());
        const juce::Graphics::ScopedSaveState saved(g);
        if (!g.reduceClipRegion(area))
            return;
        const auto drawn = g.getClipBounds();
        const auto surface = trackLaneHeaderColour(trackTint);
        drawPitchRows(g, drawn, trackLaneBodyColour(trackTint), focused ? surface.brighter(0.12f) : surface.darker(0.03f));
        const auto first = repeatAt(beatAt(drawn.getX()), clip.beat, clipFinish, notes.beats);
        const auto last = repeatAt(beatAt(drawn.getRight()), clip.beat, clipFinish, notes.beats);
        const auto beatWidth = 60 / timing.map().atQuarter(beatAt(drawn.getX())).bpm * pixelsPerSecond;
        const auto stride = std::max(1, static_cast<int>(std::ceil(2.0 / (notes.beats * beatWidth))));
        for (auto cycle = first; cycle <= last; cycle += stride)
        {
            const auto start = clip.beat + cycle * notes.beats;
            if (start >= clipFinish)
                break;
            const auto end = std::min(clipFinish, start + notes.beats);
            const auto left = std::max(0.0, beatAt(drawn.getX()) - start);
            const auto right = std::min(end - start, beatAt(drawn.getRight()) - start + step);
            if (step * beatWidth >= 5.0)
            {
                g.setColour(grid.withAlpha(0.52f));
                for (auto slot = std::floor(left / step) * step; slot < right; slot += step)
                    g.drawVerticalLine(xAtBeat(start + slot), 0.0f, static_cast<float>(getHeight()));
            }
            for (int i = 0; i < static_cast<int>(notes.notes.size()); ++i)
            {
                const auto& note = notes.notes[static_cast<size_t>(i)];
                const auto bounds = noteBounds(note, start, clipFinish);
                if (!drawn.intersects(bounds))
                    continue;
                const auto tint = clip.muted ? secondary : accent;
                g.setColour(focused && selected.contains(i) ? tint.brighter(0.60f)
                    : tint.interpolatedWith(panel, (127 - note.velocity) / 175.0f).withAlpha(focused ? 1.0f : 0.78f));
                g.fillRoundedRectangle(bounds.toFloat(), 2.0f);
                if (canEdit && !preventsEdit(clip.editLock, false))
                    paintNoteGrip(g, noteGripBounds(bounds), focused && selected.contains(i));
            }
        }
        g.setColour(focused ? accent.withAlpha(0.45f) : grid.brighter(0.30f));
        g.drawVerticalLine(leftEdge, 0.0f, static_cast<float>(getHeight()));
        g.drawVerticalLine(rightEdge - 1, 0.0f, static_cast<float>(getHeight()));
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto popup = e.mods.isPopupMenu();
        const auto target = clipAt(e.x);
        if (!canEdit || !target || (*target != active && (!chooseClip || !chooseClip(*target))))
        {
            if (popup) showContextMenu(e.getScreenPosition(), false);
            return;
        }
        grabKeyboardFocus();
        const auto beat = beatAt(static_cast<double>(e.x) + 0.5);
        const auto cycleStart = clipStart + repeatAt(beat, clipStart, clipEnd, pattern.beats) * pattern.beats;
        noteInsertionCycle = cycleStart;
        noteInsertionBeat = std::max(0.0, std::floor((beat - cycleStart) / step) * step);
        if (e.mods.isShiftDown() && e.mods.isLeftButtonDown())
        {
            boxAnchor = e.getPosition();
            selected.clear();
            syncSelection();
            repaint();
            return;
        }
        auto hit = noteAt(pattern, cycleStart, clipEnd, e.getPosition());
        if (popup)
        {
            if (hit >= 0 && !selected.contains(hit)) selected = {hit};
            syncSelection();
            repaint();
            showContextMenu(e.getScreenPosition(), true);
            return;
        }
        if (!e.mods.isLeftButtonDown())
            return;
        if (e.mods.isCtrlDown())
        {
            if (hit >= 0 && !selected.erase(hit)) selected.insert(hit);
            syncSelection();
            repaint();
            return;
        }
        const auto adding = hit < 0;
        if (adding)
        {
            if (e.y + pitches.getViewPositionY() >= rowCount() * rowHeight()) return;
            hit = appendNote(keyAt(e.y));
            if (hit < 0) return;
        }
        if (!selected.contains(hit)) selected = {hit};
        const auto& original = pattern.notes[static_cast<size_t>(hit)];
        resizing = !adding && noteGripBounds(noteBounds(original, cycleStart, clipEnd)).contains(e.getPosition());
        dragPatternBeats = pattern.beats;
        dragNotes.clear();
        for (auto index : selected) dragNotes.emplace_back(index, pattern.notes[static_cast<size_t>(index)]);
        dirty = adding;
        dragging = true;
        syncSelection();
        repaint();
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (canEdit && e.mods.isLeftButtonDown() && !e.mods.isShiftDown() && !e.mods.isCtrlDown() && !clipAt(e.x) && createClip)
            createClip(beatAt(e.x + 0.5));
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!canEdit) return;
        if (boxAnchor)
        {
            selectBox(e.getPosition());
            return;
        }
        if (!dragging || dragNotes.empty()) return;
        auto delta = std::round((beatAt(e.position.x) - beatAt(e.mouseDownPosition.x)) / step) * step;
        auto rowDelta = juce::roundToInt(e.getDistanceFromDragStartY() / static_cast<double>(rowHeight()));
        const auto endLimit = resizing ? std::max(dragPatternBeats, noteResizeLimit) : dragPatternBeats;
        double earliest = -dragPatternBeats, latest = endLimit;
        int firstRow = -(rowCount() - 1), lastRow = rowCount() - 1;
        for (const auto& item : dragNotes)
        {
            const auto& note = item.second;
            earliest = std::max(earliest, resizing ? MidiPattern::minimumLength - note.length : -note.beat);
            latest = std::min(latest, std::max(0.0, endLimit - note.beat - note.length));
            const auto row = rowForKey(note.key);
            firstRow = std::max(firstRow, -row);
            lastRow = std::min(lastRow, rowCount() - 1 - row);
        }
        delta = std::clamp(delta, earliest, latest);
        rowDelta = std::clamp(rowDelta, firstRow, lastRow);
        pattern.beats = dragPatternBeats;
        for (const auto& [index, original] : dragNotes)
        {
            auto note = original;
            if (resizing)
            {
                note.length += delta;
                pattern.beats = std::max(pattern.beats, std::min(endLimit, note.beat + note.length));
            }
            else
            {
                note.beat += delta;
                if (delta != 0 || rowDelta != 0)
                    note.key = pitchForEdit(keyForRow(rowForKey(original.key) + rowDelta), note.beat);
            }
            pattern.notes[static_cast<size_t>(index)] = note;
        }
        dirty |= delta != 0 || (!resizing && rowDelta != 0);
        repaint();
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (boxAnchor)
        {
            if (e.mouseWasDraggedSinceMouseDown()) selectBox(e.getPosition());
            boxAnchor.reset();
            box = {};
            repaint();
            return;
        }
        dragging = resizing = false;
        dragNotes.clear();
        if (std::exchange(dirty, false) && canEdit)
            commit();
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (e.mods.isCtrlDown() || e.mods.isShiftDown() || wheel.deltaX != 0.0f)
            juce::Component::mouseWheelMove(e, wheel);
        else if (!dragging)
            pitches.setViewPosition(0, pitches.getViewPositionY() - juce::roundToInt(wheel.deltaY * 180));
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey && closing)
        {
            closing();
            return true;
        }
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        {
            deleteSelection();
            return true;
        }
        if (!canEdit || active.isNull()) return false;
        constexpr int ctrl = juce::ModifierKeys::ctrlModifier;
        if (key == juce::KeyPress('A', ctrl, 0))
        {
            selectAllNotes();
            return true;
        }
        if (key == juce::KeyPress('C', ctrl, 0) || key == juce::KeyPress('X', ctrl, 0))
        {
            copyNotes();
            if (key == juce::KeyPress('X', ctrl, 0)) deleteSelection();
            return true;
        }
        if (key == juce::KeyPress('V', ctrl, 0))
        {
            pasteNotes();
            return true;
        }
        return false;
    }

    juce::MouseCursor getMouseCursor() override
    {
        return (dragging && resizing) || noteGripAt(getMouseXYRelative())
            ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor;
    }

    juce::String getTooltip() override { return tooltipAt(getMouseXYRelative()); }

    juce::String tooltipAt(juce::Point<int> point) const
    {
        return noteGripAt(point) ? tr("Drag to change note length") : juce::String{};
    }

    std::function<bool(const juce::Uuid&, const std::shared_ptr<const MidiPattern>&, MidiPattern)> edited;
    std::function<void(const juce::Uuid&)> eventListRequested;
    std::function<void(const juce::Uuid&, const std::set<int>&, double)> transformRequested;
    std::function<void(const juce::String&)> status;
    std::function<void(int, bool)> preview;
    std::function<void()> closing;
    std::function<bool(const juce::Uuid&)> canCleanTrack;
    std::function<void(const juce::Uuid&)> cleanTrack;
    std::function<bool(const juce::Uuid&)> chooseClip;
    std::function<void(double)> createClip;
    std::function<void(int)> resizeHeight;
    std::function<void(const juce::Uuid&)> openPads, generateDrums;
    std::function<void(const juce::Uuid&, const juce::Uuid&)> editDrumSteps, editDrummerRegion;

private:
    static constexpr int velocityGap = 6, velocityHeight = 18;
    static constexpr int keyHeight = 18, noteNamesWidth = 86;
    static constexpr std::array noteDivisions {4, 8, 16, 32};
    enum MenuCommand
    {
        cutNotes = 200, copySelectedNotes, pasteCopiedNotes, deleteNotes, selectNotes, switchGrid, closeEditor,
        noteDivisionBase = 300, drumPads = 400, drummer, editRegion, drumSteps, cleanMidi
    };

    static juce::String divisionLabel(int division) { return "1/" + juce::String(division); }

    void setNoteDivision(int division)
    {
        step = 4.0 / division;
        const auto gridHint = tr("Choose the MIDI note grid division") + " (" + divisionLabel(division) + ")";
        snap.setTooltip(gridHint);
        snap.setDescription(gridHint);
        repaint();
    }

    UiMenu noteDivisionMenu() const
    {
        UiMenu menu;
        for (const auto division : noteDivisions)
            menu.addItem(noteDivisionBase + division, divisionLabel(division), true, step == 4.0 / division);
        return menu;
    }

    void chooseNoteDivision() { showMenu(noteDivisionMenu(), juce::PopupMenu::Options{}.withTargetComponent(snap)); }

    static bool blackKey(int key)
    {
        constexpr std::array black {false, true, false, true, false, false, true, false, true, false, true, false};
        return black[static_cast<size_t>(key % 12)];
    }

    int rowCount() const { return isDrums ? static_cast<int>(drumRows.size()) : 128; }
    int rowHeight() const { return isDrums ? std::max(keyHeight, pitches.getHeight() / rowCount()) : keyHeight; }
    int rowAt(int y) const { return std::clamp(y / rowHeight(), 0, rowCount() - 1); }
    int keyForRow(int row) const { return isDrums ? drumRows[static_cast<size_t>(row)] : 127 - row; }
    int rowForKey(int key) const { return isDrums ? drumRowForKey[static_cast<size_t>(key)] : 127 - key; }
    int keyY(int key) const { return rowForKey(key) * rowHeight(); }
    int pitchAt(int y) const { return keyForRow(rowAt(y)); }
    int noteY(int key) const { return keyY(key) - pitches.getViewPositionY(); }
    int keyAt(int y) const { return pitchAt(y + pitches.getViewPositionY()); }
    void updateDrumRows()
    {
        std::bitset<128> used;
        drumRows.clear();
        drumRowForKey.fill(-1);
        const auto append = [&](int key) {
            drumRowForKey[static_cast<size_t>(key)] = static_cast<int>(drumRows.size());
            drumRows.push_back(key);
        };
        for (auto key : drumNotes) append(key);
        for (const auto& clip : clips)
            for (const auto& note : clip.pattern->notes)
                used.set(static_cast<size_t>(note.key));
        for (int key = 0; key < 128; ++key)
            if (used.test(static_cast<size_t>(key)) && drumRowForKey[static_cast<size_t>(key)] < 0) append(key);
        if (isDrums) names.resized();
    }

    void setDrumView(bool drumGrid)
    {
        keys.release();
        if (drumGrid) updateDrumRows();
        isDrums = drumGrid;
        drumTools.setVisible(hasDrumKit || isDrums);
        drumView.setToggleState(isDrums, juce::dontSendNotification);
        setUiTitle(drumView, isDrums ? "Piano roll" : "Drum grid");
        setUiTooltip(drumView, isDrums ? "Show piano keys" : "Show named drum rows");
        names.resized();
        const auto key = pattern.notes.empty() ? 60 : pattern.notes.front().key;
        pitches.setViewPosition(0, isDrums ? 0 : keyY(key) + keyHeight / 2 - pitches.getHeight() / 2);
        names.repaint();
        keys.repaint();
        repaint();
    }

    UiMenu drumToolsMenu() const
    {
        const auto clip = std::find_if(clips.begin(), clips.end(), [&](const auto& item) { return item.id == active; });
        UiMenu menu;
        menu.addItem(drumPads, "Drum pads and grooves...");
        menu.addItem(drummer, "Auto drummer...");
        if (clip != clips.end() && clip->drummer) menu.addItem(editRegion, "Edit drummer region...");
        menu.addItem(drumSteps, "Advanced step sequencer...");
        return menu;
    }

    void showDrumTools() { showMenu(drumToolsMenu(), juce::PopupMenu::Options{}.withTargetComponent(drumTools)); }
    double beatAt(double x) const { return timing.map().quarterAtTime(x / pixelsPerSecond); }
    static int repeatAt(double beat, double begin, double end, double length)
    {
        return static_cast<int>(std::floor((juce::jlimit(begin, end, beat) - begin) / length));
    }

    std::optional<juce::Uuid> clipAt(int x) const
    {
        const auto contains = [&](const MidiClip& clip) { return x >= xAtBeat(clip.beat) && x < xAtBeat(clip.end()); };
        for (const auto& clip : clips)
            if (clip.id == active && contains(clip))
                return clip.id;
        for (auto it = clips.rbegin(); it != clips.rend(); ++it)
            if (contains(*it))
                return it->id;
        return {};
    }
    bool hasSelection() const { return !selected.empty(); }

    void selectBox(juce::Point<int> target)
    {
        const auto from = *boxAnchor;
        box = juce::Rectangle<int>(std::min(from.x, target.x), std::min(from.y, target.y),
            std::max(1, std::abs(from.x - target.x)), std::max(1, std::abs(from.y - target.y)));
        selected.clear();
        const auto begin = beatAt(box.getX());
        for (int index = 0; index < static_cast<int>(pattern.notes.size()); ++index)
        {
            const auto& note = pattern.notes[static_cast<size_t>(index)];
            const auto first = std::max(0, static_cast<int>(std::floor((begin - clipStart - note.beat) / pattern.beats)));
            const auto cycle = clipStart + first * pattern.beats;
            if (box.intersects(noteBounds(note, cycle, clipEnd)) ||
                box.intersects(noteBounds(note, cycle + pattern.beats, clipEnd)))
                selected.insert(index);
        }
        syncSelection();
        repaint();
    }

    void selectAllNotes()
    {
        for (int index = 0; index < static_cast<int>(pattern.notes.size()); ++index) selected.insert(index);
        syncSelection();
        repaint();
    }

    void copyNotes()
    {
        if (!hasSelection()) return;
        clipboard.clear();
        for (auto index : selected) clipboard.push_back(pattern.notes[static_cast<size_t>(index)]);
        const auto first = std::min_element(clipboard.begin(), clipboard.end(),
            [](const auto& a, const auto& b) { return a.beat < b.beat; })->beat;
        for (auto& note : clipboard) note.beat -= first;
    }

    int pitchForEdit(int pitch, double beat) const
    {
        if (!isDrums && !hasDrumKit && locksMidiEditing(scaleLock))
            return timing.map().keyAtQuarter(noteInsertionCycle + beat).nearestMidiPitch(pitch);
        return pitch;
    }

    int appendNote(int pitch)
    {
        const auto remaining = std::min(pattern.beats, clipEnd - noteInsertionCycle) - noteInsertionBeat;
        if (remaining < MidiPattern::minimumLength || pattern.notes.size() + pattern.controls.size() >= MidiPattern::maxEvents)
            return -1;
        const auto index = static_cast<int>(pattern.notes.size());
        pattern.notes.push_back({noteInsertionBeat, std::min(step, remaining), pitchForEdit(pitch, noteInsertionBeat),
                                 100, noteChannel()});
        return index;
    }

    bool insertFocusedNote(int pitch)
    {
        if (!canEdit || active.isNull() || dragging || boxAnchor) return false;
        const auto index = appendNote(pitch);
        if (index < 0) return false;
        selected = {index};
        commit();
        syncSelection();
        repaint();
        return true;
    }

    void pasteNotes()
    {
        if (clipboard.empty()) return;
        if (pattern.notes.size() + pattern.controls.size() + clipboard.size() > MidiPattern::maxEvents ||
            std::any_of(clipboard.begin(), clipboard.end(), [&](const MidiNote& note) {
                return noteInsertionBeat + note.beat + note.length > pattern.beats + 1.0e-8;
            }))
        {
            if (status) status("The copied notes do not fit in the pattern.");
            return;
        }
        selected.clear();
        for (auto note : clipboard)
        {
            note.beat += noteInsertionBeat;
            note.key = pitchForEdit(note.key, note.beat);
            selected.insert(static_cast<int>(pattern.notes.size()));
            pattern.notes.push_back(note);
        }
        commit();
        syncSelection();
        repaint();
    }

    juce::Rectangle<int> noteBounds(const MidiNote& note, double start, double endBeat) const
    {
        if (rowForKey(note.key) < 0) return {};
        const auto left = xAtBeat(start + note.beat);
        const auto end = std::min(endBeat, start + note.beat + note.length);
        const auto width = std::min(xAtBeat(endBeat) - left, std::max(4, xAtBeat(end) - left - 1));
        return {left, noteY(note.key) + 1, std::max(0, width), rowHeight() - 2};
    }

    static juce::Rectangle<int> noteGripBounds(juce::Rectangle<int> bounds)
    {
        return bounds.removeFromRight(std::clamp(bounds.getWidth() / 2, 2, 10));
    }

    static void paintNoteGrip(juce::Graphics& g, juce::Rectangle<int> bounds, bool selected)
    {
        const auto face = bounds.toFloat().reduced(bounds.getWidth() >= 5 ? 1.f : 0.f, 2.f);
        if (face.isEmpty()) return;
        g.setColour(panel.withAlpha(selected ? .87f : .70f));
        g.fillRoundedRectangle(face, 2.f);
        const auto stroke = face.withSizeKeepingCentre(1.35f, std::min(8.f, face.getHeight() - 2.f));
        g.setColour(text.withAlpha(selected ? 1.f : .80f));
        if (face.getWidth() >= 5.f)
        {
            g.fillRoundedRectangle(stroke.translated(-1.5f, 0.f), .65f);
            g.fillRoundedRectangle(stroke.translated(1.5f, 0.f), .65f);
        }
        else g.fillRoundedRectangle(stroke, .65f);
    }

    int noteAt(const MidiPattern& notes, double start, double end, juce::Point<int> point) const
    {
        const auto key = keyAt(point.y);
        for (int index = static_cast<int>(notes.notes.size()) - 1; index >= 0; --index)
        {
            const auto& note = notes.notes[static_cast<size_t>(index)];
            if (note.key == key && noteBounds(note, start, end).contains(point)) return index;
        }
        return -1;
    }

    bool noteGripAt(juce::Point<int> point) const
    {
        if (!canEdit || !getLocalBounds().contains(point)) return false;
        const auto clip = clipAt(point.x);
        if (!clip) return false;
        const auto found = std::find_if(clips.begin(), clips.end(), [&](const auto& item) { return item.id == *clip; });
        if (found == clips.end() || preventsEdit(found->editLock, false)) return false;
        const auto& notes = found->id == active ? pattern : *found->pattern;
        const auto beat = beatAt(point.x + .5);
        const auto start = found->beat + repeatAt(beat, found->beat, found->end(), notes.beats) * notes.beats;
        const auto hit = noteAt(notes, start, found->end(), point);
        return hit >= 0 && noteGripBounds(noteBounds(notes.notes[static_cast<size_t>(hit)], start, found->end())).contains(point);
    }

    void syncSelection()
    {
        const auto found = hasSelection() && canEdit;
        remove.setEnabled(found);
        velocity.setEnabled(found);
        if (found)
            velocity.setValue(pattern.notes[static_cast<size_t>(*selected.begin())].velocity, juce::dontSendNotification);
    }

    void deleteSelection()
    {
        if (!hasSelection() || !canEdit)
            return;
        for (auto index = selected.rbegin(); index != selected.rend(); ++index)
            pattern.notes.erase(pattern.notes.begin() + *index);
        selected.clear();
        syncSelection();
        repaint();
        commit();
    }

    void appendNoteTools(UiMenu& menu) const
    {
        constexpr std::array targets {"Quantize note starts", "Quantize note ends", "Quantize starts and ends"};
        for (size_t i = 0; i < targets.size(); ++i)
        {
            UiMenu strength;
            for (int stepIndex = 0; stepIndex < 4; ++stepIndex)
                strength.addItem(100 + static_cast<int>(i) * 4 + stepIndex, juce::String((stepIndex + 1) * 25) + "%");
            menu.addSubMenu(targets[i], strength, !pattern.notes.empty());
        }
        menu.addItem(1, "Make legato", !pattern.notes.empty());
        UiMenu humanize;
        humanize.addItem(2, "Light timing and velocity");
        humanize.addItem(3, "Medium timing and velocity");
        menu.addSubMenu("Humanize notes", humanize, !pattern.notes.empty());
        UiMenu velocityActions;
        velocityActions.addItem(10, "Scale to 80%");
        velocityActions.addItem(11, "Scale to 120%");
        velocityActions.addItem(12, "Decrease by 10");
        velocityActions.addItem(13, "Increase by 10");
        menu.addSubMenu("Adjust velocities", velocityActions, !pattern.notes.empty());
        menu.addSeparator();
        menu.addItem(21, "Transform notes with preview...", !pattern.notes.empty());
        menu.addItem(20, "MIDI event list...");
    }

    UiMenu noteToolsMenu() const
    {
        UiMenu menu;
        appendNoteTools(menu);
        return menu;
    }

    void showNoteTools() { showMenu(noteToolsMenu(), juce::PopupMenu::Options{}.withTargetComponent(noteTools)); }

    void showContextMenu(juce::Point<int> at, bool onPattern, bool fromSidebar = false)
    {
        LocalMenu groups;
        auto& menu = groups.clipboard();
        const auto editNotes = onPattern && canEdit && !active.isNull();
        const auto selection = editNotes && hasSelection();
        if (editNotes)
        {
            groups.primary().addItem(selectNotes, "Select all", !pattern.notes.empty());
            menu.addItem(cutNotes, "Cut", selection);
            menu.addItem(copySelectedNotes, "Copy", selection);
            menu.addItem(pasteCopiedNotes, "Paste", !clipboard.empty());
            groups.destructive().addItem(deleteNotes, "Delete notes", selection);
            appendNoteTools(groups.tools());
        }
        if ((fromSidebar || onPattern) && !hasDrumKit && canCleanTrack)
            groups.properties().addItem(cleanMidi, "Clean up MIDI track...", canCleanTrack(ownerTrack));
        groups.properties().addSubMenu("Note grid", noteDivisionMenu(), canEdit);
        if (hasDrumKit || isDrums) groups.properties().addSubMenu("Drum tools", drumToolsMenu(), canEdit);
        groups.visibility().addItem(switchGrid, isDrums ? "Show piano keys" : "Show named drum rows");
        groups.visibility().addItem(closeEditor, "Close MIDI editor");
        showMenu(groups.build(), juce::PopupMenu::Options{}.withTargetScreenArea({at.x, at.y, 1, 1}));
    }

    void showMenu(UiMenu menu, const juce::PopupMenu::Options& options)
    {
        menu.showMenuAsync(options,
            [safe = juce::Component::SafePointer<PianoRoll>(this), track = ownerTrack, id = active, expected = source](int action) {
                auto* roll = safe.getComponent();
                if (!roll || action == 0 || !roll->isShowing() || roll->ownerTrack != track) return;
                if (action == cleanMidi)
                {
                    if (roll->cleanTrack && roll->canCleanTrack && roll->canCleanTrack(track)) roll->cleanTrack(track);
                    return;
                }
                if (action == closeEditor)
                {
                    if (roll->closing) roll->closing();
                    return;
                }
                if (action == switchGrid) { roll->setDrumView(!roll->isDrums); return; }
                if (!roll->canEdit) return;
                const auto division = action - noteDivisionBase;
                if (std::find(noteDivisions.begin(), noteDivisions.end(), division) != noteDivisions.end())
                {
                    roll->setNoteDivision(division);
                    return;
                }
                if (action == drumPads) { if (roll->openPads) roll->openPads(track); return; }
                if (action == drummer) { if (roll->generateDrums) roll->generateDrums(track); return; }
                if (roll->active != id || roll->source != expected) return;
                if (action == editRegion) { if (roll->editDrummerRegion) roll->editDrummerRegion(track, id); return; }
                if (action == drumSteps) { if (roll->editDrumSteps) roll->editDrumSteps(track, id); return; }
                roll->runNoteAction(action);
            });
    }

    void runNoteAction(int action)
    {
        if (action == selectNotes) { selectAllNotes(); return; }
        if (action == cutNotes || action == copySelectedNotes)
        {
            copyNotes();
            if (action == cutNotes) deleteSelection();
            return;
        }
        if (action == pasteCopiedNotes) { pasteNotes(); return; }
        if (action == deleteNotes) { deleteSelection(); return; }
        if (action == 20)
        {
            if (eventListRequested) eventListRequested(active);
            return;
        }
        if (action == 21)
        {
            if (transformRequested) transformRequested(active, selected, step);
            return;
        }
        if (action >= 100 && action < 112)
            quantizeMidiNotes(pattern, selected, step, ((action - 100) % 4 + 1) * 0.25,
                              static_cast<MidiQuantize>((action - 100) / 4));
        else if (action == 1) legatoMidiNotes(pattern, selected);
        else if (action == 2 || action == 3)
        {
            juce::Random random;
            humanizeMidiNotes(pattern, selected, std::min(0.08, step * (action == 2 ? 0.08 : 0.2)),
                              action == 2 ? 5 : 12, random);
        }
        else if (action == 10 || action == 11)
            adjustMidiVelocity(pattern, selected, action == 10 ? 0.8 : 1.2, 0);
        else if (action == 12 || action == 13)
            adjustMidiVelocity(pattern, selected, 1.0, action == 12 ? -10 : 10);
        if (!source || pattern != *source) commit();
        syncSelection();
        repaint();
    }

    void commit()
    {
        if (!edited || !source || !pattern.valid() || edited(active, source, pattern)) return;
        pattern = *source;
        selected.clear();
        syncSelection();
        repaint();
    }

    class NoteNames final : public juce::Component, public juce::TooltipClient
    {
    public:
        explicit NoteNames(PianoRoll& owner) : roll(owner)
        {
            setWantsKeyboardFocus(true);
            setMouseClickGrabsKeyboardFocus(false);
            setTitle(juce::MidiMessage::getMidiNoteName(focusedKey, true, true, 4));
            setDescription(tr("Use the arrow keys to select a note, hold Space to audition, or press Enter to add it."));
        }

        void paint(juce::Graphics& g) override
        {
            const auto visible = g.getClipBounds();
            g.fillAll(trackLaneBodyColour(roll.trackTint));
            g.setFont(juce::FontOptions(11.0f));
            if (roll.isDrums)
            {
                for (auto row = roll.rowAt(visible.getY()); row <= roll.rowAt(visible.getBottom()); ++row)
                {
                    const auto key = roll.keyForRow(row);
                    g.setColour(key == auditionKey ? accent.darker(0.45f)
                                                   : trackLaneHeaderColour(roll.trackTint).darker(row % 2 ? 0.26f : 0.0f));
                    g.fillRect(0, roll.keyY(key), getWidth(), roll.rowHeight() - 1);
                    drawName(g, key, text);
                }
            }
            else
            {
                const auto low = std::max(0, roll.pitchAt(visible.getBottom()) - 1);
                const auto high = std::min(127, roll.pitchAt(visible.getY()) + 1);
                for (auto key = low; key <= high; ++key)
                    if (!blackKey(key)) drawWhiteKey(g, key);
                for (auto key = low; key <= high; ++key)
                    if (blackKey(key)) drawBlackKey(g, key);
            }
            if (hasKeyboardFocus(false) && roll.rowForKey(focusedKey) >= 0)
            {
                g.setColour(accent);
                g.drawRect(keyBounds(focusedKey).reduced(1, 1));
            }
        }

        juce::String getTooltip() override
        {
            const auto pointer = getMouseXYRelative();
            return getLocalBounds().contains(pointer) ? noteName(hitKey(pointer)) : juce::String{};
        }

        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) roll.showContextMenu(e.getScreenPosition(), !roll.active.isNull(), true);
            else if (e.mods.isLeftButtonDown()) playPointer(e.getPosition());
        }

        void mouseDrag(const juce::MouseEvent& e) override
        {
            if (e.mods.isLeftButtonDown()) playPointer(e.getPosition());
        }

        void mouseUp(const juce::MouseEvent&) override { if (!spaceHeld) release(); }

        void focusGained(FocusChangeType) override
        {
            const auto view = roll.pitches.getViewArea();
            if (!view.contains(0, roll.keyY(focusedKey) + roll.rowHeight() / 2) || roll.rowForKey(focusedKey) < 0)
                focusedKey = roll.pitchAt(view.getCentreY());
            announceKey();
            repaint();
        }

        void focusLost(FocusChangeType) override
        {
            if (spaceHeld) release();
            repaint();
        }

        bool keyPressed(const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey)
            {
                const auto row = std::max(0, roll.rowForKey(focusedKey));
                focusedKey = roll.keyForRow(std::clamp(row + (key == juce::KeyPress::upKey ? -1 : 1), 0, roll.rowCount() - 1));
                const auto view = roll.pitches.getViewArea();
                const auto y = roll.keyY(focusedKey);
                if (y < view.getY()) roll.pitches.setViewPosition(0, y);
                else if (y + roll.rowHeight() > view.getBottom())
                    roll.pitches.setViewPosition(0, y + roll.rowHeight() - view.getHeight());
                if (spaceHeld) play(focusedKey);
                announceKey();
                repaint();
                return true;
            }
            if (key == juce::KeyPress::returnKey)
                return roll.insertFocusedNote(focusedKey);
            if (key == juce::KeyPress::spaceKey)
            {
                spaceHeld = true;
                if (roll.rowForKey(focusedKey) < 0) focusedKey = roll.keyForRow(0);
                play(focusedKey);
                return true;
            }
            return false;
        }

        bool keyStateChanged(bool isDown) override
        {
            if (isDown || !spaceHeld || juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey)) return false;
            release();
            return true;
        }

        void release() { spaceHeld = false; play(-1); }

    private:
        int blackStart() const { return getWidth() * 2 / 5; }

        juce::Rectangle<int> keyBounds(int key) const
        {
            const auto y = roll.keyY(key);
            if (roll.isDrums) return {0, y, getWidth(), roll.rowHeight() - 1};
            if (blackKey(key)) return {blackStart(), y, getWidth() - blackStart(), keyHeight};
            const auto above = key < 127 && blackKey(key + 1) ? keyHeight / 2 : 0;
            const auto below = key > 0 && blackKey(key - 1) ? keyHeight / 2 : 0;
            return {0, y - above, getWidth(), keyHeight + above + below};
        }

        int hitKey(juce::Point<int> pointer) const
        {
            const auto key = roll.pitchAt(pointer.y);
            if (roll.isDrums || !blackKey(key) || pointer.x >= blackStart()) return key;
            return key + (pointer.y - roll.keyY(key) < keyHeight / 2 ? 1 : -1);
        }

        juce::String noteName(int key) const
        {
            if (roll.isDrums)
            {
                const auto hit = std::find(drumNotes.begin(), drumNotes.end(), key);
                if (hit != drumNotes.end()) return tr(drumNames[static_cast<size_t>(hit - drumNotes.begin())]);
            }
            return juce::MidiMessage::getMidiNoteName(key, true, true, 4);
        }

        void drawName(juce::Graphics& g, int key, juce::Colour colour) const
        {
            g.setColour(colour);
            g.drawText(noteName(key), 6, roll.keyY(key), getWidth() - 12, roll.rowHeight(), juce::Justification::centredRight);
        }

        void drawWhiteKey(juce::Graphics& g, int key) const
        {
            const auto area = keyBounds(key);
            const auto face = key == auditionKey ? accent.interpolatedWith(juce::Colours::white, 0.36f)
                                                : juce::Colour(0xffeeeee9);
            g.setGradientFill(juce::ColourGradient(face.brighter(0.06f), 0.0f, 0.0f, face.darker(0.17f),
                                                   static_cast<float>(getWidth()), 0.0f, false));
            g.fillRect(area);
            g.setColour(juce::Colour(0xff888985));
            g.fillRect(area.withTop(area.getBottom() - 1));
            g.setColour(juce::Colours::white.withAlpha(0.56f));
            g.fillRect(area.withWidth(1));
            drawName(g, key, juce::Colour(0xff37383a));
        }

        void drawBlackKey(juce::Graphics& g, int key) const
        {
            const auto area = keyBounds(key).toFloat();
            const auto face = key == auditionKey ? accent.darker(0.45f) : juce::Colour(0xff2c3035);
            g.setColour(juce::Colour(0xff111216));
            g.fillRoundedRectangle(area, 2.0f);
            g.setGradientFill(juce::ColourGradient(face.brighter(0.26f), area.getX(), area.getY(), face.darker(0.34f),
                                                   area.getX(), area.getBottom(), false));
            g.fillRoundedRectangle(area.reduced(1.0f, 2.0f), 1.5f);
            drawName(g, key, juce::Colour(0xffeeeeef));
        }

        void playPointer(juce::Point<int> pointer)
        {
            if (spaceHeld) return;
            play(getLocalBounds().contains(pointer) ? hitKey(pointer) : -1);
        }

        void play(int key)
        {
            if (key >= 0 && (!roll.canEdit || !roll.preview)) return;
            if (key == auditionKey) return;
            if (auditionKey >= 0 && roll.preview) roll.preview(auditionKey, false);
            auditionKey = key;
            if (auditionKey >= 0) roll.preview(auditionKey, true);
            repaint();
        }

        void announceKey()
        {
            setTitle(noteName(focusedKey));
            setDescription(tr("Use the arrow keys to select a note, hold Space to audition, or press Enter to add it."));
            if (auto* handler = getAccessibilityHandler()) handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
        }

        PianoRoll& roll;
        int auditionKey = -1, focusedKey = 60;
        bool spaceHeld = false;
    };

    class LeftPanel final : public juce::Component
    {
    public:
        explicit LeftPanel(PianoRoll& owner) : roll(owner) {}
        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) roll.showContextMenu(e.getScreenPosition(), !roll.active.isNull(), true);
        }
        void paint(juce::Graphics& g) override
        {
            g.fillAll(trackLaneHeaderColour(roll.trackTint));
            g.setColour(trackLaneBorderColour(roll.trackTint));
            g.drawRect(getLocalBounds());
            const auto badge = trackLaneBadgeBounds(laneBadgeCentre, roll.smallTrackIcon);
            drawTrackLaneLink(g, roll.trackTint, 0, badge.getY(), roll.smallTrackIcon);
            if (roll.attachmentContinues)
                drawTrackLaneLink(g, roll.trackTint, badge.getBottom(), getHeight(), roll.smallTrackIcon);
            drawBadgeFrame(g, badge, roll.trackTint);
            drawBadgeGlyph(g, badge, roll.isDrums ? TrackBadge::drums : TrackBadge::piano, {});
        }
        void resized() override
        {
            auto area = getLocalBounds();
            const auto strip = area.removeFromRight(noteNamesWidth);
            roll.pitches.setBounds(strip);
            roll.keys.setSize(std::max(0, strip.getWidth() - roll.pitches.getScrollBarThickness()), roll.rowCount() * roll.rowHeight());
            roll.grip.setBounds(getLocalBounds().removeFromBottom(8).withSizeKeepingCentre(76, 8));
            auto tools = area.withTrimmedTop(laneFrameInset)
                .withTrimmedLeft(trackLaneTitleX(roll.smallTrackIcon)).withTrimmedRight(leftPanelPadding);
            auto titleRow = tools.removeFromTop(channelTitleHeight);
            roll.close.setBounds(titleRow.removeFromRight(channelButtonSize).withHeight(channelButtonSize));
            roll.title.setBounds(titleRow.withTrimmedRight(channelButtonGap));
            tools.removeFromTop(leftPanelPadding);
            auto heading = tools.removeFromTop(channelButtonSize);
            for (auto* button : {&roll.snap, &roll.quantize, &roll.noteTools, &roll.remove, &roll.drumView, &roll.drumTools})
            {
                button->setBounds(heading.removeFromLeft(channelButtonSize));
                heading.removeFromLeft(channelButtonGap);
            }
            tools.removeFromTop(velocityGap);
            auto fader = tools.removeFromTop(velocityHeight);
            roll.velocityLabel.setBounds(fader.removeFromLeft(channelLabelWidth));
            roll.velocity.setBounds(fader.withRight(fader.getRight() + faderInset));
            tools.removeFromTop(velocityGap);
            roll.noteLengthHint.setBounds(tools.getHeight() >= 16 ? tools.removeFromTop(16) : juce::Rectangle<int>{});
            roll.noteLengthHint.setVisible(roll.canEdit && !roll.active.isNull() && !roll.noteLengthHint.getBounds().isEmpty());
        }

    private:
        PianoRoll& roll;
    };

    juce::Uuid ownerTrack {juce::Uuid::null()}, active {juce::Uuid::null()};
    std::vector<MidiClip> clips;
    juce::Label title, velocityLabel {{}, "Velocity"}, noteLengthHint;
    TrackIcon close {TrackIcon::Kind::remove, "Close MIDI editor", "Close MIDI editor"},
        drumView {TrackIcon::Kind::drumView, "Drum grid", "Show named drum rows"},
        drumTools {TrackIcon::Kind::drumTools, "Drum tools", "Drum tools"},
        snap {TrackIcon::Kind::noteGrid, "Note grid", "Choose the MIDI note grid division"},
        quantize {TrackIcon::Kind::quantize, "Quantize", "Snap note starts to the MIDI grid"},
        noteTools {TrackIcon::Kind::settings, "MIDI note tools", "Quantize, humanize, legato, and batch velocity"},
        remove {TrackIcon::Kind::trash, "Delete note", "Delete the selected note"};
    FaderLook faderLook;
    ValueHintSlider velocity;
    NoteNames keys {*this};
    ScrollView pitches;
    TrackResizeGrip grip;
    LeftPanel names {*this};
    juce::Colour trackTint = accent;
    bool attachmentContinues = false, smallTrackIcon = false;
    MidiPattern pattern;
    std::shared_ptr<const MidiPattern> source;
    int startingHeight = height;
    std::set<int> selected;
    std::vector<std::pair<int, MidiNote>> dragNotes;
    std::vector<MidiNote> clipboard;
    std::optional<juce::Point<int>> boxAnchor;
    juce::Rectangle<int> box;
    double noteInsertionBeat = 0, noteInsertionCycle = 0, dragPatternBeats = 0, noteResizeLimit = 0;
    ScaleLockMode scaleLock = ScaleLockMode::highlight;
    double clipStart = 0.0, clipEnd = 0.0, pixelsPerSecond = 100.0, step = 0.25;
    TempoDisplay timing;
    std::vector<int> drumRows;
    std::array<int, 128> drumRowForKey {};
    bool canEdit = false, hasDrumKit = false, isDrums = false, adjustingVelocity = false;
    bool dragging = false, resizing = false, dirty = false;
};
}
