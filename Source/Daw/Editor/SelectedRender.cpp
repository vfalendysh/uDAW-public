#include "Editor.h"
#include "../../Shared/UserWorkspace.h"
#include "../SelectedRenderView.h"
#include "../Bounce.h"

namespace studio::app
{
void Editor::bounceRange(bool processed)
{
    if (!enabledCommand(processed ? editBounceProcessedRange : editBounceDryRange)) return;
    const auto range = timeline.hasEditRange() ? timeline.editRange : bar.range;
    auto tracks = timeline.rangeTracks;
    if (!timeline.hasEditRange())
    {
        const auto track = selectedTrackData();
        if (!track) return;
        tracks = {track->id};
    }
    if (!processed)
    {
        auto job = std::make_unique<InstrumentBounce>();
        if (const auto error = session.prepareRangeBounce(range, tracks, false, *job); error.isNotEmpty())
            return setStatus(error);
        launchBounce(std::move(job), "Bouncing the selected range...");
        return;
    }

    const auto revision = session.revision();
    auto form = std::make_unique<SelectedRenderView>(timeline.trackCount() < 64);
    const auto safe = juce::Component::SafePointer<Editor>(this);
    form->onRender = [safe, range, tracks = std::move(tracks), revision](const SelectedRenderOptions& options) -> juce::String {
        if (!safe || safe->session.revision() != revision || !safe->enabledCommand(editBounceProcessedRange))
            return "The project changed. Reopen the render settings.";
        if (!options.master)
            return safe->startSelectedRender(range, tracks, options);

        using Browser = juce::FileBrowserComponent;
        juce::MessageManager::callAsync([safe, range, tracks, options, revision] {
            if (!safe) return;
            const auto folder = userWorkspace::folder(userWorkspace::exports);
            safe->choosePath(tr("Export selected paths"), folder.getChildFile("Selected paths.wav"), "*.wav",
                Browser::canSelectFiles | Browser::saveMode | Browser::warnAboutOverwriting,
                [range, tracks, options, revision](Editor& owner, const juce::File& filename) {
                    if (owner.session.revision() != revision || !owner.enabledCommand(editBounceProcessedRange))
                        return owner.setStatus("The project changed. Reopen the render settings.");
                    if (!filename.hasFileExtension("wav"))
                        return owner.setStatus("Use the .wav extension for the rendered file.");
                    if (const auto error = owner.startSelectedRender(range, tracks, options, filename); error.isNotEmpty())
                        owner.setStatus(error);
                });
        });
        return {};
    };
    launchRecordingEdit("Render selected paths", std::move(form));
}

juce::String Editor::startSelectedRender(TimeRange range, const std::vector<juce::Uuid>& tracks,
                                         const SelectedRenderOptions& options, const juce::File& output)
{
    auto job = std::make_unique<InstrumentBounce>();
    if (const auto error = session.prepareSelectedRender(range, tracks, options, *job); error.isNotEmpty())
        return error;
    job->outputFile = output;
    launchBounce(std::move(job), output == juce::File{} ? "Rendering the selected paths..." : "Exporting the selected paths...");
    return {};
}
}
