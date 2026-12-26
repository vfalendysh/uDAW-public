#include "Session.h"

namespace studio
{
float vcaGain(const VcaBank& bank, const juce::Uuid& id)
{
    float db = 0;
    for (const auto& group : bank)
        if (group.members.contains(id))
        {
            if (group.muted) return 0;
            db += group.decibels;
        }
    return db == 0 ? 1.f : juce::Decibels::decibelsToGain(std::min(db, 24.f), -120.f);
}

juce::String vcaMembership(const VcaBank& bank, const juce::Uuid& id)
{
    juce::StringArray numbers;
    for (size_t i = 0; i < bank.size(); ++i)
        if (bank[i].members.contains(id)) numbers.add(juce::String(static_cast<int>(i) + 1));
    return numbers.isEmpty() ? juce::String{} : "VCA " + numbers.joinIntoString(", ");
}

static bool validBank(const VcaBank& bank, const Arrangement& project)
{
    for (const auto& group : bank)
    {
        if (!std::isfinite(group.decibels) || group.decibels < -60 || group.decibels > 12) return false;
        for (const auto& id : group.members)
            if (std::none_of(project.tracks.begin(), project.tracks.end(),
                [&](const Track& track) { return track.id == id; })) return false;
    }
    return true;
}

void saveVcaGroups(juce::DynamicObject& root, const VcaBank& bank)
{
    if (bank == VcaBank{}) return;
    juce::Array<juce::var> groups;
    for (const auto& group : bank)
    {
        juce::Array<juce::var> members;
        for (const auto& id : group.members) members.add(id.toString());
        auto* object = new juce::DynamicObject;
        object->setProperty("members", members);
        object->setProperty("db", group.decibels);
        object->setProperty("muted", group.muted);
        groups.add(juce::var(object));
    }
    root.setProperty("vcaGroups", groups);
}

bool loadVcaGroups(const juce::var& data, Arrangement& project)
{
    const auto* groups = data.getArray();
    VcaBank bank;
    if (!groups || groups->size() != static_cast<int>(bank.size())) return false;
    size_t next = 0;
    for (const auto& entry : *groups)
    {
        const auto* object = entry.getDynamicObject();
        if (!object) return false;
        const auto& level = object->getProperty("db");
        const auto& mute = object->getProperty("muted");
        const auto* ids = object->getProperty("members").getArray();
        if ((!level.isInt() && !level.isDouble()) || !mute.isBool() || !ids || ids->size() > 64) return false;
        auto& group = bank[next++];
        group.decibels = static_cast<float>(level);
        group.muted = static_cast<bool>(mute);
        for (const auto& value : *ids)
        {
            const juce::Uuid id(value.toString());
            if (!value.isString() || value.toString() != id.toString() || id.isNull() || !group.members.insert(id).second)
                return false;
        }
    }
    if (!validBank(bank, project)) return false;
    project.vcaGroups = std::move(bank);
    return true;
}
}

bool Session::setVcaGroups(const studio::VcaBank& next, uint64_t expected, bool newGesture)
{
    const std::scoped_lock guard(mutex);
    if (state.revision != expected || !takes.empty() || !studio::validBank(next, state)) return false;
    if (state.vcaGroups == next) return true;
    checkpoint(newGesture);
    state.vcaGroups = next;
    return true;
}
