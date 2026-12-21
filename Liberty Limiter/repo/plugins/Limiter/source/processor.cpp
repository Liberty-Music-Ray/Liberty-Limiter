#include "processor.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace lim = liberty::lim;

namespace Liberty { namespace Lim {

namespace {
struct Event
{
    int32 offset;
    int index;
    double value;
};
constexpr int kMaxEvents = 1024;
} // namespace

LimProcessor::LimProcessor()
{
    setControllerClass (kControllerUID);
    settings = lim::defaultSettings();
    const auto& specs = lim::allSpecs();
    norm.resize (specs.size());
    for (size_t i = 0; i < specs.size(); ++i) norm[i] = lim::defaultNorm (specs[i]);
    meters = lim::SharedRegistry::instance().create();
    meters->oversampleIndex.store (settings.oversample);
}

LimProcessor::~LimProcessor()
{
    engine.setMeters (nullptr);
    meters.reset();
    lim::SharedRegistry::instance().purge();
}

tresult PLUGIN_API LimProcessor::initialize (FUnknown* context)
{
    tresult r = AudioEffect::initialize (context);
    if (r != kResultOk) return r;
    addAudioInput (STR16 ("Stereo In"), SpeakerArr::kStereo);
    addAudioInput (STR16 ("Sidechain"), SpeakerArr::kStereo, kAux, 0); // not active until the host connects it
    addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
    return kResultOk;
}

tresult PLUGIN_API LimProcessor::connect (IConnectionPoint* other)
{
    tresult r = AudioEffect::connect (other);
    sendInstanceMessage();
    return r;
}

void LimProcessor::sendInstanceMessage()
{
    if (!meters) return;
    if (IPtr<IMessage> msg = owned (allocateMessage()))
    {
        msg->setMessageID (kInstanceMessage);
        msg->getAttributes()->setInt ("Id", (int64) meters->id);
        sendMessage (msg);
    }
}

tresult PLUGIN_API LimProcessor::setBusArrangements (SpeakerArrangement* inputs, int32 numIns, SpeakerArrangement* outputs, int32 numOuts)
{
    if (numIns < 1 || numOuts != 1) return kResultFalse;
    if (inputs[0] != SpeakerArr::kStereo || outputs[0] != SpeakerArr::kStereo) return kResultFalse;
    if (numIns > 1 && inputs[1] != SpeakerArr::kStereo && inputs[1] != SpeakerArr::kMono && inputs[1] != SpeakerArr::kEmpty) return kResultFalse;
    return AudioEffect::setBusArrangements (inputs, numIns, outputs, numOuts);
}

tresult PLUGIN_API LimProcessor::canProcessSampleSize (int32 symbolicSampleSize)
{
    return symbolicSampleSize == kSample32 ? kResultTrue : kResultFalse;
}

tresult PLUGIN_API LimProcessor::setupProcessing (ProcessSetup& setup)
{
    sampleRate = setup.sampleRate;
    engine.prepare (sampleRate); // allocates, so it is done here and never in process()
    engine.setMeters (meters.get());
    engine.setSettings (settings);
    prepared = true;
    meters->sampleRate.store (sampleRate);
    meters->latencySamples.store (engine.latency());
    return AudioEffect::setupProcessing (setup);
}

tresult PLUGIN_API LimProcessor::setActive (TBool state)
{
    if (state && prepared)
    {
        engine.reset();
        engine.setSettings (settings);
    }
    return AudioEffect::setActive (state);
}

uint32 PLUGIN_API LimProcessor::getLatencySamples()
{
    return (uint32) lim::Engine::latencyFor (sampleRate, meters ? meters->oversampleIndex.load() : settings.oversample, meters ? meters->lookIndex.load() : settings.duckLook);
}

void LimProcessor::applyNormalised (int idx, double n)
{
    const auto& spec = lim::allSpecs()[(size_t) idx];
    norm[(size_t) idx] = lim::clamp01 (n);
    lim::applyPlain (settings, spec.id, lim::plainFromNorm (spec, n));
    if (spec.id == lim::pOversample) meters->oversampleIndex.store (settings.oversample);
    if (spec.id == lim::pDuckLook) meters->lookIndex.store (settings.duckLook);
}

tresult PLUGIN_API LimProcessor::process (ProcessData& data)
{
    // ---- parameter changes, kept with their sample positions --------------------------
    Event events[kMaxEvents];
    int nEvents = 0;
    bool changed = false;
    if (data.inputParameterChanges)
    {
        const int32 nq = data.inputParameterChanges->getParameterCount();
        for (int32 q = 0; q < nq; ++q)
        {
            IParamValueQueue* queue = data.inputParameterChanges->getParameterData (q);
            if (!queue) continue;
            const int idx = lim::indexOfId ((int) queue->getParameterId());
            if (idx < 0) continue;
            const int32 np = queue->getPointCount();
            for (int32 p = 0; p < np; ++p)
            {
                int32 off = 0;
                ParamValue v = 0;
                if (queue->getPoint (p, off, v) != kResultTrue) continue;
                if (nEvents < kMaxEvents)
                {
                    int k = nEvents++;
                    while (k > 0 && events[k - 1].offset > off) { events[k] = events[k - 1]; --k; }
                    events[k] = { off, idx, v };
                }
                else { applyNormalised (idx, v); changed = true; }
            }
        }
    }

    const int32 n = data.numSamples;
    if (n <= 0 || data.numInputs < 1 || data.numOutputs < 1)
    {
        for (int e = 0; e < nEvents; ++e) applyNormalised (events[e].index, events[e].value);
        if (nEvents || changed) engine.setSettings (settings);
        return kResultOk;
    }

    AudioBusBuffers& in = data.inputs[0];
    AudioBusBuffers& out = data.outputs[0];
    if (in.numChannels < 2 || out.numChannels < 2 || !in.channelBuffers32 || !out.channelBuffers32) return kResultOk;
    float* oL = out.channelBuffers32[0];
    float* oR = out.channelBuffers32[1];
    if (in.channelBuffers32[0] != oL) std::memcpy (oL, in.channelBuffers32[0], sizeof (float) * (size_t) n);
    if (in.channelBuffers32[1] != oR) std::memcpy (oR, in.channelBuffers32[1], sizeof (float) * (size_t) n);
    out.silenceFlags = 0;

    // sidechain input, when the host has connected one
    const float* scL = nullptr;
    const float* scR = nullptr;
    if (data.numInputs > 1 && data.inputs[1].numChannels > 0 && data.inputs[1].channelBuffers32)
    {
        scL = data.inputs[1].channelBuffers32[0];
        scR = data.inputs[1].numChannels > 1 ? data.inputs[1].channelBuffers32[1] : scL;
    }

    // ---- process in chunks between parameter events -----------------------------------
    int32 pos = 0;
    int e = 0;
    while (pos < n)
    {
        bool dirty = changed;
        changed = false;
        while (e < nEvents && events[e].offset <= pos)
        {
            applyNormalised (events[e].index, events[e].value);
            ++e;
            dirty = true;
        }
        int32 next = e < nEvents ? std::min<int32> (events[e].offset, n) : n;
        if (next <= pos) next = std::min<int32> (n, pos + 1);
        if (dirty) engine.setSettings (settings);
        engine.process (oL + pos, oR + pos, next - pos, scL ? scL + pos : nullptr, scR ? scR + pos : nullptr);
        pos = next;
    }
    return kResultOk;
}

tresult PLUGIN_API LimProcessor::setState (IBStream* state)
{
    if (!state) return kResultFalse;
    int32 magic = 0, version = 0, count = 0;
    if (state->read (&magic, sizeof (magic), nullptr) != kResultOk || magic != kStateMagic) return kResultFalse;
    if (state->read (&version, sizeof (version), nullptr) != kResultOk) return kResultFalse;
    if (state->read (&count, sizeof (count), nullptr) != kResultOk || count < 0 || count > 4096) return kResultFalse;
    for (int32 i = 0; i < count; ++i)
    {
        int32 id = 0;
        double v = 0;
        if (state->read (&id, sizeof (id), nullptr) != kResultOk) break;
        if (state->read (&v, sizeof (v), nullptr) != kResultOk) break;
        const int idx = lim::indexOfId (id);
        if (idx >= 0) applyNormalised (idx, v);
    }
    engine.setSettings (settings);
    return kResultOk;
}

tresult PLUGIN_API LimProcessor::getState (IBStream* state)
{
    if (!state) return kResultFalse;
    const int32 magic = kStateMagic, version = kStateVersion, count = (int32) norm.size();
    state->write ((void*) &magic, sizeof (magic), nullptr);
    state->write ((void*) &version, sizeof (version), nullptr);
    state->write ((void*) &count, sizeof (count), nullptr);
    const auto& specs = lim::allSpecs();
    for (size_t i = 0; i < specs.size(); ++i)
    {
        const int32 id = specs[i].id;
        const double v = norm[i];
        state->write ((void*) &id, sizeof (id), nullptr);
        state->write ((void*) &v, sizeof (v), nullptr);
    }
    return kResultOk;
}

}} // namespace Liberty::Lim
