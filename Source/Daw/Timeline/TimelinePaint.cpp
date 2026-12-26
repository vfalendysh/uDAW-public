#include "Timeline.h"
#include "../PlayheadDisplay.h"
#include "../AutoScoreLane.h"
#include "../ClipEnvelope.h"
#include "../EditLockChecks.h"
#include "../TimelineControls.h"
#include <algorithm>
#include <cmath>

namespace studio::app
{
void Timeline::paint(juce::Graphics& g)
{
    const auto project = session.arrangement();
    const auto visible = g.getClipBounds();
    const auto canMute = !session.hasRecording();
    g.fillAll(background);
    const auto drawGrid = [&] {
        const auto timing = project.timing();
        drawBeatGrid(g, timing, pixelsPerSecond, 0, getHeight(), false);
        if (snapDivision && *snapDivision > 0)
        {
            const auto step = 4.0 / *snapDivision;
            const auto first = timing.quarterAtTime(visible.getX() / pixelsPerSecond);
            const auto last = timing.quarterAtTime(visible.getRight() / pixelsPerSecond);
            g.setColour(secondary.withAlpha(0.12f));
            for (auto bar = std::floor(timing.barAtQuarter(first)); timing.quarterAtBar(bar) < last; ++bar)
            {
                const auto end = std::min(last, timing.quarterAtBar(bar + 1));
                for (auto beat = timing.quarterAtBar(bar); beat < end; beat += step)
                {
                    const auto x = xAt(timing.timeAtQuarter(beat));
                    if (xAt(timing.timeAtQuarter(beat + step)) - x >= 10)
                        g.drawVerticalLine(x, 0.0f, static_cast<float>(getHeight()));
                }
            }
        }
    };
    if (!gridOverTracks)
        drawGrid();

    for (const auto& folder : folderPlacements)
    {
        const juce::Rectangle<int> bounds(0, folder.y, getWidth(), folder.height);
        g.setColour(grid.withMultipliedAlpha(0.32f));
        g.fillRect(bounds);
        g.setColour(grid);
        g.drawHorizontalLine(bounds.getY(), 0.0f, static_cast<float>(getWidth()));
        g.drawHorizontalLine(bounds.getBottom() - 1, 0.0f, static_cast<float>(getWidth()));
        if (visible.intersects(bounds) && trackFolders[folder.index].collapsed)
            paintCollapsedFolder(g, project, folder, bounds);
    }
    for (int i : displayedRows)
    {
        const auto y = trackTop(i);
        const auto height = trackHeight(i);
        const juce::Rectangle<int> row(0, y, getWidth(), height);
        const auto drawEdges = [&](juce::Rectangle<int> lane) {
            if (!visible.intersects(lane)) return;
            g.setColour(grid);
            g.drawHorizontalLine(lane.getY(), 0.0f, static_cast<float>(getWidth()));
            g.drawHorizontalLine(lane.getBottom() - 1, 0.0f, static_cast<float>(getWidth()));
        };
        drawEdges(row);
        for (const int lane : visibleTakeLanes(i))
            drawEdges(takeLaneBounds(i, lane));
    }
    const auto drawClip = [&](int i, const Clip& clip) {
        if (trackHidden(clip.track)) return;
        const auto& track = project.tracks[static_cast<size_t>(clip.track)];
        const auto bounds = clipBounds(clip);
        if (!visible.intersects(bounds))
            return;
        const auto tint = trackColour(track);
        const auto fill = tintedSurface(tint, 0.31f);
        const auto dimmed = clip.muted || track.mix.muted;
        g.setColour(dimmed ? background.interpolatedWith(secondary, 0.14f) : fill);
        g.fillRoundedRectangle(bounds.toFloat(), 4.0f);
        g.setColour(dimmed ? secondary.withAlpha(0.48f) : isLightScheme() ? tint.darker(0.45f) : fill.brighter(0.72f));
        drawWaveform(g, clip, bounds, visible, project.timing());
        const auto marked = selectedClips.contains(i);
        if (!clip.gainEnvelope.empty() || (marked && trimTool == AudioTrimTool::gain))
            drawClipGain(g, clip, bounds, marked && trimTool == AudioTrimTool::gain);
        g.setColour(marked ? accent : isLightScheme() ? tint.darker(0.13f) : fill.brighter(0.35f));
        g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), 4.0f, 1.0f);
        if (!track.frozen)
            drawFades(g, clip, bounds, marked);
        if (const auto sync = clip.visibleSyncOffset())
        {
            const auto x = static_cast<float>(xAt(clip.start + *sync));
            const auto y = static_cast<float>(bounds.getBottom() - 2);
            juce::Path marker;
            marker.addTriangle(x - 4, y, x + 4, y, x, y - 6);
            g.setColour(accent);
            g.fillPath(marker);
        }
        const auto controls = clipControls(bounds);
        const auto locked = studio::lockedClip(project, clip);
        paintClipControls(g, visible, controls,
                          clip.lane > 0 && clip.name.isEmpty() ? "Take " + juce::String(clip.lane) : clip.displayName(),
                          i, clip.muted, canMute && !studio::lockedClip(project, clip, false),
                          clip.lane == 0 ? clip.compSource : std::nullopt);
        if (locked) drawEditLock(g, bounds);
        if (!track.frozen && visible.intersects(controls.settings))
        {
            const auto adjusted = clip.gain != 1.0f || clip.invertedPolarity ||
                                  clip.fadeInShape != FadeShape::linear || clip.fadeOutShape != FadeShape::linear;
            const auto hovered = canMute && hoveredClipSettings == i;
            TrackIcon::draw(g, controls.settings, TrackIcon::Kind::settings, adjusted, canMute && !studio::lockedClip(project, clip, false),
                            hovered, hovered && pressedClipSettings && pressedClipSettings->clip == i);
        }
        if (marked && bounds.getWidth() >= 18)
        {
            g.setColour(accent);
            g.fillRect(bounds.getX() + 3, bounds.getCentreY() - 8, 2, 16);
            g.fillRect(bounds.getRight() - 5, bounds.getCentreY() - 8, 2, 16);
        }
    };
    const auto previewEnd = project.revision == moveRevision ? movePreview.end() : movePreview.begin();
    auto preview = movePreview.begin();
    for (int i = 0; i < static_cast<int>(project.clips.size()); ++i)
    {
        if (preview != previewEnd && preview->first == i)
        {
            ++preview;
            continue;
        }
        drawClip(i, i == selected && trimPreview ? *trimPreview : project.clips[static_cast<size_t>(i)]);
    }
    for (auto it = movePreview.begin(); it != previewEnd; ++it)
        drawClip(it->first, it->second);
    for (const auto& clip : project.midiClips)
    {
        const auto midiPlacement = std::find_if(midiPreview.begin(), midiPreview.end(),
            [&](const auto& item) { return item.id == clip.id; });
        const auto& shown = midiPlacement != midiPreview.end() ? *midiPlacement : clip;
        const auto row = std::find(rowIds.begin(), rowIds.end(), shown.track);
        if (row != rowIds.end() && !trackHidden(static_cast<int>(row - rowIds.begin())))
            paintMidiClip(g, visible, shown, project.tracks[static_cast<size_t>(row - rowIds.begin())],
                          static_cast<int>(row - rowIds.begin()), project.timing(), canMute);
    }
    paintRecordingPreviews(g, visible);
    paintNewTrackClipDrop(g, project);

    if (gridOverTracks)
        drawGrid();
    for (size_t i = 0; i < project.tracks.size(); ++i)
    {
        const auto& track = project.tracks[i];
        const auto row = static_cast<int>(i);
        const auto paintNotation = [&](const auto& renderer, juce::Rectangle<int> bounds) {
            if (!renderer || !visible.intersects(bounds)) return;
            const juce::Graphics::ScopedSaveState saved(g);
            if (g.reduceClipRegion(bounds)) renderer(g, row, bounds, project.timing(), pixelsPerSecond);
        };
        paintNotation(paintMusicScore, musicScoreBounds(row));
        paintNotation(paintGuitarTab, guitarTabBounds(row));
        if (track.autoScore)
            scoreLane::paint(g, autoScoreBounds(static_cast<int>(i)), trackColour(track), *track.autoScore,
                             project.timing(), pixelsPerSecond);
    }
    for (size_t i = 0; i < project.tracks.size(); ++i)
        for (size_t lane = 0; lane < automationLaneCount; ++lane)
            if (const auto parameter = static_cast<AutomationParameter>(lane); showsAutomation(static_cast<int>(i), parameter))
                drawAutomation(g, static_cast<int>(i), project.tracks[i], parameter);
    for (size_t i = 0; i < project.tracks.size(); ++i)
        if (hasPluginLanes(static_cast<int>(i)))
            for (const auto& lane : pluginLaneLayouts[i])
                drawPluginLane(g, static_cast<int>(i), project.tracks[i], lane.insert, lane.parameter);
    if (project.range.valid())
    {
        const auto start = xAt(project.range.start), finish = xAt(project.range.end);
        g.setColour(accent.withAlpha(0.055f));
        g.fillRect(start, 0, finish - start, getHeight());
    }
    if (project.tracks.empty())
    {
        g.setColour(secondary);
        g.setFont(17.0f);
        g.drawText(tr("Add a track from the Track menu or drop an audio file here."), 20, 36, getWidth() - 32, 32,
                   juce::Justification::centredLeft);
    }
}

