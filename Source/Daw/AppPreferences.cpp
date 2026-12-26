#include "AppPreferences.h"
#include "Session.h"

namespace
{
MidiSurfaceSettings readSurface(const juce::var& value)
{
    MidiSurfaceSettings result;
    const auto* root = value.getDynamicObject();
    if (!root)
        return result;
    const auto string = [root](const char* key) {
        const auto& field = root->getProperty(key);
        return field.isString() ? field.toString() : juce::String{};
    };
    result.input = string("input");
    result.inputName = string("inputName");
    result.output = string("output");
    result.outputName = string("outputName");
    if (const auto mackie = root->getProperty("mackie"); mackie.isBool())
        result.mackie = static_cast<bool>(mackie);
    if (const auto* entries = root->getProperty("bindings").getArray())
        for (const auto& entry : *entries)
        {
            const auto* fields = entry.getArray();
            if (!fields || fields->size() != 5 || !(*fields)[0].isBool() || !(*fields)[1].isInt() ||
                !(*fields)[2].isInt() || !(*fields)[3].isInt() || !(*fields)[4].isInt())
                continue;
            SurfaceBinding binding {{static_cast<int>((*fields)[1]), static_cast<int>((*fields)[2]), static_cast<bool>((*fields)[0])},
                static_cast<SurfaceAction>(static_cast<int>((*fields)[3])), static_cast<int>((*fields)[4])};
            if (binding.valid() && std::none_of(result.bindings.begin(), result.bindings.end(), [&](const SurfaceBinding& existing) {
                    return existing.key == binding.key || (existing.action == binding.action && existing.slot == binding.slot);
                }))
                result.bindings.push_back(binding);
            if (result.bindings.size() == MidiSurfaceSettings::maxBindings)
                break;
        }
    return result;
}

juce::var writeSurface(const MidiSurfaceSettings& settings)
{
    juce::var result(new juce::DynamicObject);
    auto* root = result.getDynamicObject();
    root->setProperty("input", settings.input);
    root->setProperty("inputName", settings.inputName);
    root->setProperty("output", settings.output);
    root->setProperty("outputName", settings.outputName);
    root->setProperty("mackie", settings.mackie);
    juce::Array<juce::var> entries;
    for (const auto& binding : settings.bindings)
        entries.add(juce::Array<juce::var>{binding.key.note, binding.key.channel, binding.key.number,
                                          static_cast<int>(binding.action), binding.slot});
    root->setProperty("bindings", juce::var(entries));
    return result;
}

AppPreferences::LooperTransport readLooperTransport(const juce::var& value)
{
    AppPreferences::LooperTransport result;
    const auto* data = value.getDynamicObject();
    if (!data) return result;
    const auto number = [data](const char* key, int fallback, int lower, int upper) {
        const auto& raw = data->getProperty(key);
        if (!raw.isInt()) return fallback;
        const auto parsed = static_cast<int>(raw);
        return parsed >= lower && parsed <= upper ? parsed : fallback;
    };
    const auto flag = [data](const char* key, bool fallback) {
        const auto& raw = data->getProperty(key);
        return raw.isBool() ? static_cast<bool>(raw) : fallback;
    };
    const auto rawTempo = data->getProperty("tempo");
    const auto tempo = static_cast<double>(rawTempo);
    if ((rawTempo.isDouble() || rawTempo.isInt()) && tempo >= 30 && tempo <= 300) result.tempo = tempo;
    const TimeSignature meter {number("beatsPerBar", 4, 1, 12), number("beatUnit", 4, 4, 8)};
    if (meter.isValid()) result.meter = meter;
    result.useProjectTempo = flag("useProjectTempo", true);
    result.metronome = flag("metronome", false);
    result.countInEnabled = flag("countInEnabled", true);
    result.countInBars = number("countInBars", 1, 1, 4);
    result.loopBars = number("loopBars", 4, 1, 64);
    result.passes = number("passes", 1, 1, Session::maxAutoLoopPasses);
    result.click = {number("clickSound", 0, 0, static_cast<int>(ClickSettings::sounds.size()) - 1),
                    number("clickVolume", 100, 0, 100), flag("clickSeparateOutput", false)};
    return result;
}

juce::var writeLooperTransport(const AppPreferences::LooperTransport& settings)
{
    auto data = std::make_unique<juce::DynamicObject>();
    data->setProperty("tempo", settings.tempo);
    data->setProperty("beatsPerBar", settings.meter.numerator);
    data->setProperty("beatUnit", settings.meter.denominator);
    data->setProperty("useProjectTempo", settings.useProjectTempo);
    data->setProperty("metronome", settings.metronome);
    data->setProperty("countInEnabled", settings.countInEnabled);
    data->setProperty("countInBars", settings.countInBars);
    data->setProperty("loopBars", settings.loopBars);
    data->setProperty("passes", settings.passes);
    data->setProperty("clickSound", settings.click.sound);
    data->setProperty("clickVolume", settings.click.volume);
    data->setProperty("clickSeparateOutput", settings.click.separateOutput);
    return juce::var(data.release());
}
}
#include <algorithm>

