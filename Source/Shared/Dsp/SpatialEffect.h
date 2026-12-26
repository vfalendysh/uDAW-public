#pragma once

#include "../Ui/EffectEditor.h"

namespace studio
{
class SpatialEffect : public ParameterEffect
{
public:
    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        const auto in = layout.getMainInputChannelSet();
        const auto out = layout.getMainOutputChannelSet();
        return (in == juce::AudioChannelSet::mono() &&
                (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())) ||
               (in == juce::AudioChannelSet::stereo() && out == in);
    }

protected:
    struct StereoBlock
    {
        StereoBlock(juce::AudioBuffer<float>& buffer, bool stereoInput)
            : left(buffer.getNumChannels() > 0 ? buffer.getWritePointer(0) : nullptr),
              right(buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr),
              readRight(right && stereoInput) {}

        std::array<float, 2> input(int i) const { return {left[i], readRight ? right[i] : left[i]}; }

        void output(int i, float l, float r) const
        {
            left[i] = right ? l : 0.5f * (l + r);
            if (right) right[i] = r;
        }

        float* left;
        float* right;
        bool readRight;
    };

    static float pole(double rate, float frequency)
    {
        return static_cast<float>(-std::expm1(-juce::MathConstants<double>::twoPi * std::min(rate * 0.45, static_cast<double>(frequency)) / rate));
    }

    static void setControl(juce::RangedAudioParameter& parameter, float value)
    {
        juce::ParameterAttachment attachment(parameter, [](float) {});
        attachment.setValueAsCompleteGesture(value);
    }

    static void pan(std::array<float, 2>& output, float sample, float position)
    {
        output[0] += sample * std::sqrt(0.5f * (1.0f - position));
        output[1] += sample * std::sqrt(0.5f * (1.0f + position));
    }

    static float readDelay(const std::vector<float>& line, size_t write, float distance)
    {
        const auto whole = static_cast<size_t>(distance);
        const auto size = line.size();
        const auto index = write >= whole ? write - whole : size - (whole - write);
        return std::lerp(line[index], line[index > 0 ? index - 1 : size - 1], distance - static_cast<float>(whole));
    }
};
}
