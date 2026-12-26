#include "Session.h"
#include "Mixer.h"
#include "PluginHost.h"

namespace
{
constexpr auto looperAssetType = "uDAW Auto Looper";
constexpr auto looperSettingsType = "uDAW Auto Looper Settings";

int loopFrames(double rate, double seconds) { return static_cast<int>(std::lround(rate * seconds)); }

void readLoopAudio(const Clip& layer, juce::AudioBuffer<float>& buffer, int frames, int64_t start, double rate)
{
    const auto stereo = buffer.getNumChannels() == 2;
    std::array<float, 512> monoScratch;
    auto clip = layer;
    clip.muted = false;
    for (int at = 0; at < frames;)
    {
        const auto size = std::min(frames - at, static_cast<int>(monoScratch.size()));
        auto* right = stereo ? buffer.getWritePointer(1, at) : monoScratch.data();
        if (!stereo) std::fill_n(right, size, 0.0f);
        Mixer::renderClip(clip, buffer.getWritePointer(0, at), right, size, start + at, rate);
        at += size;
    }
}

std::optional<int> firstStrum(const Clip& clip, int64_t start, int span, double rate)
{
    const auto window = std::max(1, loopFrames(rate, 0.002));
    const auto search = std::min(span, loopFrames(rate, 0.140));
    const auto windows = search / window;
    if (windows < 4) return {};
    juce::AudioBuffer<float> head(clip.source->samples.getNumChannels(), search);
    head.clear();
    readLoopAudio(clip, head, search, start, rate);
    std::vector<float> levels(static_cast<size_t>(windows));
    for (int i = 0; i < windows; ++i)
        for (int channel = 0; channel < head.getNumChannels(); ++channel)
            levels[i] = std::max(levels[i], head.getRMSLevel(channel, i * window, window));
    const auto peak = *std::max_element(levels.begin(), levels.end());
    // Lower-quartile energy rejects steady hum while leaving a quiet guitar attack detectable.
    auto ordered = levels;
    auto low = ordered.begin() + windows / 4;
    std::nth_element(ordered.begin(), low, ordered.end());
    const auto threshold = std::max(0.002f, peak * 0.06f);
    const auto attackThreshold = std::max(threshold, *low * 2.5f);
    for (int i = 0; i + 2 < windows && i * window <= loopFrames(rate, 0.120); ++i)
    {
        const auto target = i < 2 ? threshold : attackThreshold;
        if (levels[i] < target || std::max(levels[i + 1], levels[i + 2]) < target) continue;
        const auto early = std::max(0, (i - 1) * window);
        const auto end = (i + 1) * window;
        const auto guard = loopFrames(rate, 0.0005);
        for (int sample = early; sample < end; ++sample)
            for (int channel = 0; channel < head.getNumChannels(); ++channel)
                if (std::abs(head.getSample(channel, sample)) >= target)
                    return std::max(0, sample - guard);
        return std::max(0, i * window - guard);
    }
    return {};
}

struct LoopJoin
{
    int frames = 0;
    int headOffset = 0;
};

LoopJoin findLoopJoin(const juce::AudioBuffer<float>& samples, double rate, bool protectAttack)
{
    const auto span = samples.getNumSamples();
    const auto fallback = std::min(span / 8, loopFrames(rate, 0.004));
    const auto fade = std::min(span / 8, loopFrames(rate, 0.010));
    const auto probe = std::max(2, loopFrames(rate, 0.002));
    const auto limit = std::min(span - probe, loopFrames(rate, 0.035));
    if (protectAttack || fade < 2 || fade > limit) return {fallback, 0};
    auto score = 0.10;
    auto offset = 0;
    for (int candidate = fade; candidate <= limit; ++candidate)
    {
        double error = 0, energy = 0;
        for (int channel = 0; channel < samples.getNumChannels(); ++channel)
        {
            const auto* signal = samples.getReadPointer(channel);
            for (int i = 0; i < probe; i += 2)
            {
                const auto a = signal[i], b = signal[candidate + i];
                error += (a - b) * (a - b);
                energy += a * a + b * b;
            }
        }
        if (energy < 0.000001 || error >= score * energy) continue;
        score = error / energy;
        offset = candidate;
    }
    return offset == 0 ? LoopJoin{fallback, 0} : LoopJoin{fade, offset};
}

void applyLoopJoin(juce::AudioBuffer<float>& samples, LoopJoin join)
{
    if (join.frames < 2) return;
    const auto tail = samples.getNumSamples() - join.frames;
    for (int channel = 0; channel < samples.getNumChannels(); ++channel)
    {
        auto* signal = samples.getWritePointer(channel);
        for (int i = 0; i < join.frames; ++i)
        {
            const auto blend = fadeAmplitude(FadeShape::smooth, static_cast<float>(i) / (join.frames - 1));
            auto target = signal[0];
            if (join.headOffset > 0)
            {
                const auto sample = join.headOffset - join.frames + i + 1;
                target = signal[sample] + blend * (signal[0] - signal[join.headOffset]);
            }
            signal[tail + i] = juce::jmap(blend, signal[tail + i], target);
        }
    }
}
}

Session::AutoLooperOptions Session::getAutoLooperOptions() const
{
    const std::scoped_lock guard(mutex);
    return looperOptions;
}

void Session::setAutoLooperOptions(AutoLooperOptions options)
{
    if (options.cleanup.fitTiming) options.cleanup.alignStrum = true;
    const std::scoped_lock guard(mutex);
    looperOptions = options;
}

Session::AutoLooperEdits Session::getAutoLooperEdits() const
{
    const std::scoped_lock guard(mutex);
    return autoLooperEdits;
}

void Session::beginAutoLooperEditPreview()
{
    const std::scoped_lock guard(mutex);
    if (looperOnly && autoLooperTake.hasLoop && !autoLooperOpeningTake && takes.empty())
    {
        autoLooperOpeningTake = autoLooperTake;
        autoLooperOpeningEdits = autoLooperEdits;
    }
}