juce::File AppPreferences::defaultFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("MyDaw").getChildFile("Preferences.json");
}

AppPreferences::AppPreferences(juce::File path)
    : file(std::move(path)), writeLock("MyDawPrefs-" + juce::String(file.getFullPathName().toLowerCase().hashCode64()))
{
}

AppPreferences::State AppPreferences::read() const
{
    State state;
    if (!file.existsAsFile() || file.getSize() > 2 * 1024 * 1024)
        return state;
    const auto json = juce::JSON::parse(file);
    const auto* root = json.getDynamicObject();
    if (root == nullptr)
        return state;
    const auto& setupComplete = root->getProperty("initialSetupComplete");
    state.settings.initialSetupComplete = !setupComplete.isBool() || static_cast<bool>(setupComplete);
    const auto& trackSidebar = root->getProperty("trackSidebarWidth");
    if (trackSidebar.isInt())
        state.trackSidebarWidth = std::clamp(static_cast<int>(trackSidebar), minimumTrackSidebarWidth, maximumTrackSidebarWidth);
    const auto& autoOpen = root->getProperty("autoOpenLastProject");
    if (autoOpen.isBool())
        state.settings.autoOpenLastProject = static_cast<bool>(autoOpen);
    const auto& copy = root->getProperty("copyAudio");
    if (copy.isBool())
        state.settings.copyAudio = static_cast<bool>(copy);
    const auto& saveAfterTake = root->getProperty("saveAfterTake");
    if (saveAfterTake.isBool())
        state.settings.saveAfterTake = static_cast<bool>(saveAfterTake);
    const auto& transport = root->getProperty("transportAtBottom");
    if (transport.isBool())
        state.settings.transportAtBottom = static_cast<bool>(transport);
    if (const auto& deck = root->getProperty("deckButtons"); deck.isBool())
        state.settings.deckButtons = static_cast<bool>(deck);
    if (const auto& digital = root->getProperty("digitalDisplay"); digital.isBool())
        state.settings.digitalDisplay = static_cast<bool>(digital);
    const auto& notification = root->getProperty("notificationPosition");
    if (notification.isInt() && juce::isPositiveAndBelow(static_cast<int>(notification), static_cast<int>(notificationPositionNames.size())))
        state.settings.notificationPosition = static_cast<NotificationPosition>(static_cast<int>(notification));
    const auto& barTimes = root->getProperty("showTimeInBars");
    if (barTimes.isBool())
        state.settings.showTimeInBars = static_cast<bool>(barTimes);
    const auto& transportTimeBar = root->getProperty("showTransportTimeBar");
    if (transportTimeBar.isBool())
        state.settings.showTransportTimeBar = static_cast<bool>(transportTimeBar);
    const auto& trackGrid = root->getProperty("showTrackGrid");
    if (trackGrid.isBool())
        state.settings.gridOverTracks = static_cast<bool>(trackGrid);
    const auto& masterMove = root->getProperty("allowMasterLaneMove");
    if (masterMove.isBool())
        state.settings.allowMasterLaneMove = static_cast<bool>(masterMove);
    const auto& performance = root->getProperty("showPerformanceStats");
    if (performance.isBool())
        state.settings.showPerformanceStats = static_cast<bool>(performance);
    const auto& animation = root->getProperty("smoothAnimation");
    if (animation.isBool())
        state.settings.smoothAnimation = static_cast<bool>(animation);
    const auto& tunerStyle = root->getProperty("tunerVisualization");
    if (tunerStyle.isInt() && juce::isPositiveAndBelow(static_cast<int>(tunerStyle), tunerVisualizationCount))
        state.settings.tunerVisualization = static_cast<int>(tunerStyle);
    const auto& visualization = root->getProperty("masterVisualization");
    if (visualization.isInt() && juce::isPositiveAndBelow(static_cast<int>(visualization), masterVisualizationCount))
        state.settings.masterVisualization = static_cast<int>(visualization);
    const auto& showVisualization = root->getProperty("showMasterVisualization");
    if (showVisualization.isBool())
        state.settings.showMasterVisualization = static_cast<bool>(showVisualization);
    const auto& overview = root->getProperty("showAnalyzerOverview");
    if (overview.isBool()) state.settings.showAnalyzerOverview = static_cast<bool>(overview);
    const auto& smallIcons = root->getProperty("smallTrackIcons");
    if (smallIcons.isBool()) state.settings.smallTrackIcons = static_cast<bool>(smallIcons);
    const auto& cursorColour = root->getProperty("playheadColor");
    if (cursorColour.isInt() && juce::isPositiveAndBelow(int(cursorColour), int(studio::playheadColourNames.size())))
        state.settings.playheadColour = static_cast<studio::PlayheadColour>(int(cursorColour));
    const auto& cursor = root->getProperty("playheadStyle");
    if (cursor.isInt() && juce::isPositiveAndBelow(int(cursor), int(studio::playheadStyleNames.size())))
        state.settings.playheadStyle = static_cast<studio::PlayheadStyle>(int(cursor));
    const auto& palette = root->getProperty("meterPalette");
    const auto& effect = root->getProperty("meterEffect");
    if (palette.isInt() && juce::isPositiveAndBelow(int(palette), int(studio::MeterAppearance::palettes.size())))
        state.settings.meters.palette = static_cast<studio::MeterPalette>(int(palette));
    if (effect.isInt() && juce::isPositiveAndBelow(int(effect), int(studio::MeterAppearance::effects.size())))
        state.settings.meters.effect = static_cast<studio::MeterEffect>(int(effect));
    const auto& scheme = root->getProperty("colorScheme");
    if (scheme.isInt() && juce::isPositiveAndBelow(static_cast<int>(scheme), static_cast<int>(colourSchemeNames.size())))
        state.settings.colourScheme = static_cast<ColourScheme>(static_cast<int>(scheme));
    const auto& language = root->getProperty("language");
    const auto& languageCode = root->getProperty("languageCode");
    if (languageCode.isString() && languageCode.toString().isNotEmpty())
        state.settings.language = languageCode.toString();
    else if (language.isInt() && juce::isPositiveAndBelow(static_cast<int>(language), static_cast<int>(studio::legacyLanguageCodes.size())))
        state.settings.language = studio::legacyLanguageCodes[static_cast<size_t>(static_cast<int>(language))];
    if (const auto* inputs = root->getProperty("enabledInputs").getArray())
    {
        auto& enabled = state.settings.enabledInputs.emplace();
        for (const auto& input : *inputs)
            if (input.isString() && input.toString().isNotEmpty() && !studio::RecordingInput::isApplication(input.toString()))
                enabled.addIfNotAlreadyThere(input.toString());
    }
    if (const auto* input = root->getProperty("defaultRecordingInput").getDynamicObject())
    {
        const auto& device = input->getProperty("device");
        const auto& channel = input->getProperty("channel");
        const auto& stereo = input->getProperty("stereo");
        const auto& duplicate = input->getProperty("duplicate");
        if (device.isString() && channel.isInt() && stereo.isBool())
        {
            studio::RecordingInput value{device.toString(), static_cast<int>(channel), static_cast<bool>(stereo),
                                         duplicate.isBool() && static_cast<bool>(duplicate)};
            if (value.valid()) state.settings.defaultRecordingInput = std::move(value);
        }
    }
    const auto& inheritInput = root->getProperty("useDefaultRecordingInput");
    if (inheritInput.isBool()) state.settings.useDefaultRecordingInput = static_cast<bool>(inheritInput);
    state.settings.keyBindings = studio::shortcuts::decode(root->getProperty("keyboardShortcuts"));
    if (const auto* defaults = root->getProperty("defaultMetadata").getDynamicObject())
        for (size_t i = 0; i < SongMetadata::fields.size(); ++i)
            if (const auto& value = defaults->getProperty(SongMetadata::fields[i].key); value.isString())
                state.settings.defaultMetadata.set(static_cast<SongField>(i), value.toString());
    state.settings.surface = readSurface(root->getProperty("midiSurface"));
    state.looperTransport = readLooperTransport(root->getProperty("looperTransport"));
    if (const auto setup = root->getProperty("playbackSetup"); setup.isString())
        state.settings.playbackSetup = setup.toString().substring(0, 16384);
    if (const auto volume = root->getProperty("outputVolume"); volume.isInt())
        state.settings.outputVolume = std::clamp(static_cast<int>(volume), 0, 100);
    if (const auto* remote = root->getProperty("remoteControl").getDynamicObject())
    {
        const auto mode = remote->getProperty("mode");
        const auto port = remote->getProperty("port");
        const auto key = remote->getProperty("key");
        if (mode.isInt() && port.isInt() && key.isString())
        {
            const OscSettings settings {static_cast<int>(mode), static_cast<int>(port), key.toString()};
            if (settings.valid()) state.settings.remote = settings;
        }
    }
    if (const auto* assistant = root->getProperty("assistant").getDynamicObject())
    {
        auto& settings = state.settings.assistant;
        const auto& debug = assistant->getProperty("debugMode");
        settings.debugMode = debug.isBool() && static_cast<bool>(debug);
        const auto& provider = assistant->getProperty("provider");
        if (provider.isInt() && juce::isPositiveAndBelow(static_cast<int>(provider), static_cast<int>(ai::providerNames.size())))
            settings.provider = static_cast<ai::Provider>(static_cast<int>(provider));
        if (const auto* models = assistant->getProperty("models").getArray())
            for (int i = 1; i < std::min(models->size(), static_cast<int>(settings.models.size())); ++i)
                if ((*models)[i].isString() && ai::validModel((*models)[i].toString()))
                    settings.models[static_cast<size_t>(i)] = (*models)[i].toString();
    }
    if (const auto* recent = root->getProperty("recentProjects").getArray())
    {
        for (const auto& entry : *recent)
        {
            if (static_cast<int>(state.recentProjects.size()) == recentLimit)
                break;
            const auto path = entry.toString();
            if (!entry.isString() || !juce::File::isAbsolutePath(path))
                continue;
            const juce::File project(path);
            if (std::find(state.recentProjects.begin(), state.recentProjects.end(), project) == state.recentProjects.end())
                state.recentProjects.push_back(project);
        }
    }
    if (const auto* panels = root->getProperty("projectPanels").getDynamicObject())
        for (const auto& project : state.recentProjects)
            if (const auto* values = panels->getProperty(project.getFullPathName()).getArray();
                values && values->size() == 2 && (*values)[0].isBool() && (*values)[1].isBool())
                state.projectPanels.emplace(project, State::ProjectPanels{static_cast<bool>((*values)[0]), static_cast<bool>((*values)[1])});
    if (const auto* workspaces = root->getProperty("projectWorkspaces").getDynamicObject())
        for (const auto& project : state.recentProjects)
            if (const auto& value = workspaces->getProperty(project.getFullPathName()); value.isObject())
                state.projectWorkspaces.emplace(project, decodeProjectView(value));
    if (const auto& placement = root->getProperty("windowPlacement"); placement.isString())
        state.windowPlacement = placement.toString().substring(0, 250);
    if (const auto& fullscreen = root->getProperty("fullScreen"); fullscreen.isBool())
        state.fullScreen = static_cast<bool>(fullscreen);
    return state;
}