void Timeline::paintOverChildren(juce::Graphics& g)
{
    if (clipMarquee && !clipMarquee->bounds.isEmpty())
    {
        g.setColour(accent.withAlpha(0.13f));
        g.fillRect(clipMarquee->bounds);
        g.setColour(accent);
        g.drawRect(clipMarquee->bounds);
    }
    if (editRange.valid())
    {
        const auto start = rangeMovePreview.value_or(editRange.start);
        const auto left = xAt(start), width = xAt(start + editRange.end - editRange.start) - left;
        for (int track = 0; track < trackCount(); ++track)
            if (std::find(rangeTracks.begin(), rangeTracks.end(), trackId(track)) != rangeTracks.end())
            {
                const juce::Rectangle<int> bounds(left, trackTop(track), width, trackHeight(track));
                g.setColour(accent.withAlpha(0.22f));
                g.fillRect(bounds);
                g.setColour(accent.withAlpha(0.85f));
                g.drawRect(bounds);
            }
    }
    if (alignmentGuide)
    {
        const auto area = g.getClipBounds();
        g.setColour(juce::Colour(0xffd6b775));
        g.drawVerticalLine(*alignmentGuide, static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
    }
    if (audioCutCrossing && snapAudioCuts() &&
        (audioCutGuideRevision == 0 || audioCutGuideRevision == session.revision()))
    {
        const auto* viewport = findParentComponentOfClass<juce::Viewport>();
        const auto visible = viewport ? viewport->getViewArea() : getLocalBounds();
        const auto x = xAt(*audioCutCrossing);
        g.setColour(juce::Colour(0xffeac17a));
        g.drawLine(static_cast<float>(x), static_cast<float>(visible.getY()), static_cast<float>(x),
                   static_cast<float>(visible.getBottom()), 1.5f);
        if (x >= visible.getX() && x < visible.getRight())
        {
            const auto label = tr("Zero crossing");
            const auto font = juce::Font(juce::FontOptions(12.f, juce::Font::bold));
            const auto width = juce::GlyphArrangement::getStringWidthInt(font, label) + 10;
            const auto left = std::clamp(x + 5, visible.getX(), std::max(visible.getX(), visible.getRight() - width - 2));
            const juce::Rectangle<int> marker(left, visible.getY() + 4, width, 18);
            g.fillRoundedRectangle(marker.toFloat(), 3.f);
            g.setColour(juce::Colour(0xff20190f));
            g.setFont(font);
            g.drawText(label, marker, juce::Justification::centred);
        }
    }
    if (takeSwipe && takeSwipe->range.valid())
    {
        g.setColour(accent.withAlpha(0.27f));
        g.fillRect(takeSwipe->bounds.withX(xAt(takeSwipe->range.start))
            .withRight(xAt(takeSwipe->range.end)));
    }
    if (trimGesture && trimGesture->stretched.valid() && juce::isPositiveAndBelow(trimGesture->original.track, trackCount()))
    {
        const auto scope = trimGesture->stretched;
        const auto row = trimGesture->original.track;
        const juce::Rectangle<int> preview(xAt(scope.start), trackTop(row) + 3,
            std::max(1, xAt(scope.end) - xAt(scope.start)), trackHeight(row) - 6);
        g.setColour(accent.withAlpha(0.13f));
        g.fillRoundedRectangle(preview.toFloat(), 4.0f);
        g.setColour(accent);
        g.drawRoundedRectangle(preview.toFloat(), 4.0f, 1.0f);
    }
    paintPlayhead(g, xAt(playheadPosition), getHeight(), playheadAppearance);
}

void Timeline::paintCollapsedFolder(juce::Graphics& g, const Arrangement& project, const FolderPlacement& folder,
                                    juce::Rectangle<int> bounds) const
{
    bounds = bounds.reduced(0, 3);
    const auto count = static_cast<int>(folder.members.size());
    if (count == 0 || bounds.isEmpty()) return;
    const auto lanes = std::min(count, std::max(1, bounds.getHeight() / 3));
    const auto timing = project.timing();
    const auto visible = g.getClipBounds().getIntersection(bounds);
    if (visible.isEmpty()) return;
    std::array<int, 64> positions;
    positions.fill(-1);
    for (int i = 0; i < count; ++i)
        positions[static_cast<size_t>(folder.members[static_cast<size_t>(i)])] = i * lanes / count;
    const auto draw = [&](int row, double start, double end, bool muted) {
        if (!juce::isPositiveAndBelow(row, project.tracks.size()) || trackHiddenIndividually(row)) return;
        const auto lane = positions[static_cast<size_t>(row)];
        if (lane < 0) return;
        const auto left = xAt(start), right = std::max(left + 1, xAt(end));
        const auto top = bounds.getY() + lane * bounds.getHeight() / lanes;
        const auto bottom = bounds.getY() + (lane + 1) * bounds.getHeight() / lanes;
        const auto clip = juce::Rectangle<int>(left, top, right - left, std::max(1, bottom - top - 1))
            .getIntersection(visible);
        if (clip.isEmpty()) return;
        const auto& track = project.tracks[static_cast<size_t>(row)];
        g.setColour(trackColour(track).withAlpha(muted || track.mix.muted ? 0.24f : 0.72f));
        g.fillRect(clip);
    };
    for (const auto& clip : project.clips)
        if (clip.lane <= 0) draw(clip.track, clip.start, clip.end(), clip.muted);
    for (const auto& clip : project.midiClips)
        if (clip.takeLane == 0)
        {
            const auto track = std::find(rowIds.begin(), rowIds.end(), clip.track);
            if (track != rowIds.end())
                draw(static_cast<int>(track - rowIds.begin()), timing.timeAtQuarter(clip.beat),
                     timing.timeAtQuarter(clip.end()), clip.muted);
        }
}

Timeline::ClipControls Timeline::clipControls(juce::Rectangle<int> clip)
{
    constexpr int inset = 6, titleHeight = 17, gap = 4;
    const auto compact = clip.getHeight() < inset + titleHeight + gap + channelButtonSize + 2;
    const auto textHeight = compact ? 14 : titleHeight;
    const auto buttonGap = compact ? 2 : gap;
    const auto buttonSize = compact ? 16 : channelButtonSize;
    const auto controlsHeight = textHeight + buttonGap + buttonSize;
    const auto topPadding = compact ? (clip.getHeight() - controlsHeight) / 2 : inset;
    if (clip.getWidth() < 42 || topPadding < 0 || clip.getHeight() < topPadding + controlsHeight + 1)
        return {};
    const auto caption = clip.reduced(inset, 0).withY(clip.getY() + topPadding).withHeight(textHeight);
    const juce::Rectangle<int> mute(caption.getX(), caption.getBottom() + buttonGap, buttonSize, buttonSize);
    const auto settingsX = mute.getRight() + gap;
    const auto settings = settingsX + buttonSize <= caption.getRight()
        ? mute.withX(settingsX) : juce::Rectangle<int>{};
    return {caption, mute, settings};
}

juce::Rectangle<int> Timeline::compSourceBadge(const ClipControls& controls)
{
    return controls.caption.getWidth() < 65 ? juce::Rectangle<int>{} : controls.caption.withLeft(controls.caption.getRight() - 60);
}

void Timeline::paintClipControls(juce::Graphics& g, juce::Rectangle<int> visible, const ClipControls& controls,
                                 const juce::String& title, const MuteTarget& target, bool muted, bool enabled,
                                 const std::optional<CompSource>& source) const
{
    auto caption = controls.caption;
    if (source)
    {
        const auto badge = compSourceBadge(controls);
        if (!badge.isEmpty())
        {
            g.setColour(background.withAlpha(0.88f));
            g.fillRoundedRectangle(badge.toFloat().reduced(1.0f), 3.0f);
            g.setColour(accent);
            g.drawFittedText(trf("Take {0}", {juce::String(source->lane)}), badge.reduced(3, 0), juce::Justification::centred, 1);
            caption.setRight(badge.getX() - 4);
        }
    }
    const auto& button = controls.mute;
    if (button.isEmpty())
        return;
    if (visible.intersects(caption.expanded(1)))
    {
        juce::GlyphArrangement glyphs;
        glyphs.addFittedText(g.getCurrentFont(), title, static_cast<float>(caption.getX()),
            static_cast<float>(caption.getY()), static_cast<float>(caption.getWidth()),
            static_cast<float>(caption.getHeight()), juce::Justification::centredLeft, 1);
        juce::Path lettering;
        glyphs.createPath(lettering);
        g.setColour(background.withAlpha(0.92f));
        g.strokePath(lettering, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved));
        g.setColour(text);
        glyphs.draw(g);
    }
    const auto hovered = enabled && target == hoveredMute;
    TrackIcon::draw(g, button, TrackIcon::Kind::mute, muted, enabled, hovered, hovered && target == pressedMute);
}