void Session::finishAutoLooperEditPreview(bool keep)
{
    std::optional<AutoLooperTake> release;
    const std::scoped_lock guard(mutex);
    if (!autoLooperOpeningTake) return;
    if (!keep)
    {
        std::swap(autoLooperTake, *autoLooperOpeningTake);
        autoLooperEdits = autoLooperOpeningEdits;
        ++autoLooperRevision;
    }
    release.swap(autoLooperOpeningTake);
}

juce::String Session::editAutoLooperTake(AutoLooperEdits desired, const std::atomic<bool>* cancelled, bool useLivePlan) try
{
    if (desired.fitTiming) desired.alignStrum = true;
    const auto isCancelled = [&] { return cancelled && cancelled->load(std::memory_order_relaxed); };
    AutoLooperTake baseline;
    double workingRate = 0;
    int64_t available = 0;
    uint64_t revision = 0;
    bool restore = false;
    int layerLimit = 0;
    std::optional<AutoLooperCleanupPlan> plan;
    {
        const std::scoped_lock guard(mutex);
        if (isCancelled()) return {};
        if (!looperOnly || !autoLooperTake.hasLoop || !takes.empty()) return "Finish recording a loop before editing it.";
        if (desired == autoLooperEdits) return {};
        restore = desired == AutoLooperEdits{} && originalAutoLooperTake.has_value();
        baseline = originalAutoLooperTake ? *originalAutoLooperTake : autoLooperTake;
        workingRate = rate;
        available = availableMemory();
        revision = autoLooperRevision;
        layerLimit = useLivePlan ? automaticCleanupLayers : baseline.passes;
        if (useLivePlan) plan = liveAutoLooperPlan;
    }
    if (restore)
    {
        const std::scoped_lock guard(mutex);
        if (isCancelled()) return {};
        if (revision != autoLooperRevision || !takes.empty() || workingRate != rate)
            return "The loop changed before the edit finished.";
        std::swap(autoLooperTake, baseline);
        autoLooperEdits = {};
        ++autoLooperRevision;
        return {};
    }

    auto updated = baseline;
    const auto requested = desired;
    if (const auto error = renderAutoLooperCleanup(updated, desired, workingRate, available, layerLimit, plan, cancelled); error.isNotEmpty())
        return error;
    const std::scoped_lock guard(mutex);
    if (isCancelled()) return {};
    if (revision != autoLooperRevision || !takes.empty() || workingRate != rate)
        return "The loop changed before the edit finished.";
    if (!originalAutoLooperTake) originalAutoLooperTake = std::move(baseline);
    std::swap(autoLooperTake, updated);
    autoLooperEdits = desired;
    ++autoLooperRevision;
    return requested.alignStrum && !desired.alignStrum ? "No clear first strum was found near the start of the loop." : juce::String{};
}
catch (const std::bad_alloc&)
{
    return "There is not enough memory to process this loop.";
}

juce::String Session::renderAutoLooperCleanup(AutoLooperTake& updated, AutoLooperEdits& desired, double workingRate,
                                               int64_t available, int layerLimit, std::optional<AutoLooperCleanupPlan>& plan,
                                               const std::atomic<bool>* cancelled)
{
    const auto isCancelled = [&] { return cancelled && cancelled->load(std::memory_order_relaxed); };
    const auto span = static_cast<int>(std::llround(updated.range.length() * workingRate));
    const auto start = std::llround(updated.range.start * workingRate);
    const auto base = std::find_if(updated.clips.begin(), updated.clips.end(), [](const Clip& clip) { return clip.track == 0; });
    if (span <= 2 || base == updated.clips.end()) return "Finish recording a loop before editing it.";
    auto strumClip = *base;
    if (const auto dry = updated.drySources.find(base->source->id); dry != updated.drySources.end())
        strumClip.source = dry->second;
    const auto strum = plan ? (plan->knownAttack ? std::optional{plan->shift} : std::nullopt)
                            : firstStrum(strumClip, start, span, workingRate);
    if (desired.alignStrum && !strum)
    {
        if (!desired.smoothJoin) return "No clear first strum was found near the start of the loop.";
        desired.alignStrum = desired.fitTiming = false;
    }
    const auto shift = desired.alignStrum ? *strum : 0;
    const auto attack = std::min(span / 2, loopFrames(workingRate, 0.065));
    const auto fit = desired.fitTiming && shift > 0;
    if (fit && span - shift - attack < std::max(attack, shift)) return "This loop is too short to fit its timing.";

    auto channels = updated.passes > 1 ? 2 : 0;
    for (const auto& clip : updated.clips)
        if (clip.track < layerLimit)
        {
            channels += clip.source->samples.getNumChannels();
            if (const auto dry = updated.drySources.find(clip.source->id); dry != updated.drySources.end())
                channels += dry->second->samples.getNumChannels();
        }
    // Reserve the mix cache, peaks, and extra working buffers for one stereo stretch.
    const auto bytes = static_cast<int64_t>(span) * (channels + (fit ? 6 : 0)) * static_cast<int>(sizeof(float)) +
                       static_cast<int64_t>(channels) * 4096 * static_cast<int>(sizeof(WaveformPeak));
    if (bytes > available) return "There is not enough memory to process this loop.";

    updated.backingMix.reset();
    LoopJoin join = plan ? LoopJoin{plan->joinFrames, plan->joinHead} : LoopJoin{};
    const auto editLayer = [&](const Clip& input, std::shared_ptr<AudioSource>& result, bool findJoin) -> juce::String {
        result = std::make_shared<AudioSource>();
        result->name = input.source->name;
        result->rate = workingRate;
        result->samples.setSize(input.source->samples.getNumChannels(), span);
        auto& samples = result->samples;
        samples.clear();
        readLoopAudio(input, samples, span - shift, start + input.track * int64_t(span) + shift, workingRate);
        if (fit)
        {
            const auto blend = std::min(attack, loopFrames(workingRate, 0.006));
            const auto stretchStart = attack - blend;
            Clip body {result, 0, stretchStart / workingRate, (span - shift) / workingRate};
            if (const auto error = renderStretchedClip(body, (span - stretchStart) / workingRate, available); error.isNotEmpty())
                return error;
            for (int channel = 0; channel < samples.getNumChannels(); ++channel)
            {
                const auto* stretched = body.source->samples.getReadPointer(channel);
                auto* original = samples.getWritePointer(channel, stretchStart);
                for (int i = 0; i < blend; ++i)
                    original[i] = juce::jmap(fadeAmplitude(FadeShape::smooth, static_cast<float>(i) / blend), original[i], stretched[i]);
                std::copy_n(stretched + blend, span - attack, original + blend);
            }
        }
        else if (shift > 0)
        {
            const auto fade = std::min(span - shift, loopFrames(workingRate, 0.004));
            for (int channel = 0; channel < samples.getNumChannels(); ++channel)
                samples.applyGainRamp(channel, span - shift - fade, fade, 1.0f, 0.0f);
        }
        if (desired.smoothJoin)
        {
            if (findJoin && !plan)
            {
                // A near-grid onset should never be copied into the tail of the previous pass.
                const auto head = std::min(span / 3, loopFrames(workingRate, 0.012));
                const auto entry = std::min(head, loopFrames(workingRate, 0.003));
                const auto attackAtJoin = strum && (desired.alignStrum || *strum <= entry) &&
                    samples.getMagnitude(0, entry) < 0.55f * samples.getMagnitude(0, head);
                join = findLoopJoin(samples, workingRate, shift > 0 || attackAtJoin);
            }
            applyLoopJoin(samples, join);
        }
        buildPeaks(*result);
        return {};
    };
    for (auto& clip : updated.clips)
    {
        if (isCancelled()) return {};
        if (clip.track >= layerLimit) continue;
        std::shared_ptr<AudioSource> wet;
        if (const auto error = editLayer(clip, wet, clip.track == 0); error.isNotEmpty()) return error;
        if (const auto dry = updated.drySources.find(clip.source->id); dry != updated.drySources.end())
        {
            auto dryClip = clip;
            dryClip.source = dry->second;
            std::shared_ptr<AudioSource> drySource;
            if (const auto error = editLayer(dryClip, drySource, false); error.isNotEmpty()) return error;
            updated.drySources.erase(dry);
            updated.drySources.emplace(wet->id, std::move(drySource));
        }
        clip.source = std::move(wet);
        clip.start = (start + clip.track * int64_t(span)) / workingRate;
        clip.in = 0;
        clip.out = clip.source->duration();
        clip.gain = 1;
        clip.fadeIn = clip.fadeOut = clip.fadeInOffset = clip.fadeOutOffset = 0;
        clip.invertedPolarity = false;
    }
    if (isCancelled()) return {};
    updated.cacheBacking(workingRate);
    plan = AutoLooperCleanupPlan{shift, join.frames, join.headOffset, strum.has_value()};
    return {};
}

