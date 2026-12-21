#pragma once
// Coloration. Six flavours, all meant to be pushed. Tube, Tape, Transformer and Fold are
// harmonic distortion. Crystalize adds a drifting metallic shimmer to the highs. Ripple
// spreads the bass harmonics wide in stereo while the sub stays mono.
// Mix blends the effect back in parallel. Runs at the oversampled rate so the extra
// harmonics do not alias.
#include <algorithm>
#include <vector>

#include "util.h"

namespace liberty { namespace lim { namespace dsp {

enum ColorType { ctTube, ctTape, ctTransformer, ctFold, ctCrystal, ctRipple, kNumColorTypes };

class ColorChannel
{
public:
    // Allocates the short delay lines used by Crystalize and Ripple. Not for the audio thread.
    // maxRate: the highest rate configure() will ever be given (base rate times 8).
    void prepare (double maxRate)
    {
        size_t n = 64;
        while ((double) n < 0.008 * maxRate + 8) n <<= 1;
        dly_.assign (n, 0.0); comb_.assign (n, 0.0);
        mask_ = n - 1;
        reset();
    }
    void reset()
    {
        lp_ = 0; tape_ = 0;
        l1_ = l2_ = m1_ = m2_ = g1_ = g2_ = subLp1_ = subLp2_ = 0; ph_ = lfo_ = 0; combOut_ = 0;
        std::fill (dly_.begin(), dly_.end(), 0.0); std::fill (comb_.begin(), comb_.end(), 0.0);
        bandHp1_.reset(); bandHp2_.reset(); harmHp1_.reset(); harmHp2_.reset();
        pos_ = 0; rip1_ = rip2_ = (side_ == 0 ? 0.0 : kPi);
    }
    // rate: the sample rate this runs at (base rate times the oversampling factor).
    // channel: 0 = left, 1 = right (Crystalize and Ripple make the two sides differ).
    void configure (int type, double amount, double mix, double rate, int channel = 0)
    {
        if (channel != side_) { side_ = channel; rip1_ = rip2_ = (side_ == 0 ? 0.0 : kPi); }
        type_ = type;
        rate_ = rate;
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

        // Crystalize: highs above about 2.5 kHz get ring-modulated by a slowly drifting carrier and
        // run through a short resonating delay. That gives inharmonic, bell-like sidebands.
        hiK_ = 1.0 - std::exp (-2 * kPi * 2500.0 / rate);
        crysGain_ = 0.35 + 1.65 * a;
        crysFb_ = 0.30 + 0.45 * a;
        combLen_ = std::max (2.0, (side_ == 0 ? 0.00043 : 0.00047) * rate);
        carrier_ = 3300.0 * (side_ == 0 ? 1.0 : 1.017);
        carrierInc_ = 2 * kPi / rate;
        lfoInc_ = 2 * kPi * 0.33 / rate;

        // Ripple: the sub (below about 100 Hz) is left alone. Its upper harmonics are generated and
        // added to the 130 to 1400 Hz range, which is then pushed through a slowly moving delay that
        // runs opposite on the two sides, so the bass seems to roll around the room.
        subK_ = 1.0 - std::exp (-2 * kPi * 110.0 / rate);
        bandHp1_.setCoeffs (Biquad::highpass (rate, 130.0)); bandHp2_.setCoeffs (Biquad::highpass (rate, 130.0));
        harmHp1_.setCoeffs (Biquad::highpass (rate, 130.0)); harmHp2_.setCoeffs (Biquad::highpass (rate, 130.0));
        midK_ = 1.0 - std::exp (-2 * kPi * 1400.0 / rate);
        harmDrive_ = 2.5 * (1.0 + 5.0 * a);
        harmGain_ = 0.45 * a;
        wet_ = 0.25 + 0.35 * a;
        baseDelay_ = 0.0022 * rate;
        depth_ = (0.0004 + 0.0014 * a) * rate;
        rip1Inc_ = 2 * kPi * 0.23 / rate;
        rip2Inc_ = 2 * kPi * 0.71 / rate;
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
            case ctCrystal: y = crystal (x); break;
            case ctRipple: y = ripple (x); break;
            default: y = std::sin (0.5 * kPi * drive_ * x) * (2.0 / kPi); break; // wave folder
        }
        return x + mix_ * (y - x);
    }

private:
    double crystal (double x)
    {
        if (dly_.empty()) return x;
        l1_ += (x - l1_) * hiK_;
        const double h1 = x - l1_;
        l2_ += (h1 - l2_) * hiK_;
        const double hf = h1 - l2_;               // 12 dB per octave high-pass at 2.5 kHz
        lfo_ += lfoInc_; if (lfo_ > 2 * kPi) lfo_ -= 2 * kPi;
        ph_ += carrierInc_ * carrier_ * (1.0 + 0.12 * std::sin (lfo_)); if (ph_ > 2 * kPi) ph_ -= 2 * kPi;
        const double s = 0.6 * hf * std::sin (ph_) * 2.0 + 0.4 * hf;
        const size_t rd = (pos_ + comb_.size() - (size_t) combLen_) & mask_;
        const double cmb = s + crysFb_ * comb_[rd];
        comb_[pos_ & mask_] = cmb;
        pos_ = (pos_ + 1) & mask_;
        return x + crysGain_ * cmb;
    }

