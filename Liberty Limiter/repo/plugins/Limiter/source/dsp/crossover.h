#pragma once
// Four-band Linkwitz-Riley splitter. The bands add back up to the original signal
// (flat magnitude, only a smooth phase shift), so bypassed bands are transparent.
#include "util.h"

namespace liberty { namespace lim { namespace dsp {

struct Split2
{
    LR4 lp, hp;
    void set (double fs, double f) { lp.setLowpass (fs, f); hp.setHighpass (fs, f); }
    void process (double x, double& lo, double& hi) { lo = lp.process (x); hi = hp.process (x); }
    void reset() { lp.reset(); hp.reset(); }
};

class FourBand
{
public:
    void set (double fs, double f1, double f2, double f3)
    {
        x1.set (fs, f1); x2.set (fs, f2); x3.set (fs, f3);
        ap2b0.set (fs, f2); ap3b0.set (fs, f3); ap3b1.set (fs, f3);
    }
    void reset() { x1.reset(); x2.reset(); x3.reset(); ap2b0.reset(); ap3b0.reset(); ap3b1.reset(); }
    void process (double x, double b[4])
    {
        double lo1, hi1, lo2, hi2, lo3, hi3, t, u;
        x1.process (x, lo1, hi1);
        x2.process (hi1, lo2, hi2);
        x3.process (hi2, lo3, hi3);
        // The lower bands pass through the later crossovers' all-pass response so all four line up in phase.
        ap2b0.process (lo1, t, u);
        const double a0 = t + u;
        ap3b0.process (a0, t, u);
        b[0] = t + u;
        ap3b1.process (lo2, t, u);
        b[1] = t + u;
        b[2] = lo3;
        b[3] = hi3;
    }

private:
    Split2 x1, x2, x3, ap2b0, ap3b0, ap3b1;
};

}}} // namespace liberty::lim::dsp
