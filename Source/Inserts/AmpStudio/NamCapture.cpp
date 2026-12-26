#include "NamCapture.h"
#include <NAM/get_dsp.h>
#include <numbers>

namespace studio
{
struct NamCapture::Network
{
    std::unique_ptr<nam::DSP> model;
    double rate = 48000;
};

class NamCapture::Resampler
{
public:
    Resampler(double from, double to)
        : step(from / to), half(static_cast<int>(std::ceil(reach * std::max(1.0, step)))),
          history(static_cast<size_t>(2 * half + 1)), kernel(static_cast<size_t>(half * resolution + 2))
    {
        const auto cutoff = 0.95 * std::min(1.0, 1.0 / step);
        for (size_t i = 0; i < kernel.size(); ++i)
        {
            const auto x = static_cast<double>(i) / resolution;
            const auto t = x / half;
            const auto window = t >= 1 ? 0.0 : 0.42 + 0.5 * std::cos(std::numbers::pi * t) + 0.08 * std::cos(2 * std::numbers::pi * t);
            const auto phase = std::numbers::pi * cutoff * x;
            kernel[i] = static_cast<float>(cutoff * window * (phase == 0 ? 1.0 : std::sin(phase) / phase));
        }
    }

    int delay() const { return half; }

    template <typename Emit>
    void push(float sample, Emit&& emit)
    {
        cursor = cursor + 1 == history.size() ? 0 : cursor + 1;
        history[cursor] = sample;
        // next counts input samples from the newest one back to the next output.
        for (; next <= 0; next += step)
        {
            float sum = 0;
            const auto centre = half - next;
            for (size_t age = 0, at = cursor; age < history.size(); ++age, at = at == 0 ? history.size() - 1 : at - 1)
            {
                const auto distance = std::abs(static_cast<double>(age) - centre) * resolution;
                const auto index = static_cast<size_t>(distance);
                if (index + 1 < kernel.size())
                    sum += history[at] * std::lerp(kernel[index], kernel[index + 1], static_cast<float>(distance - static_cast<double>(index)));
            }
            emit(sum);
        }
        next -= 1;
    }

private:
    static constexpr int reach = 16, resolution = 256;
    double step, next = 0;
    int half;
    std::vector<float> history, kernel;
    size_t cursor = 0;
};

NamCapture::NamCapture(std::unique_ptr<Network> loaded) : network(std::move(loaded)) {}
NamCapture::~NamCapture() = default;

std::unique_ptr<NamCapture> NamCapture::create(const juce::String& json, juce::String& error)
{
    error = "Choose a supported mono NAM capture.";
    try
    {
        const auto document = nlohmann::json::parse(json.toStdString());
        if (!document.is_object()) return {};
        auto network = std::make_unique<Network>();
        network->model = nam::get_dsp(document, nam::DspLoadOptions{false});
        if (!network->model || network->model->NumInputChannels() != 1 || network->model->NumOutputChannels() != 1) return {};
        if (const auto rate = network->model->GetExpectedSampleRate(); rate > 0) network->rate = rate;
        if (!std::isfinite(network->rate) || network->rate < 8000 || network->rate > 384000) return {};
        std::unique_ptr<NamCapture> result(new NamCapture(std::move(network)));
        if (result->network->model->HasLoudness())
            result->gain = juce::Decibels::decibelsToGain(static_cast<float>(std::clamp(-18.0 - result->network->model->GetLoudness(), -40.0, 40.0)));
        error.clear();
        return result;
    }
    catch (const std::exception&)
    {
        return {};
    }
}

void NamCapture::prepare(double sampleRate, int maximumFrames)
{
    capacity = std::max(1, maximumFrames);
    const auto matched = std::abs(network->rate - sampleRate) < 0.5;
    const auto ratio = sampleRate / network->rate;
    const auto frames = matched ? capacity : static_cast<int>(std::ceil(capacity / ratio)) + 2;
    modelInput.assign(static_cast<size_t>(frames), 0.0f);
    modelOutput.assign(static_cast<size_t>(frames), 0.0f);
    toModel.reset();
    toHost.reset();
    queued = 0;
    delay = 0;
    if (!matched)
    {
        toModel = std::make_unique<Resampler>(sampleRate, network->rate);
        toHost = std::make_unique<Resampler>(network->rate, sampleRate);
        const auto margin = static_cast<int>(std::ceil(ratio)) + 2;
        queue.assign(static_cast<size_t>(capacity + 4 * margin + 8), 0.0f);
        queued = static_cast<size_t>(margin);
        delay = margin + juce::roundToInt(toModel->delay() + toHost->delay() * ratio);
    }
    network->model->SetPrewarmOnReset(true);
    network->model->Reset(network->rate, frames);
}

void NamCapture::process(float* samples, int frames)
{
    if (frames > capacity || frames <= 0) return;
    const auto run = [this](size_t count) {
        auto* input = modelInput.data();
        auto* output = modelOutput.data();
        if (count > 0) network->model->process(&input, &output, static_cast<int>(count));
        for (size_t i = 0; i < count; ++i)
            output[i] = std::isfinite(output[i]) ? std::clamp(output[i] * gain, -8.0f, 8.0f) : 0.0f;
    };
    if (!toModel)
    {
        std::copy_n(samples, frames, modelInput.begin());
        run(static_cast<size_t>(frames));
        std::copy_n(modelOutput.begin(), frames, samples);
        return;
    }
    size_t count = 0;
    for (int i = 0; i < frames; ++i)
        toModel->push(samples[i], [&](float value) { if (count < modelInput.size()) modelInput[count++] = value; });
    run(count);
    for (size_t i = 0; i < count; ++i)
        toHost->push(modelOutput[i], [&](float value) { if (queued < queue.size()) queue[queued++] = value; });
    const auto ready = std::min(queued, static_cast<size_t>(frames));
    std::copy_n(queue.begin(), ready, samples);
    std::fill(samples + ready, samples + frames, 0.0f);
    std::copy(queue.begin() + static_cast<ptrdiff_t>(ready), queue.begin() + static_cast<ptrdiff_t>(queued), queue.begin());
    queued -= ready;
}
}
