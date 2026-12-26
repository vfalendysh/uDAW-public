#pragma once

#include "EffectEditor.h"
#include "PluginParameterDraft.h"

namespace studio
{
template<size_t Count>
struct FactoryEffectPreset
{
    const char* name;
    size_t group;
    std::array<float, Count> values;
};

struct EffectControlValues
{
    const float* values = nullptr;

    template<class Parameter>
    auto get(const Parameter* parameter) const
    {
        using Value = decltype(parameter->get());
        const auto value = preview(parameter);
        return std::isfinite(value) ? static_cast<Value>(value) : parameter->get();
    }

    int get(const juce::AudioParameterChoice* parameter) const
    {
        const auto value = preview(parameter);
        return std::isfinite(value) ? static_cast<int>(value) : parameter->getIndex();
    }

private:
    float preview(const juce::RangedAudioParameter* parameter) const
    {
        return values ? values[parameter->getParameterIndex()] : std::numeric_limits<float>::quiet_NaN();
    }
};

template<size_t Count>
class EffectPresetAudition
{
public:
    using Sound = std::array<float, Count>;
    void preview(Sound values)
    {
        const juce::SpinLock::ScopedLockType guard(lock);
        next = values;
        active.store(true, std::memory_order_release);
    }

    std::optional<Sound> displayValues() const
    {
        if (!active.load(std::memory_order_acquire)) return {};
        const juce::SpinLock::ScopedLockType guard(lock);
        return next;
    }

    void stop() { active.store(false, std::memory_order_release); }

    EffectControlValues playback(const juce::AudioProcessor& processor)
    {
        if (processor.isNonRealtime() || !active.load(std::memory_order_acquire))
        {
            last.reset();
            return {};
        }
        const juce::SpinLock::ScopedTryLockType guard(lock);
        if (guard.isLocked()) last = next;
        return {last ? last->data() : nullptr};
    }

    bool panelOpen = false;
    SoundPresetBrowser::ViewState browserState;

private:
    mutable juce::SpinLock lock;
    std::atomic<bool> active {false};
    Sound next {};
    std::optional<Sound> last; // Audio thread only.
};

template<class Preset, size_t Presets, size_t Groups>
auto makeEffectPresetBrowser(SoundPresetBrowser::ViewState& state, const char* title,
    const std::array<Preset, Presets>& library, const std::array<const char*, Groups>& categories)
{
    SoundPresetBrowser::Options options {title, "Audition a factory preset while audio plays.",
                                         TrackBadge::effects, "effect-presets", {}, {}};
    for (const auto* category : categories) options.groups.push_back(tr(category));
    for (size_t index = 0; index < library.size(); ++index)
    {
        const auto& entry = library[index];
        options.factory.push_back({tr(entry.name), options.groups[entry.group], {}, entry.group, index});
    }
    options.sidePanel = true;
    options.instrument = true;
    std::vector<juce::String> names;
    for (const auto& patch : options.factory) names.push_back(patch.name);
    return std::pair{std::make_unique<SoundPresetBrowser>(state, std::move(options)), std::move(names)};
}

template<size_t Controls, size_t Presets, size_t Groups>
EffectEditor* addEffectPresets(EffectEditor* editor, juce::AudioProcessor& processor, const char* title,
    const std::array<FactoryEffectPreset<Controls>, Presets>& library,
    const std::array<const char*, Groups>& categories, EffectPresetAudition<Controls>& audition,
    std::shared_ptr<PluginParameterDraft<std::array<float, Controls>>> draft = {})
{
    jassert(static_cast<size_t>(processor.getParameters().size()) == Controls);
    auto [browser, names] = makeEffectPresetBrowser(audition.browserState, title, library, categories);
    using Sound = std::array<float, Controls>;
    if (!draft) draft = std::make_shared<PluginParameterDraft<Sound>>(processor);
    editor->bindPresetControls([&](auto& source) -> auto& { return draft->parameter(source); });
    const auto convert = [&processor](Sound values) {
        for (size_t i = 0; i < values.size(); ++i)
        {
            auto& parameter = static_cast<juce::RangedAudioParameter&>(*processor.getParameters()[static_cast<int>(i)]);
            values[i] = parameter.convertTo0to1(values[i]);
        }
        return values;
    };
    draft->onPreview = [parameters = draft.get(), &audition](const Sound&) {
        audition.preview(parameters->denormalizedEdits());
    };
    browser->onPreview = [editor, draft, &library, convert](const SoundPresetBrowser::Patch& patch) {
        draft->select(convert(library[patch.preset].values));
        editor->refreshPresetName();
        return juce::String{};
    };
    const auto finish = [draft, &audition](bool keep) {
        draft->finish(keep);
        audition.stop();
    };
    const auto current = [draft, &library, convert]() -> std::optional<size_t> {
        const auto sound = draft->values();
        for (size_t i = 0; i < library.size(); ++i)
        {
            const auto preset = convert(library[i].values);
            if (std::equal(sound.begin(), sound.end(), preset.begin(),
                           [](float a, float b) { return std::abs(a - b) < .00001f; })) return i;
        }
        return {};
    };
    editor->attachPresetLibrary(audition.panelOpen, std::move(browser), [finish] { finish(false); },
                                [finish] { finish(true); }, std::move(names), current);
    return editor;
}
}
