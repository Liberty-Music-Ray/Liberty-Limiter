#pragma once
// True-peak detection: the signal is interpolated 8x (257-tap windowed sinc). The ITU-R BS.1770
// minimum is 4x, which can miss up to half a dB at high frequencies. Accurate to about 0.05 dB
// for anything up to 0.45 x the sample rate (all real music); content right at the Nyquist
// frequency cannot be pinned down by any interpolator and can read up to about 0.45 dB low.
#include "util.h"

namespace liberty { namespace lim { namespace dsp {

namespace detail {
constexpr int kTpFactor = 8, kTpPer = 32, kTpLen = kTpFactor * kTpPer + 1; // 257 taps, centre tap at 128
struct TpTable
{
    double h[kTpLen];
    TpTable()
    {
        for (int n = 0; n < kTpLen; ++n) h[n] = (double) kTpFactor * sinc ((n - 128) / (double) kTpFactor) * kaiser (n, kTpLen - 1, 5.0);
        for (int p = 0; p < kTpFactor; ++p) // every phase must pass DC at unity
        {
            double s = 0;
            for (int m = 0; kTpFactor * m + p < kTpLen; ++m) s += h[kTpFactor * m + p];
            if (s > 0.5) for (int m = 0; kTpFactor * m + p < kTpLen; ++m) h[kTpFactor * m + p] /= s;
        }
    }
};
inline const TpTable& tp() { static const TpTable t; return t; }
} // namespace detail

class TruePeak
{
public:
    static constexpr int kDelay = 16; // samples: the result describes the signal this long ago
    void reset() { for (double& v : x_) v = 0; pos_ = 0; }
    // Feed one sample; returns the largest absolute value among the eight interpolated
    // points between the samples kDelay and kDelay-1 ago (the first one is the sample from kDelay ago).
    double process (double s)
    {
        pos_ = (pos_ + 63) & 63;
        x_[pos_] = s;
        const double* h = detail::tp().h;
        double peak = 0;
        for (int p = 0; p < detail::kTpFactor; ++p)
        {
            double acc = 0;
            for (int m = 0; detail::kTpFactor * m + p < detail::kTpLen; ++m) acc += h[detail::kTpFactor * m + p] * x_[(pos_ + m) & 63];
            peak = std::max (peak, std::fabs (acc));
        }
        return peak;
    }

private:
    double x_[64] = {};
    int pos_ = 0;
};

}}} // namespace liberty::lim::dsp
