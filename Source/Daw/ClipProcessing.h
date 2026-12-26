#pragma once

#include "ClipPitchEnvelope.h"
#include <cmath>
#include <memory>
#include <optional>
#include <vector>
#include <juce_core/juce_core.h>

struct AudioSource;

namespace studio
{
struct CleanupSettings
{
    double profileStart = 0, profileLength = 0.25;
    float reduction = 12;
    int hum = 0;
    bool clicks = false;
    bool operator==(const CleanupSettings&) const = default;
};

enum class ClipProcessKind { cleanup, transpose, notePitch, pitchEnvelope };

struct NotePitchDetail
{
    int midi = 60;
    float cents = 0, strength = 0, drift = 0, vibrato = 0;
    bool preserveTransitions = true;

    bool changesPitch() const { return cents != 0 || strength != 0 || drift != 0 || vibrato != 0; }
    bool valid() const
    {
        return midi >= 0 && midi <= 127 && std::isfinite(cents) && std::abs(cents) <= 99 &&
               std::isfinite(strength) && strength >= 0 && strength <= 1 &&
               std::isfinite(drift) && drift >= 0 && drift <= 1 &&
               std::isfinite(vibrato) && vibrato >= 0 && vibrato <= 1;
    }
    bool operator==(const NotePitchDetail&) const = default;
};

struct ClipProcessStep
{
    ClipProcessKind kind = ClipProcessKind::transpose;
    bool enabled = true;
    double first = 0, last = 0;
    float semitones = 0;
    CleanupSettings cleanup;
    std::optional<NotePitchDetail> noteDetail;
    ClipPitchEnvelope pitchEnvelope;
    bool operator==(const ClipProcessStep&) const = default;

    bool valid(double duration) const
    {
        if (!std::isfinite(first) || !std::isfinite(last) || first < 0 || last <= first || last > duration + 1.0e-9)
            return false;
        if (noteDetail && (kind != ClipProcessKind::notePitch || !noteDetail->valid()))
            return false;
        if (kind == ClipProcessKind::pitchEnvelope)
            return semitones == 0 && validClipPitchEnvelope(pitchEnvelope);
        if (!pitchEnvelope.empty()) return false;
        if (kind == ClipProcessKind::cleanup)
            return std::isfinite(cleanup.profileStart) && cleanup.profileStart >= 0 &&
                   std::isfinite(cleanup.profileLength) && cleanup.profileLength >= 0 &&
                   std::isfinite(cleanup.reduction) && cleanup.reduction >= 0 && cleanup.reduction <= 36 &&
                   (cleanup.reduction == 0 || (cleanup.profileLength >= 0.025 &&
                                               cleanup.profileStart + cleanup.profileLength <= last - first + 0.0005)) &&
                   (cleanup.hum == 0 || cleanup.hum == 50 || cleanup.hum == 60);
        return (kind == ClipProcessKind::transpose || kind == ClipProcessKind::notePitch) &&
               std::isfinite(semitones) && std::abs(semitones) <= 24;
    }
};

struct ClipProcessHistory
{
    static constexpr size_t limit = 128;
    std::shared_ptr<const AudioSource> original;
    juce::Uuid rendered;
    std::vector<ClipProcessStep> steps;
};
}
