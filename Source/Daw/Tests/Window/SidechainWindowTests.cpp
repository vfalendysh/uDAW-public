#include "../../Editor/Editor.h"
#include "../Plugins/PluginCases.h"
#include "FindSettingsControl.h"
#include <cstdio>

namespace studio::app
{
bool Editor::testSidechainWindow()
{
    const auto fail = [](const char* stage) {
        std::fprintf(stderr, "Sidechain window: %s failed.\n", stage);
        return false;
    };
    const auto row = session.addTrack();
    const auto source = session.addTrack();
    const auto bus = session.addTrack({}, false, true);
    if (row < 0 || source < 0 || bus < 0) return fail("fixture tracks");
    juce::Component::SafePointer<juce::DialogWindow> dialog;
    const juce::ScopeGuard cleanup{[&] {
        if (dialog && dialog->isCurrentlyModal()) dialog->exitModalState(0);
        session.removeTrack(bus);
        session.removeTrack(source);
        session.removeTrack(row);
        updateControls();
    }};
    auto project = session.arrangement();
    auto channel = project.tracks[static_cast<size_t>(row)];
    const auto sourceId = project.tracks[static_cast<size_t>(source)].id;
    const auto busId = project.tracks[static_cast<size_t>(bus)].id;
    auto slot = plugin_tests::PluginCases::sidechainFixture(session.sampleRate());
    slot.sidechainSource = sourceId;
    channel.plugins = {slot};
    if (!session.setTrackSettings(row, channel)) return fail("install sidechain fixture");
    updateControls();
    const auto open = [&] {
        editTrackInsert(row, 0, InsertAction::sidechain);
        dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
        return dialog && dialog->getComponentID() == "plugin-sidechain-window";
    };
    const auto chooseBus = [&](juce::ComboBox& chooser) {
        const auto sources = pluginKeySources(session.arrangement(), channel.id);
        const auto item = std::find_if(sources.begin(), sources.end(), [&](const auto& item) { return item.first == busId; });
        if (item == sources.end()) return false;
        chooser.setSelectedId(static_cast<int>(item - sources.begin()) + 2, juce::sendNotificationSync);
        return true;
    };
    if (!open()) return fail("open through the insert action");
    auto* content = dialog->getContentComponent();
    auto* sourceChoice = findSettingsControl<juce::ComboBox>(*content, tr("Sidechain source"));
    auto* tap = findSettingsControl<juce::ComboBox>(*content, tr("Sidechain tap"));
    auto* apply = dynamic_cast<juce::TextButton*>(content->findChildWithID("sidechain-apply"));
    if (!sourceChoice || !tap || !apply || tap->getNumItems() != 3 || !chooseBus(*sourceChoice))
        return fail("source, tap and apply controls");
    tap->setSelectedId(3, juce::sendNotificationSync);
    const auto sourceBounds = content->getLocalArea(sourceChoice, sourceChoice->getLocalBounds());
    const auto tapBounds = content->getLocalArea(tap, tap->getLocalBounds());
    const auto applyBounds = content->getLocalArea(apply, apply->getLocalBounds());
    const auto area = content->getLocalBounds();
    if (sourceBounds.getWidth() < 160 || sourceBounds.getHeight() < 22 || tapBounds.getWidth() != sourceBounds.getWidth() ||
        tapBounds.getHeight() != sourceBounds.getHeight() || sourceBounds.getBottom() > tapBounds.getY() ||
        tapBounds.getBottom() > applyBounds.getY() || !area.contains(sourceBounds) ||
        !area.contains(tapBounds) || !area.contains(applyBounds))
        return fail("control bounds");
    const auto screenshots = juce::SystemStats::getEnvironmentVariable("UDAW_SIDECHAIN_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(screenshots))
    {
        const juce::File directory(screenshots);
        if (directory.createDirectory().failed()) return fail("screenshot folder");
        std::fprintf(stderr, "Sidechain geometry: dialog %dx%d, source %s, tap %s, apply %s\n",
                     content->getWidth(), content->getHeight(), sourceBounds.toString().toRawUTF8(),
                     tapBounds.toString().toRawUTF8(), applyBounds.toString().toRawUTF8());
        auto image = directory.getChildFile("sidechain-taps.png").createOutputStream();
        if (!image || !image->setPosition(0) || image->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(content->createComponentSnapshot(area), *image))
            return fail("rendered screenshot");
    }
    apply->onClick();
    const auto settings = [&] { return session.arrangement().tracks[static_cast<size_t>(row)].plugins.front(); };
    if (settings().sidechainSource != busId || settings().sidechainTap != SidechainTap::postFader ||
        !session.undo() || settings().sidechainSource != sourceId || !session.redo() ||
        settings().sidechainTap != SidechainTap::postFader || !session.undo() || !session.setTrackOutput(channel.id, busId))
        return fail("apply and one-step history");

    if (!open()) return fail("reopen for feedback validation");
    content = dialog->getContentComponent();
    sourceChoice = findSettingsControl<juce::ComboBox>(*content, tr("Sidechain source"));
    apply = dynamic_cast<juce::TextButton*>(content->findChildWithID("sidechain-apply"));
    auto* status = dynamic_cast<juce::Label*>(content->findChildWithID("sidechain-status"));
    if (!sourceChoice || !apply || !status || !chooseBus(*sourceChoice)) return fail("feedback controls");
    apply->onClick();
    if (!dialog || !dialog->isCurrentlyModal() || !status->getText().containsIgnoreCase("feedback") ||
        settings().sidechainSource != sourceId)
        return fail("feedback leaves the previous route");
    dialog->exitModalState(0);
    auto unavailable = session.arrangement().tracks[static_cast<size_t>(row)];
    unavailable.plugins.front().sidechainSource = juce::Uuid{};
    if (!session.setTrackSettings(row, unavailable) || !open()) return fail("saved missing source fixture");
    content = dialog->getContentComponent();
    sourceChoice = findSettingsControl<juce::ComboBox>(*content, tr("Sidechain source"));
    status = dynamic_cast<juce::Label*>(content->findChildWithID("sidechain-status"));
    return (sourceChoice && sourceChoice->getText().containsIgnoreCase("unavailable") &&
            status && status->getText().containsIgnoreCase("unavailable")) || fail("saved missing source status");
}
}
