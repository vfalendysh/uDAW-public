#pragma once

#include "PluginHost.h"
#include "PluginCatalog.h"
#include "../Shared/Ui/UiLanguage.h"

namespace studio
{
enum class InsertAction { load = 1, edit, bypass, up, down, remove, automation, sidechain };

#if JUCE_WINDOWS
void attachNativePlugInOwner(juce::Component& owner, juce::Component& window);
void unmarkNativePlugInWindow(juce::Component& window);
#endif

inline bool insertAvailable(const PluginSlot& slot)
{
    if (slot.live) return PluginCatalog::isEnabled(slot.live->description());
    const auto xml = juce::parseXML(slot.description);
    juce::PluginDescription entry;
    return !xml || !entry.loadFromXml(*xml) || PluginCatalog::isEnabled(entry);
}

inline constexpr auto unavailableInsert = "Insert is not available. Open Manage Plug-ins.";

inline juce::String insertDisplayName(const PluginSlot& slot)
{
    return PluginRuntime::isStockPlugin(slot) ? tr(slot.name) : slot.name;
}

inline juce::String insertSignalStatus(const MixSettings& mix, const PluginSlot& slot)
{
    if (mix.muted && slot.bypassed) return tr("Track is muted and this plug-in is bypassed.");
    if (mix.muted) return tr("Track is muted.");
    if (slot.bypassed) return tr("This plug-in is bypassed.");
    if (!mix.effectsEnabled) return tr("Track effects are switched off.");
    return {};
}

inline bool canRunInsertAction(const std::vector<PluginSlot>& slots, int row, InsertAction action)
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(slots.size())))
        return false;
    const auto& slot = slots[static_cast<size_t>(row)];
    switch (action)
    {
        case InsertAction::load: return !slot.live;
        case InsertAction::edit: return slot.live != nullptr || !insertAvailable(slot);
        case InsertAction::automation: return slot.live != nullptr;
        case InsertAction::sidechain: return slot.live && slot.live->supportsSidechain();
        case InsertAction::up: return row > 0;
        case InsertAction::down: return row + 1 < static_cast<int>(slots.size());
        case InsertAction::bypass: case InsertAction::remove: return true;
    }
    return false;
}

inline void restorePluginWindowPosition(juce::DialogWindow& window, const std::optional<juce::Point<int>>& position)
{
    if (!position) return;
    auto bounds = window.getBounds().withPosition(*position);
    const auto* peer = window.getPeer();
    const auto frame = peer ? peer->getFrameSizeIfPresent() : juce::ComponentPeer::OptionalBorderSize{};
    auto outer = frame ? frame->addedTo(bounds) : bounds;
    if (const auto* screen = juce::Desktop::getInstance().getDisplays().getDisplayForRect(outer))
        outer = outer.constrainedWithin(screen->userArea);
    bounds = frame ? frame->subtractedFrom(outer) : outer;
    window.setTopLeftPosition(bounds.getPosition());
}

// A VST3 may create native child windows and its own popups. An application-wide
// JUCE modal filter can eat their mouse messages because they belong to the plug-in.
class HostedPluginWindow final : public juce::DialogWindow, private juce::ComponentListener
{
public:
    HostedPluginWindow(const juce::String& title, juce::Colour colour, juce::Component& owner,
                       std::shared_ptr<PluginRuntime> runtime, std::function<void()> onClose, juce::Uuid track)
        : DialogWindow(title, colour, true, true, juce::Component::getApproximateScaleFactorForComponent(&owner)),
          ownerWindow(&owner), plugin(std::move(runtime)), closed(std::move(onClose)), projectTrack(track)
    {
        owner.addComponentListener(this);
        setUsingNativeTitleBar(true);
        setResizable(false, false);
    }

    ~HostedPluginWindow() override
    {
        #if JUCE_WINDOWS
        unmarkNativePlugInWindow(*this);
        #endif
        if (auto* owner = ownerWindow.getComponent()) owner->removeComponentListener(this);
    }