bool AppPreferences::change(const std::function<bool(State&)>& update)
{
    if (!writeLock.enter(1000))
        return false;
    const juce::ScopeGuard release{[this] { writeLock.exit(); }};
    auto state = read();
    if (!update(state))
        return true;
    if (!file.getParentDirectory().createDirectory().wasOk())
        return false;

    juce::Array<juce::var> recent;
    for (const auto& project : state.recentProjects)
        recent.add(project.getFullPathName());
    juce::var json(new juce::DynamicObject);
    json.getDynamicObject()->setProperty("autoOpenLastProject", state.settings.autoOpenLastProject);
    json.getDynamicObject()->setProperty("copyAudio", state.settings.copyAudio);
    json.getDynamicObject()->setProperty("saveAfterTake", state.settings.saveAfterTake);
    json.getDynamicObject()->setProperty("transportAtBottom", state.settings.transportAtBottom);
    json.getDynamicObject()->setProperty("deckButtons", state.settings.deckButtons);
    json.getDynamicObject()->setProperty("digitalDisplay", state.settings.digitalDisplay);
    json.getDynamicObject()->setProperty("notificationPosition", static_cast<int>(state.settings.notificationPosition));
    json.getDynamicObject()->setProperty("showTimeInBars", state.settings.showTimeInBars);
    json.getDynamicObject()->setProperty("showTransportTimeBar", state.settings.showTransportTimeBar);
    json.getDynamicObject()->setProperty("showTrackGrid", state.settings.gridOverTracks);
    json.getDynamicObject()->setProperty("allowMasterLaneMove", state.settings.allowMasterLaneMove);
    json.getDynamicObject()->setProperty("showPerformanceStats", state.settings.showPerformanceStats);
    json.getDynamicObject()->setProperty("smoothAnimation", state.settings.smoothAnimation);
    json.getDynamicObject()->setProperty("outputVolume", state.settings.outputVolume);
    json.getDynamicObject()->setProperty("tunerVisualization", state.settings.tunerVisualization);
    json.getDynamicObject()->setProperty("masterVisualization", state.settings.masterVisualization);
    json.getDynamicObject()->setProperty("showMasterVisualization", state.settings.showMasterVisualization);
    json.getDynamicObject()->setProperty("showAnalyzerOverview", state.settings.showAnalyzerOverview);
    json.getDynamicObject()->setProperty("smallTrackIcons", state.settings.smallTrackIcons);
    json.getDynamicObject()->setProperty("colorScheme", static_cast<int>(state.settings.colourScheme));
    json.getDynamicObject()->setProperty("meterPalette", static_cast<int>(state.settings.meters.palette));
    json.getDynamicObject()->setProperty("meterEffect", static_cast<int>(state.settings.meters.effect));
    json.getDynamicObject()->setProperty("playheadStyle", static_cast<int>(state.settings.playheadStyle));
    json.getDynamicObject()->setProperty("playheadColor", static_cast<int>(state.settings.playheadColour));
    const auto knownLanguage = std::find(studio::legacyLanguageCodes.begin(), studio::legacyLanguageCodes.end(), state.settings.language);
    json.getDynamicObject()->setProperty("language", knownLanguage == studio::legacyLanguageCodes.end() ? 0 :
        static_cast<int>(knownLanguage - studio::legacyLanguageCodes.begin()));
    json.getDynamicObject()->setProperty("languageCode", state.settings.language);
    json.getDynamicObject()->setProperty("initialSetupComplete", state.settings.initialSetupComplete);
    json.getDynamicObject()->setProperty("useDefaultRecordingInput", state.settings.useDefaultRecordingInput);
    if (state.settings.defaultRecordingInput != studio::RecordingInput{})
    {
        const auto& input = state.settings.defaultRecordingInput;
        juce::var selected(new juce::DynamicObject);
        selected.getDynamicObject()->setProperty("device", input.device);
        selected.getDynamicObject()->setProperty("channel", input.channel);
        selected.getDynamicObject()->setProperty("stereo", input.stereo);
        selected.getDynamicObject()->setProperty("duplicate", input.duplicate);
        json.getDynamicObject()->setProperty("defaultRecordingInput", std::move(selected));
    }
    if (state.settings.enabledInputs)
    {
        juce::Array<juce::var> enabled;
        for (const auto& name : *state.settings.enabledInputs)
            if (!studio::RecordingInput::isApplication(name)) enabled.add(name);
        json.getDynamicObject()->setProperty("enabledInputs", juce::var(enabled));
    }
    if (state.settings.keyBindings != studio::shortcuts::Profile{})
        json.getDynamicObject()->setProperty("keyboardShortcuts", studio::shortcuts::encode(state.settings.keyBindings));
    if (state.settings.defaultMetadata != SongMetadata{})
    {
        juce::var fields(new juce::DynamicObject);
        for (size_t i = 0; i < SongMetadata::fields.size(); ++i)
            if (const auto& value = state.settings.defaultMetadata[static_cast<SongField>(i)]; value.isNotEmpty())
                fields.getDynamicObject()->setProperty(SongMetadata::fields[i].key, value);
        json.getDynamicObject()->setProperty("defaultMetadata", fields);
    }
    if (state.settings.surface != MidiSurfaceSettings{})
        json.getDynamicObject()->setProperty("midiSurface", writeSurface(state.settings.surface));
    if (state.looperTransport != LooperTransport{})
        json.getDynamicObject()->setProperty("looperTransport", writeLooperTransport(state.looperTransport));
    if (state.settings.playbackSetup.isNotEmpty())
        json.getDynamicObject()->setProperty("playbackSetup", state.settings.playbackSetup);
    if (state.settings.remote != OscSettings{})
    {
        juce::var entry(new juce::DynamicObject);
        entry.getDynamicObject()->setProperty("mode", state.settings.remote.mode);
        entry.getDynamicObject()->setProperty("port", state.settings.remote.port);
        entry.getDynamicObject()->setProperty("key", state.settings.remote.key);
        json.getDynamicObject()->setProperty("remoteControl", entry);
    }
    if (state.settings.assistant != ai::Settings{})
    {
        juce::var assistant(new juce::DynamicObject);
        assistant.getDynamicObject()->setProperty("provider", static_cast<int>(state.settings.assistant.provider));
        assistant.getDynamicObject()->setProperty("debugMode", state.settings.assistant.debugMode);
        juce::Array<juce::var> models;
        for (const auto& model : state.settings.assistant.models)
            models.add(model);
        assistant.getDynamicObject()->setProperty("models", juce::var(models));
        json.getDynamicObject()->setProperty("assistant", assistant);
    }
    json.getDynamicObject()->setProperty("recentProjects", juce::var(recent));
    juce::var panels(new juce::DynamicObject);
    for (const auto& [project, view] : state.projectPanels)
        panels.getDynamicObject()->setProperty(project.getFullPathName(), juce::var(juce::Array<juce::var>{view.mixer, view.masterEq}));
    json.getDynamicObject()->setProperty("projectPanels", panels);
    juce::var workspaces(new juce::DynamicObject);
    for (const auto& [project, view] : state.projectWorkspaces)
        workspaces.getDynamicObject()->setProperty(project.getFullPathName(), encodeProjectView(view));
    json.getDynamicObject()->setProperty("projectWorkspaces", workspaces);
    json.getDynamicObject()->setProperty("windowPlacement", state.windowPlacement);
    json.getDynamicObject()->setProperty("trackSidebarWidth", state.trackSidebarWidth);
    json.getDynamicObject()->setProperty("fullScreen", state.fullScreen);
    juce::TemporaryFile temporary(file);
    return temporary.getFile().replaceWithText(juce::JSON::toString(json)) &&
           temporary.overwriteTargetFileWithTemporary();
}