bool Session::liveAutoLooperCleanupReady() const
{
    return looperOnly && !continuingLooper && capturing && requestedStop < 0 && !liveAutoLooperCleanupStarted &&
           looperOptions.cleanup != AutoLooperEdits{} && !takes.empty() && takes.front().autoLoopCapture &&
           takes.front().autoLoopCapture->ready &&
           backingOffset - captureStart >= autoLoopPasses * (std::llround(captureRange.end * rate) - captureStart);
}

bool Session::needsLiveAutoLooperCleanup() const
{
    const std::scoped_lock guard(mutex);
    return liveAutoLooperCleanupReady();
}

juce::String Session::editLiveAutoLooperTake(const std::atomic<bool>* cancelled) try
{
    const auto isCancelled = [&] { return cancelled && cancelled->load(std::memory_order_relaxed); };
    std::shared_ptr<const AutoLoopCapture> capture;
    AutoLooperTake staged;
    AutoLooperEdits desired;
    double workingRate = 0, inputRate = 0;
    int64_t available = 0;
    {
        const std::scoped_lock guard(mutex);
        if (isCancelled() || !liveAutoLooperCleanupReady()) return {};
        liveAutoLooperCleanupStarted = true;
        staged.range = captureRange;
        staged.passes = autoLoopPasses;
        capture = takes.front().autoLoopCapture;
        desired = looperOptions.cleanup;
        workingRate = rate;
        inputRate = captureRate;
        constexpr auto frameBytes = static_cast<int64_t>(2 * sizeof(float));
        // The worker holds both the captured samples and a copy while the spools continue writing.
        available = availableMemory() - 2 * static_cast<int64_t>(capture->samples[0].size()) * frameBytes;
    }
    if (available <= 0) return "There is not enough memory to process this loop.";
    const auto span = static_cast<int>(std::llround(staged.range.length() * workingRate));
    for (int pass = 0; pass < staged.passes; ++pass)
    {
        if (isCancelled()) return {};
        const auto begin = static_cast<int>(std::llround(pass * int64_t(span) * inputRate / workingRate));
        const auto end = std::min(static_cast<int>(capture->samples[0].size()),
            static_cast<int>(std::llround((pass + 1) * int64_t(span) * inputRate / workingRate)));
        if (end <= begin) return {};
        auto source = std::make_shared<AudioSource>();
        source->rate = inputRate;
        source->samples.setSize(2, end - begin);
        for (int channel = 0; channel < 2; ++channel)
            source->samples.copyFrom(channel, 0, capture->samples[channel].data() + begin, end - begin);
        staged.clips.push_back({source, staged.range.start + pass * span / workingRate, 0, source->duration(), 1, false, pass});
    }
    std::optional<AutoLooperCleanupPlan> plan;
    if (const auto error = renderAutoLooperCleanup(staged, desired, workingRate, available, staged.passes, plan, cancelled);
        error.isNotEmpty()) return error;
    if (isCancelled() || (staged.passes > 1 && !staged.backingMix)) return {};
    const std::scoped_lock guard(mutex);
    if (isCancelled() || !capturing || takes.empty() || takes.front().autoLoopCapture.get() != capture.get() || rate != workingRate)
        return {};
    liveAutoLooperMix = staged.backingMix ? staged.backingMix->source : staged.clips.front().source;
    liveAutoLooperPlan = plan;
    const auto elapsed = backingOffset - captureStart;
    const auto fade = loopFrames(workingRate, 0.004);
    liveAutoLooperMixStart = ((elapsed + fade + span - 1) / span) * span;
    return {};
}
catch (const std::bad_alloc&)
{
    return "There is not enough memory to process this loop.";
}

