#pragma once

#include "PluginPicker.h"
#include "PluginLoading.h"
#include "SoundToolViews.h"
#include "../Shared/UserWorkspace.h"

namespace studio
{
class SelectionEffectsView final : public SoundToolView
{
public:
    enum class Render { dry, wet, take };

    SelectionEffectsView(std::shared_ptr<PluginCatalog> catalog, double workingRate, bool hasRange, const OfflineFxTake* existing = nullptr)
        : SoundToolView("Apply effects to selection", "Preview an effects chain and keep the processed audio as a take.",
                        TrackBadge::effects, "Selection effects"), rate(workingRate), picker(std::move(catalog)), editingTake(existing != nullptr)
    {
        SettingsPanel::styleChoice(range, "Process");
        configureChoice(range, std::array{"Whole clip", "Ruler range"}, hasRange ? 1 : 0);
        range.setItemEnabled(2, hasRange);
        addRow(rangeLabel, range, "Process");
        SettingsPanel::styleChoice(inserts, "Insert");
        addRow(insertLabel, inserts, "Insert");
        inserts.onChange = [this] { updateControls(); };
        for (auto* button : {&choose, &preset, &edit, &dry, &wet, &stop})
        {
            setUiTitle(*button, button->getButtonText());
            styleButton(*button);
            button->setWantsKeyboardFocus(true);
            panelContent.addAndMakeVisible(*button);
        }
        for (auto* button : {&up, &down, &bypass, &remove}) panelContent.addAndMakeVisible(*button);
        up.onClick = [this] { moveInsert(-1); };
        down.onClick = [this] { moveInsert(1); };
        bypass.onClick = [this] {
            const auto at = inserts.getSelectedId() - 1;
            if (!juce::isPositiveAndBelow(at, static_cast<int>(slots.size()))) return;
            slots[static_cast<size_t>(at)].bypassed = !slots[static_cast<size_t>(at)].bypassed;
            refreshInserts(at);
        };
        remove.onClick = [this] {
            const auto at = inserts.getSelectedId() - 1;
            if (!juce::isPositiveAndBelow(at, static_cast<int>(slots.size()))) return;
            slots.erase(slots.begin() + at);
            refreshInserts(std::min(at, static_cast<int>(slots.size()) - 1));
        };
        choose.onClick = [this] { choosePlugin(); };
        preset.onClick = [this] { loadPreset(); };
        edit.onClick = [this] {
            const auto index = inserts.getSelectedId() - 1;
            if (!juce::isPositiveAndBelow(index, static_cast<int>(slots.size()))) return;
            auto& slot = slots[static_cast<size_t>(index)];
            if (!insertAvailable(slot)) return setStatus(tr(unavailableInsert));
            if (!slot.live)
            {
                loadPluginWithProgress(*this, slot, rate, false,
                    [safe = juce::Component::SafePointer<SelectionEffectsView>(this), index, previous = slot]
                    (PluginSlot ready, const juce::String& error) {
                        if (!safe || safe->busy || !juce::isPositiveAndBelow(index, safe->slots.size()) ||
                            safe->slots[static_cast<size_t>(index)] != previous) return;
                        if (error.isNotEmpty()) return safe->setStatus(error);
                        auto& entry = safe->slots[static_cast<size_t>(index)];
                        entry = std::move(ready);
                        safe->setStatus(showPluginEditor(entry, *safe, panel));
                    });
                return;
            }
            setStatus(showPluginEditor(slot, *this, panel));
        };
        dry.onClick = [this] { start(Render::dry); };
        wet.onClick = [this] { start(Render::wet); };
        stop.onClick = [this] {
            if (busy && renderingPreview)
            {
                cancelled->store(true, std::memory_order_relaxed);
                complete({}, false);
            }
            if (stopPreview) stopPreview();
        };
        apply = [this] { start(Render::take); return false; };
        layout = [this](juce::Rectangle<int> area) {
            placeRow(area, rangeLabel, range);
            placeRow(area, insertLabel, inserts);
            auto actions = SettingsPanel::nextRow(area);
            edit.setBounds(actions.removeFromRight(settingsButtonWidth));
            actions.removeFromRight(SettingsPanel::padding);
            for (auto* icon : {&remove, &bypass, &down, &up})
            {
                icon->setBounds(actions.removeFromRight(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
                if (icon != &up) actions.removeFromRight(channelButtonGap);
            }
            for (auto* button : {&choose, &preset})
            {
                button->setBounds(actions.removeFromLeft(132));
                actions.removeFromLeft(SettingsPanel::padding);
            }
            auto previews = SettingsPanel::nextRow(area);
            for (auto* button : {&dry, &wet, &stop})
            {
                button->setBounds(previews.removeFromLeft(132));
                previews.removeFromLeft(SettingsPanel::padding);
            }
        };
        setPreferredSize(590, 3 * SettingsPanel::padding + SettingsPage::headerHeight +
                     SettingsPanel::heightForRows(4) + settingsFooterHeight);
        if (existing) setSlots(existing->chain);
        else setStatus("Choose an effect or load an FX chain.");
        updateControls();
    }

    ~SelectionEffectsView() override
    {
        cancelled->store(true, std::memory_order_relaxed);
        if (stopPreview) stopPreview();
    }

    void complete(const juce::String& error, bool applied)
    {
        busy = false;
        renderingPreview = false;
        updateControls();
        setStatus(error);
        status.setTooltip(tr(error));
        if (applied) close();
    }

    std::function<bool(Render, bool, std::vector<PluginSlot>, std::shared_ptr<std::atomic<bool>>)> onRender;
    std::function<void()> stopPreview;

private:
    void start(Render mode)
    {
        if (busy || !onRender) return;
        if (stopPreview) stopPreview();
        cancelled = std::make_shared<std::atomic<bool>>(false);
        renderingPreview = mode != Render::take;
        busy = onRender(mode, range.getSelectedId() == 2, mode == Render::dry ? std::vector<PluginSlot>{} : slots, cancelled);
        if (busy) setStatus("Rendering selection...");
        updateControls();
    }

    void updateControls()
    {
        const auto hasEffect = std::any_of(slots.begin(), slots.end(), [](const auto& slot) { return !slot.bypassed; });
        const auto index = inserts.getSelectedId() - 1;
        const auto item = juce::isPositiveAndBelow(index, static_cast<int>(slots.size()));
        choose.setEnabled(!busy && slots.size() < PluginRuntime::maxSlots);
        preset.setEnabled(!busy);
        range.setEnabled(!busy && !editingTake);
        edit.setEnabled(!busy && item);
        up.setEnabled(!busy && item && index > 0);
        down.setEnabled(!busy && item && index + 1 < static_cast<int>(slots.size()));
        bypass.setEnabled(!busy && item);
        bypass.setToggleState(item && slots[static_cast<size_t>(index)].bypassed, juce::dontSendNotification);
        remove.setEnabled(!busy && item);
        dry.setEnabled(!busy);
        wet.setEnabled(!busy && hasEffect);
        stop.setEnabled(!busy || renderingPreview);
        done.setEnabled(!busy && (hasEffect || editingTake));
    }

    void setSlots(std::vector<PluginSlot> next)
    {
        slots = std::move(next);
        refreshInserts(0);
        setStatus({});
    }

    void refreshInserts(int selected)
    {
        inserts.clear(juce::dontSendNotification);
        for (size_t i = 0; i < slots.size(); ++i)
            inserts.addItem(insertDisplayName(slots[i]) + (slots[i].bypassed ? " (" + tr("Bypassed") + ")" : juce::String{}),
                            static_cast<int>(i) + 1);
        inserts.setSelectedId(slots.empty() ? 0 : selected + 1, juce::dontSendNotification);
        updateControls();
    }

    void moveInsert(int direction)
    {
        const auto from = inserts.getSelectedId() - 1;
        const auto to = from + direction;
        if (!juce::isPositiveAndBelow(from, static_cast<int>(slots.size())) || !juce::isPositiveAndBelow(to, static_cast<int>(slots.size()))) return;
        std::swap(slots[static_cast<size_t>(from)], slots[static_cast<size_t>(to)]);
        refreshInserts(to);
    }

    void choosePlugin()
    {
        const auto safe = juce::Component::SafePointer<SelectionEffectsView>(this);
        picker.open(choose, {
            [safe](PluginSlot slot) {
                if (auto* view = safe.getComponent(); view && !view->busy && view->slots.size() < PluginRuntime::maxSlots)
                {
                    view->slots.push_back(std::move(slot));
                    view->refreshInserts(static_cast<int>(view->slots.size()) - 1);
                }
            },
            [safe](const juce::String& message) { if (safe) safe->setStatus(message); }
        });
    }

    void loadPreset()
    {
        if (chooser) return;
        chooser = std::make_unique<juce::FileChooser>(tr("Load FX Chain Preset"),
            userWorkspace::folder(userWorkspace::fxPresets), "*.udawfx", true, false, this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<SelectionEffectsView>(this)](const juce::FileChooser& result) {
                const auto file = result.getResult();
                if (!safe) return;
                safe->chooser.reset();
                if (file == juce::File{} || safe->busy) return;
                std::vector<PluginSlot> chain;
                const auto error = loadFxChainPreset(file, chain);
                if (error.isNotEmpty()) safe->setStatus(error);
                else safe->setSlots(std::move(chain));
            });
    }

    double rate;
    juce::Label rangeLabel, insertLabel;
    juce::ComboBox range, inserts;
    juce::TextButton choose {"Add VST3..."}, preset {"Load FX chain..."}, edit {"Edit"};
    TrackIcon up {TrackIcon::Kind::up, "Move up", "Move insert earlier"},
        down {TrackIcon::Kind::down, "Move down", "Move insert later"},
        bypass {TrackIcon::Kind::bypass, "Bypass", "Bypass selected insert"},
        remove {TrackIcon::Kind::remove, "Remove", "Remove selected insert"};
    juce::TextButton dry {"Preview dry"}, wet {"Preview effects"}, stop {"Stop preview"};
    PluginPicker picker;
    std::vector<PluginSlot> slots;
    std::unique_ptr<juce::FileChooser> chooser;
    std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);
    bool editingTake, busy = false, renderingPreview = false;
};
}
