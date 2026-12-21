#pragma once
// Small building blocks for the Liberty Limiter sound engine. Standard library only.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace liberty { namespace lim { namespace dsp {

constexpr double kPi = 3.14159265358979323846;

inline double dbToLin (double db) { return std::exp (db * 0.11512925464970229); }
inline double linToDb (double lin) { return 8.685889638065035 * std::log (std::max (lin, 1e-12)); }
inline double clampd (double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline bool finite (double v) { return std::isfinite (v); }

// One-pole smoother for parameter changes (removes zipper noise).
struct Smooth
{
    double cur = 0, tgt = 0, k = 0.01;
    void setTime (double ms, double sr) { k = 1.0 - std::exp (-1.0 / std::max (1.0, ms * 0.001 * sr)); }
    void jump (double v) { cur = tgt = v; }
    double next() { cur += (tgt - cur) * k; return cur; }
};

// Second-order filter, transposed direct form II.
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    double process (double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
    // Change the coefficients without touching the filter memory (no click while sweeping).
    void setCoeffs (const Biquad& c) { b0 = c.b0; b1 = c.b1; b2 = c.b2; a1 = c.a1; a2 = c.a2; }

    static Biquad lowpass (double fs, double f, double q = 0.70710678118654752)
    {
        f = clampd (f, 10.0, fs * 0.45);
        const double w = 2 * kPi * f / fs, c = std::cos (w), s = std::sin (w), al = s / (2 * q), a0 = 1 + al;
        Biquad r;
        r.b0 = (1 - c) / 2 / a0; r.b1 = (1 - c) / a0; r.b2 = r.b0;
        r.a1 = -2 * c / a0; r.a2 = (1 - al) / a0;
        return r;
    }
    static Biquad highpass (double fs, double f, double q = 0.70710678118654752)
    {
        f = clampd (f, 10.0, fs * 0.45);
        const double w = 2 * kPi * f / fs, c = std::cos (w), s = std::sin (w), al = s / (2 * q), a0 = 1 + al;
        Biquad r;
        r.b0 = (1 + c) / 2 / a0; r.b1 = -(1 + c) / a0; r.b2 = r.b0;
        r.a1 = -2 * c / a0; r.a2 = (1 - al) / a0;
        return r;
    }
};

// Fourth-order Linkwitz-Riley filter: two matching Butterworth sections.
struct LR4
{
    Biquad a, b;
    void setLowpass (double fs, double f) { const Biquad c = Biquad::lowpass (fs, f); a.setCoeffs (c); b.setCoeffs (c); }
    void setHighpass (double fs, double f) { const Biquad c = Biquad::highpass (fs, f); a.setCoeffs (c); b.setCoeffs (c); }
    double process (double x) { return b.process (a.process (x)); }
    void reset() { a.reset(); b.reset(); }
};

// Cheap random numbers for dither.
struct Rng
{
    uint32_t s = 22222u;
    double next() // uniform in [-0.5, 0.5)
    {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return (double) s * (1.0 / 4294967296.0) - 0.5;
    }
};

inline double besselI0 (double x)
{
    double sum = 1, term = 1;
    for (int k = 1; k < 40; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; if (term < 1e-14 * sum) break; }
    return sum;
}
inline double kaiser (double n, double len, double beta) // n in [0, len]
{
    const double r = 2.0 * n / len - 1.0;
    return besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / besselI0 (beta);
}
inline double sinc (double x) { return std::fabs (x) < 1e-12 ? 1.0 : std::sin (kPi * x) / (kPi * x); }

}}} // namespace liberty::lim::dsp
