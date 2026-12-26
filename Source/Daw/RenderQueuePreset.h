#pragma once

#include "Session.h"

namespace studio
{
struct RenderQueuePreset
{
    int rate = 48000, bits = 24;
    Session::RenderChecks checks;
    std::vector<Session::RenderQueueItem> jobs;

    bool save(const juce::File& file) const
    {
        juce::DynamicObject::Ptr data = new juce::DynamicObject();
        data->setProperty("version", 1);
        data->setProperty("rate", rate);
        data->setProperty("bits", bits);
        data->setProperty("measure", checks.enabled);
        data->setProperty("loudness", checks.loudness);
        data->setProperty("peak", checks.peak);
        juce::Array<juce::var> rows;
        for (const auto& job : jobs)
        {
            juce::DynamicObject::Ptr row = new juce::DynamicObject();
            row->setProperty("name", job.name);
            row->setProperty("start", job.range.start);
            row->setProperty("end", job.range.end);
            row->setProperty("mix", job.mix);
            row->setProperty("stems", job.stems);
            juce::Array<juce::var> tracks;
            for (const auto& id : job.tracks) tracks.add(id.toString());
            row->setProperty("tracks", tracks);
            rows.add(juce::var(row.get()));
        }
        data->setProperty("jobs", rows);
        const juce::TemporaryFile temporary(file);
        return temporary.getFile().replaceWithText(juce::JSON::toString(juce::var(data.get()))) &&
            temporary.overwriteTargetFileWithTemporary();
    }

    static std::optional<RenderQueuePreset> load(const juce::File& file)
    {
        if (!file.existsAsFile() || !juce::isPositiveAndBelow(file.getSize(), 1024 * 1024)) return {};
        const auto document = juce::JSON::parse(file);
        const auto* data = document.getDynamicObject();
        if (!data || data->getProperty("version") != juce::var{1}) return {};
        const auto* rows = data->getProperty("jobs").getArray();
        if (!rows || rows->isEmpty() || rows->size() > 512) return {};
        RenderQueuePreset preset;
        const auto isNumber = [](const juce::var& value) { return value.isInt() || value.isInt64() || value.isDouble(); };
        const auto sampleRate = data->getProperty("rate"), bitDepth = data->getProperty("bits");
        if (!sampleRate.isInt() || !bitDepth.isInt() || !data->getProperty("measure").isBool() ||
            !isNumber(data->getProperty("loudness")) || !isNumber(data->getProperty("peak"))) return {};
        preset.rate = static_cast<int>(sampleRate);
        preset.bits = static_cast<int>(bitDepth);
        preset.checks = {static_cast<bool>(data->getProperty("measure")), static_cast<double>(data->getProperty("loudness")),
                          static_cast<double>(data->getProperty("peak"))};
        if (!ProjectAudioRates::supports(preset.rate) || !ProjectAudioRates::supportsBitDepth(preset.bits) || !preset.checks.valid())
            return {};
        for (const auto& value : *rows)
        {
            const auto* row = value.getDynamicObject();
            if (!row) return {};
            const auto* tracks = row->getProperty("tracks").getArray();
            if (!tracks || tracks->size() > 64 || !row->getProperty("name").isString() ||
                !row->getProperty("mix").isBool() || !row->getProperty("stems").isBool() ||
                !isNumber(row->getProperty("start")) || !isNumber(row->getProperty("end"))) return {};
            Session::RenderQueueItem job;
            job.name = row->getProperty("name").toString().trim();
            job.range = {static_cast<double>(row->getProperty("start")), static_cast<double>(row->getProperty("end"))};
            job.mix = static_cast<bool>(row->getProperty("mix"));
            job.stems = static_cast<bool>(row->getProperty("stems"));
            if (job.name.isEmpty() || job.name.length() > 160 || (!job.mix && !job.stems) ||
                (job.range != TimeRange{} && (!job.range.valid() || !std::isfinite(job.range.start) ||
                    !std::isfinite(job.range.end) || job.range.start < 0 || job.range.end > Session::maxTime))) return {};
            for (const auto& item : *tracks)
            {
                const auto key = item.toString();
                const juce::Uuid id(key);
                if (!item.isString() || id.isNull() || id.toString() != key ||
                    std::find(job.tracks.begin(), job.tracks.end(), id) != job.tracks.end()) return {};
                job.tracks.push_back(id);
            }
            preset.jobs.push_back(std::move(job));
        }
        return preset;
    }
};
}