bool AppPreferences::saveSettings(const Settings& settings)
{
    return change([&settings](State& state) {
        if (state.settings == settings)
            return false;
        state.settings = settings;
        return true;
    });
}

bool AppPreferences::saveTrackSidebarWidth(int width)
{
    if (width < minimumTrackSidebarWidth || width > maximumTrackSidebarWidth) return false;
    return change([width](State& state) { return std::exchange(state.trackSidebarWidth, width) != width; });
}

bool AppPreferences::saveOutputVolume(int percent)
{
    return change([percent](State& state) {
        return std::exchange(state.settings.outputVolume, percent) != percent;
    });
}

bool AppPreferences::saveLooperTransport(const LooperTransport& settings)
{
    return change([&](State& state) { return std::exchange(state.looperTransport, settings) != settings; });
}

bool AppPreferences::saveTunerVisualization(int mode)
{
    if (!juce::isPositiveAndBelow(mode, tunerVisualizationCount)) return false;
    return change([mode](State& state) { return std::exchange(state.settings.tunerVisualization, mode) != mode; });
}

bool AppPreferences::saveDisplayOption(bool Settings::* option, bool visible)
{
    return change([option, visible](State& state) {
        return std::exchange(state.settings.*option, visible) != visible;
    });
}

bool AppPreferences::saveAnalyzerOverview(bool visible)
{
    return change([visible](State& state) {
        return std::exchange(state.settings.showAnalyzerOverview, visible) != visible;
    });
}

