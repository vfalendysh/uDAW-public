#include "ProjectInternal.h"
#include "../Mixer.h"
#include "../PluginHost.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace udaw::project
{
static juce::var encodeView(const ProjectView& view, bool includeEditingViews = true)
{
    juce::Array<juce::var> heights, selected, midiSelection, automation, takes, hiddenTracks, compactMixer, mixerEqualizers, analysis;
    juce::Array<juce::var> folders;
    for (const auto& folder : view.trackFolders)
    {
        juce::Array<juce::var> members;
        for (const auto& member : folder.members) members.add(member.toString());
        auto entry = object({{"id", folder.id.toString()}, {"name", folder.name}, {"collapsed", folder.collapsed},
                             {"size", static_cast<int>(folder.size)}, {"members", members}});
        if (folder.beforeTrack) entry.getDynamicObject()->setProperty("beforeTrack", folder.beforeTrack->toString());
        folders.add(std::move(entry));
    }
    for (const auto height : view.trackHeights)
        heights.add(height);
    for (const auto clip : view.selectedClips)
        selected.add(clip);
    for (const auto& clip : view.selectedMidiClips)
        midiSelection.add(clip);
    for (const auto& [track, parameter] : view.automationRows)
        automation.add(juce::Array<juce::var>{track, parameter});
    for (const auto& track : view.hiddenTakes)
        takes.add(track);
    for (const auto& track : view.hiddenTracks)
        hiddenTracks.add(track);
    for (const auto& track : view.compactMixerTracks)
        compactMixer.add(track);
    for (const auto& track : view.mixerTrackEqualizers)
        mixerEqualizers.add(track);
    for (const auto& track : view.trackAnalysis)
        analysis.add(track);
    juce::Array<juce::var> pinnedTracks;
    for (const auto& track : view.pinnedTracks) pinnedTracks.add(track);
    juce::Array<juce::var> analysisPanels, analysisHeights, analysisReferences, pausedAnalysis;
    for (const auto& track : view.analysisPanels.pausedTracks) pausedAnalysis.add(track);
    for (const auto& [track, panels] : view.analysisPanels.tracks)
        analysisPanels.add(juce::var(juce::Array<juce::var>{track, panels}));
    for (const auto& [track, height] : view.analysisPanels.trackHeights)
        analysisHeights.add(juce::var(juce::Array<juce::var>{track, height}));
    for (const auto& [track, reference] : view.analysisPanels.references)
        analysisReferences.add(juce::var(juce::Array<juce::var>{track, reference}));
    auto result = object({{"trackHeights", juce::var(heights)}, {"masterHeight", view.masterHeight},
                   {"expandedHeight", view.expandedHeight}, {"scrollY", view.scrollY},
                   {"selectedTrack", view.selectedTrack}, {"selectedClip", view.selectedClip},
                   {"selectedClips", selected}, {"selectedMidi", view.selectedMidi}, {"selectedMidiClips", midiSelection},
                   {"masterSelected", view.masterSelected}, {"masterBefore", view.masterBefore},
                   {"zoom", view.zoom}, {"scrollTime", view.scrollTime}, {"playhead", view.playhead},
                   {"loop", view.loop}, {"punch", view.punch}, {"showMixer", view.showMixer}, {"showDeviceDock", view.showDeviceDock},
                   // Preserve the project keys written before the Muse rename.
                   {"showThirdEye", view.showMuse}, {"thirdEyeGuitar", view.museGuitar}, {"thirdEyeTrack", view.museTrack},
                   {"thirdEyeLabels", view.museLabels}, {"thirdEyeSourceNotes", view.museSourceNotes},
                   {"thirdEyeFullChords", view.museFullChords}, {"museChordShapes", view.museChordShapes},
                   {"museTuning", view.museTuning}, {"museGuitarPosition", view.museGuitarPosition}, {"museScaleMode", view.museScaleMode},
                   {"museWheel", view.museWheel}, {"museIdeas", view.museIdeas}, {"museEasyShapes", view.museEasyShapes},
                   {"museFollowChords", view.museFollowChords}, {"museArpeggio", view.museArpeggio},
                   {"musePhraseScope", view.musePhraseScope}, {"museMood", view.museMood}, {"museSketch", view.museSketch},
                   {"showChords", view.showChords}, {"showOverrides", view.showOverrides},
                   {"showMasterEq", view.showMasterEq}, {"showMasterSpectrum", view.showMasterSpectrum}, {"mixerScrollX", view.mixerScrollX},
                   {"compactMixerTracks", compactMixer}, {"compactMixerMaster", view.compactMixerMaster},
                   {"mixerTrackEqualizers", mixerEqualizers},
                   {"trackAnalysis", analysis}, {"pinnedTracks", pinnedTracks}, {"showMasterAnalysis", view.showMasterAnalysis},
                   {"trackAnalysisPanels", analysisPanels}, {"masterAnalysisPanels", view.analysisPanels.master},
                   {"pausedTrackAnalysis", pausedAnalysis}, {"masterAnalysisPaused", view.analysisPanels.masterPaused},
                   {"trackAnalysisHeights", analysisHeights}, {"masterAnalysisHeight", view.analysisPanels.masterHeight},
                   {"analysisReferences", analysisReferences},
                   {"showProjectHistory", view.showProjectHistory}, {"milestoneBase", view.milestoneBase},
                   {"showArrangementNavigator", view.showArrangementNavigator},
                   {"showAssistant", view.showAssistant}, {"snap", view.snap}, {"follow", view.follow}, {"click", view.click},
                   {"clickSound", view.clickSettings.sound}, {"clickVolume", view.clickSettings.volume},
                   {"clickSeparateOutput", view.clickSettings.separateOutput},
                   {"countIn", view.countIn}, {"snapDivision", view.snapDivision}, {"relativeClipSnap", view.relativeClipSnap},
                   {"zeroCrossingSnap", view.zeroCrossingSnap}, {"nudgeAmount", view.nudgeAmount}, {"autoCrossfade", view.autoCrossfade}, {"suspendClipGroups", view.suspendClipGroups},
                   {"countInBars", view.countInBars}, {"ripple", view.ripple},
                   {"pianoTrack", view.pianoTrack}, {"pianoClip", view.pianoClip}, {"pianoHeight", view.pianoHeight},
                   {"pianoDivision", view.pianoDivision}, {"pianoScroll", view.pianoScroll}, {"automationRows", automation}, {"hiddenTakes", takes},
                   {"compactTrackLayout", view.usesCompactTrackLayout}, {"hiddenTracks", hiddenTracks}, {"trackFolders", folders}});
    if (view.pianoDrumGrid) result.getDynamicObject()->setProperty("pianoDrumGrid", *view.pianoDrumGrid);
    if (!view.inlineLaneOrders.empty())
    {
        juce::Array<juce::var> orders;
        for (const auto& [track, lanes] : view.inlineLaneOrders)
        {
            juce::Array<juce::var> ids;
            for (const auto& lane : lanes) ids.add(lane);
            orders.add(juce::Array<juce::var>{track.toString(), ids});
        }
        result.getDynamicObject()->setProperty("inlineLaneOrders", orders);
    }
    if (view.reverseMasterAutomation) result.getDynamicObject()->setProperty("reverseMasterAutomation", true);
    if (includeEditingViews && !view.editingViews.empty())
    {
        juce::Array<juce::var> saved;
        for (const auto& entry : view.editingViews)
        {
            juce::Array<juce::var> tracks, rangeTracks;
            for (const auto& id : entry.trackOrder) tracks.add(id);
            for (const auto& id : entry.rangeTracks) rangeTracks.add(id);
            saved.add(object({{"name", entry.name}, {"layout", encodeView(entry.layout, false)}, {"tracks", tracks},
                              {"rangeTracks", rangeTracks}, {"rangeStart", entry.rangeStart}, {"rangeEnd", entry.rangeEnd}}));
        }
        result.getDynamicObject()->setProperty("editingViews", saved);
    }
    return result;
}

static bool validInlineLaneId(const juce::String& id)
{
    if (id == "score" || id == "tabs" || id == "roll" || id == "auto-score") return true;
    const auto validIndex = [](const juce::String& text, int limit) {
        if (text.isEmpty() || text.length() > 3 || !text.containsOnly("0123456789")) return false;
        const auto value = text.getIntValue();
        return value < limit && juce::String(value) == text;
    };
    if (id.startsWith("automation:"))
        return validIndex(id.substring(11), static_cast<int>(automationLaneCount));
    if (!id.startsWith("plugin:") || id.length() > 200) return false;
    // Split only the slot prefix. Parameter IDs may contain colons.
    const auto separator = id.indexOfChar(7, ':');
    if (separator < 0 || separator + 1 == id.length() || id.length() - separator - 1 > 160) return false;
    const auto slot = id.substring(7, separator);
    if (slot == "-1" || validIndex(slot, PluginRuntime::maxSlots)) return true;
    return slot.length() == 32 && !juce::Uuid(slot).isNull() && juce::Uuid(slot).toString() == slot;
}

static void readInlineLaneOrders(const juce::var& value, ProjectView& view)
{
    const auto* orders = value.getArray();
    if (!orders || orders->size() > 64) return;
    constexpr auto maxLanes = 4 + automationLaneCount + (PluginRuntime::maxSlots + 1) * PluginAutomation::maxLanes;
    for (const auto& row : *orders)
    {
        const auto* fields = row.getArray();
        if (!fields || fields->size() != 2 || !(*fields)[0].isString()) continue;
        const auto key = (*fields)[0].toString();
        const auto* ids = (*fields)[1].getArray();
        if (key.length() != 32 || !ids || static_cast<size_t>(ids->size()) > maxLanes) continue;
        const juce::Uuid track(key);
        if (track.isNull() || track.toString() != key || view.inlineLaneOrders.contains(track)) continue;
        juce::StringArray lanes;
        for (const auto& lane : *ids)
            if (lane.isString() && validInlineLaneId(lane.toString())) lanes.addIfNotAlreadyThere(lane.toString());
        if (!lanes.isEmpty()) view.inlineLaneOrders.emplace(track, std::move(lanes));
    }
}

static ProjectView decodeView(const juce::DynamicObject* data, bool includeEditingViews = true)
{
    ProjectView view;
    if (data == nullptr)
        return view;
    const auto readInt = [data](const char* field, int& value) {
        const auto& item = data->getProperty(field);
        if (item.isInt()) value = static_cast<int>(item);
    };
    readInt("masterHeight", view.masterHeight);
    readInt("expandedHeight", view.expandedHeight);
    readInt("scrollY", view.scrollY);
    readInt("selectedTrack", view.selectedTrack);
    readInt("selectedClip", view.selectedClip);
    readInt("snapDivision", view.snapDivision);
    readInt("nudgeAmount", view.nudgeAmount);
    readInt("countInBars", view.countInBars);
    readInt("ripple", view.ripple);
    readInt("mixerScrollX", view.mixerScrollX);
    readInt("pianoHeight", view.pianoHeight);
    readInt("pianoDivision", view.pianoDivision);
    readInt("pianoScroll", view.pianoScroll);
    if (const auto& mode = data->getProperty("pianoDrumGrid"); mode.isBool())
        view.pianoDrumGrid = static_cast<bool>(mode);
    const auto readId = [data](const char* field, juce::String& value) {
        const auto& item = data->getProperty(field);
        if (item.isString() && item.toString().length() == 32) value = item.toString();
    };
    readId("pianoTrack", view.pianoTrack);
    readId("masterBefore", view.masterBefore);
    readId("pianoClip", view.pianoClip);
    readId("selectedMidi", view.selectedMidi);
    readId("milestoneBase", view.milestoneBase);
    const auto& compactTrackLayout = data->getProperty("compactTrackLayout");
    view.usesCompactTrackLayout = compactTrackLayout.isBool() && static_cast<bool>(compactTrackLayout);
    if (const auto* heights = data->getProperty("trackHeights").getArray(); heights && heights->size() <= 64)
        for (const auto& height : *heights)
            view.trackHeights.push_back(height.isInt() ? static_cast<int>(height) : 0);
    if (const auto* selected = data->getProperty("selectedClips").getArray(); selected && selected->size() <= 4096)
        for (const auto& clip : *selected)
            if (clip.isInt() && static_cast<int>(clip) >= 0)
                view.selectedClips.push_back(static_cast<int>(clip));
    if (const auto* selected = data->getProperty("selectedMidiClips").getArray(); selected && selected->size() <= 4096)
        for (const auto& clip : *selected)
            if (clip.isString() && clip.toString().length() == 32 && clip.toString().containsOnly("0123456789abcdef"))
                view.selectedMidiClips.push_back(clip.toString());
    readInlineLaneOrders(data->getProperty("inlineLaneOrders"), view);
    constexpr auto maxAutomationRows = 64 * static_cast<int>(automationFields.size());
    if (const auto* rows = data->getProperty("automationRows").getArray(); rows && rows->size() <= maxAutomationRows)
        for (const auto& row : *rows)
            if (const auto* fields = row.getArray(); fields && fields->size() == 2 &&
                (*fields)[0].isString() && (*fields)[0].toString().length() == 32 && (*fields)[1].isInt())
                view.automationRows.emplace_back((*fields)[0].toString(), static_cast<int>((*fields)[1]));
    if (const auto* takes = data->getProperty("hiddenTakes").getArray(); takes && takes->size() <= 64)
        for (const auto& track : *takes)
            if (track.isString() && track.toString().length() == 32)
                view.hiddenTakes.push_back(track.toString());
    const auto readTrackIds = [data](const char* key, std::vector<juce::String>& ids) {
        if (const auto* tracks = data->getProperty(key).getArray(); tracks && tracks->size() <= 64)
            for (const auto& track : *tracks)
                if (track.isString() && track.toString().length() == 32 && track.toString().containsOnly("0123456789abcdef"))
                    ids.push_back(track.toString());
    };
    readTrackIds("compactMixerTracks", view.compactMixerTracks);
    readTrackIds("mixerTrackEqualizers", view.mixerTrackEqualizers);
    readTrackIds("trackAnalysis", view.trackAnalysis);
    readTrackIds("pinnedTracks", view.pinnedTracks);
    readTrackIds("pausedTrackAnalysis", view.analysisPanels.pausedTracks);
    view.analysisPanels.masterPaused = static_cast<bool>(data->getProperty("masterAnalysisPaused"));
    const auto readAnalysisSetting = [data](const char* trackKey, const char* masterKey, int minValue, int maxValue,
                                            auto& tracks, int& master) {
        const auto valid = [=](const juce::var& value) {
            return value.isInt() && static_cast<int>(value) >= minValue && static_cast<int>(value) <= maxValue;
        };
        if (const auto& value = data->getProperty(masterKey); valid(value))
            master = static_cast<int>(value);
        if (const auto* rows = data->getProperty(trackKey).getArray(); rows && rows->size() <= 64)
            for (const auto& row : *rows)
                if (const auto* fields = row.getArray(); fields && fields->size() == 2 && (*fields)[0].isString() &&
                    (*fields)[0].toString().length() == 32 && (*fields)[0].toString().containsOnly("0123456789abcdef") &&
                    valid((*fields)[1]))
                    tracks.emplace_back((*fields)[0].toString(), static_cast<int>((*fields)[1]));
    };
    readAnalysisSetting("trackAnalysisPanels", "masterAnalysisPanels", 0, AnalysisPanelLayout::maximumMask,
                        view.analysisPanels.tracks, view.analysisPanels.master);
    readAnalysisSetting("trackAnalysisHeights", "masterAnalysisHeight", AnalysisPanelLayout::minimumHeight,
                        AnalysisPanelLayout::maximumHeight, view.analysisPanels.trackHeights, view.analysisPanels.masterHeight);
    if (const auto* pairs = data->getProperty("analysisReferences").getArray(); pairs && pairs->size() <= 65)
        for (const auto& pair : *pairs)
            if (const auto* fields = pair.getArray(); fields && fields->size() == 2)
            {
                const auto from = (*fields)[0].toString(), to = (*fields)[1].toString();
                if (from != to && from.length() == 32 && to.length() == 32 &&
                    from.containsOnly("0123456789abcdef") && to.containsOnly("0123456789abcdef"))
                    view.analysisPanels.references.emplace_back(from, to);
            }
    readTrackIds("hiddenTracks", view.hiddenTracks);
    if (const auto* folders = data->getProperty("trackFolders").getArray();
        folders && static_cast<size_t>(folders->size()) <= TrackFolder::maximumCount)
    {
        std::set<juce::Uuid> folderIds, assignedTracks;
        for (const auto& value : *folders)
        {
            auto* folder = value.getDynamicObject();
            if (!folder) continue;
            const auto name = folder->getProperty("name").toString().trim().substring(0, 116);
            const auto key = folder->getProperty("id").toString();
            const auto id = juce::Uuid(key);
            const auto* members = folder->getProperty("members").getArray();
            if (id.isNull() || id.toString() != key || name.isEmpty() || !members || members->size() > 64 ||
                !folderIds.insert(id).second)
                continue;
            TrackFolder entry {id, name, {}, static_cast<bool>(folder->getProperty("collapsed"))};
            const auto& size = folder->getProperty("size");
            if (size.isInt() && static_cast<int>(size) >= 0 && static_cast<int>(size) <= static_cast<int>(TrackFolder::Size::superCompact))
                entry.size = static_cast<TrackFolder::Size>(static_cast<int>(size));
            const auto before = folder->getProperty("beforeTrack").toString();
            if (const juce::Uuid anchor(before); anchor.toString() == before) entry.beforeTrack = anchor;
            for (const auto& member : *members)
            {
                const auto track = juce::Uuid(member.toString());
                if (member.isString() && !track.isNull() && track.toString() == member.toString() && assignedTracks.insert(track).second)
                    entry.members.push_back(track);
            }
            view.trackFolders.push_back(std::move(entry));
        }
    }
    double value = 0;
    if (readNumber(*data, "zoom", value)) view.zoom = value;
    if (readNumber(*data, "scrollTime", value)) view.scrollTime = value;
    if (readNumber(*data, "playhead", value)) view.playhead = value;
    if (data->getProperty("loop").isBool()) view.loop = static_cast<bool>(data->getProperty("loop"));
    if (data->getProperty("punch").isBool()) view.punch = static_cast<bool>(data->getProperty("punch"));
    if (data->getProperty("showMixer").isBool()) view.showMixer = static_cast<bool>(data->getProperty("showMixer"));
    if (data->getProperty("showDeviceDock").isBool()) view.showDeviceDock = static_cast<bool>(data->getProperty("showDeviceDock"));
    if (data->getProperty("showChords").isBool()) view.showChords = static_cast<bool>(data->getProperty("showChords"));
    if (data->getProperty("showOverrides").isBool()) view.showOverrides = static_cast<bool>(data->getProperty("showOverrides"));
    if (data->getProperty("showMasterEq").isBool()) view.showMasterEq = static_cast<bool>(data->getProperty("showMasterEq"));
    const auto readBool = [data](const char* field, bool& value) {
        const auto& item = data->getProperty(field);
        if (item.isBool()) value = static_cast<bool>(item);
    };
    readBool("reverseMasterAutomation", view.reverseMasterAutomation);
    readBool("showThirdEye", view.showMuse);
    readBool("thirdEyeGuitar", view.museGuitar);
    readBool("thirdEyeSourceNotes", view.museSourceNotes);
    readBool("thirdEyeFullChords", view.museFullChords);
    readBool("museChordShapes", view.museChordShapes);
    readBool("museWheel", view.museWheel);
    readBool("museIdeas", view.museIdeas);
    readBool("museEasyShapes", view.museEasyShapes);
    readBool("museFollowChords", view.museFollowChords);
    readBool("museArpeggio", view.museArpeggio);
    if (const auto& scope = data->getProperty("musePhraseScope"); scope.isInt()) view.musePhraseScope = static_cast<int>(scope);
    if (const auto& mood = data->getProperty("museMood"); mood.isInt()) view.museMood = static_cast<int>(mood);
    if (const auto* draft = data->getProperty("museSketch").getArray(); draft && draft->size() <= 16)
        view.museSketch = *draft;
    if (const auto& tuning = data->getProperty("museTuning"); tuning.isInt())
        view.museTuning = static_cast<int>(tuning);
    if (const auto& position = data->getProperty("museGuitarPosition"); position.isInt())
        view.museGuitarPosition = static_cast<int>(position);
    if (const auto& mode = data->getProperty("museScaleMode"); mode.isInt())
        view.museScaleMode = static_cast<int>(mode);
    if (const auto& labels = data->getProperty("thirdEyeLabels"); labels.isInt())
        view.museLabels = juce::jlimit(0, 2, static_cast<int>(labels));
    if (data->getProperty("thirdEyeTrack").isString())
        view.museTrack = data->getProperty("thirdEyeTrack").toString().substring(0, 36);
    readBool("showMasterSpectrum", view.showMasterSpectrum);
    readBool("showMasterAnalysis", view.showMasterAnalysis);
    readBool("compactMixerMaster", view.compactMixerMaster);
    readBool("showAssistant", view.showAssistant);
    readBool("showArrangementNavigator", view.showArrangementNavigator);
    readBool("showProjectHistory", view.showProjectHistory);
    readBool("snap", view.snap);
    readBool("relativeClipSnap", view.relativeClipSnap);
    readBool("zeroCrossingSnap", view.zeroCrossingSnap);
    readBool("autoCrossfade", view.autoCrossfade);
    readBool("suspendClipGroups", view.suspendClipGroups);
    readBool("follow", view.follow);
    readBool("click", view.click);
    const auto sound = data->getProperty("clickSound");
    const auto volume = data->getProperty("clickVolume");
    if (sound.isInt() && juce::isPositiveAndBelow(static_cast<int>(sound), static_cast<int>(ClickSettings::sounds.size())))
        view.clickSettings.sound = static_cast<int>(sound);
    if (volume.isInt())
        view.clickSettings.volume = juce::jlimit(0, 100, static_cast<int>(volume));
    readBool("clickSeparateOutput", view.clickSettings.separateOutput);
    readBool("countIn", view.countIn);
    readBool("masterSelected", view.masterSelected);
    if (const auto* entries = data->getProperty("editingViews").getArray(); includeEditingViews && entries)
    {
        for (const auto& item : *entries)
        {
            if (view.editingViews.size() >= NamedEditingView::limit) break;
            const auto* entry = item.getDynamicObject();
            if (!entry) continue;
            const auto name = entry->getProperty("name").toString().trim().substring(0, 80);
            const auto* layout = entry->getProperty("layout").getDynamicObject();
            if (name.isEmpty() || !layout || std::any_of(view.editingViews.begin(), view.editingViews.end(),
                [&](const auto& existing) { return existing.name.equalsIgnoreCase(name); })) continue;
            NamedEditingView saved;
            saved.name = name;
            saved.layout = decodeView(layout, false);
            const auto readIds = [&](const char* field, std::vector<juce::String>& ids) {
                if (const auto* values = entry->getProperty(field).getArray())
                    for (const auto& value : *values)
                    {
                        if (ids.size() >= 64) break;
                        const auto id = value.toString();
                        if (id.length() != 32 || juce::Uuid(id).isNull() || juce::Uuid(id).toString() != id) continue;
                        if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
                    }
            };
            readIds("tracks", saved.trackOrder);
            readIds("rangeTracks", saved.rangeTracks);
            if (!readNumber(*entry, "rangeStart", saved.rangeStart) || !readNumber(*entry, "rangeEnd", saved.rangeEnd) ||
                saved.rangeStart < 0 || saved.rangeEnd > Session::maxTime || saved.rangeEnd <= saved.rangeStart)
                saved.rangeStart = saved.rangeEnd = 0;
            view.editingViews.push_back(std::move(saved));
        }
    }
    return view;
}
}

using namespace udaw::project;

juce::var encodeProjectView(const ProjectView& view) { return encodeView(view); }

ProjectView decodeProjectView(const juce::var& value) { return decodeView(value.getDynamicObject()); }
