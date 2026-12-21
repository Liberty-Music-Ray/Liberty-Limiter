#pragma once

#include <memory>
#include <vector>

#include "dsp/engine.h"
#include "ids.h"
#include "lim_params.h"
#include "meters.h"

namespace Liberty { namespace Lim {

class LimProcessor : public Steinberg::Vst::AudioEffect
{
public:
    LimProcessor();
    ~LimProcessor() override;

    static Steinberg::FUnknown* createInstance (void*)
    {
        return static_cast<Steinberg::Vst::IAudioProcessor*> (new LimProcessor);
    }

    Steinberg::tresult PLUGIN_API initialize (Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API connect (Steinberg::Vst::IConnectionPoint* other) override;
    Steinberg::tresult PLUGIN_API setBusArrangements (Steinberg::Vst::SpeakerArrangement* inputs, Steinberg::int32 numIns,
                                                      Steinberg::Vst::SpeakerArrangement* outputs, Steinberg::int32 numOuts) override;
    Steinberg::tresult PLUGIN_API setupProcessing (Steinberg::Vst::ProcessSetup& setup) override;
    Steinberg::tresult PLUGIN_API setActive (Steinberg::TBool state) override;
    Steinberg::tresult PLUGIN_API canProcessSampleSize (Steinberg::int32 symbolicSampleSize) override;
    Steinberg::tresult PLUGIN_API process (Steinberg::Vst::ProcessData& data) override;
    Steinberg::tresult PLUGIN_API setState (Steinberg::IBStream* state) override;
    Steinberg::tresult PLUGIN_API getState (Steinberg::IBStream* state) override;
    Steinberg::uint32 PLUGIN_API getLatencySamples() override;

private:
    void applyNormalised (int specIndex, double normalised);
    void sendInstanceMessage();

    liberty::lim::Engine engine;
    liberty::lim::Settings settings;
    std::vector<double> norm;
    std::shared_ptr<liberty::lim::Meters> meters;
    double sampleRate = 48000.0;
    bool prepared = false;
};

}} // namespace Liberty::Lim