bool AppPreferences::saveMasterVisualization(int mode, bool visible)
{
    if (!juce::isPositiveAndBelow(mode, masterVisualizationCount)) return false;
    return change([mode, visible](State& state) {
        const auto oldMode = std::exchange(state.settings.masterVisualization, mode);
        const auto oldVisibility = std::exchange(state.settings.showMasterVisualization, visible);
        return oldMode != mode || oldVisibility != visible;
    });
}

bool AppPreferences::rememberProject(const juce::File& project, std::optional<State::ProjectPanels> panels,
                                     std::optional<ProjectView> workspace)
{
    return change([&](State& state) {
        bool viewChanged = false;
        if (panels)
        {
            const auto previous = state.projectPanels.find(project);
            viewChanged = previous == state.projectPanels.end() || previous->second != *panels;
            if (viewChanged) state.projectPanels[project] = *panels;
        }
        if (workspace)
        {
            const auto previous = state.projectWorkspaces.find(project);
            if (previous == state.projectWorkspaces.end() || previous->second != *workspace)
            {
                state.projectWorkspaces[project] = std::move(*workspace);
                viewChanged = true;
            }
        }
        auto& recent = state.recentProjects;
        if (!recent.empty() && recent.front() == project)
            return viewChanged;
        std::erase(recent, project);
        recent.insert(recent.begin(), project);
        if (recent.size() > recentLimit)
        {
            state.projectPanels.erase(recent.back());
            state.projectWorkspaces.erase(recent.back());
            recent.pop_back();
        }
        return true;
    });
}