std::array<float, 2> Session::getAutoLooperGains() const
{
    const std::scoped_lock guard(mutex);
    return looperGains;
}

void Session::setAutoLooperGain(int bus, float gain)
{
    if (!juce::isPositiveAndBelow(bus, 2) || !std::isfinite(gain)) return;
    const std::scoped_lock guard(mutex);
    auto& level = looperGains[static_cast<size_t>(bus)];
    gain = juce::jlimit(0.0f, 2.0f, gain);
    if (level != gain)
    {
        level = gain;
        ++looperSettingsRevision;
    }
}

void Session::AutoLooperTake::cacheBacking(double sampleRate) try
{
    if (passes < 2) return;
    const auto span = static_cast<int>(std::llround(range.length() * sampleRate));
    if (span <= 0) return;
    auto mix = std::make_shared<AudioSource>();
    mix->rate = sampleRate;
    mix->samples.setSize(2, span);
    mix->samples.clear();
    auto* left = mix->samples.getWritePointer(0);
    auto* right = mix->samples.getWritePointer(1);
    for (const auto& clip : clips)
        if (clip.track < passes)
            Mixer::renderClip(clip, left, right, span, std::llround(range.start * sampleRate) + clip.track * int64_t(span),
                              sampleRate);
    backingMix = Clip {mix, range.start, 0, mix->duration(), 1, false, 0};
}
catch (const std::bad_alloc&)
{
    backingMix.reset();
}

juce::String Session::saveAutoLooperSettings(const juce::File& file, Track track, AutoLooperOptions options) const
{
    Session profile;
    profile.adoptProjectSave(readProjectSaveOrigin(file));
    {
        const std::scoped_lock guard(mutex);
        if (!looperOnly || !takes.empty()) return "Finish the current take first.";
        profile.projectRates = projectRates;
        profile.state.tracks.push_back(std::move(track));
        auto metadata = std::make_unique<juce::DynamicObject>();
        metadata->setProperty("type", looperSettingsType);
        metadata->setProperty("stopMetronome", options.stopMetronome);
        metadata->setProperty("countInPerformance", options.countInPerformance);
        metadata->setProperty("performanceCountInBars", options.performanceCountInBars);
        metadata->setProperty("alignFirstStrum", options.cleanup.alignStrum);
        metadata->setProperty("fitLoopTiming", options.cleanup.fitTiming);
        metadata->setProperty("smoothLoopJoin", options.cleanup.smoothJoin);
        profile.memo = juce::JSON::toString(juce::var(metadata.release()), true);
    }
    return profile.saveProject(file, false);
}

juce::String Session::loadAutoLooperSettings(const juce::File& file)
{
    if (!looperOnly || hasRecording()) return "Finish the current take first.";
    PreparedProject profile;
    if (auto error = prepareProject(file, profile); error.isNotEmpty()) return error;
    const auto metadata = juce::JSON::parse(profile.memo);
    if (metadata.getProperty("type", {}).toString() != looperSettingsType ||
        profile.arrangement.tracks.size() != 1 || !profile.arrangement.tracks.front().acceptsAudio() ||
        !profile.arrangement.clips.empty() || !profile.arrangement.midiClips.empty())
        return "This file is not an Auto Looper settings profile.";
    auto track = std::move(profile.arrangement.tracks.front());
    const auto workingRate = sampleRate();
    for (auto& slot : track.plugins)
    {
        juce::String error;
        slot.live = PluginRuntime::load(slot, workingRate, false, error);
    }
    if (!setTrackSettings(0, std::move(track))) return "Could not restore the Auto Looper settings.";
    setAutoLooperOptions({static_cast<bool>(metadata.getProperty("stopMetronome", false)),
                          static_cast<bool>(metadata.getProperty("countInPerformance", false)),
                         {static_cast<bool>(metadata.getProperty("alignFirstStrum", false)),
                          static_cast<bool>(metadata.getProperty("fitLoopTiming", false)),
                          static_cast<bool>(metadata.getProperty("smoothLoopJoin", false))},
                          juce::jlimit(0, 4, static_cast<int>(metadata.getProperty("performanceCountInBars", 0)))});
    return {};
}

juce::String Session::saveAutoLooper(const juce::File& file, int countIn, int passes) const
{
    return saveAutoLooper(file, countIn, passes, nullptr);
}