    void open(bool modeless)
    {
        if (modeless)
        {
            #if JUCE_WINDOWS
            if (auto* owner = ownerWindow.getComponent()) attachNativePlugInOwner(*owner, *this);
            #endif
            reveal();
        }
        else
        {
            modalOwner = getCurrentlyModalComponent();
            #if JUCE_WINDOWS
            auto* parent = modalOwner ? modalOwner->getTopLevelComponent() : ownerWindow.getComponent();
            if (parent) attachNativePlugInOwner(*parent, *this);
            #endif
            const auto safe = juce::Component::SafePointer<HostedPluginWindow>(this);
            enterModalState(true, juce::ModalCallbackFunction::create([safe](int) {
                if (safe) safe->closeButtonPressed();
            }));
        }
    }

    static bool raiseExisting(const PluginRuntime& runtime, const juce::Component* requester = nullptr)
    {
        auto& desktop = juce::Desktop::getInstance();
        for (int i = 0; i < desktop.getNumComponents(); ++i)
            if (auto* window = dynamic_cast<HostedPluginWindow*>(desktop.getComponent(i));
                window && window->plugin.get() == &runtime && !window->closing)
            {
                auto* modal = getCurrentlyModalComponent();
                if (requester && modal && (modal == requester || modal->isParentOf(requester)) &&
                    window->isCurrentlyBlockedByAnotherModalComponent())
                    window->open(false);
                else
                    window->reveal();
                return true;
            }
        return false;
    }

    static bool isOpen(const PluginRuntime& runtime)
    {
        auto& desktop = juce::Desktop::getInstance();
        for (int i = 0; i < desktop.getNumComponents(); ++i)
            if (auto* window = dynamic_cast<HostedPluginWindow*>(desktop.getComponent(i));
                window && window->plugin.get() == &runtime && !window->closing)
                return true;
        return false;
    }

    static void closeDisabledEditors()
    {
        auto& desktop = juce::Desktop::getInstance();
        for (int i = desktop.getNumComponents(); --i >= 0;)
            if (auto* window = dynamic_cast<HostedPluginWindow*>(desktop.getComponent(i));
                window && !PluginCatalog::isEnabled(window->plugin->description()))
                window->closeButtonPressed();
    }

    static void closeMissing(juce::Component& owner, const Arrangement& project)
    {
        auto& desktop = juce::Desktop::getInstance();
        for (int i = desktop.getNumComponents(); --i >= 0;)
            if (auto* window = dynamic_cast<HostedPluginWindow*>(desktop.getComponent(i));
                window && window->ownerWindow.getComponent() == &owner && !window->projectTrack.isNull())
            {
                const auto usesPlugin = [window](const Track& track) {
                    if (track.id != window->projectTrack) return false;
                    const auto same = [window](const PluginSlot& slot) { return slot.live == window->plugin; };
                    return (track.instrument && same(*track.instrument)) ||
                           std::any_of(track.plugins.begin(), track.plugins.end(), same);
                };
                if (!usesPlugin(project.master) && std::none_of(project.tracks.begin(), project.tracks.end(), usesPlugin))
                {
                    window->closed = {};
                    window->closeButtonPressed();
                }
            }
    }

    static void disposeOwned(juce::Component& owner)
    {
        auto& desktop = juce::Desktop::getInstance();
        for (int i = desktop.getNumComponents(); --i >= 0;)
            if (auto* window = dynamic_cast<HostedPluginWindow*>(desktop.getComponent(i));
                window && window->ownerWindow.getComponent() == &owner)
                window->dispose();
    }

    void closeButtonPressed() override;

private:
    void reveal()
    {
        setVisible(true);
        if (isMinimised()) setMinimised(false);
        restorePluginWindowPosition(*this, getPosition());
        toFront(true);
    }

    void componentBeingDeleted(juce::Component& owner) override
    {
        owner.removeComponentListener(this);
        ownerWindow = nullptr;
        dispose();
    }

    void dispose()
    {
        closing = true;
        if (isCurrentlyModal(false)) exitModalState(0);
        setVisible(false);
        clearContentComponent();
        delete this;
    }

    juce::Component::SafePointer<juce::Component> ownerWindow;
    juce::Component::SafePointer<juce::Component> modalOwner;
    std::shared_ptr<PluginRuntime> plugin;
    std::function<void()> closed;
    juce::Uuid projectTrack;
    bool closing = false;
};

