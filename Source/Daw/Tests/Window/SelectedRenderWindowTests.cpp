#include "../../Editor/Editor.h"
#include "../../Bounce.h"
#include "DispatchWindowMessages.h"
#include <cstdio>

namespace studio::app
{
namespace
{
juce::Component* findRenderControl(juce::Component& parent, const juce::String& id)
{
    if (parent.getComponentID() == id) return &parent;
    for (auto* child : parent.getChildren())
        if (auto* control = findRenderControl(*child, id)) return control;
    return nullptr;
}
}

bool Editor::testSelectedRenderWindow()
{
#if JUCE_WINDOWS
    const auto fail = [](const char* stage) {
        std::fprintf(stderr, "Selected render window: %s failed.\n", stage);
        return false;
    };
    const auto row = session.addTrack();
    if (row < 0) return fail("fixture track");
    auto audio = std::make_shared<AudioSource>();
    audio->name = "Window render input";
    audio->rate = session.sampleRate();
    audio->samples.setSize(1, 4096);
    juce::FloatVectorOperations::fill(audio->samples.getWritePointer(0), 0.2f, 4096);
    Session::buildPeaks(*audio);
    int clip = -1;
    if (session.pasteClip({audio, 0, 0, audio->duration()}, row, 0, clip).isNotEmpty()) return fail("fixture clip");
    const auto original = session.arrangement();
    const auto id = original.tracks[static_cast<size_t>(row)].id;
    const juce::ScopeGuard cleanup{[&] {
        if (auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent()))
            dialog->exitModalState(0);
        timeline.clearEditRange();
        const auto state = session.arrangement();
        if (state.tracks.size() > original.tracks.size())
            session.removeTrack(static_cast<int>(original.tracks.size()));
        session.removeTrack(row);
        midiEdited();
    }};
    midiEdited();
    selectTrack(row);
    timeline.editRange = {0.02, 0.06};
    timeline.rangeTracks = {id};

    const auto open = [&]() -> juce::Component* {
        runCommand(editBounceProcessedRange);
        if (auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent()))
            return dialog->getContentComponent();
        return nullptr;
    };
    auto* content = open();
    if (!content) return fail("open from the Edit command");
    auto* destination = dynamic_cast<juce::ComboBox*>(findRenderControl(*content, "render-destination"));
    auto* mute = dynamic_cast<juce::ToggleButton*>(findRenderControl(*content, "render-mute"));
    auto* cancel = dynamic_cast<juce::TextButton*>(findRenderControl(*content, "render-cancel"));
    auto* apply = dynamic_cast<juce::TextButton*>(findRenderControl(*content, "render-apply"));
    auto* hint = dynamic_cast<juce::Label*>(findRenderControl(*content, "render-destination-hint"));
    if (!destination || !mute || !cancel || !apply || !hint) return fail("render controls");
    const auto initialRevision = session.revision();
    const auto area = content->getLocalBounds();
    std::vector<juce::Rectangle<int>> rows;
    for (const auto* controlId : {"render-destination", "render-groups", "render-sends", "render-returns", "render-tails", "render-mute"})
    {
        const auto* control = findRenderControl(*content, controlId);
        if (!control) return fail("routing control is missing");
        rows.push_back(content->getLocalArea(control, control->getLocalBounds()));
    }
    const auto footer = content->getLocalArea(apply, apply->getLocalBounds());
    const auto hintBounds = content->getLocalArea(hint, hint->getLocalBounds());
    for (size_t i = 0; i < rows.size(); ++i)
        if (!area.contains(rows[i]) || rows[i].getHeight() != SettingsPanel::rowHeight ||
            (i > 0 && rows[i].getY() - rows[i - 1].getBottom() != SettingsPanel::padding))
            return fail("24 px rows with 12 px gaps");
    if (!area.contains(hintBounds) || !area.contains(footer) ||
        hintBounds.getY() - rows.back().getBottom() != SettingsPanel::padding ||
        hintBounds.getBottom() > footer.getY() || footer.getWidth() != settingsButtonWidth ||
        footer.getHeight() != settingsFooterHeight)
        return fail("render explanatory and footer bounds");
    destination->setSelectedId(2, juce::sendNotificationSync);
    if (mute->isEnabled() || !hint->getText().containsIgnoreCase("WAV")) return fail("Master export leaves sources alone");

    const auto screenshots = juce::SystemStats::getEnvironmentVariable("UDAW_SELECTED_RENDER_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(screenshots))
    {
        const juce::File folder(screenshots);
        if (folder.createDirectory().failed()) return fail("screenshot folder");
        std::fprintf(stderr, "Selected render geometry: %s, first %s, last %s, note %s, Render %s\n",
                     area.toString().toRawUTF8(), rows.front().toString().toRawUTF8(), rows.back().toString().toRawUTF8(),
                     hintBounds.toString().toRawUTF8(), footer.toString().toRawUTF8());
        auto stream = folder.getChildFile("selected-render.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(content->createComponentSnapshot(area), *stream))
            return fail("screenshot");
    }
    cancel->onClick();
    if (session.revision() != initialRevision || bounceJob) return fail("cancel leaves the document alone");

    content = open();
    if (!content) return fail("reopen render settings");
    mute = dynamic_cast<juce::ToggleButton*>(findRenderControl(*content, "render-mute"));
    apply = dynamic_cast<juce::TextButton*>(findRenderControl(*content, "render-apply"));
    if (!mute || !apply) return fail("new track controls");
    mute->setToggleState(true, juce::dontSendNotification);
    apply->onClick();
    if (!bounceJob || !dispatchWindowMessagesUntil([&] { return !bounceJob; })) return fail("wait for background render");
    const auto result = session.arrangement();
    if (result.tracks.size() != original.tracks.size() + 1 || !result.tracks[static_cast<size_t>(row)].mix.muted ||
        result.clips.back().track != static_cast<int>(original.tracks.size()) ||
        std::abs(result.clips.back().start - 0.02) > 0.5 / session.sampleRate())
        return fail("aligned new track and source mute");
#endif
    return true;
}
}