void Timeline::drawEditLock(juce::Graphics& g, juce::Rectangle<int> bounds)
{
    if (bounds.getWidth() < 20 || bounds.getHeight() < 17) return;
    const auto x = static_cast<float>(bounds.getRight() - 13);
    const auto y = static_cast<float>(bounds.getBottom() - 12);
    g.setColour(background.withAlpha(0.83f));
    g.fillRoundedRectangle(x - 2, y - 2, 12, 12, 2);
    g.setColour(text.withAlpha(0.9f));
    g.drawRoundedRectangle(x + 1.5f, y, 5, 6, 2, 1);
    g.fillRoundedRectangle(x, y + 3, 8, 5, 1);
}

void Timeline::drawClipGain(juce::Graphics& g, const Clip& clip, juce::Rectangle<int> bounds, bool editing) const
{
    if (bounds.getHeight() < 12 || bounds.getWidth() < 8) return;
    const auto& points = clip.gainEnvelope;
    juce::Path line;
    line.startNewSubPath(gainPosition(clip, bounds, {0, studio::clipGainAt(points, 0)}));
    g.setColour(accent.withAlpha(editing ? 0.95f : 0.63f));
    for (const auto& point : points)
        if (point.time <= clip.duration())
        {
            const auto p = gainPosition(clip, bounds, point);
            line.lineTo(p);
            if (editing) g.fillEllipse(p.x - 3, p.y - 3, 6, 6);
        }
    line.lineTo(gainPosition(clip, bounds, {clip.duration(), studio::clipGainAt(points, clip.duration())}));
    g.strokePath(line, juce::PathStrokeType(1.4f));
}

