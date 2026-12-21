#pragma once
// Liberty Limiter parameter definitions. Standard library only, so the sound engine, the
// window, the plugin wrapper and the offline tests all share them.
//
// Automation rule (Live 12 corrupts automation above 128 automatable parameters): only
// continuous controls where a move over time is useful are automatable. Switches, lists and
// settings that could clash with another control are not. They still save with the project.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace liberty { namespace lim {

constexpr int kBands = 4;

enum Id
{
    pInput = 100, pSqueeze, pMode, pOutput, pCeiling, pColorAmt, pColorType,
    pAuto = 110, pDelta, pBypass,                                         // 100 .. 112
    pAttack = 130, pRelease, pKnee, pLink, pSideHpf, pOversample, pCeilRel, // 130 .. 136
    pMbOn = 150, pXo1, pXo2, pXo3, pBandSq0 = 154,                       // 150 .. 157
    pMeterWin = 170,                                                      // window only
    // sidechain ducker
    pDuckOn = 180, pDuckSrc, pDuckDepth, pDuckThresh, pDuckAttack, pDuckRelease, pDuckHold,
    pDuckKeyHpf, pDuckKeyLpf, pDuckListen, pDuckLook, pDuckBand0 = 191    // 180 .. 194
};
constexpr int duckBandId (int b) { return pDuckBand0 + b; }
constexpr int bandSqId (int b) { return pBandSq0 + b; }
constexpr int kIdSpace = 200;

enum class Kind { Toggle, List, Linear, Log, Int };
enum class Fmt { None, Hz, Db, DbPlain, Percent, SignedPercent, Ms, Ratio, Int0, Times };

struct ParamSpec
{
    int id = 0;
    std::string name, title;
    Kind kind = Kind::Linear;
    Fmt fmt = Fmt::None;
    double lo = 0, hi = 1, def = 0;
    int steps = 0;
    bool automatable = false;
    const char* const* labels = nullptr;
};

inline const char* const kModeNames[2] = {"Compress", "Limit"};
inline const char* const kColorNames[6] = {"Tube", "Tape", "Transformer", "Fold", "Crystalize", "Ripple"};
inline const char* const kOsNames[4] = {"1x", "2x", "4x", "8x"};
inline const char* const kOnOff[2] = {"Off", "On"};
inline const char* const kMeterWinNames[3] = {"Momentary", "Short-term", "Integrated"};
inline const char* const kDuckSrcNames[2] = {"Sidechain", "Internal"};
inline const char* const kLookNames[3] = {"Off", "1 ms", "2 ms"};

