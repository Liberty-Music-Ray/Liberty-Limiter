// Offline tests for the Liberty Limiter sound engine (no plugin SDK needed).
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "../source/dsp/engine.h"

using namespace liberty::lim;
using namespace liberty::lim::dsp;

static int fails = 0, passes = 0;
static void check (bool ok, const char* what, double val = 0)
{
    std::printf ("%s  %s  (%.4g)\n", ok ? "PASS" : "FAIL", what, val);
    ok ? ++passes : ++fails;
}

static double db (double lin) { return 20.0 * std::log10 (std::max (lin, 1e-12)); }

// Independent true-peak measurement: 8x sinc interpolation, 64 taps each side.
static double truePeakOf (const std::vector<float>& x, size_t from, size_t to)
{
    double peak = 0;
    const int T = 64;
    for (size_t i = from; i < to; ++i)
    {
        peak = std::max (peak, (double) std::fabs (x[i]));
        for (int p = 1; p < 8; ++p)
        {
            const double frac = p / 8.0;
            double acc = 0;
            for (int k = -T + 1; k <= T; ++k)
            {
                const long idx = (long) i + k;
                if (idx < 0 || idx >= (long) x.size()) continue;
                const double d = frac - k;
                const double win = 0.5 + 0.5 * std::cos (kPi * d / (T + 1));
                acc += x[(size_t) idx] * sinc (d) * win;
            }
            peak = std::max (peak, std::fabs (acc));
        }
    }
    return peak;
}

// Noise with nothing above `cutoff` (fraction of the sample rate), like real programme material.
static std::vector<float> bandLimited (std::mt19937& rng, size_t n, double cutoff, double sigma)
{
    std::normal_distribution<float> nd (0, 1.0f);
    const int T = 64;
    std::vector<double> h (2 * T + 1);
    for (int k = -T; k <= T; ++k) h[(size_t) (k + T)] = 2 * cutoff * sinc (2 * cutoff * k) * kaiser (k + T, 2 * T, 8.0);
    std::vector<float> w (n + 2 * T), o (n);
    for (auto& v : w) v = nd (rng);
    double pw = 0;
    for (size_t i = 0; i < n; ++i)
    {
        double acc = 0;
        for (int k = 0; k <= 2 * T; ++k) acc += h[(size_t) k] * w[i + (size_t) k];
        o[i] = (float) acc; pw += acc * acc;
    }
    const double g = sigma / std::sqrt (pw / (double) n);
    for (auto& v : o) v *= (float) g;
    return o;
}

static Settings neutral()
{
    Settings s = defaultSettings();
    s.squeeze = 0; s.kneeDb = 0; s.ceilingDb = 0; s.colorAmt = 0; s.oversample = 1;
    for (auto& b : s.band) b.squeeze = 0;
    return s;
}

struct Run
{
    std::vector<float> l, r;
};

static Run runEngine (const Settings& s, const std::vector<float>& inL, const std::vector<float>& inR, double sr, Meters* m = nullptr, int block = 480)
{
    Engine e;
    e.prepare (sr);
    e.setMeters (m);
    e.setSettings (s);
    e.reset();
    Run o { inL, inR };
    for (size_t pos = 0; pos < o.l.size(); pos += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, o.l.size() - pos);
        e.process (o.l.data() + pos, o.r.data() + pos, n);
    }
    return o;
}

static std::vector<float> sine (double f, double amp, size_t n, double sr, double phase = 0)
{
    std::vector<float> v (n);
    for (size_t i = 0; i < n; ++i) v[i] = (float) (amp * std::sin (2 * kPi * f * (double) i / sr + phase));
    return v;
}
static double rmsOf (const std::vector<float>& x, size_t a, size_t b)
{
    double s = 0;
    for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i];
    return std::sqrt (s / (double) (b - a));
}