void Timeline::paintMidiClip(juce::Graphics& g, juce::Rectangle<int> visible, const MidiClip& clip,
                             const Track& track, int row, TempoMap timing, bool canMute) const
{
    const auto box = midiBounds(clip, row, timing);
    if (!visible.intersects(box))
        return;
    const auto tint = clip.muted || track.mix.muted ? secondary : trackColour(track).interpolatedWith(accent, 0.42f);
    g.setColour(tintedSurface(tint.darker(0.7f), 0.22f));
    g.fillRoundedRectangle(box.toFloat(), 4);
    g.setColour(isMidiClipSelected(clip.id)
                ? accent.brighter(0.35f) : tint);
    g.drawRoundedRectangle(box.toFloat().reduced(0.5f), 4, 1);
    constexpr int titleHeight = 15;
    const auto inner = box.reduced(5, 3);
    const auto showTitle = inner.getHeight() >= titleHeight;
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(box.reduced(1));
    const auto notes = showTitle ? inner.withTrimmedTop(titleHeight) : box.reduced(5, 2);
    paintMidiNotes(g, visible, clip, notes, isLightScheme() ? tint.darker(0.48f) : tint, timing);
    const auto controls = clipControls(box);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    if (showTitle && controls.mute.isEmpty())
    {
        g.setColour(text);
        g.drawText(clip.name, inner.withHeight(titleHeight), juce::Justification::centredLeft);
    }
    else if (!controls.mute.isEmpty())
        paintClipControls(g, visible, controls, clip.name, clip.id, clip.muted,
                          canMute && !preventsEdit(clip.editLock, false) && !preventsEdit(track.editLock, false),
                          clip.takeLane == 0 ? clip.compSource : std::nullopt);
    if (clip.editLock != EditLock::none || track.editLock != EditLock::none) drawEditLock(g, box);
}