juce::String Session::saveAutoLooper(const juce::File& file, int countIn, int passes, std::pair<uint64_t, uint64_t>* revision) const
{
    Session package;
    {
        const std::scoped_lock lock(mutex);
        if (!looperOnly || !takes.empty() || autoLooperTake.clips.empty() || state.tracks.size() != 1)
            return "Stop the looper and record a take before saving.";
        package.projectRates = projectRates;
        package.state.bpm = state.bpm;
        package.state.signature = state.signature;
        package.state.range = autoLooperTake.range;
        package.state.tracks.push_back(state.tracks.front());
        for (const auto* name : {"Loop preview", "Performance preview", "Loop", "Performance"})
        {
            Track track;
            track.name = name;
            track.badge = autoLooperTake.badge;
            package.state.tracks.push_back(std::move(track));
        }
        std::array<bool, 2> hasDry {}, hasPreviewOnly {};
        for (auto clip : autoLooperTake.clips)
        {
            clip.start = std::max(0.0, clip.start - clip.track * autoLooperTake.range.length());
            if (clip.track < autoLooperTake.passes)
                clip.start += autoLooperTake.layerOffsets[static_cast<size_t>(clip.track)];
            clip.track = clip.track < autoLooperTake.passes ? 1 : 2;
            const auto bus = static_cast<size_t>(clip.track - 1);
            if (const auto dry = autoLooperTake.drySources.find(clip.source->id); dry != autoLooperTake.drySources.end())
            {
                hasDry[bus] = true;
                auto recording = clip;
                recording.track += 2;
                recording.name = clip.source->id.toString();
                recording.source = dry->second;
                package.state.clips.push_back(std::move(recording));
            }
            else
                hasPreviewOnly[bus] = true;
            package.state.clips.push_back(std::move(clip));
        }
        for (size_t bus = 0; bus < hasDry.size(); ++bus)
        {
            // Older loop layers may only have a preview. Play the complete bus when opened as a project.
            package.state.tracks[bus + 1].mix.muted = hasDry[bus] && !hasPreviewOnly[bus];
            package.state.tracks[bus + 3].mix.muted = hasDry[bus] && hasPreviewOnly[bus];
        }
        auto metadata = std::make_unique<juce::DynamicObject>();
        metadata->setProperty("type", looperAssetType);
        metadata->setProperty("version", 3);
        metadata->setProperty("layers", autoLooperTake.passes);
        metadata->setProperty("bars", autoLooperTake.bars);
        // Version 1 loop packages store the count-in in half-bar units.
        metadata->setProperty("countIn", juce::jlimit(0, 4, countIn) * 2);
        metadata->setProperty("passes", passes);
        metadata->setProperty("metronome", click);
        metadata->setProperty("clickSound", clickSettings.sound);
        metadata->setProperty("clickVolume", clickSettings.volume);
        metadata->setProperty("clickSeparateOutput", clickSettings.separateOutput);
        metadata->setProperty("loopGain", looperGains[0]);
        metadata->setProperty("performanceGain", looperGains[1]);
        if (revision != nullptr) *revision = {autoLooperRevision, looperSettingsRevision};
        metadata->setProperty("performanceOffset", autoLooperTake.performanceOffset);
        package.memo = juce::JSON::toString(juce::var(metadata.release()), true);
    }
    return package.saveProject(file, true, {}, nullptr, {}, ProjectSaveMode::portable);
}

juce::String Session::loadAutoLooper(const juce::File& file, int& countIn, int& passes)
{
    if (!looperOnly || hasRecording()) return "Finish the current take first.";
    PreparedProject package;
    if (auto error = prepareProject(file, package); error.isNotEmpty()) return error;
    const auto metadata = juce::JSON::parse(package.memo);
    const auto layers = static_cast<int>(metadata.getProperty("layers", -1));
    const auto bars = static_cast<int>(metadata.getProperty("bars", 0));
    const auto version = static_cast<int>(metadata.getProperty("version", 0));
    auto& project = package.arrangement;
    if (metadata.getProperty("type", {}).toString() != looperAssetType ||
        (version < 1 || version > 3) ||
        layers < 0 || layers > maxAutoLooperLayers || bars < 1 || bars > 64 || package.rates.working != package.rates.recording ||
        !project.range.valid() || project.range.start != 0 ||
        std::llround(project.range.length() * package.rates.working) <= 0 ||
        (version == 1 ? project.tracks.size() != project.clips.size() + 1 : project.tracks.size() != (version == 2 ? 3u : 5u)) ||
        project.clips.empty() || project.clips.size() < static_cast<size_t>(layers) ||
        (version == 1 && project.clips.size() > static_cast<size_t>(layers + 1)) || !project.tracks.front().acceptsAudio())
        return "This file is not a saved Auto Looper take.";
    std::stable_sort(project.clips.begin(), project.clips.end(), [](const Clip& a, const Clip& b) { return a.track < b.track; });
    const auto wetEnd = version == 3 ? std::find_if(project.clips.begin(), project.clips.end(),
        [](const Clip& clip) { return clip.track > 2; }) : project.clips.end();
    const auto wetCount = static_cast<size_t>(std::distance(project.clips.begin(), wetEnd));
    if (wetCount == 0 || wetCount < static_cast<size_t>(layers)) return "This file is not a saved Auto Looper take.";
    std::map<juce::String, const Clip*> dryClips;
    for (auto clip = wetEnd; clip != project.clips.end(); ++clip)
        if (clip->name.isEmpty() || !dryClips.emplace(clip->name, &*clip).second)
            return "This file is not a saved Auto Looper take.";
    AutoLooperTake take;
    take.range = project.range;
    take.passes = layers;
    take.bars = bars;
    take.badge = project.tracks.front().badge;
    take.hasLoop = layers != 0;
    take.hasPerformance = wetCount > static_cast<size_t>(layers);
    const auto span = take.range.length();
    take.performanceOffset = static_cast<double>(metadata.getProperty("performanceOffset", layers * span));
    if (!std::isfinite(take.performanceOffset) || take.performanceOffset < 0 || take.performanceOffset > maxTime)
        return "This file is not a saved Auto Looper take.";
    const auto barAlignedPerformance = std::round(take.performanceOffset / span) * span;
    if (std::abs(take.performanceOffset - barAlignedPerformance) > 0.5 / package.rates.working)
        return "This file is not a saved Auto Looper take.";
    take.performanceOffset = barAlignedPerformance;
    for (size_t i = 0; i < wetCount; ++i)
    {
        auto clip = std::move(project.clips[i]);
        const bool backing = i < static_cast<size_t>(layers);
        if (const auto dry = dryClips.find(clip.source->id.toString()); dry != dryClips.end())
        {
            const auto& recording = *dry->second;
            if (recording.track != clip.track + 2 || recording.start != clip.start ||
                recording.in != clip.in || recording.out != clip.out)
                return "This file is not a saved Auto Looper take.";
            take.drySources.emplace(clip.source->id, recording.source);
            dryClips.erase(dry);
        }
        if (backing)
        {
            const auto onset = version == 1 ? i * span : std::floor((clip.start + 0.5 / package.rates.working) / span) * span;
            take.layerOffsets.push_back(onset);
            if (version >= 2) clip.start = std::max(0.0, clip.start - onset);
        }
        if (clip.track != (version == 1 ? static_cast<int>(i) + 1 : backing ? 1 : 2) || (backing &&
            clip.end() > take.range.end + 0.5 / package.rates.working))
            return "This file is not a saved Auto Looper take.";
        if (!backing) take.performanceEnd = std::max(take.performanceEnd, clip.end());
        clip.track = backing ? static_cast<int>(i) : layers;
        clip.start += clip.track * take.range.length();
        take.clips.push_back(std::move(clip));
    }
    if (!dryClips.empty() || take.performanceEnd + take.performanceOffset > maxTime + 0.5 / package.rates.working)
        return "This file is not a saved Auto Looper take.";
    take.cacheBacking(package.rates.working);
    auto& signalTrack = project.tracks.front();
    if (signalTrack.inputDevice == "Auto Looper")
    {
        signalTrack.inputDevice.clear();
        if (signalTrack.name == "Audio 1" || signalTrack.name == "Track 1") signalTrack.name = "Auto Looper";
    }
    for (auto& slot : signalTrack.plugins)
    {
        auto installedSlot = slot;
        const auto xml = juce::parseXML(slot.description);
        juce::PluginDescription description;
        if (!xml || !description.loadFromXml(*xml) ||
            (!PluginRuntime::isStockEffect(description) && (!juce::File::isAbsolutePath(description.fileOrIdentifier) ||
             !PluginRuntime::isInstalledModule(juce::File(description.fileOrIdentifier)))))
            installedSlot.description.clear();
        juce::String error;
        slot.live = PluginRuntime::load(installedSlot, package.rates.working, false, error);
    }
    project.clips.clear();
    project.tracks.resize(1);
    project.range = {};
    package.memo.clear();
    if (auto error = installProject(std::move(package), false); error.isNotEmpty()) return error;
    const std::scoped_lock lock(mutex);
    autoLooperTake = std::move(take);
    originalAutoLooperTake.reset();
    autoLooperOpeningTake.reset();
    autoLooperEdits = {};
    ++autoLooperRevision;
    click = static_cast<bool>(metadata.getProperty("metronome", false));
    clickSettings.sound = juce::jlimit(0, static_cast<int>(ClickSettings::sounds.size()) - 1,
                                       static_cast<int>(metadata.getProperty("clickSound", 0)));
    clickSettings.volume = juce::jlimit(0, 100, static_cast<int>(metadata.getProperty("clickVolume", 100)));
    clickSettings.separateOutput = static_cast<bool>(metadata.getProperty("clickSeparateOutput", false));
    for (int bus = 0; bus < 2; ++bus)
    {
        const auto gain = static_cast<float>(metadata.getProperty(bus == 0 ? "loopGain" : "performanceGain", 1.0));
        looperGains[static_cast<size_t>(bus)] = std::isfinite(gain) ? juce::jlimit(0.0f, 2.0f, gain) : 1.0f;
    }
    const auto savedHalfBars = juce::jlimit(0, 8, static_cast<int>(metadata.getProperty("countIn", 2)));
    countIn = (savedHalfBars + 1) / 2;
    passes = juce::jlimit(1, maxAutoLoopPasses, static_cast<int>(metadata.getProperty("passes", 1)));
    return {};
}