int main()
{
    const double srs[3] = { 44100, 48000, 96000 };

    // 1. loudness meter against the EBU reference: a stereo 997 Hz sine at -23 dBFS reads -23.0 LUFS
    for (double sr : srs)
    {
        LoudnessMeter lm; lm.prepare (sr);
        const size_t n = (size_t) (sr * 6);
        for (size_t i = 0; i < n; ++i) { const double v = std::pow (10.0, -23.0 / 20) * std::sin (2 * kPi * 997 * (double) i / sr); lm.process (v, v); }
        char t[96];
        std::snprintf (t, sizeof t, "loudness: -23 dBFS sine reads -23 LUFS momentary at %.0f Hz", sr);
        check (std::fabs (lm.momentary() + 23.0) < 0.1, t, lm.momentary());
        std::snprintf (t, sizeof t, "loudness: short-term at %.0f Hz", sr);
        check (std::fabs (lm.shortTerm() + 23.0) < 0.1, t, lm.shortTerm());
        std::snprintf (t, sizeof t, "loudness: integrated at %.0f Hz", sr);
        check (std::fabs (lm.integrated() + 23.0) < 0.1, t, lm.integrated());
    }
    {
        // gating: a loud part then silence must not drag the integrated reading down
        LoudnessMeter lm; lm.prepare (48000);
        for (int i = 0; i < 48000 * 5; ++i) { const double v = 0.1 * std::sin (2 * kPi * 997 * i / 48000.0); lm.process (v, v); }
        const double loud = lm.integrated();
        for (int i = 0; i < 48000 * 10; ++i) lm.process (0, 0);
        check (std::fabs (lm.integrated() - loud) < 0.2, "loudness: silence is gated out of the integrated value", lm.integrated() - loud);
    }

    // 2. true-peak detector sees inter-sample peaks: fs/4 sine at 45 degrees has sample peaks of 0.707 but a true peak of 1.0
    {
        TruePeak tp;
        double mx = 0, smp = 0;
        for (int i = 0; i < 400; ++i)
        {
            const double v = std::sin (2 * kPi * 0.25 * i + kPi / 4);
            smp = std::max (smp, std::fabs (v));
            if (i > 40) mx = std::max (mx, tp.process (v)); else tp.process (v);
        }
        check (std::fabs (smp - 0.7071) < 0.01, "true peak: test signal has 0.707 sample peaks", smp);
        check (std::fabs (db (mx)) < 0.15, "true peak: detector finds the 0 dBTP peak between samples", db (mx));
    }

    // 3. neutral engine is transparent and the latency number is right
    for (int osIdx = 0; osIdx < 4; ++osIdx)
    {
        const double sr = 48000;
        Settings s = neutral(); s.oversample = osIdx;
        std::vector<float> x (48000, 0.0f);
        x[1000] = 0.5f;
        Run o = runEngine (s, x, x, sr);
        size_t pk = 0; for (size_t i = 0; i < o.l.size(); ++i) if (std::fabs (o.l[i]) > std::fabs (o.l[pk])) pk = i;
        const int lat = Engine::latencyFor (sr, osIdx);
        char t[96];
        std::snprintf (t, sizeof t, "latency: impulse emerges exactly at the reported latency (%dx)", 1 << osIdx);
        check ((int) pk - 1000 == lat, t, (double) ((int) pk - 1000 - lat));
        std::snprintf (t, sizeof t, "latency: impulse keeps its height (%dx)", 1 << osIdx);
        check (osIdx == 0 ? std::fabs (db (std::fabs (o.l[pk]) / 0.5)) < 0.01 : std::fabs (db (std::fabs (o.l[pk]) / 0.5)) < 0.4, t, db (std::fabs (o.l[pk]) / 0.5)); // an impulse has content up to Nyquist, where the half-band filter rolls off
        auto sig = sine (1000, 0.25, 48000, sr);
        Run o2 = runEngine (s, sig, sig, sr);
        std::snprintf (t, sizeof t, "transparent: 1 kHz sine passes at unity (%dx)", 1 << osIdx);
        check (std::fabs (db (rmsOf (o2.l, 20000, 40000) / rmsOf (sig, 20000, 40000))) < 0.05, t, db (rmsOf (o2.l, 20000, 40000) / rmsOf (sig, 20000, 40000)));
        auto sigH = sine (15000, 0.25, 48000, sr);
        Run o3 = runEngine (s, sigH, sigH, sr);
        std::snprintf (t, sizeof t, "transparent: 15 kHz sine within 0.3 dB (%dx)", 1 << osIdx);
        check (std::fabs (db (rmsOf (o3.l, 20000, 40000) / rmsOf (sigH, 20000, 40000))) < 0.3, t, db (rmsOf (o3.l, 20000, 40000) / rmsOf (sigH, 20000, 40000)));
    }

    // 4. ceiling: loud programme-like noise never exceeds the ceiling, even between samples
    for (double ceilDb : { -0.3, -1.0, -6.0 })
    {
        const double sr = 48000;
        Settings s = neutral(); s.ceilingDb = ceilDb; s.inputDb = 18; s.oversample = 1;
        std::mt19937 rng (3);
        std::vector<float> a = bandLimited (rng, 48000 * 4, 0.42, 0.35), b = bandLimited (rng, 48000 * 4, 0.42, 0.35);
        Run o = runEngine (s, a, b, sr);
        const double tpL = truePeakOf (o.l, 4000, o.l.size() - 100), tpR = truePeakOf (o.r, 4000, o.r.size() - 100);
        char t[96];
        std::snprintf (t, sizeof t, "ceiling %.1f dBTP: true peak of loud band-limited noise stays under it", ceilDb);
        check (db (std::max (tpL, tpR)) <= ceilDb + 0.02, t, db (std::max (tpL, tpR)) - ceilDb);
        std::snprintf (t, sizeof t, "ceiling %.1f dBTP: it is actually used (peaks reach within 1 dB)", ceilDb);
        check (db (std::max (tpL, tpR)) > ceilDb - 1.0, t, db (std::max (tpL, tpR)) - ceilDb);
    }
    {
        // torture: full-band white noise has energy right at Nyquist, which no interpolator can measure exactly
        const double sr = 48000;
        Settings s = neutral(); s.ceilingDb = -1.0; s.inputDb = 18; s.oversample = 1;
        std::mt19937 rng (3); std::normal_distribution<float> nd (0, 0.35f);
        std::vector<float> a (48000 * 3), b (a.size());
        for (size_t i = 0; i < a.size(); ++i) { a[i] = nd (rng); b[i] = nd (rng); }
        Run o = runEngine (s, a, b, sr);
        const double tp = std::max (truePeakOf (o.l, 4000, o.l.size() - 100), truePeakOf (o.r, 4000, o.r.size() - 100));
        check (db (tp) <= -1.0 + 0.7, "ceiling: even full-band white noise (worst case) stays within 0.7 dB of it", db (tp) + 1.0);
    }
    {
        // inter-sample peak signal at the ceiling
        const double sr = 48000;
        Settings s = neutral(); s.ceilingDb = -1.0; s.oversample = 1;
        std::vector<float> x (48000);
        for (size_t i = 0; i < x.size(); ++i) x[i] = (float) std::sin (2 * kPi * 0.25 * (double) i + kPi / 4);
        Run o = runEngine (s, x, x, sr);
        const double tp = truePeakOf (o.l, 4000, 44000);
        check (db (tp) <= -1.0 + 0.05, "ceiling: fs/4 inter-sample-peak signal is held to the ceiling", db (tp) + 1.0);
    }
    {
        // quiet material is untouched by the ceiling
        Settings s = neutral(); s.ceilingDb = -1.0;
        auto sig = sine (440, 0.1, 48000, 48000);
        Run o = runEngine (s, sig, sig, 48000);
        check (std::fabs (db (rmsOf (o.l, 20000, 40000) / rmsOf (sig, 20000, 40000))) < 0.02, "ceiling: signals below it pass untouched");
    }

    // 5. optical stage
    {
        const double sr = 48000;
        OpticalCell c; c.prepare (sr);
        OpticalParams p; p.threshDb = -20; p.ratio = 3; p.kneeDb = 0; p.attackMs = 10; p.releaseScale = 1;
        check (std::fabs (OpticalCell::staticReduction (-10, p) - (10.0 * (1 - 1.0 / 3))) < 1e-9, "optical: static curve gives 6.67 dB at 10 dB over, 3:1");
        check (OpticalCell::staticReduction (-30, p) == 0.0, "optical: nothing below threshold");
        // hold 0 dB for a while: settles at the static value
        for (int i = 0; i < 48000; ++i) c.process (0.0, p);
        check (std::fabs (c.gainReductionDb() - 13.333) < 0.3, "optical: settles on the static reduction", c.gainReductionDb());
        // release after a short squeeze vs after a long one
        auto releaseAfter = [&] (int holdSamples)
        {
            OpticalCell k; k.prepare (sr);
            for (int i = 0; i < holdSamples; ++i) k.process (0.0, p);
            const double start = k.gainReductionDb();
            for (int i = 0; i < (int) (0.3 * sr); ++i) k.process (-60.0, p);
            return k.gainReductionDb() / start; // fraction still left after 300 ms
        };
        const double shortLeft = releaseAfter (2400), longLeft = releaseAfter (48000 * 8);
        check (longLeft > shortLeft + 0.2, "optical: program-dependent release (long squeeze lets go more slowly)", longLeft - shortLeft);
        check (shortLeft < 0.1, "optical: a short squeeze releases within ~300 ms", shortLeft);
        // attack speed responds to the setting
        OpticalCell fast, slow; fast.prepare (sr); slow.prepare (sr);
        OpticalParams pf = p, ps = p; pf.attackMs = 2; ps.attackMs = 60;
        for (int i = 0; i < 480; ++i) { fast.process (0.0, pf); slow.process (0.0, ps); }
        check (fast.gainReductionDb() > slow.gainReductionDb() * 2, "optical: faster attack setting reduces sooner");
    }
    {
        // engine: squeeze reduces level, and reduction shows on the meter
        const double sr = 48000;
        Settings s = neutral(); s.squeeze = 0.8; s.ceilingDb = 0;
        auto sig = sine (200, 0.5, 48000 * 3, sr);
        Meters m;
        Run o = runEngine (s, sig, sig, sr, &m);
        const double red = db (rmsOf (sig, 96000, 140000)) - db (rmsOf (o.l, 96000, 140000));
        check (red > 3.0, "engine: squeeze 80% takes level down", red);
        check (m.grDb.load() > 3.0, "engine: gain reduction meter reads it", m.grDb.load());
        Settings lim = s; lim.mode = 1;
        Run o2 = runEngine (lim, sig, sig, sr);
        check (rmsOf (o2.l, 96000, 140000) < rmsOf (o.l, 96000, 140000), "engine: Limit mode squeezes harder than Compress");
    }

    // 6. crossover: four bands add back up flat, and split where they should
    {
        const double sr = 48000;
        FourBand fb; fb.set (sr, 50, 100, 250);
        const double fr[] = { 25, 70, 150, 600, 4000, 12000 };
        for (double f : fr)
        {
            FourBand k; k.set (sr, 50, 100, 250);
            double sumSq = 0, inSq = 0;
            double bandSq[4] = { 0, 0, 0, 0 };
            for (int i = 0; i < 96000; ++i)
            {
                const double x = std::sin (2 * kPi * f * i / sr);
                double b[4]; k.process (x, b);
                if (i > 48000) { const double y = b[0] + b[1] + b[2] + b[3]; sumSq += y * y; inSq += x * x; for (int q = 0; q < 4; ++q) bandSq[q] += b[q] * b[q]; }
            }
            char t[96];
            std::snprintf (t, sizeof t, "crossover: bands sum flat at %.0f Hz", f);
            check (std::fabs (db (std::sqrt (sumSq / inSq))) < 0.2, t, db (std::sqrt (sumSq / inSq)));
            int top = 0; for (int q = 1; q < 4; ++q) if (bandSq[q] > bandSq[top]) top = q;
            const int expect = f < 50 ? 0 : (f < 100 ? 1 : (f < 250 ? 2 : 3));
            if (f != 70 || true)
            {
                std::snprintf (t, sizeof t, "crossover: %.0f Hz lands mostly in band %d", f, expect + 1);
                check (top == expect, t, top + 1);
            }
        }
    }
    {
        // multiband engine: each band squeezes by its own amount
        const double sr = 48000;
        Settings s = neutral(); s.mbOn = true; s.ceilingDb = 0;
        s.band[0].squeeze = 0.9; s.band[1].squeeze = 0; s.band[2].squeeze = 0; s.band[3].squeeze = 0;
        auto lowTone = sine (30, 0.5, 48000 * 3, sr), midTone = sine (1000, 0.5, 48000 * 3, sr);
        Meters m;
        Run a = runEngine (s, lowTone, lowTone, sr, &m);
        const double lowRed = db (rmsOf (lowTone, 96000, 140000)) - db (rmsOf (a.l, 96000, 140000));
        Run b = runEngine (s, midTone, midTone, sr);
        const double midRed = db (rmsOf (midTone, 96000, 140000)) - db (rmsOf (b.l, 96000, 140000));
        check (lowRed > 3.0 && std::fabs (midRed) < 0.3, "multiband: only the squeezed band loses level", lowRed);
        Run d = runEngine (neutral(), midTone, midTone, sr), d2 = runEngine ([&] { Settings k = neutral(); k.mbOn = true; return k; }(), midTone, midTone, sr);
        check (std::fabs (db (rmsOf (d2.l, 96000, 140000) / rmsOf (d.l, 96000, 140000))) < 0.2, "multiband: untouched bands are transparent");
    }

    // 7. coloration
    {
        const double sr = 48000;
        auto sig = sine (440, 0.4, 48000, sr);
        for (int type = 0; type < 4; ++type)
        {
            Settings s = neutral(); s.colorType = type; s.colorAmt = 0.8; s.oversample = 2; s.ceilingDb = 0;
            Run o = runEngine (s, sig, sig, sr);
            bool finiteAll = true;
            for (float v : o.l) if (!std::isfinite (v)) finiteAll = false;
            // distortion: energy outside the fundamental
            const size_t a = 24000, n = 24000;
            double re = 0, im = 0, tot = 0;
            for (size_t i = a; i < a + n; ++i) { re += o.l[i] * std::cos (2 * kPi * 440 * (double) i / sr); im += o.l[i] * std::sin (2 * kPi * 440 * (double) i / sr); tot += (double) o.l[i] * o.l[i]; }
            const double fund = 2.0 * (re * re + im * im) / ((double) n * (double) n) * (double) n / 2.0 * 2.0 / 2.0;
            const double thd = std::sqrt (std::max (0.0, 1.0 - fund / tot)) ;
            char t[96];
            std::snprintf (t, sizeof t, "color %d: stays finite and adds harmonics", type);
            check (finiteAll && thd > 0.05, t, thd);
        }
        for (int type = 0; type < 6; ++type)
        {
            Settings off = neutral(); off.colorType = type; off.colorAmt = 0; off.oversample = 2; off.ceilingDb = 0;
            Run o = runEngine (off, sig, sig, sr), ref = runEngine ([&] { Settings k = neutral(); k.oversample = 2; k.ceilingDb = 0; return k; }(), sig, sig, sr);
            double dmax = 0; for (size_t i = 0; i < o.l.size(); ++i) dmax = std::max (dmax, (double) std::fabs (o.l[i] - ref.l[i]));
            char t[96]; std::snprintf (t, sizeof t, "color %d: amount 0 changes nothing at all", type);
            check (dmax < 1e-6, t, dmax);
        }

        // Crystalize: sidebands appear around a high tone, and the lows are left alone
        {
            const size_t n = 48000;
            auto hi = sine (6000, 0.2, n, sr), lo = sine (200, 0.3, n, sr);
            Settings s = neutral(); s.colorType = 4; s.colorAmt = 0.8; s.oversample = 2; s.ceilingDb = 0;
            Run oh = runEngine (s, hi, hi, sr), ol = runEngine (s, lo, lo, sr);
            const size_t a = 24000, m = 24000;
            double re = 0, im = 0, tot = 0;
            for (size_t i = a; i < a + m; ++i) { re += oh.l[i] * std::cos (2 * kPi * 6000 * (double) i / sr); im += oh.l[i] * std::sin (2 * kPi * 6000 * (double) i / sr); tot += (double) oh.l[i] * oh.l[i]; }
            const double fund = 2.0 * (re * re + im * im) / ((double) m * (double) m) * (double) m / 2.0;
            const double side = std::sqrt (std::max (0.0, 1.0 - fund / tot));
            check (side > 0.2, "crystalize: a high tone grows inharmonic sidebands", side);
            check (std::fabs (db (rmsOf (ol.l, a, a + m) / rmsOf (lo, a, a + m))) < 0.5, "crystalize: low tones are left alone");
            bool fin = true; for (float v : oh.l) if (!std::isfinite (v) || std::fabs (v) > 4) fin = false;
            check (fin, "crystalize: stays finite and bounded");
        }
        // Ripple: the sub stays identical on both sides, the bass body is spread
        {
            const size_t n = 96000;
            auto sub = sine (50, 0.3, n, sr), body = sine (250, 0.3, n, sr);
            Settings s = neutral(); s.colorType = 5; s.colorAmt = 0.8; s.oversample = 2; s.ceilingDb = 0;
            Run os = runEngine (s, sub, sub, sr), ob = runEngine (s, body, body, sr);
            double dBody = 0, sr1 = 0, si1 = 0;
            for (size_t i = 48000; i < n; ++i)
            {
                dBody = std::max (dBody, (double) std::fabs (ob.l[i] - ob.r[i]));
                const double d = (double) os.l[i] - (double) os.r[i];
                sr1 += d * std::cos (2 * kPi * 50 * (double) i / sr); si1 += d * std::sin (2 * kPi * 50 * (double) i / sr);
            }
            const double dSub = 2.0 * std::sqrt (sr1 * sr1 + si1 * si1) / (double) (n - 48000);   // 50 Hz part of L minus R
            check (dSub < 0.01, "ripple: the 50 Hz sub is identical on both sides", dSub);
            check (dBody > 0.08, "ripple: a 250 Hz bass body is spread between the sides", dBody);
            const double lv = db (rmsOf (ob.l, 48000, n) / rmsOf (body, 48000, n));
            check (std::fabs (lv) < 3.0, "ripple: level stays within 3 dB", lv);
            bool fin = true; for (float v : ob.l) if (!std::isfinite (v) || std::fabs (v) > 4) fin = false;
            check (fin, "ripple: stays finite and bounded");
        }
    }

    // 8. sidechain duck
    {
        const double sr = 48000;
        const size_t N = 48000 * 3;
        std::vector<float> lowT = sine (60, 0.2, N, sr), highT = sine (3000, 0.2, N, sr);
        std::vector<float> prog (N);
        for (size_t i = 0; i < N; ++i) prog[i] = lowT[i] + highT[i];
        // key: silent for 1 s, then a loud burst of 100 Hz for 1 s, then silent
        std::vector<float> key (N, 0.0f);
        for (size_t i = 48000; i < 96000; ++i) key[i] = (float) (0.5 * std::sin (2 * kPi * 100 * (double) i / sr));
        auto runKey = [&] (const Settings& st, const std::vector<float>& in, const std::vector<float>& k, Meters* m = nullptr)
        {
            Engine e; e.prepare (sr); e.setMeters (m); e.setSettings (st); e.reset();
            std::vector<float> l = in, r = in;
            for (size_t pos = 0; pos < l.size(); pos += 480)
            {
                const int n = (int) std::min<size_t> (480, l.size() - pos);
                e.process (l.data() + pos, r.data() + pos, n, k.data() + pos, k.data() + pos);
            }
            return Run { l, r };
        };
        Settings s = neutral(); s.duckOn = true; s.duckDepthDb = 12; s.duckThreshDb = -30; s.duckAttackMs = 1; s.duckReleaseMs = 100; s.duckHoldMs = 20;
        const std::vector<float> none (N, 0.0f);
        Run quiet = runKey (s, prog, none);
        Run ref = runEngine (neutral(), prog, prog, sr);
        double dmax = 0; for (size_t i = 0; i < N; ++i) dmax = std::max (dmax, (double) std::fabs (quiet.l[i] - ref.l[i]));
        check (dmax < 1e-4, "duck: a silent key leaves the audio untouched", dmax);
        Run on = runKey (s, prog, key);
        const double before = rmsOf (on.l, 20000, 40000), during = rmsOf (on.l, 60000, 90000), after = rmsOf (on.l, 130000, 144000);
        check (std::fabs (db (during / before) + 12.0) < 0.6, "duck: a loud key pulls the audio down by the depth (12 dB)", db (during / before));
        check (std::fabs (db (after / before)) < 0.3, "duck: the audio comes back after the key stops", db (after / before));
        Settings off = s; off.duckOn = false;
        Run offRun = runKey (off, prog, key);
        dmax = 0; for (size_t i = 0; i < N; ++i) dmax = std::max (dmax, (double) std::fabs (offRun.l[i] - ref.l[i]));
        check (dmax < 1e-4, "duck: off means the key does nothing", dmax);
        // a key below the threshold does not duck
        std::vector<float> weak (N, 0.0f);
        for (size_t i = 48000; i < 96000; ++i) weak[i] = (float) (0.004 * std::sin (2 * kPi * 100 * (double) i / sr));
        Run weakRun = runKey (s, prog, weak);
        check (std::fabs (db (rmsOf (weakRun.l, 60000, 90000) / before)) < 0.3, "duck: a key under the threshold does not duck", db (rmsOf (weakRun.l, 60000, 90000) / before));
        // key filter: a 100 Hz key with the key high-pass at 400 Hz does not duck
        Settings hp = s; hp.duckKeyHpf = 600;
        Run hpRun = runKey (hp, prog, key);
        check (std::fabs (db (rmsOf (hpRun.l, 60000, 90000) / before)) < 1.0, "duck: the key high-pass can filter the kick out of the key", db (rmsOf (hpRun.l, 60000, 90000) / before));
        // internal key: the program itself ducks itself when it is loud enough
        Settings in = s; in.duckSrc = 1; in.duckThreshDb = -40; in.duckDepthDb = 6;
        Run inRun = runKey (in, prog, none);
        check (db (rmsOf (inRun.l, 60000, 90000) / rmsOf (prog, 60000, 90000)) < -4.0, "duck: the internal key ducks from the main signal", db (rmsOf (inRun.l, 60000, 90000) / rmsOf (prog, 60000, 90000)));
        // per band: only the low band ducks
        Settings mb = s; mb.mbOn = true;
        mb.duckBand[0] = true; mb.duckBand[1] = true; mb.duckBand[2] = false; mb.duckBand[3] = false;
        Run mbRun = runKey (mb, prog, key);
        Run mbRef = runKey (mb, prog, none);
        // measure each tone with a narrow probe: filter by running tones separately
        Run lowRun = runKey (mb, lowT, key), highRun = runKey (mb, highT, key);
        const double lowDuck = db (rmsOf (lowRun.l, 60000, 90000) / rmsOf (lowT, 60000, 90000)), highDuck = db (rmsOf (highRun.l, 60000, 90000) / rmsOf (highT, 60000, 90000));
        check (lowDuck < -9.0, "duck per band: a 60 Hz tone in a ducked band goes down", lowDuck);
        check (std::fabs (highDuck) < 0.5, "duck per band: a 3 kHz tone in an unducked band is untouched", highDuck);
        (void) mbRun; (void) mbRef;
        // key listen outputs the key
        Settings ls = s; ls.duckListen = true; ls.duckKeyHpf = 20; ls.duckKeyLpf = 20000;
        Run lr = runKey (ls, prog, key);
        check (rmsOf (lr.l, 60000, 90000) > 0.2 && rmsOf (lr.l, 20000, 40000) < 1e-4, "duck: key listen plays the sidechain, not the audio", rmsOf (lr.l, 60000, 90000));
        // look-ahead: latency grows by the look-ahead and the engine reports it
        for (int look = 0; look < 3; ++look)
        {
            Settings lk = neutral(); lk.duckLook = look;
            Engine e; e.prepare (sr); e.setSettings (lk);
            char t[96]; std::snprintf (t, sizeof t, "duck look-ahead %d: latency matches latencyFor", look);
            check (e.latency() == Engine::latencyFor (sr, lk.oversample, look), t, e.latency());
        }
        {
            Settings lk = neutral(); lk.duckLook = 2;
            auto imp = std::vector<float> (24000, 0.0f); imp[5000] = 0.5f;
            Run o = runEngine (lk, imp, imp, sr);
            size_t pk = 0; for (size_t i = 0; i < o.l.size(); ++i) if (std::fabs (o.l[i]) > std::fabs (o.l[pk])) pk = i;
            check ((int) pk - 5000 == Engine::latencyFor (sr, lk.oversample, 2), "duck look-ahead 2 ms: the audio arrives exactly latencyFor samples late", (double) ((int) pk - 5000));
        }
        // auto gain does not undo a duck
        Settings ag = s; ag.autoGain = true;
        Run agRun = runKey (ag, prog, key);
        check (db (rmsOf (agRun.l, 100000, 140000) / rmsOf (prog, 100000, 140000)) > -1.5 && db (rmsOf (agRun.l, 70000, 90000) / rmsOf (prog, 70000, 90000)) < -7.0, "duck: auto gain does not cancel the duck", db (rmsOf (agRun.l, 70000, 90000) / rmsOf (prog, 70000, 90000)));
    }

    // 9. listening tools
    {
        const double sr = 48000;
        std::mt19937 rng (9); std::normal_distribution<float> nd (0, 0.1f);
        std::vector<float> a (48000 * 2), b (a.size());
        for (size_t i = 0; i < a.size(); ++i) { a[i] = nd (rng); b[i] = nd (rng); }
        Settings s = neutral(); s.ceilingDb = 0; s.delta = true; s.oversample = 0;
        Run o = runEngine (s, a, b, sr);
        check (db (rmsOf (o.l, 20000, 90000) / rmsOf (a, 20000, 90000)) < -70, "delta: with nothing happening, the difference is silent", db (rmsOf (o.l, 20000, 90000) / rmsOf (a, 20000, 90000)));
        {
            Settings s2 = neutral(); s2.ceilingDb = 0; s2.delta = true; s2.oversample = 2;
            std::vector<float> tones (a.size());
            for (size_t i = 0; i < tones.size(); ++i) tones[i] = (float) (0.2 * std::sin (2 * kPi * 220 * (double) i / sr) + 0.1 * std::sin (2 * kPi * 5000 * (double) i / sr) + 0.05 * std::sin (2 * kPi * 12000 * (double) i / sr));
            Run o5 = runEngine (s2, tones, tones, sr);
            check (db (rmsOf (o5.l, 20000, 90000) / rmsOf (tones, 20000, 90000)) < -50, "delta: with 4x oversampling on, band-limited material still cancels", db (rmsOf (o5.l, 20000, 90000) / rmsOf (tones, 20000, 90000)));
        }
        Settings sq = neutral(); sq.ceilingDb = 0; sq.squeeze = 0.8; sq.delta = true;
        Run o2 = runEngine (sq, a, b, sr);
        check (db (rmsOf (o2.l, 20000, 90000) / rmsOf (a, 20000, 90000)) > -30, "delta: squeezing leaves something to hear");
        Settings by = neutral(); by.squeeze = 0.9; by.bypass = true; by.inputDb = 12;
        Run o3 = runEngine (by, a, b, sr);
        const int lat = Engine::latencyFor (sr, by.oversample);
        double dmax = 0; for (size_t i = 20000; i < 90000; ++i) dmax = std::max (dmax, (double) std::fabs (o3.l[i] - a[i - (size_t) lat]));
        check (dmax < 1e-6, "bypass: output is the input, delayed by the latency", dmax);
    }

    // 10. auto gain keeps loudness near the input
    {
        const double sr = 48000;
        std::mt19937 rng (11); std::normal_distribution<float> nd (0, 0.15f);
        std::vector<float> a (48000 * 14), b (a.size());
        for (size_t i = 0; i < a.size(); ++i) { a[i] = nd (rng); b[i] = nd (rng); }
        Settings s = neutral(); s.squeeze = 0.9; s.ceilingDb = -0.3;
        Run off = runEngine (s, a, b, sr);
        s.autoGain = true;
        Run on = runEngine (s, a, b, sr);
        const double lIn = db (rmsOf (a, 400000, 640000)), lOff = db (rmsOf (off.l, 400000, 640000)), lOn = db (rmsOf (on.l, 400000, 640000));
        check (lOff < lIn - 3, "auto gain: without it, heavy squeeze lowers the level", lOff - lIn);
        check (std::fabs (lOn - lIn) < 1.5, "auto gain: with it, level is back within 1.5 dB of the input", lOn - lIn);
    }

    // 10b. auto gain does not cancel the Input knob: more input is still louder
    {
        const double sr = 48000;
        std::mt19937 rng (12); std::normal_distribution<float> nd (0, 0.05f);
        std::vector<float> a (48000 * 14), b (a.size());
        for (size_t i = 0; i < a.size(); ++i) { a[i] = nd (rng); b[i] = nd (rng); }
        Settings s = neutral(); s.squeeze = 0.5; s.ceilingDb = -0.3; s.autoGain = true;
        Run base = runEngine (s, a, b, sr);
        s.inputDb = 6;
        Run hot = runEngine (s, a, b, sr);
        const double d = db (rmsOf (hot.l, 400000, 640000)) - db (rmsOf (base.l, 400000, 640000));
        check (d > 3.0 && d < 7.5, "auto gain: +6 dB input is still about 6 dB louder", d);
    }

    // 12. loudness through the engine, true-peak meter, and robustness
    {
        const double sr = 48000;
        Settings s = neutral(); s.ceilingDb = 0;
        std::vector<float> sg = sine (997, std::pow (10.0, -23.0 / 20), 48000 * 6, sr);
        Meters m;
        runEngine (s, sg, sg, sr, &m);
        check (std::fabs (m.momentary.load() + 23.0) < 0.15, "engine meter: -23 LUFS in, -23 LUFS read", m.momentary.load());
        check (std::fabs (m.outTruePeakDb.load() + 23.0) < 0.2, "engine meter: true peak reads the sine peak", m.outTruePeakDb.load());
        // abuse
        Settings w = defaultSettings(); w.squeeze = 1; w.colorAmt = 1; w.mbOn = true; w.oversample = 3; w.inputDb = 24; w.autoGain = true;
        std::vector<float> junk (48000);
        std::mt19937 rng (13); std::uniform_real_distribution<float> ud (-100.f, 100.f);
        for (auto& v : junk) v = ud (rng);
        junk[100] = std::nanf (""); junk[200] = INFINITY; junk[300] = -INFINITY;
        Run o = runEngine (w, junk, junk, sr);
        bool ok = true; for (size_t i = 0; i < o.l.size(); ++i) if (!std::isfinite (o.l[i]) || !std::isfinite (o.r[i])) ok = false;
        check (ok, "robust: NaN, infinity and huge input never produce NaN or infinity");
        std::vector<float> den (48000, 1e-30f);
        Run o2 = runEngine (w, den, den, sr);
        ok = true; for (float v : o2.l) if (!std::isfinite (v)) ok = false;
        check (ok, "robust: tiny values are safe");
        // odd block sizes
        Settings s2 = defaultSettings(); s2.mbOn = true;
        auto x = sine (300, 0.3, 48000, sr);
        Run a = runEngine (s2, x, x, sr, nullptr, 480), b = runEngine (s2, x, x, sr, nullptr, 37), c = runEngine (s2, x, x, sr, nullptr, 1);
        double d1 = 0, d2 = 0; for (size_t i = 0; i < x.size(); ++i) { d1 = std::max (d1, (double) std::fabs (a.l[i] - b.l[i])); d2 = std::max (d2, (double) std::fabs (a.l[i] - c.l[i])); }
        check (d1 < 1e-4 && d2 < 1e-4, "block size: 480, 37 and 1-sample blocks give the same sound", std::max (d1, d2));
        // sample rates
        for (double r : { 44100.0, 96000.0, 192000.0 })
        {
            Settings s3 = defaultSettings(); s3.mbOn = true; s3.oversample = 2; s3.colorAmt = 0.5;
            auto y = sine (1000, 0.3, (size_t) r, r);
            Run o3 = runEngine (s3, y, y, r);
            bool f = true; for (float v : o3.l) if (!std::isfinite (v)) f = false;
            char t[64]; std::snprintf (t, sizeof t, "sample rate %.0f Hz runs", r);
            check (f && rmsOf (o3.l, (size_t) r / 2, (size_t) r) > 0.05, t);
        }
    }

    // 13. speed (worst case: multiband, 8x, colour on)
    {
        const double sr = 48000;
        Settings w = defaultSettings(); w.mbOn = true; w.oversample = 3; w.colorAmt = 0.6; w.squeeze = 0.6; w.autoGain = true;
        std::mt19937 rng (17); std::normal_distribution<float> nd (0, 0.2f);
        std::vector<float> a (48000 * 10), b (a.size());
        for (size_t i = 0; i < a.size(); ++i) { a[i] = nd (rng); b[i] = nd (rng); }
        Meters m;
        const auto t0 = std::chrono::steady_clock::now();
        runEngine (w, a, b, sr, &m);
        const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("INFO  worst case (4 bands, 8x, colour): 10 s of audio in %.2f s = %.1f%% of one core\n", sec, sec / 10.0 * 100.0);
        check (sec < 5.0, "speed: worst case is well under real time", sec);
    }

    std::printf ("%d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
