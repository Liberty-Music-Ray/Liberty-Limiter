#pragma once
// Linear-phase half-band oversampling, up to 8x (three cascaded 2x stages).
// Used around the coloration stage so its harmonics do not fold back as aliasing.
#include <vector>

#include "util.h"

namespace liberty { namespace lim { namespace dsp {

namespace detail {
constexpr int kHbTaps = 65, kHbCenter = 32;
struct HalfbandTable
{
    double odd[32]; // h[2m+1], m = 0..31
    HalfbandTable()
    {
        double sum = 0;
        for (int m = 0; m < 32; ++m)
        {
            const int j = 2 * m + 1;
            const double o = j - kHbCenter;
            odd[m] = 0.5 * sinc (o / 2.0) * kaiser (j, kHbTaps - 1, 9.0);
            sum += odd[m];
        }
        for (int m = 0; m < 32; ++m) odd[m] *= 0.5 / sum; // the odd taps must add up to exactly 1/2
    }
};
inline const HalfbandTable& hb() { static const HalfbandTable t; return t; }
} // namespace detail

class Oversampler
{
public:
    // Samples of delay added by one 2x, 4x or 8x round trip.
    static int latencyForStages (int stages)
    {
        int l = 0;
        for (int s = 0; s < stages; ++s) l += 32 >> s;
        return l;
    }

    void prepare (int maxBlock)
    {
        maxBlock_ = maxBlock;
        for (int i = 0; i < 2; ++i) buf_[i].assign ((size_t) maxBlock * 8 + 8, 0.0);
        work_.assign ((size_t) maxBlock * 8 + 128, 0.0);
        for (int s = 0; s < 3; ++s) { upHist_[s].assign (31, 0.0); downHist_[s].assign (64, 0.0); }
    }
    void setStages (int s)
    {
        s = std::max (0, std::min (3, s));
        if (s == stages_) return;
        stages_ = s;
        for (int i = 0; i < 3; ++i) { std::fill (upHist_[i].begin(), upHist_[i].end(), 0.0); std::fill (downHist_[i].begin(), downHist_[i].end(), 0.0); }
    }
    int stages() const { return stages_; }
    int factor() const { return 1 << stages_; }
    int latency() const { return latencyForStages (stages_); }

    // In-place. fn is called once per sample at the oversampled rate.
    template <class Fn>
    void process (double* x, int n, Fn&& fn)
    {
        if (stages_ == 0) { for (int i = 0; i < n; ++i) x[i] = fn (x[i]); return; }
        double* cur = x;
        int len = n, which = 0;
        for (int s = 0; s < stages_; ++s)
        {
            double* nxt = buf_[which].data();
            up (s, cur, len, nxt);
            cur = nxt; len *= 2; which ^= 1;
        }
        for (int i = 0; i < len; ++i) cur[i] = fn (cur[i]);
        for (int s = stages_ - 1; s >= 0; --s)
        {
            double* dst = (s == 0) ? x : buf_[which].data();
            down (s, cur, len, dst);
            cur = dst; len /= 2; which ^= 1;
        }
    }

private:
    void up (int s, const double* in, int n, double* out)
    {
        std::vector<double>& h = upHist_[s];
        double* w = work_.data();
        std::copy (h.begin(), h.end(), w);
        std::copy (in, in + n, w + 31);
        const double* t = detail::hb().odd;
        for (int k = 0; k < n; ++k)
        {
            const double* xk = w + 31 + k; // xk[-m] = x[k - m]
            out[2 * k] = xk[-16];
            double acc = 0;
            for (int m = 0; m < 32; ++m) acc += t[m] * xk[-m];
            out[2 * k + 1] = 2.0 * acc;
        }
        std::copy (w + n, w + n + 31, h.begin());
    }
    void down (int s, const double* in, int n2, double* out)
    {
        std::vector<double>& h = downHist_[s];
        double* w = work_.data();
        std::copy (h.begin(), h.end(), w);
        std::copy (in, in + n2, w + 64);
        const double* t = detail::hb().odd;
        const int n = n2 / 2;
        for (int k = 0; k < n; ++k)
        {
            const double* uk = w + 64 + 2 * k; // uk[-j] = u[2k - j]
            double acc = 0.5 * uk[-32];
            for (int m = 0; m < 32; ++m) acc += t[m] * uk[-(2 * m + 1)];
            out[k] = acc;
        }
        std::copy (w + n2, w + n2 + 64, h.begin());
    }

    int maxBlock_ = 0, stages_ = 0;
    std::vector<double> buf_[2], work_, upHist_[3], downHist_[3];
};

}}} // namespace liberty::lim::dsp