bool Session::playAutoLooper()
{
    const std::scoped_lock lock(mutex);
    if (!takes.empty() || autoLooperTake.clips.empty()) return false;
    previewSource.reset();
    autoLooperPlaybackTime = 0;
    return true;
}

void Session::stopAutoLooperPlayback()
{
    const std::scoped_lock lock(mutex);
    autoLooperPlaybackTime = -1;
    looperBusPeaks = {};
}

std::pair<uint64_t, uint64_t> Session::autoLooperSaveRevision() const
{
    const std::scoped_lock lock(mutex);
    return {autoLooperRevision, looperSettingsRevision};
}

void Session::clearAutoLooper()
{
    const std::scoped_lock lock(mutex);
    autoLooperPlaybackTime = -1;
    looperBusPeaks = {};
    autoLooperTake = {};
    originalAutoLooperTake.reset();
    autoLooperOpeningTake.reset();
    autoLooperEdits = {};
    ++autoLooperRevision;
}

void Session::renderAutoLooperPlayback(float* const* outputs, int channels, int count)
{
    if (autoLooperPlaybackTime < 0) return;
    const auto start = std::llround(autoLooperPlaybackTime * rate);
    const auto position = renderStagedAutoLoop(outputs, channels, count, start, true);
    if (looperOnly && click)
    {
        if (autoLooperTake.hasLoop)
            renderLooperClick(outputs, channels, count, start, std::llround(autoLooperTake.range.length() * rate));
        else
            renderClick(outputs, channels, count, start, true);
    }
    autoLooperPlaybackTime = autoLooperTake.hasLoop || position < std::llround(autoLooperTake.performanceEnd * rate)
        ? position / rate : -1;
}

void Session::renderLooperClick(float* const* outputs, int channels, int count, int64_t position,
                               int64_t loopFrames, int offset) const
{
    // Use the same rounded frame boundary as the recorded loop.
    auto within = position % loopFrames;
    while (count > 0)
    {
        const auto frames = static_cast<int>(std::min<int64_t>(count, loopFrames - within));
        renderClick(outputs, channels, frames, within, true, offset);
        within = 0;
        offset += frames;
        count -= frames;
    }
}

