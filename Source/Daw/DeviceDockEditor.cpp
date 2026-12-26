#include "DeviceDockEditor.h"
#include "../Shared/Ui/EffectEditor.h"

namespace studio
{
DeviceDockEditor::DeviceDockEditor(std::shared_ptr<PluginRuntime> source, Commit callback)
    : runtime(std::move(source)), editor(runtime->createEditor()), commit(std::move(callback))
{
    if (!editor) return;
    if (auto* stockEditor = dynamic_cast<EffectEditor*>(editor.get()))
        stockEditor->useEmbeddedPresentation();
    opening = std::make_shared<const juce::MemoryBlock>(runtime->captureState());
    lastChange = runtime->changes();
    editor->setComponentID("stock-device-editor");
    addAndMakeVisible(*editor);
    editor->addComponentListener(this);
    editor->getAudioProcessor()->addListener(this);
}

DeviceDockEditor::~DeviceDockEditor()
{
    if (editor)
    {
        editor->getAudioProcessor()->removeListener(this);
        editor->removeComponentListener(this);
    }
    cancelPendingUpdate();
    flush();
}

int DeviceDockEditor::fittedWidth(int bodyHeight) const
{
    if (!editor || editor->getHeight() <= 0 || editor->getWidth() <= 0) return 0;
    const auto scale = std::min(1.0f, static_cast<float>(bodyHeight) / editor->getHeight());
    return scale < minimumScale ? 0 : juce::roundToInt(editor->getWidth() * scale);
}

void DeviceDockEditor::resized()
{
    if (!editor || getWidth() == 0 || getHeight() == 0) return;
    const auto scale = std::min({1.0f, static_cast<float>(getHeight()) / std::max(1, editor->getHeight()),
                                static_cast<float>(getWidth()) / std::max(1, editor->getWidth())});
    editor->setTopLeftPosition(0, 0);
    editor->setTransform(juce::AffineTransform::scale(scale));
}

void DeviceDockEditor::audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& changes)
{
    if ((changes.nonParameterStateChanged || changes.programChanged) &&
        juce::MessageManager::getInstance()->isThisTheMessageThread())
        triggerAsyncUpdate();
}

void DeviceDockEditor::audioProcessorParameterChanged(juce::AudioProcessor*, int, float) {}

void DeviceDockEditor::audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int)
{
    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        triggerAsyncUpdate();
}

void DeviceDockEditor::handleAsyncUpdate() { flush(); }

void DeviceDockEditor::componentMovedOrResized(juce::Component&, bool, bool wasResized)
{
    if (wasResized) resized();
}

void DeviceDockEditor::flush()
{
    if (!opening || runtime->changes() == lastChange) return;
    const auto snapshot = std::make_shared<const juce::MemoryBlock>(runtime->captureState());
    lastChange = runtime->changes();
    if (*snapshot == *opening) return;
    if (commit) commit({runtime, opening});
    opening = snapshot;
}
}

bool PluginRuntime::patchParameterGesture(const juce::String& id, bool begin)
{
    const juce::ScopedLock lock(instance->getCallbackLock());
    if (const auto* parameter = findAutomationParameter(id))
    {
        if (begin) parameter->control->beginChangeGesture();
        else parameter->control->endChangeGesture();
        return true;
    }
    return false;
}