inline juce::String showPluginEditor(const PluginSlot& slot, juce::Component& parent, juce::Colour background,
                                    const juce::String& signalStatus = {}, std::function<void()> closed = {},
                                    juce::Uuid track = juce::Uuid::null())
{
    if (!insertAvailable(slot)) return tr(unavailableInsert);
    if (!slot.live)
        return tr("Load the plug-in before editing it.");
    if (HostedPluginWindow::raiseExisting(*slot.live, &parent)) return {};
    juce::String error;
    auto editor = slot.live->createEditor(&error);
    if (!editor)
        return error;
    struct EditorContent final : juce::Component
    {
        EditorContent(std::shared_ptr<PluginRuntime> owner, PluginRuntime::EditorPtr content, const juce::String& reason)
            : keepAlive(std::move(owner)), pluginEditor(std::move(content))
        {
            if (reason.isNotEmpty())
            {
                status.setText(reason, juce::dontSendNotification);
                status.setMinimumHorizontalScale(0.75f);
                addAndMakeVisible(status);
            }
            addAndMakeVisible(*pluginEditor);
            childBoundsChanged(pluginEditor.get());
        }
        void resized() override
        {
            status.setBounds(getLocalBounds().removeFromTop(28).reduced(12, 0));
            pluginEditor->setTopLeftPosition(0, status.isVisible() ? 28 : 0);
        }
        void childBoundsChanged(juce::Component* child) override
        {
            if (child != pluginEditor.get()) return;
            const auto width = std::max(status.isVisible() ? 360 : 200, child->getWidth());
            const auto height = std::max(100, child->getHeight()) + (status.isVisible() ? 28 : 0);
            const auto grows = width > getWidth() || height > getHeight();
            setSize(width, height);
            if (grows)
                if (auto* window = findParentComponentOfClass<juce::DialogWindow>())
                    restorePluginWindowPosition(*window, window->getPosition());
        }
        std::shared_ptr<PluginRuntime> keepAlive;
        PluginRuntime::EditorPtr pluginEditor;
        juce::Label status;
    };
    auto& owner = *parent.getTopLevelComponent();
    auto* window = new HostedPluginWindow(insertDisplayName(slot), background, owner, slot.live, std::move(closed), track);
    window->setContentOwned(new EditorContent(slot.live, std::move(editor), signalStatus), true);
    window->centreAroundComponent(&owner, window->getWidth(), window->getHeight());
    restorePluginWindowPosition(*window, slot.live->editorPosition.value_or(window->getPosition()));
    const auto& description = slot.live->description();
    const bool modeless = description.pluginFormatName == "VST3";
    window->open(modeless && juce::Component::getCurrentlyModalComponent() == nullptr);
    return {};
}

inline bool moveInsert(std::vector<PluginSlot>& slots, int from, int to)
{
    const auto size = static_cast<int>(slots.size());
    if (from == to || !juce::isPositiveAndBelow(from, size) || !juce::isPositiveAndBelow(to, size)) return false;
    const auto start = slots.begin();
    if (from < to)
        std::rotate(start + from, start + from + 1, start + to + 1);
    else
        std::rotate(start + to, start + from, start + from + 1);
    return true;
}

inline int runInsertAction(std::vector<PluginSlot>& slots, int row, InsertAction action,
                           const MixSettings& mix, juce::Component& parent, juce::Colour background, juce::String& error)
{
    auto& slot = slots[static_cast<size_t>(row)];
    switch (action)
    {
        case InsertAction::load: break;
        case InsertAction::edit: error = showPluginEditor(slot, parent, background, insertSignalStatus(mix, slot)); break;
        case InsertAction::automation: case InsertAction::sidechain: break;
        case InsertAction::bypass: slot.bypassed = !slot.bypassed; break;
        case InsertAction::up: case InsertAction::down:
        {
            const auto next = row + (action == InsertAction::up ? -1 : 1);
            moveInsert(slots, row, next);
            return next;
        }
        case InsertAction::remove:
            slots.erase(slots.begin() + row);
            return std::min(row, static_cast<int>(slots.size()) - 1);
    }
    return row;
}

inline PluginSlot loadNewPlugin(const juce::PluginDescription& description, double sampleRate, bool instrument, juce::String& error)
{
    PluginSlot slot {description.name, description.createXml()->toString(), {}, {}, false};
    slot.live = PluginRuntime::load(slot, sampleRate, false, error, instrument);
    return slot;
}
}