inline const std::vector<ParamSpec>& allSpecs()
{
    static const std::vector<ParamSpec> specs = []
    {
        std::vector<ParamSpec> v;
        auto add = [&] (int id, const char* n, const char* t, Kind k, Fmt f, double lo, double hi, double def, int steps, bool au,
                        const char* const* labels = nullptr)
        {
            ParamSpec s;
            s.id = id; s.name = n; s.title = t; s.kind = k; s.fmt = f; s.lo = lo; s.hi = hi; s.def = def;
            s.steps = steps; s.automatable = au; s.labels = labels;
            v.push_back (s);
        };
        // main
        add (pInput, "Input", "Input Gain", Kind::Linear, Fmt::Db, -12, 24, 0, 0, true);
        add (pSqueeze, "Squeeze", "Squeeze (peak reduction)", Kind::Linear, Fmt::Percent, 0, 1, 0.35, 0, true);
        add (pMode, "Mode", "Compress / Limit", Kind::List, Fmt::None, 0, 1, 0, 2, false, kModeNames);
        add (pOutput, "Output", "Output Gain", Kind::Linear, Fmt::Db, -24, 12, 0, 0, true);
        add (pCeiling, "Ceiling", "Ceiling (true peak)", Kind::Linear, Fmt::Db, -12, 0, -0.3, 0, true);
        add (pColorAmt, "Color", "Color Amount", Kind::Linear, Fmt::Percent, 0, 1, 0, 0, true);
        add (pColorType, "Color Type", "Color Type", Kind::List, Fmt::None, 0, 5, 0, 6, false, kColorNames);
        add (pAuto, "Auto Gain", "Auto Gain (loudness match)", Kind::Toggle, Fmt::None, 0, 1, 0, 2, false, kOnOff);
        add (pDelta, "Delta", "Delta (hear what is removed)", Kind::Toggle, Fmt::None, 0, 1, 0, 2, false, kOnOff);
        add (pBypass, "Bypass", "Bypass", Kind::Toggle, Fmt::None, 0, 1, 0, 2, true, kOnOff);
        // advanced
        add (pAttack, "Attack", "Attack", Kind::Log, Fmt::Ms, 1, 100, 10, 0, true);
        add (pRelease, "Release", "Release Scale", Kind::Log, Fmt::Times, 0.25, 4, 1, 0, true);
        add (pKnee, "Knee", "Knee", Kind::Linear, Fmt::Db, 0, 24, 12, 0, true);
        add (pLink, "Link", "Stereo Link", Kind::Linear, Fmt::Percent, 0, 1, 1, 0, true);
        add (pSideHpf, "Side HPF", "Detector High-Pass", Kind::Log, Fmt::Hz, 20, 500, 20, 0, true);
        add (pOversample, "Oversample", "Oversampling", Kind::List, Fmt::None, 0, 3, 1, 4, false, kOsNames);
        add (pCeilRel, "Ceil Release", "Ceiling Release", Kind::Log, Fmt::Ms, 10, 500, 80, 0, true);
        // multiband
        add (pMbOn, "Multiband", "Multiband On", Kind::Toggle, Fmt::None, 0, 1, 0, 2, false, kOnOff);
        add (pXo1, "Split 1", "Crossover 1", Kind::Log, Fmt::Hz, 20, 200, 50, 0, true);
        add (pXo2, "Split 2", "Crossover 2", Kind::Log, Fmt::Hz, 40, 400, 100, 0, true);
        add (pXo3, "Split 3", "Crossover 3", Kind::Log, Fmt::Hz, 100, 4000, 250, 0, true);
        for (int b = 0; b < kBands; ++b)
        {
            static char names[kBands][2][24], titles[kBands][2][40];
            std::snprintf (names[b][0], 24, "B%d Squeeze", b + 1); std::snprintf (titles[b][0], 40, "Band %d Squeeze", b + 1);
            add (bandSqId (b), names[b][0], titles[b][0], Kind::Linear, Fmt::Percent, 0, 1, 0.35, 0, true);
        }
        // sidechain ducker
        add (pDuckOn, "Duck", "Duck On", Kind::Toggle, Fmt::None, 0, 1, 0, 2, false, kOnOff);
        add (pDuckSrc, "Duck Key", "Duck Key Source", Kind::List, Fmt::None, 0, 1, 0, 2, false, kDuckSrcNames);
        add (pDuckDepth, "Duck Depth", "Duck Depth", Kind::Linear, Fmt::DbPlain, 0, 36, 9, 0, true);
        add (pDuckThresh, "Duck Thresh", "Duck Threshold", Kind::Linear, Fmt::DbPlain, -60, 0, -30, 0, true);
        add (pDuckAttack, "Duck Attack", "Duck Attack", Kind::Log, Fmt::Ms, 0.1, 50, 1, 0, true);
        add (pDuckRelease, "Duck Release", "Duck Release", Kind::Log, Fmt::Ms, 10, 1000, 150, 0, true);
        add (pDuckHold, "Duck Hold", "Duck Hold", Kind::Linear, Fmt::Ms, 0, 200, 20, 0, true);
        add (pDuckKeyHpf, "Key HPF", "Key High-Pass", Kind::Log, Fmt::Hz, 20, 1000, 20, 0, true);
        add (pDuckKeyLpf, "Key LPF", "Key Low-Pass", Kind::Log, Fmt::Hz, 200, 20000, 20000, 0, true);
        add (pDuckListen, "Key Listen", "Key Listen (hear the sidechain)", Kind::Toggle, Fmt::None, 0, 1, 0, 2, false, kOnOff);
        add (pDuckLook, "Duck Look", "Duck Look-Ahead", Kind::List, Fmt::None, 0, 2, 0, 3, false, kLookNames);
        for (int b = 0; b < kBands; ++b)
        {
            static char names[kBands][24], titles[kBands][40];
            std::snprintf (names[b], 24, "B%d Duck", b + 1); std::snprintf (titles[b], 40, "Band %d Ducks", b + 1);
            add (duckBandId (b), names[b], titles[b], Kind::Toggle, Fmt::None, 0, 1, b < 2 ? 1 : 0, 2, true, kOnOff);
        }
        // window only (never sent to the host as automation)
        add (pMeterWin, "Meter", "Loudness Meter Window", Kind::List, Fmt::None, 0, 2, 0, 3, false, kMeterWinNames);
        return v;
    }();
    return specs;
}