int64_t Session::renderStagedAutoLoop(float* const* outputs, int channels, int count, int64_t position, bool performance)
{
    const auto& take = autoLooperTake;
    const auto first = std::llround(take.range.start * rate);
    const auto span = std::llround(take.range.length() * rate);
    const auto performanceEnd = std::llround(take.performanceEnd * rate);
    const auto& mix = state.master.mix;
    const auto gain = mix.muted ? 0.0f : mix.gain;
    const auto leftGain = gain * (1 - std::max(0.0f, mix.pan));
    const auto rightGain = gain * (1 + std::min(0.0f, mix.pan));
    MonitorDestinations destinations;
    const auto targetCount = monitorDestinations(destinations, channels);
    std::array<std::array<float, 512>, 2> left, right;
    for (int offset = 0; offset < count;)
    {
        const auto withinLoop = position % span;
        const auto size = static_cast<int>(std::min<int64_t>({count - offset, span - withinLoop, static_cast<int64_t>(left[0].size())}));
        for (int bus = 0; bus < 2; ++bus)
        {
            std::fill_n(left[bus].begin(), size, 0.0f);
            std::fill_n(right[bus].begin(), size, 0.0f);
        }
        for (const auto& clip : take.clips)
        {
            const auto backing = clip.track < take.passes;
            if (backing && take.backingMix) continue;
            const auto bus = backing ? 0 : 1;
            if (looperGains[bus] > 0 && (backing || (performance && position < performanceEnd)))
                Mixer::renderClip(clip, left[bus].data(), right[bus].data(), size,
                                  first + clip.track * span + (backing ? withinLoop : position), rate);
        }
        if (take.backingMix && looperGains[0] > 0)
            Mixer::renderClip(*take.backingMix, left[0].data(), right[0].data(), size, first + withinLoop, rate);
        for (int i = 0; i < size; ++i)
        {
            const auto loopLeft = left[0][i] * looperGains[0], loopRight = right[0][i] * looperGains[0];
            const auto performanceLeft = left[1][i] * looperGains[1], performanceRight = right[1][i] * looperGains[1];
            if (looperOnly)
            {
                looperBusPeaks[0] = std::max({looperBusPeaks[0], std::abs(loopLeft * leftGain), std::abs(loopRight * rightGain)});
                looperBusPeaks[1] = std::max({looperBusPeaks[1], std::abs(performanceLeft * leftGain), std::abs(performanceRight * rightGain)});
            }
            const auto l = loopLeft + performanceLeft;
            const auto r = loopRight + performanceRight;
            for (const auto& target : std::span(destinations).first(targetCount))
            {
                if (auto* out = outputs[target.channel])
                {
                    const auto sample = channels == 1 ? (l * target.left + r * target.right) * .5f : l * target.left;
                    out[offset + i] = std::clamp(out[offset + i] + sample, -1.0f, 1.0f);
                }
                if (channels > 1)
                    if (auto* out = outputs[target.channel + 1])
                        out[offset + i] = std::clamp(out[offset + i] + r * target.right, -1.0f, 1.0f);
            }
        }
        offset += size;
        position += size;
    }
    return position;
}

void Session::copyAutoLoopSamples(Take& take, int sampleOffset, int framesToRecord, bool printed,
                                  const float* const* resolved)
{
    const auto& track = state.tracks[static_cast<size_t>(take.route.track)];
    const auto alignedStart = take.start + std::llround(track.recordingOffset * rate);
    const auto firstSample = recordingFrame(static_cast<int>(captureStart - alignedStart));
    auto* capture = take.autoLoopCapture.get();
    const auto lastSample = firstSample + (capture ? static_cast<int>(capture->samples[0].size()) : 0);
    const auto from = std::max(firstSample, sampleOffset);
    const auto to = std::min(lastSample, sampleOffset + framesToRecord);
    const auto effect = printed ? InputEffect::none : track.recordedInputEffect();
    const auto& source = printed ? take.processed : take.samples;
    const auto samples = [&](int lane) { return resolved ? resolved[lane] : source[lane].data(); };
    for (auto index = finishedOverdubBuffers; index < looperOverdubs.size(); ++index)
    {
        auto& overdub = looperOverdubs[index];
        const auto start = recordingFrame(static_cast<int>(captureStart + overdub.start - alignedStart));
        const auto size = recordingFrame(static_cast<int>(captureStart + overdub.start +
            std::llround(captureRange.length() * rate) - alignedStart)) - start;
        const auto begin = std::max(start, sampleOffset);
        const auto end = std::min({start + size, sampleOffset + framesToRecord,
                                   start + static_cast<int>(overdub.samples[0].size())});
        if (start >= sampleOffset + framesToRecord) break;
        if (end <= begin) continue;
        for (int lane = 0; lane < 2; ++lane)
            std::copy_n(samples(lane) + (begin - sampleOffset), end - begin,
                        overdub.samples[lane].data() + (begin - start));
    }
    if (!capture || from >= to) return;
    for (int lane = 0; lane < (printed ? 2 : take.route.channels()); ++lane)
        for (auto sample = from; sample < to; ++sample)
        {
            const auto value = applyInputEffect(effect, samples(lane)[sample - sampleOffset]);
            capture->samples[lane][static_cast<size_t>(sample - firstSample)] =
                projectRates.recordingBits == 32 ? value : std::clamp(value, -1.0f, 1.0f);
        }
    // After the last write, the worker can read this buffer without holding the audio lock.
    capture->ready = to == lastSample;
}

