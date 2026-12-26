#include "DialogAudit.h"
#include "../../../Shared/Ui/TrackBadges.h"
#include "../../CueMixView.h"
#include "../../DynamicsView.h"
#include "../../EqualizerView.h"
#include "../../HardwareInsertView.h"
#include "../../HostMacroView.h"
#include "../../HostModulationView.h"
#include "../../InsertAutomationView.h"
#include "../../LevelMetersView.h"
#include "../../LinkedTracksView.h"
#include "../../MergeTracksView.h"
#include "../../MidiSurfaceView.h"
#include "../../OutputControlView.h"
#include "../../PluginBrowser.h"
#include "../../PluginCatalog.h"
#include "../../PluginLibraryView.h"
#include "../../PluginLoading.h"
#include "../../PluginManagerView.h"
#include "../../PluginSidechainView.h"
#include "../../RecordingEditDialog.h"
#include "../../ReferenceComparison.h"
#include "../../RoutingMatrixView.h"
#include "../../Session.h"
#include "../../SignalPathView.h"
#include "../../TrackPatchBrowser.h"
#include "../../TrackSettings.h"
#include "../../TunerView.h"

namespace studio::app
{
void captureVca(DialogAudit& audit);

void captureTracks(DialogAudit& audit)
{
    const auto& project = audit.project;
    const auto& audio = project.tracks[0];
    const auto& midi = project.tracks[1];
    auto catalog = std::make_shared<PluginCatalog>(audit.folder.getChildFile("plug-in-cache"),
                                                   audit.folder.getChildFile("plug-in-settings.json"));
    const auto capture = [&audit](const char* title, auto&& content) { audit.capture(title, content); };
    const auto rate = audit.session.sampleRate();

    capture("Master Settings", TrackSettings{catalog, -1, project.master, false, {}, rate, 360});
    capture("Track Settings - audio", TrackSettings{catalog, 0, audio, false, {}, rate, 360});
    capture("Track Settings - MIDI", TrackSettings{catalog, 1, midi, false, {}, rate, 360});
    capture("Looper Settings", TrackSettings{catalog, 0, audio, true, {}, rate, 360, true});
    RecordingEditDialog patch("Save track patch", "Save the current sound in your patch library.",
                              "Patch name", "Guitar", 120, juce::String{}, "Save");
    patch.addMode("Patch contents", {tr("Full sound"), tr("Mix & FX only")}, {});
    patch.addTextField("Group", 64, "Instruments");
    audit.capture("Save Track Patch", patch);
    DynamicsView dynamics{audio.mix.dynamics};
    audit.capture("Dynamics", dynamics);
    const auto checkFaders = [&](auto&& visit, juce::Component& parent) -> void {
        for (auto* child : parent.getChildren())
        {
            if (!child->isVisible()) continue;
            if (auto* slider = dynamic_cast<juce::Slider*>(child); slider && slider->getHeight() < SettingsPanel::rowHeight)
            {
                std::fprintf(stderr, "Dynamics slider clipped at %d px.\n", slider->getHeight());
                ++audit.errors;
            }
            visit(visit, *child);
        }
    };
    checkFaders(checkFaders, dynamics);
    EqualizerView trackEq;
    trackEq.setSize(EqualizerView::preferredWidth, 360);
    trackEq.update(audio.name + " EQ", audio.mix, true);
    audit.capture("Track EQ", trackEq);
    EqualizerView masterEq(true);
    masterEq.setSize(EqualizerView::preferredWidth, 360);
    masterEq.update(project.master.name + " EQ", project.master.mix, true);
    audit.capture("Master EQ", masterEq);
    TunerView tuner;
    audit.capture("Tuner", tuner);
    PitchTuner::Snapshot signal;
    signal.rate = 48000;
    for (int i = 0; i < 9600; ++i)
    {
        const auto phase = juce::MathConstants<double>::twoPi * i * 221.0 / signal.rate;
        signal.samples.push_back(static_cast<float>(0.5 * std::sin(phase) + 0.13 * std::sin(phase * 2.0)));
    }
    tuner.update("Audio 1", signal);
    for (size_t i = 0; i < tunerStyles.size(); ++i)
    {
        tuner.setStyle(static_cast<int>(i));
        audit.capture("Tuner - " + juce::String(tunerStyles[i]), tuner);
    }
    LevelMetersView levels;
    levels.updateTracks(project);
    audit.capture("Level Meters", levels);
    capture("Reference track comparison", ReferenceComparisonView{});

    std::array<juce::String, CueSend::pairCount> outputs{};
    outputs[0] = "Outputs 1-2";
    capture("Monitor and cue mixes", CueMixView{project, outputs});
    capture("Output Control", OutputControlView{project, nullptr});
    capture("Routing matrix", RoutingMatrixView{project.tracks});
    capture("Output Connection", OutputControlView::TestConnection{"Audio 1 / Output 1-2", audio.id, nullptr});
    capture("Bus Connection", RoutingMatrixView::TestSend{"Audio 1", "Guitars", false, {}});
    captureVca(audit);
    capture("Host Modulation", HostModulationView{HostModulationGraph{}, {{audio.id, audio.name, {}},
                                                                       {midi.id, midi.name, {}}}});
    capture("Host Macros", HostMacroView{audio.name, true});
    capture("MIDI Control", MidiSurfaceView{MidiSurfaceSettings{}, {}, {}});

    juce::PluginDescription effect;
    effect.name = "Example audio effect";
    effect.manufacturerName = "Example";
    effect.pluginFormatName = "VST3";
    juce::PluginDescription instrument = effect;
    instrument.name = "Example instrument";
    instrument.isInstrument = true;

    juce::Array<juce::PluginDescription> descriptions;
    descriptions.add(effect);
    descriptions.add(instrument);
    PluginSlot slot;
    slot.name = effect.name;
    capture("Load plug-in", PluginLoadProgress{slot.name});
    capture("Manage Plug-ins", PluginManagerView{catalog});
    capture("Plug-In and Preset Library", PluginLibraryView{descriptions, {}, true, true, true});
    PluginBrowser effects(false, 0);
    effects.addResults(descriptions);
    audit.capture("Add a Plug-in", effects);
    PluginBrowser instruments(true, 0);
    instruments.addResults(descriptions);
    audit.capture("Choose an Instrument", instruments);
    capture("Plug-in sidechain", PluginSidechainView{slot, {{audio.id, audio.name}}});
    const auto description = PluginRuntime::installedUdawPlugin("uDAW Bloom Reverb");
    if (description)
    {
        slot = PluginSlot{description->name, description->createXml()->toString()};
        juce::String loadError;
        slot.live = PluginRuntime::load(slot, rate, false, loadError);
    }
    if (slot.live) capture("Plug-in automation", InsertAutomationView{slot, 0.0, 4.0});
    else
    {
        std::fputs("Missing automation test plug-in.\\n", stderr);
        ++audit.errors;
    }

    capture("Track patches - audio", TrackPatchBrowser{false, LibraryPreferences{}});
    capture("Track patches - MIDI", TrackPatchBrowser{true, LibraryPreferences{}});
    capture("Track color", TrackColourPicker{audio.colourPreset});
    TrackBadgePicker icons{audio.badge, "A", juce::Colour(0xff464674)};
    audit.capture("Track Icon", icons);
    const auto iconGrid = icons.createComponentSnapshot(icons.getLocalBounds());
    if (iconGrid.getPixelAt(1, 1) != panel || iconGrid.getPixelAt(icons.getWidth() / 2, icons.getHeight() / 2) != panel)
        ++audit.errors;
    capture("Merge tracks", MergeTracksView{project.tracks, {audio.id, midi.id}});
    capture("Linked Editing", LinkedTracksView{project.tracks, 0});
    capture("Hardware Insert", HardwareInsertView{audit.session});
    SignalPathView signalPath{850};
    if (const auto snapshot = audit.session.inspectSignalPath())
    {
        SignalPath::Devices devices;
        devices.output = "Example audio output";
        devices.channels = "Outputs 1-2";
        signalPath.update(SignalPath::build(*snapshot, devices));
    }
    audit.capture("Signal Path", signalPath);
    capture("Low-latency monitoring", RecordingEditDialog{"Low-latency monitoring",
        "Set the plug-in delay allowed while monitoring.", "Plug-in delay budget (ms)", "10", 3, "0123456789"});
}
}