void Timeline::paintMidiNotes(juce::Graphics& g, juce::Rectangle<int> visible, const MidiClip& clip,
                              juce::Rectangle<int> body, juce::Colour tint, TempoMap timing) const
{
    if (body.getHeight() < 9 || clip.pattern->notes.empty())
        return;
    const auto [low, high] = std::minmax_element(clip.pattern->notes.begin(), clip.pattern->notes.end(),
        [](const MidiNote& a, const MidiNote& b) { return a.key < b.key; });
    const auto pitchRange = std::max(8, high->key - low->key);
    const auto first = std::max(0, static_cast<int>(std::floor((timing.quarterAtTime(timeAt(visible.getX())) - clip.beat) / clip.pattern->beats)));
    g.setColour(tint.brighter(0.55f).withAlpha(clip.muted ? 0.46f : 0.9f));
    for (int repeat = first; repeat < first + 128; ++repeat)
    {
        const auto begin = clip.beat + repeat * clip.pattern->beats;
        if (begin >= clip.end() || xAt(timing.timeAtQuarter(begin)) > visible.getRight())
            break;
        for (const auto& note : clip.pattern->notes)
        {
            if (begin + note.beat >= clip.end())
                continue;
            const auto x = xAt(timing.timeAtQuarter(begin + note.beat));
            const auto end = xAt(timing.timeAtQuarter(std::min(clip.end(), begin + note.beat + note.length)));
            const auto y = body.getBottom() - 2 - (note.key - low->key) * (body.getHeight() - 4) / pitchRange;
            g.fillRect(x, y, std::max(2, end - x), 2);
        }
    }
}

