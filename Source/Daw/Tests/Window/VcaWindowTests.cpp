#include "../../Editor/Editor.h"
#include "FindSettingsControl.h"

namespace studio::app
{
bool Editor::testVcaGroups()
{
    const auto row = session.addTrack({}, false, false, false, 0, false, false, "Guitars");
    if (row < 0) return false;
    const auto id = session.arrangement().tracks[row].id;
    showVcaGroups(id);
    auto* window = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    if (!window || window->getName() != tr("VCA Groups") || window->getComponentID() != "vca-groups-window") return false;
    const auto cleanup = juce::ScopeGuard{[&] { window->exitModalState(0); }};
    auto* view = window->getContentComponent();
    auto* member = findSettingsControl<juce::ToggleButton>(*view, "VCA 1");
    auto* gain = findSettingsControl<juce::Slider>(*view, "VCA 1 " + tr("Gain"));
    auto* reset = findSettingsControl<juce::TextButton>(*view, "VCA 8 " + tr("Reset"));
    if (!member || !gain || !reset || !member->onClick || !gain->onDragStart || !gain->onDragEnd ||
        reset->getHeight() != 24 || gain->getHeight() != 24 || gain->getX() - member->getRight() != 12) return false;
    member->setToggleState(true, juce::sendNotificationSync);
    gain->onDragStart();
    gain->setValue(-2, juce::sendNotificationSync);
    gain->setValue(-6, juce::sendNotificationSync);
    gain->onDragEnd();
    const auto bank = session.arrangement().vcaGroups;
    if (!bank[0].members.contains(id) || bank[0].decibels != -6) return false;
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_VCA_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(path))
    {
        const juce::File dir(path);
        if (dir.createDirectory().failed()) return false;
        auto output = dir.getChildFile("vca-groups.png").createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *output))
            return false;
    }
    return session.undo() && session.arrangement().vcaGroups[0].decibels == 0 &&
           session.arrangement().vcaGroups[0].members.contains(id);
}
}