constexpr int kNumAutomatableMax = 128;
inline int countAutomatable()
{
    int n = 0;
    for (const auto& s : allSpecs()) n += s.automatable ? 1 : 0;
    return n;
}

inline int indexOfId (int id)
{
    static const std::vector<int> table = []
    {
        std::vector<int> t ((size_t) kIdSpace, -1);
        const auto& s = allSpecs();
        for (size_t i = 0; i < s.size(); ++i) t[(size_t) s[i].id] = (int) i;
        return t;
    }();
    return (id >= 0 && id < kIdSpace) ? table[(size_t) id] : -1;
}

inline const ParamSpec* findSpec (int id)
{
    const int i = indexOfId (id);
    return i < 0 ? nullptr : &allSpecs()[(size_t) i];
}

inline double clamp01 (double v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

inline double plainFromNorm (const ParamSpec& s, double n)
{
    n = clamp01 (n);
    switch (s.kind)
    {
        case Kind::Linear: return s.lo + n * (s.hi - s.lo);
        case Kind::Log: return s.lo * std::pow (s.hi / s.lo, n);
        default:
        {
            const int count = s.steps < 2 ? 2 : s.steps;
            return s.lo + std::floor (n * (count - 1) + 0.5) * ((s.hi - s.lo) / (count - 1));
        }
    }
}

inline double normFromPlain (const ParamSpec& s, double p)
{
    switch (s.kind)
    {
        case Kind::Log: return clamp01 (std::log (p / s.lo) / std::log (s.hi / s.lo));
        default: return clamp01 ((p - s.lo) / (s.hi - s.lo));
    }
}

inline double defaultNorm (const ParamSpec& s) { return normFromPlain (s, s.def); }

inline std::string formatPlain (const ParamSpec& s, double p)
{
    char buf[48];
    if (s.kind == Kind::Toggle || s.kind == Kind::List)
    {
        const int i = (int) (p + 0.5);
        if (s.labels && i >= 0 && i < s.steps) return s.labels[i];
        std::snprintf (buf, sizeof buf, "%d", i);
        return buf;
    }
    switch (s.fmt)
    {
        case Fmt::Hz:
            if (p >= 1000) std::snprintf (buf, sizeof buf, "%.2f kHz", p / 1000);
            else if (p >= 100) std::snprintf (buf, sizeof buf, "%.0f Hz", p);
            else std::snprintf (buf, sizeof buf, "%.1f Hz", p);
            break;
        case Fmt::Db: std::snprintf (buf, sizeof buf, "%+.1f dB", p); break;
        case Fmt::DbPlain: std::snprintf (buf, sizeof buf, "%.1f dB", p); break;
        case Fmt::Percent: std::snprintf (buf, sizeof buf, "%.0f%%", p * 100); break;
        case Fmt::SignedPercent:
            if (std::fabs (p) < 0.005) std::snprintf (buf, sizeof buf, "C");
            else std::snprintf (buf, sizeof buf, "%c%.0f", p < 0 ? 'L' : 'R', std::fabs (p) * 100);
            break;
        case Fmt::Ms: std::snprintf (buf, sizeof buf, p >= 100 ? "%.0f ms" : "%.1f ms", p); break;
        case Fmt::Int0: std::snprintf (buf, sizeof buf, "%.0f", p); break;
        case Fmt::Times: std::snprintf (buf, sizeof buf, "%.2fx", p); break;
        default: std::snprintf (buf, sizeof buf, "%.2f", p); break;
    }
    return buf;
}

inline bool parsePlain (const ParamSpec& s, const char* text, double& plain)
{
    if (!text) return false;
    if ((s.kind == Kind::Toggle || s.kind == Kind::List) && s.labels)
        for (int i = 0; i < s.steps; ++i)
            if (std::strcmp (text, s.labels[i]) == 0) { plain = i; return true; }
    char* end = nullptr;
    double v = std::strtod (text, &end);
    if (end == text) return false;
    if (s.fmt == Fmt::Hz && (std::strchr (text, 'k') || std::strchr (text, 'K'))) v *= 1000;
    if (s.fmt == Fmt::Percent) v /= 100;
    if (s.fmt == Fmt::SignedPercent)
    {
        v /= 100;
        if (std::strchr (text, 'L') || std::strchr (text, 'l')) v = -std::fabs (v);
    }
    if (s.kind == Kind::Int || s.kind == Kind::List || s.kind == Kind::Toggle) v = std::floor (v + 0.5);
    plain = v < s.lo ? s.lo : (v > s.hi ? s.hi : v);
    return true;
}

// ---- Plain-valued settings the sound engine reads ---------------------------------------

struct BandSet { double squeeze = 0.35; };

struct Settings
{
    double inputDb = 0, squeeze = 0.35;
    int mode = 0;
    double outputDb = 0, ceilingDb = -0.3;
    double colorAmt = 0; int colorType = 0;
    bool autoGain = false, delta = false, bypass = false;
    double attackMs = 10, releaseScale = 1, kneeDb = 12, link = 1, sideHpf = 20;
    int oversample = 1;           // 0..3 = 1x, 2x, 4x, 8x
    double ceilRelMs = 80;
    bool mbOn = false;
    double xo[3] = { 50, 100, 250 };
    BandSet band[kBands];
    int meterWin = 0;
    // sidechain ducker
    bool duckOn = false;
    int duckSrc = 0;              // 0 = sidechain input, 1 = the main input
    double duckDepthDb = 9, duckThreshDb = -30, duckAttackMs = 1, duckReleaseMs = 150, duckHoldMs = 20;
    double duckKeyHpf = 20, duckKeyLpf = 20000;
    bool duckListen = false;
    int duckLook = 0;             // 0..2 = off, 1 ms, 2 ms
    bool duckBand[kBands] = { true, true, false, false };
};

inline void applyPlain (Settings& st, int id, double p)
{
    switch (id)
    {
        case pInput: st.inputDb = p; break;
        case pSqueeze: st.squeeze = p; break;
        case pMode: st.mode = (int) (p + 0.5); break;
        case pOutput: st.outputDb = p; break;
        case pCeiling: st.ceilingDb = p; break;
        case pColorAmt: st.colorAmt = p; break;
        case pColorType: st.colorType = (int) (p + 0.5); break;
        case pAuto: st.autoGain = p > 0.5; break;
        case pDelta: st.delta = p > 0.5; break;
        case pBypass: st.bypass = p > 0.5; break;
        case pAttack: st.attackMs = p; break;
        case pRelease: st.releaseScale = p; break;
        case pKnee: st.kneeDb = p; break;
        case pLink: st.link = p; break;
        case pSideHpf: st.sideHpf = p; break;
        case pOversample: st.oversample = (int) (p + 0.5); break;
        case pCeilRel: st.ceilRelMs = p; break;
        case pMbOn: st.mbOn = p > 0.5; break;
        case pXo1: st.xo[0] = p; break;
        case pXo2: st.xo[1] = p; break;
        case pXo3: st.xo[2] = p; break;
        case pMeterWin: st.meterWin = (int) (p + 0.5); break;
        case pDuckOn: st.duckOn = p > 0.5; break;
        case pDuckSrc: st.duckSrc = (int) (p + 0.5); break;
        case pDuckDepth: st.duckDepthDb = p; break;
        case pDuckThresh: st.duckThreshDb = p; break;
        case pDuckAttack: st.duckAttackMs = p; break;
        case pDuckRelease: st.duckReleaseMs = p; break;
        case pDuckHold: st.duckHoldMs = p; break;
        case pDuckKeyHpf: st.duckKeyHpf = p; break;
        case pDuckKeyLpf: st.duckKeyLpf = p; break;
        case pDuckListen: st.duckListen = p > 0.5; break;
        case pDuckLook: st.duckLook = (int) (p + 0.5); break;
        default:
            if (id >= pBandSq0 && id < pBandSq0 + kBands) st.band[id - pBandSq0].squeeze = p;
            else if (id >= pDuckBand0 && id < pDuckBand0 + kBands) st.duckBand[id - pDuckBand0] = p > 0.5;
            break;
    }
}

inline void applyNormalized (Settings& st, int id, double n)
{
    if (const ParamSpec* s = findSpec (id)) applyPlain (st, id, plainFromNorm (*s, n));
}

inline Settings defaultSettings()
{
    Settings st;
    for (const auto& s : allSpecs()) applyPlain (st, s.id, s.def);
    return st;
}

}} // namespace liberty::lim