juce::Rectangle<int> Timeline::fadeHandle(const Clip& clip, juce::Rectangle<int> bounds, bool right) const
{
    if (bounds.getWidth() < 24)
        return {};
    const auto distance = juce::jlimit(5, bounds.getWidth() - 5, xAt(right ? clip.fadeOut - clip.fadeOutOffset : clip.fadeIn - clip.fadeInOffset));
    const auto x = right ? bounds.getRight() - distance : bounds.getX() + distance;
    return {x - 3, bounds.getY() + 2, 6, 6};
}

void Timeline::drawFades(juce::Graphics& g, const Clip& clip, juce::Rectangle<int> bounds, bool marked) const
{
    for (const bool right : {false, true})
    {
        const auto fade = right ? clip.fadeOut : clip.fadeIn;
        const auto offset = right ? clip.fadeOutOffset : clip.fadeInOffset;
        const auto shape = right ? clip.fadeOutShape : clip.fadeInShape;
        const auto length = std::min(clip.duration(), fade - offset);
        const auto handle = fadeHandle(clip, bounds, right);
        if (length > 0)
        {
            const auto edge = static_cast<float>(right ? bounds.getRight() - 1 : bounds.getX());
            const auto inner = edge + (right ? -1 : 1) * xAt(length);
            const auto y = static_cast<float>(bounds.getY() + 9);
            const auto bottom = static_cast<float>(bounds.getBottom() - 3);
            juce::Path curve;
            const auto point = [&](float position) {
                const auto amplitude = fadeAmplitude(shape, static_cast<float>((offset + length * position) / fade));
                return juce::Point<float>(juce::jmap(position, edge, inner), juce::jmap(amplitude, bottom, y));
            };
            curve.startNewSubPath(point(0));
            constexpr auto steps = 24;
            for (int step = 1; step <= steps; ++step)
                curve.lineTo(point(static_cast<float>(step) / steps));
            auto shaded = curve;
            shaded.lineTo(inner, y);
            shaded.lineTo(edge, y);
            shaded.closeSubPath();
            g.setColour(background.withAlpha(0.46f));
            g.fillPath(shaded);
            g.setColour(accent.withAlpha(0.85f));
            g.strokePath(curve, juce::PathStrokeType(1.3f));
        }
        if (!handle.isEmpty() && (marked || length > 0))
        {
            g.setColour(accent);
            g.fillRoundedRectangle(handle.toFloat(), 1.6f);
        }
    }
}

