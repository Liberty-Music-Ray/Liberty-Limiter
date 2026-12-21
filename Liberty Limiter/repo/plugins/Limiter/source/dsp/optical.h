#pragma once
// Optical-style gain reduction, modelled on the way an electro-luminescent panel and
// photocell behave (the idea behind the classic LA-2A):
//  - a soft-knee compressor curve decides how much reduction the signal asks for,
//  - the "cell" follows that request with a quick, level-dependent attack,
//  - release is program dependent: after a short squeeze the cell lets go in about
//    60 ms, but the longer and harder it was squeezed the slower it relaxes
//    (the cell has a memory that builds up while it is held down).
#include "util.h"

namespace liberty { namespace lim { namespace dsp {

struct OpticalParams
{
    double threshDb = -10, ratio = 3, kneeDb = 12;
    double attackMs = 10, releaseScale = 1;
};

class OpticalCell
{
public:
    void prepare (double sr) { sr_ = sr; memUp_ = 1.0 - std::exp (-1.0 / (1.2 * sr)); memDown_ = 1.0 - std::exp (-1.0 / (6.0 * sr)); reset(); }
    void reset() { gr_ = 0; mem_ = 0; }
    double gainReductionDb() const { return gr_; }

    // levelDb: detector level in dB. Returns gain reduction in dB (0 or positive).
    double process (double levelDb, const OpticalParams& p)
    {
        const double target = staticReduction (levelDb, p);
        if (target > gr_)
        {
            // Bigger demands are answered faster, like a cell that lights up harder.
            const double boost = 1.0 + std::min (3.0, (target - gr_) / 8.0);
            const double tc = std::max (0.0002, p.attackMs * 0.001 / boost);
            gr_ += (target - gr_) * (1.0 - std::exp (-1.0 / (tc * sr_)));
        }
        else
        {
            const double tc = std::max (0.005, p.releaseScale * (0.06 + 2.4 * mem_ * mem_));
            gr_ += (target - gr_) * (1.0 - std::exp (-1.0 / (tc * sr_)));
        }
        const double heat = std::min (1.0, gr_ / 10.0);
        mem_ += (heat - mem_) * (heat > mem_ ? memUp_ : memDown_);
        return gr_;
    }

    static double staticReduction (double levelDb, const OpticalParams& p)
    {
        const double over = levelDb - p.threshDb;
        const double slope = 1.0 - 1.0 / std::max (1.0, p.ratio);
        const double k = std::max (0.0, p.kneeDb);
        if (k < 1e-6) return over > 0 ? over * slope : 0.0;
        if (over <= -k * 0.5) return 0.0;
        if (over >= k * 0.5) return over * slope;
        const double t = over + k * 0.5;
        return slope * t * t / (2.0 * k);
    }

private:
    double sr_ = 48000, gr_ = 0, mem_ = 0, memUp_ = 0, memDown_ = 0;
};

}}} // namespace liberty::lim::dsp
