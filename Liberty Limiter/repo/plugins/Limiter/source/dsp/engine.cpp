#include "engine.h"

#include <cstring>

namespace liberty { namespace lim {

using namespace dsp;

static int lookFor (double sampleRate, int lookIndex)
{
    return (int) std::lround (0.001 * sampleRate * std::max (0, std::min (2, lookIndex)));
}

int Engine::latencyFor (double sampleRate, int oversampleIndex, int lookIndex)
{
    const int n = std::max (16, (int) std::lround (1.5 * 0.001 * sampleRate));
    return (n + TruePeak::kDelay) + Oversampler::latencyForStages (std::max (0, std::min (3, oversampleIndex))) + lookFor (sampleRate, lookIndex);
}

void Engine::prepare (double sampleRate)
{
    sr_ = sampleRate;
    for (int b = 0; b < kBands; ++b) for (int c = 0; c < 2; ++c) cell_[b][c].prepare (sr_);
    for (int c = 0; c < 2; ++c) { os_[c].prepare (kChunk); color_[c].prepare (sr_ * 8.0); }
    ceil_.prepare (sr_, 1.5);
    kIn_[0].prepare (sr_); kIn_[1].prepare (sr_); kPost_[0].prepare (sr_); kPost_[1].prepare (sr_);
    loud_.prepare (sr_);
    inGain_.setTime (8, sr_); outGain_.setTime (8, sr_); bypassMix_.setTime (6, sr_); autoMakeup_.setTime (400, sr_);
    agK_ = 1.0 - std::exp (-1.0 / (1.5 * sr_));
    histEvery_ = std::max (1, (int) std::lround (0.016 * sr_));
    const size_t dryLen = 16384;
    dryL_.assign (dryLen, 0.0); dryR_.assign (dryLen, 0.0);
    bufL_.assign (kChunk, 0.0); bufR_.assign (kChunk, 0.0); dL_.assign (kChunk, 0.0); dR_.assign (kChunk, 0.0);
    keyBuf_.assign (kChunk, 0.0);
    lookL_.assign (1024, 0.0); lookR_.assign (1024, 0.0);
    prepared_ = true;
    haveApplied_ = false;
    applyDerived();
    reset();
}

void Engine::reset()
{
    for (int b = 0; b < kBands; ++b) for (int c = 0; c < 2; ++c) cell_[b][c].reset();
    for (int c = 0; c < 2; ++c) { sideHp_[c].reset(); split_[c].reset(); color_[c].reset(); tpOut_[c].reset(); kIn_[c].reset(); kPost_[c].reset(); }
    keyHp_.reset(); keyLp_.reset(); keyEnv_ = duckRed_ = 0; duckHold_ = 0; lookPos_ = 0;
    std::fill (lookL_.begin(), lookL_.end(), 0.0); std::fill (lookR_.begin(), lookR_.end(), 0.0);
    ceil_.reset();
    loud_.reset();
    std::fill (dryL_.begin(), dryL_.end(), 0.0); std::fill (dryR_.begin(), dryR_.end(), 0.0);
    pIn_ = pPost_ = 0; outTrueHold_ = 0; inPeakDecay_ = outPeakDecay_ = 0;
    histIn_ = histOut_ = histGr_ = 0; histCount_ = 0; smoothedGrDb_ = 0;
    inGain_.jump (dbToLin (st_.inputDb)); outGain_.jump (dbToLin (st_.outputDb));
    bypassMix_.jump (st_.bypass ? 1.0 : 0.0); autoMakeup_.jump (1.0);
    lastStages_ = -1;
}

void Engine::setSettings (const Settings& s)
{
    st_ = s;
    st_.xo[1] = std::max (st_.xo[1], st_.xo[0] * 1.25);
    st_.xo[2] = std::max (st_.xo[2], st_.xo[1] * 1.25);
    if (prepared_) applyDerived();
}

void Engine::applyDerived()
{
    inGain_.tgt = dbToLin (st_.inputDb);
    outGain_.tgt = dbToLin (st_.outputDb);
    bypassMix_.tgt = st_.bypass ? 1.0 : 0.0;
    ceil_.setCeilingDb (st_.ceilingDb);
    ceil_.setRelease (st_.ceilRelMs);
    const int stages = std::max (0, std::min (3, st_.oversample));
    if (stages != lastStages_)
    {
        for (int c = 0; c < 2; ++c) { os_[c].setStages (stages); color_[c].reset(); }
        lastStages_ = stages;
    }
    if (!haveApplied_ || st_.xo[0] != applied_.xo[0] || st_.xo[1] != applied_.xo[1] || st_.xo[2] != applied_.xo[2])
        for (int c = 0; c < 2; ++c) split_[c].set (sr_, st_.xo[0], st_.xo[1], st_.xo[2]);
    if (!haveApplied_ || st_.sideHpf != applied_.sideHpf)
        for (int c = 0; c < 2; ++c) sideHp_[c].setCoeffs (Biquad::highpass (sr_, st_.sideHpf));
    if (!haveApplied_ || st_.duckKeyHpf != applied_.duckKeyHpf) keyHp_.setCoeffs (Biquad::highpass (sr_, st_.duckKeyHpf));
    if (!haveApplied_ || st_.duckKeyLpf != applied_.duckKeyLpf) keyLp_.setCoeffs (Biquad::lowpass (sr_, std::min (st_.duckKeyLpf, sr_ * 0.45)));
    lookSamples_ = lookFor (sr_, st_.duckLook);
    const double rate = sr_ * (1 << stages);
    for (int c = 0; c < 2; ++c) color_[c].configure (st_.colorType, st_.colorAmt, 1.0, rate, c);
    applied_ = st_;
    haveApplied_ = true;
}

void Engine::process (float* l, float* r, int n, const float* keyL, const float* keyR)
{
    if (!prepared_) return;
    if (meters_)
    {
        if (meters_->resetPeak.exchange (false)) outTrueHold_ = 0;
        if (meters_->resetIntegrated.exchange (false)) loud_.resetIntegrated();
    }
    int pos = 0;
    while (pos < n)
    {
        const int len = std::min (kChunk, n - pos);
        processChunk (l + pos, r + pos, len, keyL ? keyL + pos : nullptr, keyR ? keyR + pos : (keyL ? keyL + pos : nullptr));
        pos += len;
    }
}

void Engine::processChunk (float* l, float* r, int n, const float* keyL, const float* keyR)
{
    const Settings& s = st_;
    const int latencyNow = latency();
    const int dryMask = (int) dryL_.size() - 1;

    // ---- dry copy, delayed to line up with the processed signal -------------------------
    for (int i = 0; i < n; ++i)
    {
        dryL_[(size_t) (dryPos_ & dryMask)] = l[i]; dryR_[(size_t) (dryPos_ & dryMask)] = r[i];
        const int rd = (dryPos_ - latencyNow) & dryMask;
        dL_[(size_t) i] = dryL_[(size_t) rd]; dR_[(size_t) i] = dryR_[(size_t) rd];
        ++dryPos_;
    }

    // ---- stage 1: optical squeeze ---------------------------------------------------------
    OpticalParams op;
    op.ratio = s.mode == 0 ? 3.0 : 10.0;
    op.kneeDb = s.kneeDb;
    op.attackMs = s.attackMs;
    op.releaseScale = s.releaseScale;
    auto threshFor = [] (double squeeze) { return 6.0 - 46.0 * clampd (squeeze, 0.0, 1.0); };
    const double link = clampd (s.link, 0.0, 1.0);
    double grMax = 0, bandMax[kBands] = { 0, 0, 0, 0 };

    // sidechain duck coefficients
    const double attMs = std::max (0.05, s.duckAttackMs), relMs = std::max (1.0, s.duckReleaseMs);
    const double aAtt = 1.0 - std::exp (-1.0 / (attMs * 0.001 * sr_)), aRel = 1.0 - std::exp (-1.0 / (relMs * 0.001 * sr_));
    const double keyRel = std::exp (-1.0 / (0.02 * sr_));
    const int holdSamples = (int) std::lround (s.duckHoldMs * 0.001 * sr_);
    const int lookMask = (int) lookL_.size() - 1;
    double duckMax = 0, keyMax = 0;
    bool duckBandOn[kBands];
    for (int b = 0; b < kBands; ++b) duckBandOn[b] = s.duckBand[b];

    for (int i = 0; i < n; ++i)
    {
        const double g = inGain_.next();
        const double rawL = l[i], rawR = r[i];
        const double xl0 = finite (rawL) ? rawL * g : 0.0, xr0 = finite (rawR) ? rawR * g : 0.0;

        // key signal: the sidechain input, or the main input
        double key = 0;
        if (s.duckSrc == 1) key = 0.5 * (xl0 + xr0);
        else if (keyL && keyR) { const double a = keyL[i], b = keyR[i]; key = 0.5 * ((finite (a) ? a : 0.0) + (finite (b) ? b : 0.0)); }
        key = keyLp_.process (keyHp_.process (key));
        keyBuf_[(size_t) i] = key;
        keyEnv_ = std::max (std::fabs (key), keyEnv_ * keyRel);
        const double keyDb = linToDb (keyEnv_);
        keyMax = std::max (keyMax, keyDb);
        const double target = s.duckOn ? s.duckDepthDb * clampd ((keyDb - s.duckThreshDb) / 6.0, 0.0, 1.0) : 0.0;
        if (target > duckRed_) { duckRed_ += (target - duckRed_) * aAtt; duckHold_ = holdSamples; }
        else if (duckHold_ > 0) --duckHold_;
        else duckRed_ += (target - duckRed_) * aRel;
        if (duckRed_ < 1e-6 && target == 0.0) duckRed_ = 0.0;
        duckMax = std::max (duckMax, duckRed_);
        const double dg = dbToLin (-duckRed_);

        // the audio waits a moment so the duck can start just before the key arrives
        lookL_[(size_t) (lookPos_ & lookMask)] = xl0; lookR_[(size_t) (lookPos_ & lookMask)] = xr0;
        const int rd = (lookPos_ - lookSamples_) & lookMask;
        const double xl = lookL_[(size_t) rd], xr = lookR_[(size_t) rd];
        ++lookPos_;

        double yl = 0, yr = 0;
        if (!s.mbOn)
        {
            const double dl0 = xl * dg, dr0 = xr * dg;
            // Loudness going into the squeeze stage, after Input and the duck (for auto gain). Auto gain only
            // makes up for what the squeeze and colour take away: turning Input up still makes the result louder,
            // and a duck stays a duck.
            { const double a = kIn_[0].process (dl0), b = kIn_[1].process (dr0); pIn_ += (a * a + b * b - pIn_) * agK_; }
            op.threshDb = threshFor (s.squeeze);
            const double dl = sideHp_[0].process (dl0), dr = sideHp_[1].process (dr0);
            const double gl = cell_[0][0].process (linToDb (std::fabs (dl)), op);
            const double gr = cell_[0][1].process (linToDb (std::fabs (dr)), op);
            const double mx = std::max (gl, gr);
            const double kl = link * mx + (1 - link) * gl, kr = link * mx + (1 - link) * gr;
            yl = dl0 * dbToLin (-kl); yr = dr0 * dbToLin (-kr);
            grMax = std::max (grMax, std::max (kl, kr));
        }
        else
        {
            double bl[4], br[4];
            split_[0].process (xl, bl);
            split_[1].process (xr, br);
            double sumL = 0, sumR = 0;
            for (int b = 0; b < kBands; ++b)
            {
                if (duckBandOn[b]) { bl[b] *= dg; br[b] *= dg; }
                sumL += bl[b]; sumR += br[b];
            }
            { const double a = kIn_[0].process (sumL), b = kIn_[1].process (sumR); pIn_ += (a * a + b * b - pIn_) * agK_; }
            for (int b = 0; b < kBands; ++b)
            {
                op.threshDb = threshFor (s.band[b].squeeze);
                const double gl = cell_[b][0].process (linToDb (std::fabs (bl[b])), op);
                const double gr = cell_[b][1].process (linToDb (std::fabs (br[b])), op);
                const double mx = std::max (gl, gr);
                const double kl = link * mx + (1 - link) * gl, kr = link * mx + (1 - link) * gr;
                yl += bl[b] * dbToLin (-kl);
                yr += br[b] * dbToLin (-kr);
                bandMax[b] = std::max (bandMax[b], std::max (kl, kr));
                grMax = std::max (grMax, std::max (kl, kr));
            }
        }
        bufL_[(size_t) i] = yl; bufR_[(size_t) i] = yr;
    }

    // ---- stage 2: coloration, oversampled ------------------------------------------------
    os_[0].process (bufL_.data(), n, [this] (double x) { return color_[0].process (x); });
    os_[1].process (bufR_.data(), n, [this] (double x) { return color_[1].process (x); });

    // ---- loudness after the processing, for auto gain ----------------------------------------
    for (int i = 0; i < n; ++i)
    {
        const double ka = kPost_[0].process (bufL_[(size_t) i]), kb = kPost_[1].process (bufR_[(size_t) i]);
        pPost_ += (ka * ka + kb * kb - pPost_) * agK_;
    }

    // ---- auto gain: bring the loudness back to what came in ------------------------------
    double makeupDb = 0;
    if (s.autoGain && pIn_ > 1e-10 && pPost_ > 1e-10) makeupDb = clampd (10.0 * std::log10 (pIn_ / pPost_), -24.0, 24.0);
    else if (s.autoGain) makeupDb = autoMakeup_.cur > 0 ? linToDb (autoMakeup_.cur) : 0.0;
    autoMakeup_.tgt = dbToLin (makeupDb);

    // ---- stage 4: output gain, ceiling, listening tools, meters -------------------------
    double blkInPeak = 0, blkOutPeak = 0, blkTp = outTrueHold_;
    for (int i = 0; i < n; ++i)
    {
        const double go = outGain_.next() * autoMakeup_.next();
        double wl, wr;
        ceil_.process (bufL_[(size_t) i] * go, bufR_[(size_t) i] * go, wl, wr);
        if (!finite (wl)) wl = 0;
        if (!finite (wr)) wr = 0;
        // loudness and true peak of what leaves the limiter
        loud_.process (wl, wr);
        blkTp = std::max (blkTp, std::max (tpOut_[0].process (wl), tpOut_[1].process (wr)));
        double ol = wl, orr = wr;
        if (s.delta) { ol = dL_[(size_t) i] - wl; orr = dR_[(size_t) i] - wr; }
        if (s.duckListen) { ol = orr = keyBuf_[(size_t) i]; }
        const double bp = bypassMix_.next();
        if (bp > 1e-6 && !s.duckListen) { ol = ol + bp * (dL_[(size_t) i] - ol); orr = orr + bp * (dR_[(size_t) i] - orr); }
        blkInPeak = std::max (blkInPeak, std::max (std::fabs ((double) l[i]), std::fabs ((double) r[i])));
        blkOutPeak = std::max (blkOutPeak, std::max (std::fabs (ol), std::fabs (orr)));
        if (meters_)
        {
            meters_->inRing.push ((float) (0.5 * ((double) l[i] + (double) r[i])));
            meters_->outRing.push ((float) (0.5 * (ol + orr)));
        }
        l[i] = (float) ol; r[i] = (float) orr;
    }
    outTrueHold_ = blkTp;

    // ---- meters -----------------------------------------------------------------------
    const double ceilGr = ceil_.grDb();
    const double totalGr = grMax + ceilGr;
    if (meters_)
    {
        const double blockSec = n / sr_;
        inPeakDecay_ = std::max (blkInPeak, inPeakDecay_ * std::exp (-blockSec / 0.4));
        outPeakDecay_ = std::max (blkOutPeak, outPeakDecay_ * std::exp (-blockSec / 0.4));
        meters_->inPeakDb.store ((float) linToDb (inPeakDecay_));
        meters_->outPeakDb.store ((float) linToDb (outPeakDecay_));
        meters_->outTruePeakDb.store ((float) linToDb (outTrueHold_));
        const double fall = std::exp (-blockSec / 0.25);
        smoothedGrDb_ = std::max (totalGr, smoothedGrDb_ * fall);
        meters_->grDb.store ((float) smoothedGrDb_);
        for (int b = 0; b < kBands; ++b) meters_->bandGrDb[b].store ((float) bandMax[b]);
        for (int b = 0; b < kBands; ++b) meters_->duckDb[b].store ((float) ((!s.mbOn || duckBandOn[b]) ? duckMax : 0.0));
        meters_->keyDb.store ((float) keyMax);
        meters_->lookIndex.store (s.duckLook);
        meters_->momentary.store ((float) loud_.momentary());
        meters_->shortTerm.store ((float) loud_.shortTerm());
        meters_->integrated.store ((float) loud_.integrated());
        meters_->autoGainDb.store ((float) (s.autoGain ? makeupDb : 0.0));
        meters_->sampleRate.store (sr_);
        meters_->latencySamples.store (latency());
        meters_->oversampleIndex.store (s.oversample);
        histIn_ = std::max (histIn_, blkInPeak); histOut_ = std::max (histOut_, blkOutPeak); histGr_ = std::max (histGr_, totalGr);
        histCount_ += n;
        if (histCount_ >= histEvery_)
        {
            meters_->pushHistory ((float) linToDb (histIn_), (float) linToDb (histOut_), (float) histGr_);
            histIn_ = histOut_ = histGr_ = 0; histCount_ = 0;
        }
    }
}

}} // namespace liberty::lim
