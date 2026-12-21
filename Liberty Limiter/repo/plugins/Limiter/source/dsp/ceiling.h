#pragma once
// True-peak brickwall ceiling with look-ahead. Nothing leaves this stage above the ceiling
// (measured as true peak, including peaks between samples).
//
// How it works: the incoming audio waits in a delay line while the true-peak detector looks
// at it a little ahead. For every sample the needed gain is worked out, the lowest value in
// the look-ahead window is held, and a moving average turns that into a smooth ramp that
// reaches the needed gain exactly when the peak arrives. A separate release then lets the gain
// come back up slowly (it can only ever follow the ramp down, never above it).
#include <vector>

#include "truepeak.h"
#include "util.h"

namespace liberty { namespace lim { namespace dsp {

class Ceiling
{
public:
    void prepare (double sr, double lookaheadMs = 1.5)
    {
        sr_ = sr;
        n_ = std::max (16, (int) std::lround (lookaheadMs * 0.001 * sr));
        delay_ = n_ + TruePeak::kDelay;
        minLen_ = n_ + 1 + kSpread;
        avgLen_ = n_ + 1;
        dl_.assign ((size_t) delay_ + 1, 0.0); dr_.assign ((size_t) delay_ + 1, 0.0);
        minIdx_.assign ((size_t) minLen_ + 2, 0); minVal_.assign ((size_t) minLen_ + 2, 1.0);
        avgBuf_.assign ((size_t) avgLen_, 1.0);
        setRelease (80);
        reset();
    }
    // The gain around a peak is held down this many samples to either side, so the ramp is flat
    // across the whole span that interpolation looks at (otherwise gain changes smear into overshoots).
    static constexpr int kSpread = 16;
    int latency() const { return delay_; }
    void reset()
    {
        std::fill (dl_.begin(), dl_.end(), 0.0); std::fill (dr_.begin(), dr_.end(), 0.0);
        std::fill (avgBuf_.begin(), avgBuf_.end(), 1.0);
        tpL_.reset(); tpR_.reset();
        wr_ = 0; avgPos_ = 0; avgSum_ = (double) avgLen_; t_ = 0; head_ = tail_ = 0; rel_ = 1.0; grDb_ = 0;
        for (auto& v : minVal_) v = 1.0;
    }
    void setCeilingDb (double db) { ceil_ = dbToLin (db) * 0.9886; } // 0.1 dB of safety
    void setRelease (double ms) { relK_ = 1.0 - std::exp (-1.0 / std::max (1.0, ms * 0.001 * sr_)); }
    double grDb() const { return grDb_; }

    void process (double inL, double inR, double& outL, double& outR)
    {
        // delay line
        dl_[(size_t) wr_] = inL; dr_[(size_t) wr_] = inR;
        const int rd = (wr_ + 1) % (delay_ + 1);
        const double dL = dl_[(size_t) rd], dR = dr_[(size_t) rd];
        wr_ = (wr_ + 1) % (delay_ + 1);

        // needed gain for the signal kDelay samples ago (the detector's own delay)
        const double pk = std::max (tpL_.process (inL), tpR_.process (inR));
        const double req = pk > ceil_ ? ceil_ / pk : 1.0;

        // lowest requirement within the last minLen_ values (monotonic queue)
        const int cap = minLen_ + 2;
        while (head_ != tail_ && minVal_[(size_t) ((tail_ + cap - 1) % cap)] >= req) tail_ = (tail_ + cap - 1) % cap;
        minIdx_[(size_t) tail_] = t_; minVal_[(size_t) tail_] = req; tail_ = (tail_ + 1) % cap;
        while (minIdx_[(size_t) head_] <= t_ - minLen_) head_ = (head_ + 1) % cap;
        const double gmin = minVal_[(size_t) head_];
        ++t_;

        // moving average of that (a ramp that arrives just in time)
        avgSum_ += gmin - avgBuf_[(size_t) avgPos_];
        avgBuf_[(size_t) avgPos_] = gmin;
        avgPos_ = (avgPos_ + 1) % avgLen_;
        if ((t_ & 4095) == 0) { double s = 0; for (double v : avgBuf_) s += v; avgSum_ = s; }
        const double gatt = std::min (1.0, avgSum_ / avgLen_);

        // release: follow the ramp down at once, come back up slowly
        if (gatt < rel_) rel_ = gatt; else rel_ += (gatt - rel_) * relK_;
        outL = dL * rel_; outR = dR * rel_;
        grDb_ = -linToDb (rel_);
    }

private:
    double sr_ = 48000, ceil_ = 1, relK_ = 0.001, rel_ = 1, avgSum_ = 0, grDb_ = 0;
    int n_ = 72, delay_ = 78, minLen_ = 74, avgLen_ = 73, wr_ = 0, avgPos_ = 0, head_ = 0, tail_ = 0;
    long long t_ = 0;
    std::vector<double> dl_, dr_, avgBuf_, minVal_;
    std::vector<long long> minIdx_;
    TruePeak tpL_, tpR_;
};

}}} // namespace liberty::lim::dsp
