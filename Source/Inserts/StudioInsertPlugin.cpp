#include "../Shared/Ui/PluginAbout.h"
#include <array>
#include <vector>

#if defined(UDAW_STUDIO_INSERT_INTERACTIVE_EQ)
 #include "InteractiveDynamicEq/InteractiveDynamicEq.h"
 using Processor = studio::InteractiveDynamicEq;
#elif defined(UDAW_STUDIO_INSERT_TRUE_PEAK)
 #include "TruePeakLimiter/TruePeakLimiter.h"
 using Processor = studio::TruePeakLimiter;
#elif defined(UDAW_STUDIO_INSERT_CURVE_SHAPER)
 #include "TempoCurveShaper/TempoCurveShaper.h"
 using Processor = studio::TempoCurveShaper;
#elif defined(UDAW_STUDIO_INSERT_PITCH_CORRECTION) || defined(UDAW_STUDIO_INSERT_PITCH_HARMONIZER)
 #include "Pitch/PitchCorrection.h"
 using Processor = studio::PitchCorrection;
#elif defined(UDAW_STUDIO_INSERT_VOICE_CHANGER) || defined(UDAW_STUDIO_INSERT_ROBOT_VOICE)
 #include "Voice/VoiceEffects.h"
 #if defined(UDAW_STUDIO_INSERT_VOICE_CHANGER)
  using Processor = studio::VoiceChanger;
 #else
  using Processor = studio::RobotVoice;
 #endif
#elif defined(UDAW_STUDIO_INSERT_BLOOM)
 #include "BloomReverb/BloomReverb.h"
 using Processor = studio::BloomReverb;
#elif defined(UDAW_STUDIO_INSERT_STEREO_DELAY)
 #include "StereoTempoDelay/CreativeEffects.h"
 using Processor = studio::CreativeEffect;
#elif defined(UDAW_STUDIO_INSERT_COUNTERPHRASE)
 #include "Counterphrase/Counterphrase.h"
 using Processor = studio::Counterphrase;
#elif defined(UDAW_STUDIO_INSERT_CABINET_IR)
 #include "CabinetIR/CabinetIR.h"
 using Processor = studio::CabinetIR;
#elif defined(UDAW_STUDIO_INSERT_TRANSIENT) || defined(UDAW_STUDIO_INSERT_MULTIBAND_DRIVE) || defined(UDAW_STUDIO_INSERT_RETRO_TEXTURE)
 #include "ProductionEffects/ProductionEffects.h"
 using Processor = studio::ProductionEffect;
#else
 #error A studio insert target must select a processor
#endif

namespace
{
class StudioInsert : public Processor
{
public:
    using Processor::Processor;

    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        const auto input = layout.getMainInputChannelSet();
        const auto output = layout.getMainOutputChannelSet();
        return (input == juce::AudioChannelSet::mono() &&
                (output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo())) ||
               (input == juce::AudioChannelSet::stereo() && output == input);
    }

    void prepareToPlay(double rate, int frames) override
    {
        monoWork.setSize(2, std::max(1, frames));
        Processor::prepareToPlay(rate, std::max(1, frames));
        dryDelay.assign(static_cast<size_t>(this->getLatencySamples()), {});
        dryHead = 0;
    }

    void reset() override
    {
        Processor::reset();
        std::fill(dryDelay.begin(), dryDelay.end(), Stereo{});
        dryHead = 0;
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        if (audio.getNumChannels() == 0 || monoWork.getNumSamples() == 0) return;
        if (!dryDelay.empty() && audio.getNumSamples() > 0) trackDry(audio, 0, audio.getNumSamples(), false);
        if (audio.getNumChannels() == 1)
        {
            for (int offset = 0; offset < audio.getNumSamples(); offset += monoWork.getNumSamples())
            {
                const auto frames = std::min(audio.getNumSamples() - offset, monoWork.getNumSamples());
                for (int channel = 0; channel < 2; ++channel)
                    monoWork.copyFrom(channel, 0, audio, 0, offset, frames);
                juce::AudioBuffer<float> stereo(monoWork.getArrayOfWritePointers(), 2, frames);
                Processor::processBlock(stereo, midi);
                audio.copyFrom(0, offset, stereo.getReadPointer(0), frames, 0.5f);
                audio.addFrom(0, offset, stereo, 1, 0, frames, 0.5f);
            }
            return;
        }
        if (getTotalNumInputChannels() == 1)
            audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
        Processor::processBlock(audio, midi);
    }

