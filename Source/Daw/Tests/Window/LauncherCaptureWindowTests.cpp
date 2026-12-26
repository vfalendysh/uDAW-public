#include "../../Editor/Editor.h"
#include "../../ClipLauncher.h"
#include "DispatchWindowMessages.h"

namespace studio::app
{
bool Editor::testLauncherCaptureWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* detail) {
        std::fprintf(stderr, "Launcher capture window: %s\n", detail);
        return false;
    };
    const auto opening = session.arrangement();
    if (opening.clips.empty() || opening.clipLauncher) return fail("the opening arrangement fixture is unavailable");
    const auto& source = opening.clips.front();
    session.stop();
    const TimelineMarker marker {"Capture fixture", source.start, source.end()};
    session.setMarker(marker);
    midiEdited();
    runCommand(viewClipLauncher);
    auto* view = clipLauncherWindow ? clipLauncherWindow->getContentComponent() : nullptr;
    if (!view || !view->isShowing()) return fail("the clip launcher did not open");
    const auto find = [](auto&& self, juce::Component& item, const char* id) -> juce::Component* {
        if (item.getComponentID() == id) return &item;
        for (auto* child : item.getChildren())
            if (auto* found = self(self, *child, id)) return found;
        return nullptr;
    };
    const auto button = [&](juce::Component& parent, const char* id) {
        return dynamic_cast<juce::TextButton*>(find(find, parent, id));
    };
    auto* scenes = button(*view, "launcher-scene-tools");
    if (!scenes || !scenes->isShowing()) return fail("missing scene tools");
    scenes->onClick();
    auto* section = dynamic_cast<juce::ComboBox*>(find(find, *view, "launcher-section-choice"));
    auto* convert = button(*view, "launcher-section-convert");
    auto* launch = button(*view, "launcher-play-scene");
    auto* record = button(*view, "launcher-capture-record");
    auto* review = button(*view, "launcher-capture-review");
    auto* discard = button(*view, "launcher-capture-clear");
    if (!section || !section->isShowing() || !convert || !convert->isShowing() || !launch || !record || !review || !discard ||
        !convert->isEnabled() || !record->isEnabled() || review->isEnabled())
        return fail("section and capture controls were missing");
    for (int item = 0; item < section->getNumItems(); ++item)
        if (section->getItemText(item) == marker.name) section->setSelectedItemIndex(item, juce::dontSendNotification);
    if (section->getText() != marker.name) return fail("could not select the named section");
    convert->onClick();
    if (!dispatchWindowMessagesUntil([&] { return launch->isEnabled() && session.arrangement().clipLauncher != nullptr; }))
        return fail("Section to scene did not make a playable column");
    const auto converted = session.arrangement();
    if (converted.clips != opening.clips || converted.clipLauncher->scenes.front().name != marker.name)
        return fail("converting the section changed its source clips");
    record->onClick();
    if (!session.launcherCaptureState().recording || record->getButtonText() != tr("Finish capture"))
        return fail("Start capture did not arm the visible launcher");
    launch->onClick();
    juce::AudioBuffer<float> block(2, 127);
    for (int i = 0; i < 14; ++i)
        session.audioDeviceIOCallbackWithContext(nullptr, 0, block.getArrayOfWritePointers(), 2, block.getNumSamples(), {});
    refreshClipLauncherPlayback();
    record->onClick();
    session.stop();
    refreshClipLauncherPlayback();
    if (!review->isEnabled() || !discard->isEnabled() || session.launcherCaptureState().runs == 0)
        return fail("a rendered launch did not become reviewable");

    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_LAUNCHER_CAPTURE_SCREENSHOTS", {});
    const auto capture = [&](juce::Component& content, const char* filename) {
        if (!juce::File::isAbsolutePath(folder)) return true;
        const juce::File output(folder);
        if (output.createDirectory().failed()) return false;
        auto stream = output.getChildFile(filename).createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(content.createComponentSnapshot(content.getLocalBounds()), *stream);
    };
    if (!capture(*view, "clip-launcher-capture.png")) return fail("could not capture the rendered launcher");
    const auto isReviewShowing = [&] { return launcherPerformanceWindow && launcherPerformanceWindow->isShowing(); };
    review->onClick();
    if (!dispatchWindowMessagesUntil(isReviewShowing)) return fail("Review capture did not open the destination dialog");
    if (launcherPerformanceWindow->getName() != tr("Review Launcher Capture"))
        return fail("the review dialog title");
    auto* summary = launcherPerformanceWindow->getContentComponent();
    auto* start = dynamic_cast<juce::Label*>(find(find, *summary, "launcher-review-start"));
    auto* end = dynamic_cast<juce::Label*>(find(find, *summary, "launcher-review-end"));
    auto* policy = dynamic_cast<juce::Label*>(find(find, *summary, "launcher-review-policy"));
    auto* apply = button(*summary, "launcher-review-apply");
    auto* cancel = button(*summary, "launcher-review-cancel");
    if (!start || !end || !policy || !apply || !cancel || start->getText().getDoubleValue() >= end->getText().getDoubleValue() ||
        policy->getText() != tr("Append after the arrangement. Keep the source clips."))
        return fail("the review did not display its destination and overlap policy");
    const auto bounds = summary->getScreenBounds(), right = apply->getScreenBounds(), left = cancel->getScreenBounds();
    const auto policyWidth = juce::GlyphArrangement::getStringWidthInt(policy->getFont(), policy->getText());
    if (right.getWidth() != settingsButtonWidth || right.getHeight() != settingsFooterHeight ||
        left.getWidth() != right.getWidth() || left.getHeight() != right.getHeight() ||
        bounds.getRight() - right.getRight() != SettingsPanel::padding ||
        bounds.getBottom() - right.getBottom() != SettingsPanel::padding ||
        right.getX() - left.getRight() != SettingsPanel::padding || right.getY() != left.getY() ||
        policyWidth > policy->getWidth() - policy->getBorderSize().getLeftAndRight())
        return fail("the review text or footer exceeded its visible bounds");
    if (!capture(*summary, "launcher-capture-review.png")) return fail("could not capture the rendered review");
    if (juce::File::isAbsolutePath(folder))
        std::fprintf(stderr, "Launcher review policy %dpx in %dpx, footer %dx%d, gap %dpx\n",
                     policyWidth, policy->getWidth(), right.getWidth(), right.getHeight(), right.getX() - left.getRight());

    cancel->onClick();
    if (isReviewShowing() || session.revision() != converted.revision || session.arrangement().clips != opening.clips ||
        !review->isEnabled())
        return fail("Cancel modified the timeline or discarded the capture");
    review->onClick();
    if (!dispatchWindowMessagesUntil(isReviewShowing)) return fail("could not reopen the same capture");
    auto* applyAgain = button(*launcherPerformanceWindow->getContentComponent(), "launcher-review-apply");
    if (!applyAgain) return fail("the reopened review has no Apply button");
    applyAgain->onClick();
    const auto appended = session.arrangement();
    if (isReviewShowing() || appended.clips.size() <= opening.clips.size() ||
        !std::equal(opening.clips.begin(), opening.clips.end(), appended.clips.begin()) ||
        appended.clips.back().launcherSource.isNull() || session.launcherCaptureState().runs != 0)
        return fail("Apply did not append editable clips and retain the source");
    runCommand(editUndo);
    if (session.arrangement().clips != opening.clips || session.arrangement().clipLauncher != converted.clipLauncher)
        return fail("one Undo did not restore the opening timeline");
    launcherPerformanceWindow.reset();
    clipLauncherWindow.reset();
    if (!session.undo() || !session.undo() || session.arrangement().clipLauncher ||
        session.arrangement().markers != opening.markers || session.arrangement().clips != opening.clips)
        return fail("could not restore the original project");
    midiEdited();
   #endif
    return true;
}
}
