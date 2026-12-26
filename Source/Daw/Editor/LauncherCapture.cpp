#include "Editor.h"
#include "../ClipLauncherView.h"

#if defined(UDAW_ENABLE_TESTS)
#include "../Tests/Window/DialogAudit.h"
#endif

namespace studio::app
{
namespace
{
class LauncherPerformanceView final : public SoundToolView
{
public:
    explicit LauncherPerformanceView(const Session::LauncherPerformance& plan)
        : SoundToolView("Review Launcher Capture", "Review where the captured clips will be added.",
                        TrackBadge::waveform, "Arrangement destination")
    {
        addRow(startLabel, start, "Start");
        addRow(endLabel, end, "End");
        addRow(clipsLabel, clips, "Editable clips");
        addRow(policyLabel, policy, "Overlap policy");
        start.setComponentID("launcher-review-start");
        end.setComponentID("launcher-review-end");
        policy.setComponentID("launcher-review-policy");
        for (auto* value : {&start, &end, &clips, &policy}) value->setBorderSize({0, 4, 0, 0});
        start.setText(juce::String(plan.destination.start, 3) + " s", juce::dontSendNotification);
        end.setText(juce::String(plan.destination.end, 3) + " s", juce::dontSendNotification);
        clips.setText(trf("{0} audio / {1} MIDI", {juce::String(static_cast<int>(plan.audio.size())),
                                                   juce::String(static_cast<int>(plan.midi.size()))}), juce::dontSendNotification);
        policy.setText(tr("Append after the arrangement. Keep the source clips."), juce::dontSendNotification);
        done.setComponentID("launcher-review-apply");
        cancel.setComponentID("launcher-review-cancel");
        layout = [this](juce::Rectangle<int> bounds) {
            placeRow(bounds, startLabel, start);
            placeRow(bounds, endLabel, end);
            placeRow(bounds, clipsLabel, clips);
            placeRow(bounds, policyLabel, policy);
        };
        setPreferredContentSize(675, 4 * (SettingsPanel::rowHeight + SettingsPanel::padding),
                               4 * (SettingsPanel::rowHeight + SettingsPanel::padding));
        apply = [this] { return commit && commit(); };
    }
    std::function<bool()> commit;
private:
    juce::Label startLabel, start, endLabel, end, clipsLabel, clips, policyLabel, policy;
};
}

void Editor::bindLauncherCapture(ClipLauncherView& launcher)
{
    const juce::Component::SafePointer<Editor> safe(this);
    const juce::Component::SafePointer<ClipLauncherView> view(&launcher);
    launcher.recordCapture = [safe](bool recording) -> juce::String {
        auto* owner = safe.getComponent();
        if (!owner || owner->projectOpenJob) return "The clip launcher is unavailable.";
        const auto error = owner->session.recordLauncherPerformance(recording);
        owner->refreshClipLauncherPlayback();
        return error;
    };
    launcher.clearCapture = [safe, view] {
        if (auto* owner = safe.getComponent(); owner && !owner->projectOpenJob)
        {
            owner->session.clearLauncherPerformance();
            if (view) view->setStatus({});
            owner->refreshClipLauncherPlayback();
        }
    };
    launcher.sectionToScene = [safe, view](TimelineMarker section) {
        auto* owner = safe.getComponent();
        if (!owner || owner->projectOpenJob || !view) return;
        view->setPreparing(true);
        view->setStatus("Preparing section scene...");
        owner->previewWorker.addJob([safe, view, target = &owner->session, section = std::move(section),
                                     revision = owner->session.revision()] {
            juce::Uuid id;
            const auto error = target->createLauncherSceneFromSection(section, revision, id);
            juce::MessageManager::callAsync([safe, view, id, error] {
                if (view) view->setPreparing(false);
                auto* destination = safe.getComponent();
                if (!destination || destination->projectOpenJob) return;
                if (error.isEmpty())
                {
                    destination->midiEdited();
                    if (view) view->selectScene(id);
                }
                if (view) view->setStatus(error.isEmpty() ? "Added scene from the named section." : error);
            });
        });
    };
    launcher.reviewCapture = [safe, view] {
        auto* owner = safe.getComponent();
        if (!owner || owner->projectOpenJob || !view) return;
        view->setPreparing(true);
        view->setStatus("Preparing capture review...");
        owner->previewWorker.addJob([safe, view, target = &owner->session] {
            auto plan = std::make_shared<Session::LauncherPerformance>();
            const auto error = target->prepareLauncherPerformance(*plan);
            juce::MessageManager::callAsync([safe, view, plan = std::move(plan), error] {
                auto* destination = safe.getComponent();
                if (view) view->setPreparing(false);
                if (!destination || destination->projectOpenJob || !view || !view->isShowing()) return;
                view->setStatus(error);
                if (error.isNotEmpty()) return;
                auto review = std::make_unique<LauncherPerformanceView>(*plan);
                const juce::Component::SafePointer<LauncherPerformanceView> form(review.get());
                review->commit = [safe, form, plan] {
                    auto* editor = safe.getComponent();
                    if (!editor || editor->projectOpenJob || !form) return false;
                    TimeRange inserted;
                    if (const auto failure = editor->session.applyLauncherPerformance(*plan, inserted); failure.isNotEmpty())
                    {
                        form->setStatus(failure);
                        return false;
                    }
                    editor->session.seek(inserted.start);
                    editor->midiEdited();
                    return true;
                };
                destination->launchLiveSoundTool("Review Launcher Capture", std::move(review), destination->launcherPerformanceWindow);
            });
        });
    };
}
#if defined(UDAW_ENABLE_TESTS)
void captureLauncherReview(DialogAudit& audit)
{
    LauncherPerformanceView view(Session::LauncherPerformance{});
    audit.capture("Review Launcher Capture", view);
}
#endif
}
