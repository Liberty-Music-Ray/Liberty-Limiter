#pragma once
// Harmonic coloration. Four flavours, all meant to be pushed: the amount goes from
// a whisper of warmth to heavy distortion, and Mix blends it back in parallel.
// Runs at the oversampled rate so the extra harmonics do not alias.
#include "util.h"

namespace liberty { namespace lim { namespace dsp {

enum ColorType { ctTube, ctTape, ctTransformer, ctFold, kNumColorTypes };

class ColorChannel
{
public:
    void reset() { lp_ = 0; tape_ = 0; }
    // rate: the sample rate this runs at (base rate times the oversampling factor).
    void configure (int type, double amount, double mix, double rate)
    {
        type_ = type;
        const double a = clampd (amount, 0.0, 1.0);
        drive_ = 1.0 + 19.0 * a;
        // Below about 5% the effect fades in, so the knob has no sudden step at its bottom.
        const double fade = clampd (a / 0.05, 0.0, 1.0);
        mix_ = clampd (mix, 0.0, 1.0) * fade * fade * (3 - 2 * fade);
        bias_ = 0.35 * std::min (1.0, 2.0 * a);
        tapeK_ = 1.0 - std::exp (-2 * kPi * (20000.0 - 12000.0 * a) / rate);
        lowK_ = 1.0 - std::exp (-2 * kPi * 160.0 / rate);
        lowDrive_ = 1.0 + 14.0 * a;
        norm_ = 1.0;
        if (type_ == ctTube) norm_ = 0.3 / std::max (1e-3, std::tanh (drive_ * 0.3 + bias_) - std::tanh (bias_));
        if (type_ == ctTape) norm_ = 0.3 / std::max (1e-3, std::tanh (drive_ * 0.3));
    }
    bool active() const { return mix_ > 1e-6; }

    double process (double x)
    {
        if (mix_ <= 1e-6) return x;
        double y = x;
        switch (type_)
        {
            case ctTube: y = (std::tanh (drive_ * x + bias_) - std::tanh (bias_)) * norm_; break;
            case ctTape:
            {
                const double s = std::tanh (drive_ * x) * norm_;
                tape_ += (s - tape_) * tapeK_;
                y = tape_;
                break;
            }
            case ctTransformer:
            {
                lp_ += (x - lp_) * lowK_;
                const double hi = x - lp_;
                const double lo = std::tanh (lowDrive_ * lp_) / lowDrive_;
                const double d2 = 1.0 + 0.2 * (drive_ - 1.0);
                y = std::tanh (d2 * (hi + lo)) / d2;
                break;
            }
            default: y = std::sin (0.5 * kPi * drive_ * x) * (2.0 / kPi); break; // wave folder
        }
        return x + mix_ * (y - x);
    }

private:
    int type_ = ctTube;
    double drive_ = 1, mix_ = 0, bias_ = 0, tapeK_ = 0.5, lowK_ = 0.01, lowDrive_ = 1, norm_ = 1;
    double lp_ = 0, tape_ = 0;
};

}}} // namespace liberty::lim::dsp
