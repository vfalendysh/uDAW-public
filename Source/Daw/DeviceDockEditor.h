#pragma once

#include "PluginHost.h"

namespace studio
{
class DeviceDockEditor final : public juce::Component, private juce::AudioProcessorListener,
                               private juce::ComponentListener, private juce::AsyncUpdater
{
public:
    using Commit = std::function<void(const PluginHistoryEdit&)>;
    static constexpr float minimumScale = 0.5f;

    DeviceDockEditor(std::shared_ptr<PluginRuntime>, Commit);
    ~DeviceDockEditor() override;
    bool ready() const { return editor != nullptr; }
    int fittedWidth(int bodyHeight) const;
    void resized() override;
    void flush();

private:
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override;
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int) override;
    void handleAsyncUpdate() override;
    void componentMovedOrResized(juce::Component&, bool, bool resized) override;

    const std::shared_ptr<PluginRuntime> runtime;
    PluginRuntime::EditorPtr editor;
    Commit commit;
    std::shared_ptr<const juce::MemoryBlock> opening;
    uint64_t lastChange = 0;
};
}