    double ripple (double x)
    {
        if (dly_.empty()) return x;
        m1_ += (x - m1_) * midK_;                 // lowpass at 1400 Hz
        m2_ += (m1_ - m2_) * midK_;
        const double band = bandHp2_.process (bandHp1_.process (m2_));   // about 130 Hz to 1400 Hz
        subLp1_ += (x - subLp1_) * subK_;         // the sub, only used to make harmonics
        subLp2_ += (subLp1_ - subLp2_) * subK_;
        // harmonics of the sub, without the sub itself, so small speakers can hear the bass
        const double hr = std::tanh (harmDrive_ * subLp2_);
        const double harm = harmGain_ * harmHp2_.process (harmHp1_.process (hr));
        const double v = band + harm;
        dly_[pos_ & mask_] = v;
        rip1_ += rip1Inc_; if (rip1_ > 2 * kPi) rip1_ -= 2 * kPi;
        rip2_ += rip2Inc_; if (rip2_ > 2 * kPi) rip2_ -= 2 * kPi;
        const double d = baseDelay_ + depth_ * (0.7 * std::sin (rip1_) + 0.3 * std::sin (rip2_));
        const double rp = (double) pos_ - d;
        const double fl = std::floor (rp);
        const double fr = rp - fl;
        const size_t i0 = (size_t) ((long long) fl) & mask_, i1 = (i0 + 1) & mask_;
        const double del = dly_[i0] + (dly_[i1] - dly_[i0]) * fr;
        pos_ = (pos_ + 1) & mask_;
        // everything outside the band passes straight through, the band is crossfaded to its delayed copy
        return x - band + (1.0 - wet_) * v + wet_ * del;
    }

    int type_ = ctTube;
    double drive_ = 1, mix_ = 0, bias_ = 0, tapeK_ = 0.5, lowK_ = 0.01, lowDrive_ = 1, norm_ = 1;
    double lp_ = 0, tape_ = 0;
    // Crystalize and Ripple
    int side_ = 0;
    double rate_ = 48000;
    double hiK_ = 0.2, crysGain_ = 0, crysFb_ = 0, combLen_ = 20, carrier_ = 3300, carrierInc_ = 0, lfoInc_ = 0;
    double subK_ = 0.01, midK_ = 0.1, harmDrive_ = 1, harmGain_ = 0, wet_ = 0, baseDelay_ = 0, depth_ = 0;
    double rip1Inc_ = 0, rip2Inc_ = 0, rip1_ = 0, rip2_ = 0;
    double l1_ = 0, l2_ = 0, m1_ = 0, m2_ = 0, g1_ = 0, g2_ = 0, subLp1_ = 0, subLp2_ = 0, ph_ = 0, lfo_ = 0, combOut_ = 0;
    Biquad bandHp1_, bandHp2_, harmHp1_, harmHp2_;
    std::vector<double> dly_, comb_;
    size_t mask_ = 63, pos_ = 0;
};

}}} // namespace liberty::lim::dsp
