#include "GuitarTabLane.h"
#include "GuitarTabSource.h"
#include "GuitarTabScore.h"
#include "GuitarHarmony.h"
#include "Session.h"

namespace studio::guitartab
{
namespace
{
// Do not retain the session's plug-ins, unrelated media or mix automation
// in a background job. The one selected track is always row zero here.
std::shared_ptr<Arrangement> snapshot(const Arrangement& project, int row)
{
    auto copy = std::make_shared<Arrangement>();
    copy->bpm = project.bpm;
    copy->signature = project.signature;
    copy->tempoChanges = project.tempoChanges;
    const auto& original = project.tracks[static_cast<size_t>(row)];
    auto& channel = copy->tracks.emplace_back();
    channel.id = original.id;
    channel.isMidi = original.isMidi;
    channel.isGroup = original.isGroup;
    channel.frozen = original.frozen;
    channel.drumKit = original.drumKit;
    channel.followSectionTranspose = original.followSectionTranspose;
    channel.midiProcessors = original.midiProcessors;
    if (channel.isMidi)
    {
        for (const auto& clip : project.midiClips)
            if (clip.track == original.id && !clip.muted && clip.takeLane == 0) copy->midiClips.push_back(clip);
    }
    else
    {
        const auto lane = channel.frozen ? Clip::frozenLane : 0;
        for (const auto& clip : project.clips)
            if (clip.track == row && clip.lane == lane && !clip.muted)
                copy->clips.emplace_back(clip).track = 0;
    }
    return copy;
}

bool matches(const Arrangement& a, const Arrangement& b)
{
    const auto& left = a.tracks.front();
    const auto& right = b.tracks.front();
    return a.bpm == b.bpm && a.signature == b.signature && a.tempoChanges == b.tempoChanges &&
           left.isMidi == right.isMidi && left.frozen == right.frozen && left.drumKit == right.drumKit &&
           left.followSectionTranspose == right.followSectionTranspose && left.midiProcessors == right.midiProcessors &&
           a.clips == b.clips && a.midiClips == b.midiClips;
}
}

Lane::Lane(juce::ThreadPool& pool) : workers(pool)
{
    scoreHeader.refresh = header.refresh = [this] { schedule(true, true); };
    header.changePosition = [this](int value) {
        options.position = std::clamp(value, 0, std::min(21, guitarLastFret - options.capo));
        schedule(false, true);
    };
    scoreHeader.change = header.change = [this](int tuning, int capo, bool chords) {
        const bool analyze = options.chords != chords;
        options = {tuning, capo, chords, std::min(options.position, guitarLastFret - capo)};
        schedule(analyze, true);
    };
}

void Lane::setTabsShown(bool show)
{
    tabsShown = show;
    if (show && !mapped && source) schedule(false, true);
}

Lane::~Lane()
{
    stopTimer();
    if (stop) stop->store(true);
}

void Lane::sync(const Arrangement& project, int row, juce::Colour colour)
{
    header.refreshColours();
    scoreHeader.refreshColours();
    const bool changed = tint != colour;
    tint = colour;
    if (!source || revision != project.revision)
    {
        revision = project.revision;
        auto next = snapshot(project, row);
        if (!source || !matches(*source, *next))
        {
            const auto initial = !source;
            source = std::move(next);
            schedule(true, initial);
            return;
        }
    }
    if (changed) updateHeader();
}

void Lane::updateHeader()
{
    for (auto* h : {&header, &scoreHeader})
        h->update(tint, source->tracks.front().isMidi, options.tuning, options.capo, options.chords, ready(), options.position);
}

void Lane::showSheet(juce::Component& owner, const juce::String& trackName)
{
    if (!ready()) return;
    auto copy = *source;
    copy.tracks.front().name = trackName;
    open(owner, std::move(copy), 0, options, notes);
}

void Lane::schedule(bool readSource, bool immediate)
{
    if (stop) stop->store(true);
    stopTimer();
    if (readSource)
    {
        notes.reset();
        staff.clear();
    }
    mapped = false;
    for (auto& line : strings) line.clear();
    hasEvents = false;
    message = !source->tracks.front().isMidi && !notes ? "Analyzing audio..." : "Mapping notes...";
    updateHeader();
    if (repaintRow) repaintRow();
    // Debounce rapid note moves and trims, but show an explicit request right away.
    if (immediate) timerCallback();
    else startTimer(130);
}

void Lane::timerCallback()
{
    stopTimer();
    stop = std::make_shared<std::atomic<bool>>(false);
    const auto tuning = museTunings[static_cast<size_t>(options.tuning)].strings;
    workers.addJob([weak = weak_from_this(), token = stop, input = source, cached = notes, tuning,
                               settings = options, tab = tabsShown] {
        if (token->load()) return;
        auto output = std::make_shared<Output>();
        try
        {
            output->notes = cached;
            if (!cached)
            {
                auto pitches = std::make_shared<std::vector<Note>>();
                output->message = collect(*input, 0, *token, *pitches, settings.chords);
                if (output->message.isEmpty()) output->notes = std::move(pitches);
            }
            if (token->load()) return;
            if (output->notes)
            {
                const auto timing = input->timing();
                if (!cached)
                {
                    output->staff.reserve(output->notes->size());
                    for (const auto& note : *output->notes)
                    {
                        if (token->load()) return;
                        output->staff.push_back({timing.midiTimeAtQuarter(note.start),
                                                 timing.midiTimeAtQuarter(note.start + note.length), note.pitch});
                    }
                    std::sort(output->staff.begin(), output->staff.end(), [](const ScoreNote& a, const ScoreNote& b) {
                        return std::tie(a.start, a.pitch) < std::tie(b.start, b.pitch);
                    });
                }
                const auto result = tab ? assign(*output->notes, tuning, settings.capo, token.get(), settings.position) : Result{};
                output->events.reserve(result.hits.size());
                for (const auto& hit : result.hits)
                {
                    if (token->load()) return;
                    output->events.push_back({timing.midiTimeAtQuarter(hit.start),
                                              timing.midiTimeAtQuarter(hit.start + hit.length), hit.string, hit.fret});
                }
                if (tab && output->events.empty()) output->message = "No playable notes. Try another tuning or a lower capo.";
            }
        }
        catch (const std::bad_alloc&)
        {
            output->events.clear();
            output->staff.clear();
            output->notes.reset();
            output->message = "Could not allocate memory to detect notes.";
        }
        if (token->load()) return;
        juce::MessageManager::callAsync([weak, token, output] {
            if (token->load()) return;
            if (const auto lane = weak.lock()) lane->apply(std::move(*output));
        });
    });
}

void Lane::paintScore(juce::Graphics& g, juce::Rectangle<int> bounds, TempoMap timing, double scale, juce::Rectangle<int> view) const
{
    const juce::Graphics::ScopedSaveState state(g);
    if (!g.reduceClipRegion(bounds)) return;
    g.setColour(trackLaneHeaderColour(tint));
    g.fillRect(bounds);
    g.setColour(trackLaneBorderColour(tint));
    g.drawRect(bounds);
    if (scoreReady()) return paintStaff(g, bounds, timing, scale, staff);
    g.setFont(juce::FontOptions(14.f));
    g.setColour(text);
    g.drawFittedText(tr(message), bounds.withX(view.getX()).withWidth(view.getWidth()).reduced(leftPanelPadding),
                     juce::Justification::centred, 2);
}

void Lane::apply(Output output)
{
    for (const auto& event : output.events) strings[static_cast<size_t>(event.string)].push_back(event);
    hasEvents = !output.events.empty();
    mapped = tabsShown;
    if (!output.staff.empty()) staff = std::move(output.staff);
    message = std::move(output.message);
    notes = std::move(output.notes);
    updateHeader();
    if (repaintRow) repaintRow();
}
}
