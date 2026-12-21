#pragma once
// Loudness measurement after ITU-R BS.1770 / EBU R128: K-weighting, momentary (400 ms),
// short-term (3 s) and integrated (gated) loudness, in LUFS.
#include <vector>

#include "util.h"

namespace liberty { namespace lim { namespace dsp {

struct KWeight
{
    Biquad shelf, rlb;
    void prepare (double fs)
    {
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan (kPi * f0 / fs), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            shelf.b0 = (Vh + Vb * K / Q + K * K) / a0; shelf.b1 = 2.0 * (K * K - Vh) / a0; shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
            shelf.a1 = 2.0 * (K * K - 1.0) / a0; shelf.a2 = (1.0 - K / Q + K * K) / a0;
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan (kPi * f0 / fs);
            const double a0 = 1.0 + K / Q + K * K;
            rlb.b0 = 1.0; rlb.b1 = -2.0; rlb.b2 = 1.0;
            rlb.a1 = 2.0 * (K * K - 1.0) / a0; rlb.a2 = (1.0 - K / Q + K * K) / a0;
        }
        reset();
    }
    void reset() { shelf.reset(); rlb.reset(); }
    double process (double x) { return rlb.process (shelf.process (x)); }
};

class LoudnessMeter
{
public:
    static constexpr double kFloor = -120.0;

    void prepare (double sr)
    {
        blockLen_ = std::max (1, (int) std::lround (0.1 * sr));
        kl_.prepare (sr); kr_.prepare (sr);
        reset();
        resetIntegrated();
    }
    void reset()
    {
        kl_.reset(); kr_.reset();
        acc_ = 0; cnt_ = 0; nBlocks_ = 0; head_ = 0;
        for (double& v : ring_) v = 0;
        momentary_ = shortTerm_ = kFloor;
    }
    void resetIntegrated()
    {
        std::fill (binCount_, binCount_ + kBins, 0.0);
        std::fill (binEnergy_, binEnergy_ + kBins, 0.0);
        integrated_ = kFloor;
    }

    void process (double l, double r)
    {
        const double a = kl_.process (l), b = kr_.process (r);
        acc_ += a * a + b * b;
        if (++cnt_ >= blockLen_) finishBlock();
    }
    double momentary() const { return momentary_; }
    double shortTerm() const { return shortTerm_; }
    double integrated() const { return integrated_; }

private:
    static constexpr int kBins = 900; // 0.1 LU steps from -70 to +20
    static double toLufs (double e) { return e > 1e-12 ? -0.691 + 10.0 * std::log10 (e) : kFloor; }

    void finishBlock()
    {
        ring_[head_] = acc_ / cnt_;
        head_ = (head_ + 1) % 30;
        acc_ = 0; cnt_ = 0;
        if (nBlocks_ < 1000000) ++nBlocks_;
        auto meanOf = [&] (int count)
        {
            double s = 0;
            for (int i = 0; i < count; ++i) s += ring_[(head_ + 30 - 1 - i) % 30];
            return s / count;
        };
        momentary_ = nBlocks_ >= 4 ? toLufs (meanOf (4)) : toLufs (meanOf (std::max (1, nBlocks_)));
        shortTerm_ = toLufs (meanOf (std::min (30, std::max (1, nBlocks_))));
        if (nBlocks_ >= 4)
        {
            const double e = meanOf (4), l = toLufs (e);
            if (l > -70.0)
            {
                const int bin = std::min (kBins - 1, (int) ((l + 70.0) * 10.0));
                binCount_[bin] += 1; binEnergy_[bin] += e;
            }
            updateIntegrated();
        }
    }
    void updateIntegrated()
    {
        double n = 0, e = 0;
        for (int i = 0; i < kBins; ++i) { n += binCount_[i]; e += binEnergy_[i]; }
        if (n < 1) { integrated_ = kFloor; return; }
        const double gate = toLufs (e / n) - 10.0;
        double n2 = 0, e2 = 0;
        for (int i = 0; i < kBins; ++i)
            if (-70.0 + i * 0.1 >= gate) { n2 += binCount_[i]; e2 += binEnergy_[i]; }
        integrated_ = n2 >= 1 ? toLufs (e2 / n2) : kFloor;
    }

    KWeight kl_, kr_;
    int blockLen_ = 4800, cnt_ = 0, nBlocks_ = 0, head_ = 0;
    double acc_ = 0, ring_[30] = {}, momentary_ = kFloor, shortTerm_ = kFloor, integrated_ = kFloor;
    double binCount_[kBins] = {}, binEnergy_[kBins] = {};
};

}}} // namespace liberty::lim::dsp