void Session::renderAutoLoop(float* const* output, int channels, int count, int64_t start)
{
    const auto& master = state.master.mix;
    if (takes.empty()) return;
    const auto& take = takes.front();
    const auto* samples = take.autoLoopCapture ? &take.autoLoopCapture->samples : nullptr;
    if (!samples && looperOverdubs.empty()) return;
    const auto end = std::llround(captureRange.end * rate);
    const auto span = end - captureStart;
    const auto gain = master.muted ? 0.0f : looperGains[0] * master.gain;
    const auto gainLeft = gain * (1 - std::max(0.0f, master.pan));
    const auto gainRight = gain * (1 + std::min(0.0f, master.pan));
    const auto rightLane = take.route.stereo || looperOnly ? 1 : 0;
    std::array<size_t, maxAutoLoopPasses + 1> boundaries {};
    const auto initialPasses = continuingLooper ? 0 : autoLoopPasses;
    for (int pass = 1; pass <= initialPasses; ++pass)
        boundaries[static_cast<size_t>(pass)] = std::min((*samples)[0].size(),
            static_cast<size_t>(std::llround(pass * span * captureRate / rate)));
    const auto* cleanedLeft = liveAutoLooperMix ? liveAutoLooperMix->samples.getReadPointer(0) : nullptr;
    const auto* cleanedRight = liveAutoLooperMix ? liveAutoLooperMix->samples.getReadPointer(1) : nullptr;
    const auto mixFade = std::max(1, loopFrames(rate, 0.004));
    size_t audibleOverdubs = static_cast<size_t>(std::upper_bound(looperOverdubs.begin(), looperOverdubs.end(),
        start - captureStart - span, [](int64_t at, const AutoLooperOverdub& layer) { return at < layer.start; }) -
        looperOverdubs.begin());
    for (int i = 0; i < count; ++i)
    {
        const auto elapsed = start + i - captureStart;
        const auto playingPasses = static_cast<int>(std::min<int64_t>(initialPasses, elapsed / span));
        const auto within = static_cast<size_t>((elapsed + looperPhaseOffset) % span);
        const auto position = within * captureRate / rate;
        const auto fraction = static_cast<float>(position - std::floor(position));
        auto left = 0.0f, right = 0.0f;
        if (cleanedLeft && elapsed >= liveAutoLooperMixStart)
        {
            left = cleanedLeft[within];
            right = cleanedRight[within];
        }
        else
        {
            for (int pass = 0; pass < playingPasses; ++pass)
            {
                const auto base = boundaries[static_cast<size_t>(pass)];
                const auto last = boundaries[static_cast<size_t>(pass + 1)] - 1;
                const auto index = std::min(last, base + static_cast<size_t>(position));
                const auto next = std::min(index + 1, last);
                left += juce::jmap(fraction, (*samples)[0][index], (*samples)[0][next]);
                right += juce::jmap(fraction, (*samples)[rightLane][index], (*samples)[rightLane][next]);
            }
            if (cleanedLeft && elapsed >= liveAutoLooperMixStart - mixFade)
            {
                const auto transition = static_cast<float>(elapsed - liveAutoLooperMixStart + mixFade + 1) / mixFade;
                const auto weight = fadeAmplitude(FadeShape::smooth, transition);
                left = juce::jmap(weight, left, cleanedLeft[within]);
                right = juce::jmap(weight, right, cleanedRight[within]);
            }
        }
        while (audibleOverdubs < looperOverdubs.size() && elapsed >= looperOverdubs[audibleOverdubs].start + span)
            ++audibleOverdubs;
        if (audibleOverdubs != 0)
        {
            // Fold finished passes into the backing one frame at a time, with no callback allocation.
            auto& layers = overdubMix.layers[within];
            auto& mixed = overdubMix.samples;
            while (layers < audibleOverdubs)
            {
                auto& overdub = looperOverdubs[layers];
                const auto last = overdub.samples[0].size() - 1;
                const auto index = std::min(last, static_cast<size_t>(position));
                const auto next = std::min(index + 1, last);
                mixed[0][within] += juce::jmap(fraction, overdub.samples[0][index], overdub.samples[0][next]);
                mixed[1][within] += juce::jmap(fraction, overdub.samples[1][index], overdub.samples[1][next]);
                ++overdub.mixedFrames;
                ++layers;
            }
            left += mixed[0][within];
            right += mixed[1][within];
        }
        left *= gainLeft;
        right *= gainRight;
        if (looperOnly) looperBusPeaks[0] = std::max({looperBusPeaks[0], std::abs(left), std::abs(right)});
        if (channels > 0 && output[0])
            output[0][i] = std::clamp(output[0][i] + (channels == 1 ? (left + right) * 0.5f : left), -1.0f, 1.0f);
        if (channels > 1 && output[1]) output[1][i] = std::clamp(output[1][i] + right, -1.0f, 1.0f);
    }
}

void Session::scheduleLoopMidi(int64_t passFrames, int within, int pass, int count)
{
    for (const auto& take : takes)
    {
        if (!take.route.midi || take.events.empty())
            continue;
        for (int layer = 0; layer < pass; ++layer)
        {
            const auto at = static_cast<double>(layer * passFrames + within);
            const auto first = std::lower_bound(take.events.begin(), take.events.end(), at,
                [](const juce::MidiMessage& message, double time) { return message.getTimeStamp() < time; });
            for (auto message = first; message != take.events.end() && message->getTimeStamp() < at + count; ++message)
                mixer->enqueueMidi(take.route.track, *message, juce::roundToInt(message->getTimeStamp() - at));
        }
    }
}

void Session::readLoopLayers(std::span<std::array<const float*, 2>> sources, int count, int within,
                             int pass, int64_t passFrames, int available)
{
    const auto rateRatio = captureRate / rate;
    const auto capturedSamples = recordingFrame(available);
    for (auto& take : takes)
    {
        if (take.route.midi || !take.aligned || take.layersMerged.empty())
            continue;
        const auto index = static_cast<size_t>(take.route.track);
        const auto effect = state.tracks[index].recordedInputEffect();
        for (int i = 0; i < count; ++i)
        {
            const auto position = static_cast<size_t>(within + i);
            auto& merged = take.layersMerged[position];
            while (merged < pass)
            {
                const auto at = (captureStart + merged * passFrames + within + i - take.start) * rateRatio;
                if (at >= capturedSamples)
                    break;
                if (at >= 0)
                {
                    const auto a = static_cast<int>(at);
                    const auto b = std::min(a + 1, capturedSamples - 1);
                    for (int lane = 0; lane < take.route.channels(); ++lane)
                        take.layerSum[lane][position] += juce::jmap(static_cast<float>(at - a),
                            applyInputEffect(effect, take.samples[lane][a]), applyInputEffect(effect, take.samples[lane][b]));
                }
                ++merged;
            }
        }
        sources[index] = {take.layerSum[0].data() + within, take.layerSum[take.route.stereo ? 1 : 0].data() + within};
    }
}
