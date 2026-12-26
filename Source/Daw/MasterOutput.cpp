#include "MasterOutput.h"
#include "PlayheadDisplay.h"
#include "PluginHost.h"
#include <algorithm>
#include <cmath>

namespace studio
{
MasterOutputView::MasterOutputView() { setTitle("Master mix waveform"); }

MasterOutputView::~MasterOutputView()
{
    if (job) job->cancelled.store(true, std::memory_order_relaxed);
    if (worker.joinable()) worker.join();
}

void MasterOutputView::clear()
{
    if (job)
        job->cancelled.store(true, std::memory_order_relaxed);
    rate = 0;
    waveform = {};
    columns = {};
    incomplete = failed = false;
    repaint();
}

void MasterOutputView::RenderJob::collect(Track& track)
{
    // Keep only weak references to devices awaiting their turn. An edit or
    // project switch can then release the old live rack immediately.
    if (track.instrument)
    {
        auto& slot = *track.instrument;
        if (!track.frozen && slot.live)
            devices.push_back({&slot, slot.live, true, !track.mix.muted});
        else if (!track.frozen && !track.mix.muted)
            partial = true;
        slot.live.reset();
    }
    for (auto& slot : track.plugins)
    {
        if (!track.frozen && track.mix.effectsEnabled && !slot.bypassed && slot.live && slot.live->canProcess())
            devices.push_back({&slot, slot.live, false, true});
        slot.live.reset();
    }
}

bool MasterOutputView::RenderJob::cloneNext()
{
    if (prepared == devices.size()) return false;
    const auto& device = devices[prepared++];
    auto& slot = *device.slot;
    slot.live = device.source.lock();
    if (slot.live)
    {
        juce::String error;
        slot.live = PluginRuntime::cloneForOffline(slot, rate, error, device.instrument);
    }
    partial |= device.warn && !slot.live;
    return true;
}

bool MasterOutputView::RenderJob::releaseNext()
{
    while (prepared > 0)
    {
        auto& clone = devices[--prepared].slot->live;
        if (!clone) continue;
        clone.reset();
        break;
    }
    return prepared > 0;
}

void MasterOutputView::refresh(Session& session, uint64_t pluginChanges)
{
    refreshAt(session, pluginChanges, juce::Time::getMillisecondCounter(), isMouseButtonDownAnywhere());
}

void MasterOutputView::refreshAt(Session& session, uint64_t pluginChanges, uint32_t now, bool interacting)
{
    // A hosted device may pump messages during initialization or teardown.
    if (refreshing) return;
    const juce::ScopedValueSetter guard(refreshing, true);
    const auto currentRevision = session.revision();
    const auto currentRate = session.sampleRate();
    if (revision != currentRevision || pluginRevision != pluginChanges || rate != currentRate)
    {
        revision = currentRevision;
        pluginRevision = pluginChanges;
        rate = currentRate;
        changedAt = now;
        pending = true;
        if (job)
            job->cancelled.store(true, std::memory_order_relaxed);
    }

    // Always invalidate obsolete work, even during a drag. Keep all plug-in
    // lifetime operations on the message thread, one device per idle tick.
    if (interacting) return;
    if (worker.joinable())
    {
        finishRender();
        return;
    }
    if (job && (job->retiring || job->cancelled.load(std::memory_order_relaxed)))
    {
        if (!job->releaseNext()) job.reset();
        return;
    }
    if ((!job && (!pending || now - changedAt < 220)) || session.hasRecording()) return;

    try
    {
        if (!job)
        {
            pending = false;
            failed = false;
            auto project = session.arrangement();
            if (project.clips.empty() && project.midiClips.empty())
            {
                const bool hadWaveform = !waveform.points.empty();
                waveform = {};
                columns = {};
                incomplete = false;
                if (hadWaveform && waveformChanged)
                    waveformChanged();
                repaint();
                return;
            }
            job = std::make_unique<RenderJob>();
            job->project = std::move(project);
            job->rate = rate;
            for (auto& track : job->project.tracks) job->collect(track);
            job->collect(job->project.master);
            repaint();
        }
        // Launch on the following tick so edits during the last state capture
        // are checked before the worker sees the completed snapshot.
        if (job->cloneNext()) return;
        worker = std::thread([request = job.get()] {
            try { request->waveform = StereoWaveform::render(request->project, request->rate, request->cancelled); }
            catch (const std::exception&) { request->failed = true; }
            request->done.store(true, std::memory_order_release);
        });
    }
    catch (const std::exception&)
    {
        if (job) job->retiring = true;
        failed = true;
        repaint();
    }
}

void MasterOutputView::finishRender()
{
    if (!job->done.load(std::memory_order_acquire)) return;
    worker.join();
    job->retiring = true;
    if (job->cancelled.load(std::memory_order_relaxed)) return;
    failed = job->failed;
    if (!failed)
    {
        columns = {};
        waveform = std::move(job->waveform);
        incomplete = job->partial;
        if (waveformChanged) waveformChanged();
    }
    repaint();
}

void MasterOutputView::setTimeline(double newScale, int newScroll, int newWidth, TempoMap map, bool newGridOverTracks)
{
    if (newScale == scale && newScroll == scroll && newWidth == width && map.bpm == timing.bpm &&
        map.meter == timing.meter && std::ranges::equal(map.changes, timing.changes) && newGridOverTracks == gridOverTracks)
        return;
    if (scale != newScale) columns = {};
    scale = newScale;
    scroll = newScroll;
    width = newWidth;
    timing.update(map);
    gridOverTracks = newGridOverTracks;
    repaint();
}

void MasterOutputView::setPosition(double time, PlayheadAppearance appearance)
{
    if (time != position || appearance != playheadAppearance)
    {
        const auto previous = juce::roundToInt(position * scale) - scroll;
        const auto next = juce::roundToInt(time * scale) - scroll;
        position = time;
        if (previous == next && playheadAppearance == appearance) return;
        repaint(playheadBounds(previous, getHeight(), playheadAppearance.style));
        playheadAppearance = appearance;
        repaint(playheadBounds(next, getHeight(), playheadAppearance.style));
    }
}

void MasterOutputView::setColourPreset(int preset)
{
    if (colourPreset == preset) return;
    colourPreset = preset;
    repaint();
}

void MasterOutputView::setSmallTrackIcon(bool enabled)
{
    if (std::exchange(smallTrackIcon, enabled) != enabled) repaint();
}

void MasterOutputView::paint(juce::Graphics& g)
{
    g.fillAll(masterBackground);
    drawMasterLaneDividers(g, getLocalBounds(), smallTrackIcon);
    const auto canvas = getLocalBounds().withWidth(std::min(width, getWidth()));
    if (!g.reduceClipRegion(canvas.reduced(0, smallTrackIcon ? smallTrackFrameWidth : masterLaneDividerHeight)))
        return;
    if (!gridOverTracks)
        drawBeatGrid(g, timing.map(), scale, scroll, getHeight(), false);
    if (!waveform.points.empty())
    {
        const auto end = juce::roundToInt(waveform.duration * scale) - scroll;
        auto waves = canvas.reduced(0, 6);
        const juce::Rectangle<int> clip(-scroll, waves.getY(), end + scroll, waves.getHeight());
        if (clip.intersects(canvas))
        {
            const auto tint = colourPreset >= 0 ? paletteColour(colourPreset) : masterTint;
            g.setColour(tint);
            g.fillRoundedRectangle(clip.toFloat(), 4.0f);
            g.setColour(tint.brighter(0.35f));
            g.drawRoundedRectangle(clip.toFloat().reduced(0.5f), 4.0f, 1.0f);
            waves = clip.reduced(1, 2);
            const auto left = waves.removeFromTop(waves.getHeight() / 2);
            g.setColour(tint.brighter(0.72f));
            drawWave(g, left, 0);
            drawWave(g, waves, 1);
        }
    }
    if (gridOverTracks)
        drawBeatGrid(g, timing.map(), scale, scroll, getHeight(), false);
    const auto rendering = job && !job->retiring && !job->cancelled.load(std::memory_order_relaxed);
    if (failed || ((rendering || incomplete) && (waveform.points.empty() || incomplete)))
    {
        g.setColour(secondary);
        g.setFont(juce::FontOptions(12.0f));
        const auto message = failed ? "Could not render the master waveform."
            : incomplete ? "Some inserts are unavailable in the waveform preview" : "Rendering waveform...";
        g.drawText(tr(message),
                   canvas.reduced(10, 0), juce::Justification::centredLeft, true);
    }
    paintPlayhead(g, juce::roundToInt(position * scale) - scroll, getHeight(), playheadAppearance);
}

void MasterOutputView::drawWave(juce::Graphics& g, juce::Rectangle<int> lane, size_t channel) const
{
    const auto centre = static_cast<float>(lane.getCentreY());
    const auto extent = lane.getHeight() * 0.44f;
    const auto visible = lane.getIntersection(g.getClipBounds());
    const auto pointPixels = scale * waveform.secondsPerPoint;
    const auto count = static_cast<int>(waveform.points.size());
    if (visible.isEmpty()) return;
    auto& cache = columns[channel];
    const int capacity = std::clamp(getWidth(), 1, 16384);
    if (static_cast<int>(cache.size()) != capacity) cache.assign(static_cast<size_t>(capacity), Column{});
    for (int x = visible.getX(); x < visible.getRight(); ++x)
    {
        const auto sourceX = x + scroll;
        auto& entry = cache[static_cast<size_t>(sourceX) % cache.size()];
        if (entry.sourceX != sourceX)
        {
            const auto first = std::clamp(static_cast<int>(sourceX / pointPixels), 0, count - 1);
            const auto last = std::clamp(static_cast<int>(std::ceil((sourceX + 1) / pointPixels)), first + 1, count);
            entry = {sourceX};
            for (int i = first; i < last; ++i)
            {
                const auto& point = waveform.points[static_cast<size_t>(i)];
                entry.low = std::min(entry.low, point.low[channel]);
                entry.high = std::max(entry.high, point.high[channel]);
            }
        }
        const auto high = entry.high, low = entry.low;
        const auto top = centre - high * extent;
        g.drawVerticalLine(x, top, std::max(top + 1.0f, centre - low * extent));
    }
}
}
