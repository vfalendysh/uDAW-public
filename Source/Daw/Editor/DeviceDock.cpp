#include "Editor.h"

namespace studio::app
{
void Editor::setDeviceDockVisible(bool visible)
{
    if (visible)
    {
        effectsRack.setDockMode(true);
        effectsRack.setVisible(true);
        effectsRack.setDeviceEditorsSuspended(settingsWindow || projectOpenJob || session.hasRecording());
        updateEffectsRack(session.arrangement());
    }
    else if (effectsRack.docked())
    {
        effectsRack.setVisible(false);
        effectsRack.setDockMode(false);
        effectsRack.clearDisplayedDevices();
    }
    resized();
    repaint();
}

void Editor::refreshDeviceDock()
{
    if (!effectsRack.docked()) return;
    if (effectsRack.setDeviceEditorsSuspended(settingsWindow || projectOpenJob || session.hasRecording()))
        updateEffectsRack(session.arrangement());
    effectsRack.refreshDeviceEditors();
}
}