    void processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        if (dryDelay.empty())
        {
            Processor::processBlockBypassed(audio, midi);
            return;
        }
        if (audio.getNumChannels() == 0) return;

        // While the host hears latency-aligned dry input, continue processing
        // the same signal so that switching out of bypass retains DSP history.
        const auto rightInput = audio.getNumChannels() > 1 && this->getMainBusNumInputChannels() > 1 ? 1 : 0;
        for (int offset = 0; offset < audio.getNumSamples(); offset += monoWork.getNumSamples())
        {
            const auto frames = std::min(audio.getNumSamples() - offset, monoWork.getNumSamples());
            monoWork.copyFrom(0, 0, audio, 0, offset, frames);
            monoWork.copyFrom(1, 0, audio, rightInput, offset, frames);
            juce::AudioBuffer<float> stereo(monoWork.getArrayOfWritePointers(), 2, frames);
            Processor::processBlock(stereo, midi);
            trackDry(audio, offset, frames, true);
        }
    }

    double getTailLengthSeconds() const override
    {
        // Hosts may cache this value before the user loads an IR or chooses a reverb mode.
       #if defined(UDAW_STUDIO_INSERT_CABINET_IR)
        return studio::CabinetIR::maxSeconds;
       #elif defined(UDAW_STUDIO_INSERT_BLOOM)
        return 17.0;
       #elif defined(UDAW_STUDIO_INSERT_STEREO_DELAY)
        return this->tailAtTempo(30.0, 200.0);
       #else
        return Processor::getTailLengthSeconds();
       #endif
    }

private:
    using Stereo = std::array<float, 2>;

    void trackDry(juce::AudioBuffer<float>& audio, int offset, int frames, bool bypass)
    {
        auto* left = audio.getWritePointer(0, offset);
        auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1, offset) : nullptr;
        const bool stereo = right && this->getMainBusNumInputChannels() > 1;
        for (int i = 0; i < frames; ++i)
        {
            auto& slot = dryDelay[dryHead];
            const auto delayed = slot;
            slot = {left[i], stereo ? right[i] : left[i]};
            if (++dryHead == dryDelay.size()) dryHead = 0;
            if (bypass)
            {
                left[i] = delayed[0];
                if (right) right[i] = delayed[1];
            }
        }
    }

    juce::AudioBuffer<float> monoWork;
    std::vector<Stereo> dryDelay;
    size_t dryHead = 0;
};

using PackagedInsert = studio::ExternalPlugin<StudioInsert>;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
   #if defined(UDAW_STUDIO_INSERT_PITCH_HARMONIZER)
    return new PackagedInsert(true);
   #elif defined(UDAW_STUDIO_INSERT_STEREO_DELAY)
    return new PackagedInsert(studio::CreativeEffect::Kind::delay);
   #elif defined(UDAW_STUDIO_INSERT_TRANSIENT)
    return new PackagedInsert(studio::ProductionEffect::Kind::transient);
   #elif defined(UDAW_STUDIO_INSERT_MULTIBAND_DRIVE)
    return new PackagedInsert(studio::ProductionEffect::Kind::bands);
   #elif defined(UDAW_STUDIO_INSERT_RETRO_TEXTURE)
    return new PackagedInsert(studio::ProductionEffect::Kind::retro);
   #else
    return new PackagedInsert();
   #endif
}
