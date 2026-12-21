#pragma once
// Liberty Limiter sound engine. Standard library only (no plugin SDK).
//
// Signal path:
//   input gain -> sidechain duck (full band, or chosen bands) -> optical squeeze (full band, or 4 bands)
//   -> coloration (oversampled) -> output gain (+ auto gain) -> true-peak ceiling
// Delta, key listen and bypass are listening tools that act on the very end of the chain.
#include <vector>

#include "../lim_params.h"
#include "../meters.h"
#include "ceiling.h"
#include "color.h"
#include "crossover.h"
#include "loudness.h"
#include "optical.h"
#include "oversampler.h"
#include "truepeak.h"

namespace liberty { namespace lim {

class Engine
{
public:
    static constexpr int kChunk = 512;

    void prepare (double sampleRate);          // allocates. Never call from the audio thread.
    void reset();
    void setSettings (const Settings& s);
    void setMeters (Meters* m) { meters_ = m; }
    // Samples between input and output (look-ahead plus oversampling).
    int latency() const { return ceil_.latency() + os_[0].latency() + lookSamples_; }
    static int latencyFor (double sampleRate, int oversampleIndex, int lookIndex = 0);
    // In place. keyL / keyR are the sidechain input (null when the host has not connected one).
    void process (float* l, float* r, int n, const float* keyL = nullptr, const float* keyR = nullptr);

private:
    void processChunk (float* l, float* r, int n, const float* keyL, const float* keyR);
    void applyDerived();

    double sr_ = 48000;
    bool prepared_ = false;
    Settings st_, applied_;
    bool haveApplied_ = false;
    Meters* meters_ = nullptr;

    // gain staging
    dsp::Smooth inGain_, outGain_, bypassMix_, autoMakeup_;
    // optical: [band][channel]; index 0 is the full-band path
    dsp::OpticalCell cell_[kBands][2];
    dsp::Biquad sideHp_[2];
    dsp::FourBand split_[2];
    // coloration
    dsp::Oversampler os_[2];
    dsp::ColorChannel color_[2];
    // sidechain duck
    dsp::Biquad keyHp_, keyLp_;
    double keyEnv_ = 0, duckRed_ = 0;
    int duckHold_ = 0, lookSamples_ = 0;
    std::vector<double> lookL_, lookR_;
    int lookPos_ = 0;
    std::vector<double> keyBuf_;
    // ceiling and meters
    dsp::Ceiling ceil_;
    dsp::KWeight kIn_[2], kPost_[2];
    double pIn_ = 0, pPost_ = 0, agK_ = 0.001;
    dsp::LoudnessMeter loud_;
    dsp::TruePeak tpOut_[2];
    double outTrueHold_ = 0, inPeakDecay_ = 0, outPeakDecay_ = 0;
    double histIn_ = 0, histOut_ = 0, histGr_ = 0;
    int histCount_ = 0, histEvery_ = 768;

    // dry path (latency-matched) for delta and bypass
    std::vector<double> dryL_, dryR_;
    int dryPos_ = 0;
    std::vector<double> bufL_, bufR_, dL_, dR_;
    double smoothedGrDb_ = 0;
    int lastStages_ = -1;
};

}} // namespace liberty::lim