void Timeline::drawWaveform(juce::Graphics& g, const Clip& clip,
                            juce::Rectangle<int> bounds, juce::Rectangle<int> visible, TempoMap timing) const
{
    const auto& peaks = clip.source->peaks;
    if (peaks.empty())
        return;
    const auto scale = peaks.size() / clip.source->duration();
    const auto xMin = juce::jmax(bounds.getX() + 2, visible.getX());
    const auto xMax = juce::jmin(bounds.getRight() - 2, visible.getRight());
    const auto count = static_cast<int>(peaks.size());
    const auto secondsPerPixel = clip.duration() / bounds.getWidth();
    const bool stereo = clip.source->channels() == 2;
    const auto drawLane = [&](juce::Rectangle<int> lane, size_t channel) {
        const auto centre = static_cast<float>(lane.getCentreY());
        const auto extent = lane.getHeight() * (stereo ? 0.44f : 0.42f);
        for (int x = xMin; x < xMax; ++x)
        {
            const auto elapsed = (x - bounds.getX()) * secondsPerPixel;
            const auto phase = clip.sourceOffset(elapsed, timing);
            const auto time = clip.loop ? clip.loop->sourceTime(phase) : phase;
            const auto span = clip.loop && clip.loop->followsTempo() ? clip.sourceOffset(elapsed + secondsPerPixel, timing) - phase : secondsPerPixel;
            float low = 0, high = 0;
            const auto add = [&](double begin, double end) {
                const auto first = std::clamp(static_cast<int>(begin * scale), 0, count - 1);
                const auto last = std::clamp(static_cast<int>(std::ceil(end * scale)), first + 1, count);
                for (int i = first; i < last; ++i)
                {
                    low = std::min(low, peaks[static_cast<size_t>(i)].low[channel]);
                    high = std::max(high, peaks[static_cast<size_t>(i)].high[channel]);
                }
            };
            if (!clip.loop) add(time, time + secondsPerPixel);
            else if (span >= clip.loop->length()) add(clip.loop->begin, clip.loop->end);
            else
            {
                const auto end = time + span;
                add(time, std::min(end, clip.loop->end));
                if (end > clip.loop->end) add(clip.loop->begin, clip.loop->begin + end - clip.loop->end);
            }
            if (clip.invertedPolarity)
            {
                std::swap(low, high);
                low = -low;
                high = -high;
            }
            low *= clip.gain;
            high *= clip.gain;
            if (stereo)
            {
                const auto top = centre - std::min(high, 1.0f) * extent;
                g.drawVerticalLine(x, top, std::max(top + 1.0f, centre - std::max(low, -1.0f) * extent));
            }
            else
            {
                const auto height = std::clamp(std::max(-low, high) * extent, 1.0f, extent);
                g.drawVerticalLine(x, centre - height, centre + height);
            }
        }
    };
    if (stereo)
        drawLane(bounds.removeFromTop(bounds.getHeight() / 2), 0);
    drawLane(bounds, stereo ? 1 : 0);
}
}