bool AppPreferences::saveWindowPlacement(juce::String placement, bool fullScreen)
{
    return change([&](State& state) {
        if (state.windowPlacement == placement && state.fullScreen == fullScreen)
            return false;
        state.windowPlacement = std::move(placement);
        state.fullScreen = fullScreen;
        return true;
    });
}

#if defined(UDAW_ENABLE_TESTS)
int runPreferencesTest()
{
    const juce::TemporaryFile config(".json");
    AppPreferences prefs(config.getFile());
    const auto fresh = prefs.read();
    if (fresh.settings != AppPreferences::Settings{} || !fresh.recentProjects.empty() ||
        fresh.trackSidebarWidth != AppPreferences::defaultTrackSidebarWidth)
        return 101;
    if (!config.getFile().replaceWithText("{\"autoOpenLastProject\":true}") || !prefs.read().settings.initialSetupComplete)
        return 101;
    AppPreferences second(config.getFile());
    AppPreferences::Settings configured;
    configured.autoOpenLastProject = false;
    configured.copyAudio = false;
    configured.saveAfterTake = true;
    configured.transportAtBottom = false;
    configured.deckButtons = false;
    configured.digitalDisplay = false;
    configured.notificationPosition = AppPreferences::NotificationPosition::off;
    configured.showTimeInBars = true;
    configured.showTransportTimeBar = true;
    configured.gridOverTracks = false;
    configured.allowMasterLaneMove = false;
    configured.showPerformanceStats = false;
    configured.colourScheme = AppPreferences::ColourScheme::slateMist;
    configured.playheadStyle = studio::PlayheadStyle::comet;
    configured.playheadColour = studio::PlayheadColour::pink;
    configured.meters = {studio::MeterPalette::rainbow, studio::MeterEffect::lightTrail};
    configured.language = "uk";
    configured.keyBindings.preset = studio::shortcuts::Preset::editing;
    configured.keyBindings.overrides.emplace(studio::viewMixer, studio::shortcuts::Key{'M', studio::shortcuts::ctrl});
    configured.keyBindings.overrides.emplace(studio::editSplit, studio::shortcuts::Key{});
    auto conflicting = configured.keyBindings;
    conflicting.overrides.emplace(studio::viewFollow, studio::shortcuts::Key{'S', studio::shortcuts::ctrl});
    if (studio::shortcuts::decode(studio::shortcuts::encode(conflicting)) != configured.keyBindings)
        return 101;
    configured.defaultMetadata.set(SongField::artist, "Fixture artist");
    configured.defaultMetadata.set(SongField::year, "2026");
    configured.defaultMetadata.set(SongField::comments, "Recorded at home.\nMixed independently.");
    configured.enabledInputs = juce::StringArray {"USB input", "Line In"};
    configured.defaultRecordingInput = {"Line In", 2, true, true};
    configured.useDefaultRecordingInput = true;
    configured.initialSetupComplete = true;
    configured.surface = {"input-id", "Controller", "output-id", "Feedback",
                          {{{1, 1, false}, SurfaceAction::gain, 0}, {{4, 32, true}, SurfaceAction::record, -1}}};
    MidiSurfaceQueue surface;
    surface.configure(configured.surface);
    const auto modulation = juce::MidiMessage::controllerEvent(1, 1, 104);
    if (surface.receive("other input", modulation) || !surface.receive("input-id", modulation))
        return 250;
    const auto mapped = surface.take();
    if (mapped.size() != 1 || mapped.front().control != configured.surface.bindings.front().key ||
        mapped.front().value != 104 || mapped.front().learned)
        return 251;
    surface.sent(configured.surface.bindings.front().key, 104);
    if (!surface.receive("input-id", modulation) || !surface.take().empty())
        return 253;
    surface.learn("keyboard");
    if (!surface.receive("keyboard", juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100))))
        return 252;
    const auto learning = surface.take();
    if (learning.size() != 1 || !learning.front().learned)
        return 252;
    configured.surface.mackie = true;
    surface.learn({});
    surface.configure(configured.surface);
    const auto master = juce::MidiMessage::pitchWheel(9, 12345);
    if (!surface.receive("input-id", master) || surface.receive("input-id", juce::MidiMessage::pitchWheel(10, 12345)))
        return 254;
    const auto mackie = surface.take();
    if (mackie.size() != 1 || !mackie.front().control.pitch || mackie.front().value != 12345 ||
        mackie.front().control.message(12345).getPitchWheelValue() != 12345 ||
        !surface.receive("input-id", juce::MidiMessage::noteOn(1, 0x5e, static_cast<juce::uint8>(127))))
        return 255;
    {
        juce::DatagramSocket probe;
        if (!probe.bindToPort(0, "127.0.0.1"))
            return 260;
        const auto port = probe.getBoundPort();
        probe.shutdown();
        configured.remote = {1, port, "0123456789abcdef0123456789abcdef"};
        OscControl receiver;
        juce::OSCSender sender;
        if (!receiver.configure(configured.remote) || !sender.connect("127.0.0.1", port) ||
            !sender.send("/udaw/play") || !sender.send(configured.remote.prefix() + "track/2/gain", -12.0f))
            return 261;
        std::vector<OscControlCommand> commands;
        for (int retry = 0; commands.empty() && retry < 100; ++retry)
        {
            juce::Thread::sleep(5);
            commands = receiver.take();
        }
        if (commands.size() != 1 || commands.front().action != OscControlCommand::gain ||
            commands.front().track != 1 || commands.front().value != -12)
            return 262;
    }
    if (!second.saveSettings(configured))
        return 102;
    const AppPreferences::LooperTransport looper {135.5, {7, 8}, {2, 65, true}, false, true, false, 3, 12, 4};
    if (!prefs.saveLooperTransport(looper) || second.read().looperTransport != looper || second.read().settings != configured)
        return 265;
    configured.outputVolume = 37;
    if (!prefs.saveOutputVolume(configured.outputVolume) || second.read().settings != configured)
        return 263;
    configured.tunerVisualization = AppPreferences::tunerVisualizationCount - 1;
    if (!prefs.saveTunerVisualization(configured.tunerVisualization) ||
        prefs.saveTunerVisualization(AppPreferences::tunerVisualizationCount) || second.read().settings != configured)
        return 264;
    configured.showAnalyzerOverview = true;
    if (!prefs.saveAnalyzerOverview(true) || second.read().settings != configured) return 269;
    configured.masterVisualization = AppPreferences::masterVisualizationCount - 1;
    configured.showMasterVisualization = false;
    if (!prefs.saveMasterVisualization(configured.masterVisualization, configured.showMasterVisualization) ||
        prefs.saveMasterVisualization(AppPreferences::masterVisualizationCount, true) ||
        second.read().settings != configured)
        return 264;
    const auto path = [&](int i) { return config.getFile().getSiblingFile("MyDaw fixture " + juce::String(i) + ".mydaw"); };
    for (int i = 0; i < AppPreferences::recentLimit + 2; ++i)
        if (!prefs.rememberProject(path(i)))
            return 103;
    const auto firstRead = second.read();
    if (firstRead.settings != configured || firstRead.recentProjects.size() != AppPreferences::recentLimit ||
        firstRead.recentProjects.front() != path(11) || firstRead.recentProjects.back() != path(2))
        return 104;
    auto consented = configured;
    consented.enabledInputs->add(juce::String(studio::RecordingInput::applicationPrefix) + "Fixture.exe (PID 42) [abc]");
    if (!prefs.saveSettings(consented) || second.read().settings.enabledInputs != configured.enabledInputs) return 267;
    configured.autoOpenLastProject = true;
    configured.enabledInputs = juce::StringArray{};
    constexpr int sidebarWidth = 482;
    if (!prefs.saveTrackSidebarWidth(sidebarWidth) || prefs.saveTrackSidebarWidth(-1) ||
        second.read().trackSidebarWidth != sidebarWidth)
        return 266;
    if (!second.rememberProject(path(5)) || !prefs.saveSettings(configured))
        return 105;
    const auto reloaded = AppPreferences(config.getFile()).read();
    if (reloaded.settings != configured || reloaded.trackSidebarWidth != sidebarWidth ||
        reloaded.looperTransport != looper || reloaded.recentProjects.size() != AppPreferences::recentLimit ||
        reloaded.recentProjects[0] != path(5) || reloaded.recentProjects[1] != path(11) ||
        reloaded.recentProjects.back() != path(2))
        return 106;
    configured.defaultMetadata = {};
    configured.useDefaultRecordingInput = false;
    return prefs.saveSettings(configured) && second.read().settings == configured ? 0 : 2070;
}
#endif
