#pragma once

#include "Session.h"

namespace studio::stemSeparation
{
inline constexpr int outputRate = 44100;
enum class Model { four, six };

struct ModelOutput { const char* file; const char* label; };
struct ModelSpec { const char* id; std::span<const ModelOutput> outputs; };

inline constexpr std::array sixOutputs{
    ModelOutput{"vocals.wav", "Vocals"}, ModelOutput{"drums.wav", "Drums"}, ModelOutput{"bass.wav", "Bass"},
    ModelOutput{"guitar.wav", "Guitar"}, ModelOutput{"piano.wav", "Piano"}, ModelOutput{"other.wav", "Other"}
};
inline constexpr std::array fourOutputs{sixOutputs[0], sixOutputs[1], sixOutputs[2], sixOutputs[5]};

inline constexpr ModelSpec modelSpec(Model model)
{
    if (model == Model::six) return {"htdemucs_6s", sixOutputs};
    return {"htdemucs", fourOutputs};
}

inline constexpr size_t tracksNeeded(Model model) { return modelSpec(model).outputs.size() + 1; }
inline constexpr bool supportedStemCount(size_t count) { return count == fourOutputs.size() || count == sixOutputs.size(); }
inline constexpr std::array packages {"Demucs", "PyTorch", "torchaudio", "SoundFile"};

enum class Outcome { ready, missingPython, dependencies, installFailed, missingModel, downloadFailed, processing, cancelled };
enum class Commit { keepOriginal, useStems };
enum class Execution { succeeded, failed, couldNotStart, cancelled };

struct Report
{
    Outcome outcome = Outcome::missingPython;
    juce::String detail;
    std::array<bool, packages.size()> imports{};
};

using Stems = std::vector<std::shared_ptr<const AudioSource>>;
using Run = std::function<Execution(const juce::StringArray&, const std::atomic<bool>&)>;

bool eligible(const Clip&);
juce::File findPython();
juce::File managedPython();
Report installPackages(const juce::File& python, const juce::File& environment, Model,
                       const std::atomic<bool>&, const Run& = {}, const juce::File& progress = {});
Report preflight(const juce::File& python, Model, bool download, const std::atomic<bool>&, const Run& = {});
Report separate(const Clip&, const juce::File& python, Model, int64_t available, const std::atomic<bool>&, Stems&, const Run& = {});
std::shared_ptr<const AudioSource> audition(const Clip&, const Track&, std::span<const std::shared_ptr<const AudioSource>>,
                                           double rate, int64_t budget, const std::atomic<bool>&);
Arrangement makeTracks(const Clip&, const Track&, std::span<const std::shared_ptr<const AudioSource>>, Commit);
}
