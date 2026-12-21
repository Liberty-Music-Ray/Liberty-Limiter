#include "ui_core.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "logo_image.h"

namespace liberty { namespace ui {

namespace {

// Palette (the logo colours).
constexpr unsigned BG = 0x0C0A12, PANEL = 0x15121B, EDGE = 0x2B2237, TRACK = 0x2C2638, BODY = 0x0F0C14;
constexpr unsigned TEXT = 0xDEDAE6, MUTED = 0x7B7488;
constexpr unsigned CYAN = 0x19F0FF, GREEN = 0x39FF6A, MAGENTA = 0xE81FC0, VIOLET = 0x8C6BFF, ORANGE = 0xFF5A2E, YELLOW = 0xFFEA1A;
constexpr unsigned BLUE = 0x3D7BFF;
constexpr unsigned kBandColours[4] = { BLUE, ORANGE, YELLOW, GREEN };
constexpr float kPi = 3.14159265f;

unsigned lerpColour (unsigned a, unsigned b, float t)
{
    auto ch = [&] (int sh) { return (unsigned) std::lround (((a >> sh) & 255) * (1 - t) + ((b >> sh) & 255) * t) & 255u; };
    return (ch (16) << 16) | (ch (8) << 8) | ch (0);
}

unsigned logoColour (float t)
{
    static const struct { float at; unsigned col; } stops[4] = { { 0.0f, MAGENTA }, { 0.30f, GREEN }, { 0.56f, CYAN }, { 0.90f, YELLOW } };
    if (t <= stops[0].at) return stops[0].col;
    for (int i = 1; i < 4; ++i)
        if (t <= stops[i].at) return lerpColour (stops[i - 1].col, stops[i].col, (t - stops[i - 1].at) / (stops[i].at - stops[i - 1].at));
    return stops[3].col;
}

constexpr const char* kLinkUrl = "https://hyperfollow.com/LibertyMusicRay";
constexpr const char* kVersionLine = "Liberty Music Ray  |  Liberty Limiter 1.0.0  |  VST is a registered trademark of Steinberg Media Technologies GmbH";

enum Action
{
    aPresetPrev = 1, aPresetNext, aPresetOpen, aSave, aAB, aUndo, aRedo, aLoadPreset, aEntryCategory, aEntryOk, aEntryCancel,
    aMenuNone, aLink, aResetPeak, aResetInt, aToggleAdv
};

constexpr float kHistX = 692.0f, kHistW = 170.0f;
constexpr float kGraphMinDb = -90.0f;


} // namespace

LimUi::LimUi (Host* host) : host_ (host)
{
    st_ = lim::defaultSettings();
    anaIn_.assign (kPts, -200.0f);
    anaOut_.assign (kPts, -200.0f);
    fft_.init (kFft);
    win_.resize ((size_t) kFft);
    for (int i = 0; i < kFft; ++i) win_[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979 * i / kFft);
    buf_.assign ((size_t) kFft, dsp::Cx());
    tmp_.assign ((size_t) kFft, 0.0f);
}

// ---------------------------------------------------------------------------------------------
// state helpers

double LimUi::plain (int id)
{
    const lim::ParamSpec* s = lim::findSpec (id);
    return s ? lim::plainFromNorm (*s, host_->get (id)) : 0.0;
}

void LimUi::setPlain (int id, double v)
{
    const lim::ParamSpec* s = lim::findSpec (id);
    if (s) host_->set (id, lim::normFromPlain (*s, v));
}

void LimUi::refreshSettings()
{
    for (const auto& s : lim::allSpecs()) lim::applyNormalized (st_, s.id, host_->get (s.id));
}

void LimUi::cycleParam (int id, int dir)
{
    const lim::ParamSpec* s = lim::findSpec (id);
    if (!s) return;
    const int n = s->kind == lim::Kind::Toggle ? 2 : s->steps;
    if (n < 2) return;
    int v = (int) std::floor (plain (id) + 0.5);
    v = ((v + dir) % n + n) % n;
    host_->begin (id);
    setPlain (id, v);
    host_->end (id);
    host_->commitUndo();
}

// ---------------------------------------------------------------------------------------------
// presets

void LimUi::rebuildPresetList()
{
    presets_ = lim::factoryPresets();
    for (auto& p : lim::loadUserPresets()) presets_.push_back (std::move (p));
    const auto& cats = lim::presetCategories();
    auto catIdx = [&] (const std::string& c) { for (size_t i = 0; i < cats.size(); ++i) if (cats[i] == c) return (int) i; return 99; };
    std::stable_sort (presets_.begin(), presets_.end(), [&] (const lim::Preset& a, const lim::Preset& b) { return catIdx (a.category) < catIdx (b.category); });
    presetsLoaded_ = true;
}

void LimUi::stepPreset (int dir)
{
    if (!presetsLoaded_) rebuildPresetList();
    if (presets_.empty()) return;
    const std::string cur = host_->presetName();
    int idx = -1;
    for (size_t i = 0; i < presets_.size(); ++i) if (presets_[i].name == cur) { idx = (int) i; break; }
    const int n = (int) presets_.size();
    idx = idx < 0 ? (dir > 0 ? 0 : n - 1) : ((idx + dir) % n + n) % n;
    host_->applyPreset (presets_[(size_t) idx]);
}

void LimUi::openPresetBrowser()
{
    rebuildPresetList();
    std::vector<MenuItem> items;
    for (const auto& cat : lim::presetCategories())
    {
        bool header = false;
        for (size_t i = 0; i < presets_.size(); ++i)
        {
            if (presets_[i].category != cat) continue;
            if (!header) { items.push_back ({ cat, aMenuNone, 0, true }); header = true; }
            items.push_back ({ presets_[i].name, aLoadPreset, (int) i, false });
        }
    }
    openMenu (344, 48, std::move (items));
}

void LimUi::openMenu (float x, float y, std::vector<MenuItem> items)
{
    menu_.items = std::move (items);
    menu_.scroll = 0;
    const float w = 200;
    const int rows = std::min<int> ((int) menu_.items.size(), 22);
    const float h = rows * menu_.rowH + 8;
    menu_.r = { std::min (x, kW - w - 8), std::min (y, kH - h - 8), w, h };
    menu_.open = true;
}

void LimUi::openEntry (int kind, const std::string& title, const std::string& text, int paramId)
{
    entry_ = Entry();
    entry_.open = true;
    entry_.kind = kind;
    entry_.title = title;
    entry_.text = text;
    entry_.paramId = paramId;
    entry_.category = "Custom";
    entry_.hint = kind == 0 ? "Type a name and press Enter" : "Type a value and press Enter";
}

void LimUi::commitEntry()
{
    if (!entry_.open) return;
    if (entry_.kind == 0)
    {
        std::string name = entry_.text;
        while (!name.empty() && name.back() == ' ') name.pop_back();
        if (name.empty()) { entry_.error = "Enter a name first"; return; }
        if (lim::userPresetExists (entry_.category, name) && !entry_.overwriteArmed)
        {
            entry_.overwriteArmed = true;
            entry_.error = "That name exists. Press Enter again to overwrite.";
            return;
        }
        std::string err;
        if (!lim::saveUserPreset (host_->currentPreset (name, entry_.category), true, &err))
        {
            entry_.error = "Could not save: " + err;
            return;
        }
        host_->setPresetName (name);
        rebuildPresetList();
        flash_ = "Saved preset \"" + name + "\"";
        flashTicks_ = 75;
        entry_.open = false;
    }
    else
    {
        const lim::ParamSpec* s = lim::findSpec (entry_.paramId);
        double v = 0;
        if (s && lim::parsePlain (*s, entry_.text.c_str(), v))
        {
            if (entry_.paramId >= lim::pXo1 && entry_.paramId <= lim::pXo3) v = clampCrossover (entry_.paramId - lim::pXo1, v);
            host_->begin (entry_.paramId); setPlain (entry_.paramId, v); host_->end (entry_.paramId);
            host_->commitUndo();
            entry_.open = false;
        }
        else entry_.error = "Could not read that value";
    }
}

// Keeps the three splits in order (each at least a third of an octave above the one before).
double LimUi::clampCrossover (int i, double f)
{
    const lim::ParamSpec* s = lim::findSpec (lim::pXo1 + i);
    double lo = s ? s->lo : 20, hi = s ? s->hi : 20000;
    const double gap = 1.26;
    if (i > 0) lo = std::max (lo, plain (lim::pXo1 + i - 1) * gap);
    if (i < 2) hi = std::min (hi, plain (lim::pXo1 + i + 1) / gap);
    return std::max (lo, std::min (hi, f));
}

// ---------------------------------------------------------------------------------------------
// actions

void LimUi::perform (int action, int arg, bool right)
{
    (void) right;
    switch (action)
    {
        case aPresetPrev: stepPreset (-1); break;
        case aPresetNext: stepPreset (1); break;
        case aPresetOpen: openPresetBrowser(); break;
        case aSave: openEntry (0, "Save preset", host_->presetName() == "Init" ? "" : host_->presetName(), 0); break;
        case aAB: host_->toggleAB(); break;
        case aUndo: host_->undo(); break;
        case aRedo: host_->redo(); break;
        case aLoadPreset:
            if (arg >= 0 && arg < (int) presets_.size()) host_->applyPreset (presets_[(size_t) arg]);
            break;
        case aEntryCategory:
            entry_.category = lim::presetCategories()[(size_t) arg];
            entry_.overwriteArmed = false;
            entry_.error.clear();
            break;
        case aEntryOk: commitEntry(); break;
        case aEntryCancel: entry_.open = false; break;
        case aLink: host_->openUrl (kLinkUrl); break;
        case aResetPeak: if (host_->meters()) host_->meters()->resetPeak.store (true); outHoldReset_ = true; break;
        case aToggleAdv: advOpen_ = !advOpen_; break;
        case aResetInt: if (host_->meters()) host_->meters()->resetIntegrated.store (true); break;
        default: break;
    }
}

// ---------------------------------------------------------------------------------------------
// graph mapping and analyzer

float LimUi::xOfFreq (double f) const
{
    const double t = std::log (std::max (20.0, std::min (20000.0, f)) / 20.0) / std::log (1000.0);
    return plot_.x + (float) t * plot_.w;
}

double LimUi::freqOfX (float x) const
{
    const double t = std::max (0.0, std::min (1.0, (double) ((x - plot_.x) / plot_.w)));
    return 20.0 * std::pow (1000.0, t);
}

void LimUi::analyze (const lim::SampleRing& ring, std::vector<float>& out, bool& fresh)
{
    const int n = kFft;
    fresh = false;
    if (!ring.latest (tmp_.data(), n)) return;
    fresh = true;
    for (int i = 0; i < n; ++i) { buf_[(size_t) i].r = tmp_[(size_t) i] * win_[(size_t) i]; buf_[(size_t) i].i = 0; }
    fft_.forward (buf_.data());
    const double fs = host_->meters() ? host_->meters()->sampleRate.load() : 48000.0;
    double wsum = 0;
    for (double v : win_) wsum += v;
    const double norm = 2.0 / wsum;
    const double binHz = fs / n;
    const double step = std::pow (1000.0, 1.0 / (kPts - 1));
    auto binDb = [&] (int b)
    {
        b = std::max (1, std::min (n / 2 - 1, b));
        const double m = std::sqrt (buf_[(size_t) b].r * buf_[(size_t) b].r + buf_[(size_t) b].i * buf_[(size_t) b].i) * norm;
        return 20.0 * std::log10 (m + 1e-9);
    };
    for (int i = 0; i < kPts; ++i)
    {
        const double f = 20.0 * std::pow (1000.0, (double) i / (kPts - 1));
        if (f >= fs * 0.5) { out[(size_t) i] = std::max (-200.0f, out[(size_t) i] - 3.0f); continue; }
        const double lo = f / std::sqrt (step), hi = f * std::sqrt (step);
        const int b0 = (int) std::floor (lo / binHz), b1 = (int) std::ceil (hi / binHz);
        double db;
        if (b1 - b0 < 2)
        {
            const double pos = f / binHz;
            const int b = (int) std::floor (pos);
            const double t = pos - b;
            db = binDb (b) * (1 - t) + binDb (b + 1) * t;
        }
        else
        {
            double p = 0;
            int cnt = 0;
            for (int b = b0; b <= b1; ++b) { p += std::pow (10.0, binDb (b) / 10.0); ++cnt; }
            db = 10.0 * std::log10 (p / cnt + 1e-20);
        }
        db += 4.5 * std::log2 (f / 1000.0);   // pink-noise style tilt so music looks level across the graph
        float& o = out[(size_t) i];
        if (o < -150.0f) o = (float) db;
        else o += ((float) db - o) * ((float) db > o ? 0.6f : 0.12f);
    }
}

void LimUi::updateAnalyzer()
{
    lim::Meters* m = host_->meters();
    if (!m) return;
    const uint64_t wi = m->inRing.written(), wo = m->outRing.written();
    bool f1 = false, f2 = false;
    if (wi != lastIn_) analyze (m->inRing, anaIn_, f1);
    if (wo != lastOut_) analyze (m->outRing, anaOut_, f2);
    lastIn_ = wi; lastOut_ = wo;
}

void LimUi::tick()
{
    refreshSettings();
    lim::Meters* m = host_->meters();
    if (!m) return;
    const uint64_t wi = m->inRing.written();
    if (wi == lastIn_)
    {
        for (auto& v : anaIn_) v = v < -150.0f ? -200.0f : v - 1.5f;
        for (auto& v : anaOut_) v = v < -150.0f ? -200.0f : v - 1.5f;
    }
    else updateAnalyzer();
    const float a = m->inPeakDb.load(), b = m->outPeakDb.load(), g = m->grDb.load();
    meterIn_ = a > meterIn_ ? a : meterIn_ - 1.2f;
    meterOut_ = b > meterOut_ ? b : meterOut_ - 1.2f;
    grShown_ = g > grShown_ ? g : grShown_ - 0.6f;
    holdIn_ = std::max (holdIn_ - 0.15f, meterIn_);
    holdOut_ = std::max (holdOut_ - 0.15f, meterOut_);
    for (int i = 0; i < 4; ++i)
    {
        const float v = m->bandGrDb[i].load();
        bandGr_[i] = v > bandGr_[i] ? v : bandGr_[i] - 0.5f;
        if (bandGr_[i] < 0) bandGr_[i] = 0;
        const float d = m->duckDb[i].load();
        duckShown_[i] = d > duckShown_[i] ? d : std::max (0.0f, duckShown_[i] - 0.6f);
    }
    if (grShown_ < 0) grShown_ = 0;
    { const float k = m->keyDb.load(); keyShown_ = k > keyShown_ ? k : keyShown_ - 1.5f; }
    if (flashTicks_ > 0) --flashTicks_;
    outHoldReset_ = false;
}

// ---------------------------------------------------------------------------------------------
// drawing helpers

void LimUi::panel (Canvas& c, const Rect& r, const char* title)
{
    c.fillRect (r.x, r.y, r.w, r.h, 10, PANEL);
    c.strokeRect (r.x + 0.5f, r.y + 0.5f, r.w - 1, r.h - 1, 10, 1, EDGE);
    c.text (title, r.x + 14, r.y + 6, 240, 22, 11.5f, true, Align::Left, MUTED);
}

void LimUi::chip (Canvas& c, const Rect& r, const char* label, bool on, unsigned colour, Kind kind, int a, int b, bool bold)
{
    const bool hot = hoverHit_ >= 0 && hoverHit_ < (int) hits_.size() && hits_[(size_t) hoverHit_].kind == kind && hits_[(size_t) hoverHit_].a == a && hits_[(size_t) hoverHit_].b == b && hits_[(size_t) hoverHit_].r.x == r.x;
    c.fillRect (r.x, r.y, r.w, r.h, 7, on ? colour : BODY, on ? 0.22f : 1.0f);
    c.strokeRect (r.x + 0.5f, r.y + 0.5f, r.w - 1, r.h - 1, 7, 1, on ? colour : (hot ? 0x4A3F5E : EDGE), on ? 0.9f : 1.0f);
    c.text (label, r.x, r.y, r.w, r.h, 12, bold, Align::Center, on ? 0xFFFFFF : (hot ? TEXT : 0xB8B2C6));
    addHit (r, kind, a, b);
}

// Both options always visible, the active one lit.
void LimUi::segmented (Canvas& c, const Rect& r, int id, unsigned colour0, unsigned colour1)
{
    const lim::ParamSpec* s = lim::findSpec (id);
    if (!s || s->steps != 2 || !s->labels) return;
    const int cur = plainInt (id);
    c.fillRect (r.x, r.y, r.w, r.h, 8, BODY);
    c.strokeRect (r.x + .5f, r.y + .5f, r.w - 1, r.h - 1, 8, 1, EDGE);
    const float hw = r.w * 0.5f;
    for (int i = 0; i < 2; ++i)
    {
        const Rect seg { r.x + 2 + i * (hw - 1), r.y + 2, hw - 3, r.h - 4 };
        const bool on = cur == i;
        if (on) c.fillRect (seg.x, seg.y, seg.w, seg.h, 6, i == 0 ? colour0 : colour1, 0.9f);
        c.text (s->labels[i], seg.x, seg.y, seg.w, seg.h, 12, on, Align::Center, on ? 0x0C0A12 : 0x8F89A0);
        addHit (seg, kSet, id, i);
    }
}

void LimUi::cycleChip (Canvas& c, const Rect& r, int id, const char* prefix, unsigned colour)
{
    const lim::ParamSpec* s = lim::findSpec (id);
    if (!s) return;
    const double p = plain (id);
    std::string label = prefix ? std::string (prefix) : std::string();
    label += s->labels ? s->labels[(int) std::floor (p + 0.5)] : lim::formatPlain (*s, p).c_str();
    const bool on = s->kind == lim::Kind::Toggle && p > 0.5;
    chip (c, r, label.c_str(), on, colour, kCycle, id);
}

// A toggle with a small warm orange LED: dark when off, glowing when on.
void LimUi::ledChip (Canvas& c, const Rect& r, const char* label, bool on, int paramId)
{
    const bool hot = hoverHit_ >= 0 && hoverHit_ < (int) hits_.size() && hits_[(size_t) hoverHit_].kind == kCycle && hits_[(size_t) hoverHit_].a == paramId;
    constexpr unsigned LED = 0xFF8A1E;
    c.fillRect (r.x, r.y, r.w, r.h, 7, BODY);
    c.strokeRect (r.x + 0.5f, r.y + 0.5f, r.w - 1, r.h - 1, 7, 1, on ? 0x7A4A1A : (hot ? 0x4A3F5E : EDGE));
    const float lx = r.x + 12, ly = r.y + r.h * 0.5f;
    if (on)
    {
        c.fillCircle (lx, ly, 8, LED, 0.18f);
        c.fillCircle (lx, ly, 5, LED, 1.0f);
        c.fillCircle (lx - 1, ly - 1.2f, 1.8f, 0xFFE2B8, 0.9f);
    }
    else
    {
        c.fillCircle (lx, ly, 5, 0x2A2230);
        c.strokeCircle (lx, ly, 5, 1, 0x3C3346);
    }
    c.text (label, r.x + 22, r.y, r.w - 24, r.h, 12, on, Align::Center, on ? 0xFFFFFF : (hot ? TEXT : 0xB8B2C6));
    addHit (r, kCycle, paramId);
}

void LimUi::knob (Canvas& c, float cx, float cy, int id, const char* label, bool dim, unsigned colour)
{
    const lim::ParamSpec* s = lim::findSpec (id);
    if (!s) return;
    const float r = 22.0f;
    const double n = host_->get (id);
    const double p = lim::plainFromNorm (*s, n);
    const float alpha = dim ? 0.4f : 1.0f;
    c.text (label, cx - 36, cy - r - 22, 72, 16, 11, true, Align::Center, MUTED, alpha);
    c.fillCircle (cx, cy, r - 5, BODY);
    c.strokeCircle (cx, cy, r - 5, 1, EDGE);
    const float a0 = 135.0f, sweep = 270.0f;
    c.arc (cx, cy, r, a0, a0 + sweep, 4, TRACK);
    const bool bipolar = s->lo < 0 && s->hi > 0 && std::fabs (s->lo + s->hi) < 1e-9;
    const float aMid = a0 + sweep * 0.5f, aVal = a0 + sweep * (float) n;
    if (bipolar)
    {
        if (std::fabs (aVal - aMid) > 0.6f) c.arc (cx, cy, r, std::min (aMid, aVal), std::max (aMid, aVal), 4, colour, alpha);
    }
    else if (aVal - a0 > 0.6f) c.arc (cx, cy, r, a0, aVal, 4, colour, alpha);
    const float ang = aVal * kPi / 180.0f;
    c.line (cx + std::cos (ang) * (r - 14), cy + std::sin (ang) * (r - 14), cx + std::cos (ang) * (r - 6), cy + std::sin (ang) * (r - 6), 2.5f, 0xFFFFFF, alpha);
    c.text (lim::formatPlain (*s, p).c_str(), cx - 40, cy + r + 2, 80, 16, 11.5f, false, Align::Center, dim ? MUTED : TEXT);
    addHit ({ cx - 34, cy - r - 22, 68, r * 2 + 42 }, kKnob, id);
}

void LimUi::gradientText (Canvas& c, const char* text, float x, float y, float h, float size, float t0, float t1)
{
    const int n = (int) std::strlen (text);
    std::vector<float> w ((size_t) n);
    float total = 0;
    for (int i = 0; i < n; ++i)
    {
        char s1[2] = { text[i], 0 };
        w[(size_t) i] = c.textWidth (s1, size, true) + (text[i] == ' ' ? 0.0f : size * 0.04f);
        total += w[(size_t) i];
    }
    float cx = x;
    for (int i = 0; i < n; ++i)
    {
        const float mid = (cx - x + w[(size_t) i] * 0.5f) / (total > 0 ? total : 1.0f);
        char s1[2] = { text[i], 0 };
        if (text[i] != ' ') c.text (s1, cx, y, w[(size_t) i] + 6, h, size, true, Align::Left, logoColour (t0 + (t1 - t0) * mid));
        cx += w[(size_t) i];
    }
}

void LimUi::drawLogo (Canvas& c)
{
    const float size = 22;
    const float wl = c.textWidth ("LIBERTY", size, true) + 7 * size * 0.04f, ws = c.textWidth (" ", size, true), we = c.textWidth ("LIMITER", size, true) + 7 * size * 0.04f;
    const float total = wl + ws + we;
    gradientText (c, "LIBERTY", 16, 10, 34, size, 0.0f, wl / total);
    gradientText (c, "LIMITER", 16 + wl + ws, 10, 34, size, (wl + ws) / total, 1.0f);
}

void LimUi::drawFooter (Canvas& c)
{
    c.text (kVersionLine, 16, 748, 900, 16, 9.5f, false, Align::Left, 0x5A5368);
    const Rect b { 984, 746, 180, 20 };
    const bool hot = hoverHit_ >= 0 && hoverHit_ < (int) hits_.size() && hits_[(size_t) hoverHit_].a == aLink && hits_[(size_t) hoverHit_].kind == kAction;
    c.fillRect (b.x, b.y, b.w, b.h, 10, hot ? 0x241C30 : BODY);
    c.strokeRect (b.x + .5f, b.y + .5f, b.w - 1, b.h - 1, 10, 1, hot ? GREEN : EDGE);
    c.drawImage (kLogoPixels, kLogoW, kLogoH, b.x + 5, b.y + 2, 16, 16, 1.0f);
    c.text ("Music, presets, repos", b.x + 28, b.y, b.w - 34, b.h, 10.5f, true, Align::Left, hot ? 0xFFFFFF : 0xB8B2C6);
    addHit (b, kAction, aLink);
}

// ---------------------------------------------------------------------------------------------
// header

void LimUi::seekFromX (float x)
{
    const int n = host_->historySize();
    if (n < 2) return;
    const float t = std::max (0.0f, std::min (1.0f, (toLogical (x, 0).x - kHistX) / kHistW));
    host_->seekHistory ((int) std::floor (t * (float) (n - 1) + 0.5f));
}

void LimUi::drawHistory (Canvas& c)
{
    const int n = host_->historySize(), pos = host_->historyPos();
    char label[32];
    std::snprintf (label, sizeof label, "History %d/%d", pos + 1, n);
    c.text (label, 616, 43, 74, 18, 9.5f, false, Align::Left, n > 1 ? 0xB8B2C6 : MUTED);
    const float ty = 52.0f;
    c.fillRect (kHistX, ty - 2, kHistW, 4, 2, EDGE);
    const float t = n > 1 ? (float) pos / (float) (n - 1) : 0.0f;
    if (n > 1) c.fillRect (kHistX, ty - 2, std::max (4.0f, kHistW * t), 4, 2, CYAN, 0.8f);
    c.fillCircle (kHistX + kHistW * t, ty, 5, n > 1 ? 0xFFFFFF : MUTED);
    addHit ({ kHistX - 6, 42, kHistW + 12, 20 }, kHistory, 0);
}

void LimUi::drawHeader (Canvas& c)
{
    drawLogo (c);
    const Rect prev { 300, 12, 28, 28 }, name { 334, 12, 246, 28 }, next { 586, 12, 28, 28 };
    c.fillRect (prev.x, prev.y, prev.w, prev.h, 7, BODY); c.strokeRect (prev.x + .5f, prev.y + .5f, prev.w - 1, prev.h - 1, 7, 1, EDGE);
    c.fillRect (next.x, next.y, next.w, next.h, 7, BODY); c.strokeRect (next.x + .5f, next.y + .5f, next.w - 1, next.h - 1, 7, 1, EDGE);
    Pt l[3] = { { prev.x + 17, prev.y + 8 }, { prev.x + 17, prev.y + 20 }, { prev.x + 9, prev.y + 14 } };
    Pt rr[3] = { { next.x + 11, next.y + 8 }, { next.x + 11, next.y + 20 }, { next.x + 19, next.y + 14 } };
    c.fillPolygon (l, 3, TEXT); c.fillPolygon (rr, 3, TEXT);
    addHit (prev, kAction, aPresetPrev); addHit (next, kAction, aPresetNext);
    c.fillRect (name.x, name.y, name.w, name.h, 7, BODY); c.strokeRect (name.x + .5f, name.y + .5f, name.w - 1, name.h - 1, 7, 1, EDGE);
    c.text (host_->presetName().c_str(), name.x + 12, name.y, name.w - 36, name.h, 13, true, Align::Left, TEXT);
    Pt dn[3] = { { name.x + name.w - 22, name.y + 11 }, { name.x + name.w - 10, name.y + 11 }, { name.x + name.w - 16, name.y + 18 } };
    c.fillPolygon (dn, 3, MUTED);
    addHit (name, kAction, aPresetOpen);

    chip (c, { 624, 12, 54, 28 }, "Save", false, CYAN, kAction, aSave);
    // A/B: both letters shown, the active one lit
    const Rect ab { 684, 12, 62, 28 };
    const bool isB = host_->abSlot() == 1;
    c.fillRect (ab.x, ab.y, ab.w, ab.h, 7, BODY); c.strokeRect (ab.x + .5f, ab.y + .5f, ab.w - 1, ab.h - 1, 7, 1, VIOLET, 0.8f);
    c.fillRect (ab.x + (isB ? 31 : 2), ab.y + 2, 29, ab.h - 4, 5, VIOLET, 0.55f);
    c.text ("A", ab.x + 2, ab.y, 29, ab.h, 13, true, Align::Center, isB ? MUTED : 0xFFFFFF);
    c.text ("B", ab.x + 31, ab.y, 29, ab.h, 13, true, Align::Center, isB ? 0xFFFFFF : MUTED);
    addHit (ab, kAction, aAB);
    chip (c, { 752, 12, 50, 28 }, "Undo", false, CYAN, kAction, aUndo);
    chip (c, { 808, 12, 50, 28 }, "Redo", false, CYAN, kAction, aRedo);
    drawHistory (c);
    cycleChip (c, { 1070, 12, 94, 28 }, lim::pBypass, "Bypass ", ORANGE);
}

// ---------------------------------------------------------------------------------------------
// graph: input (magenta, behind) and output (cyan, in front), four band regions with gain reduction

void LimUi::drawGraph (Canvas& c)
{
    const Rect g { 16, 64, 860, 292 };
    c.fillRect (g.x, g.y, g.w, g.h, 10, BODY);
    c.strokeRect (g.x + .5f, g.y + .5f, g.w - 1, g.h - 1, 10, 1, EDGE);
    plot_ = { g.x + 12, g.y + 34, g.w - 12 - 40, g.h - 34 - 24 };

    const bool mb = st_.mbOn;
    c.text (mb ? "Multiband on: drag the lines to move the splits" : "Full band. Turn Multiband on to work each region on its own", g.x + 14, g.y + 7, 480, 20, 11, false, Align::Left, MUTED);
    c.fillCircle (g.x + g.w - 196, g.y + 18, 5, MAGENTA);
    c.text ("Input", g.x + g.w - 186, g.y + 6, 70, 24, 11.5f, false, Align::Left, TEXT);
    c.fillCircle (g.x + g.w - 108, g.y + 18, 5, CYAN);
    c.text ("Output", g.x + g.w - 98, g.y + 6, 70, 24, 11.5f, false, Align::Left, TEXT);

    c.pushClip (g.x + 1, g.y + 1, g.w - 2, g.h - 2);

    // band regions: 0-50, 50-100, 100-250 and 250 up to the top of the range
    double edges[5] = { 20.0, plain (lim::pXo1), plain (lim::pXo2), plain (lim::pXo3), 20000.0 };
    const double fs = host_->meters() ? host_->meters()->sampleRate.load() : 48000.0;
    edges[4] = std::min (20000.0, fs * 0.5);
    const float yTop = plot_.y, yBot = plot_.y + plot_.h;
    for (int b = 0; b < 4; ++b)
    {
        const float x0 = xOfFreq (edges[b]), x1 = xOfFreq (edges[b + 1]);
        const unsigned col = kBandColours[b];
        if (mb) c.fillRect (x0, yTop, x1 - x0, plot_.h, 0, col, b % 2 ? 0.07f : 0.035f);
        // gain reduction hangs from the top of the region: 18 dB fills the whole height
        const float gr = mb ? bandGr_[b] : (b == 0 ? grShown_ : 0.0f);
        const float x0g = mb ? x0 : xOfFreq (20), x1g = mb ? x1 : xOfFreq (20000);
        if (gr > 0.05f && (mb || b == 0))
        {
            const float h = std::min (1.0f, gr / 18.0f) * plot_.h;
            c.fillRect (x0g, yTop, x1g - x0g, h, 0, mb ? col : ORANGE, 0.18f);
            c.line (x0g, yTop + h, x1g, yTop + h, 2, mb ? col : ORANGE, 0.95f);
        }
        // duck amount rises from the bottom of the region (full width when the bands are off)
        {
            const bool all = !mb;
            const float dk = all ? duckShown_[0] : (st_.duckBand[b] ? duckShown_[b] : 0.0f);
            if (st_.duckOn && dk > 0.05f && (mb || b == 0))
            {
                const float xa = all ? xOfFreq (20) : x0, xb = all ? xOfFreq (20000) : x1;
                const float h = std::min (1.0f, dk / 18.0f) * plot_.h * 0.7f;
                c.fillRect (xa, yBot - h, xb - xa, h, 0, 0xFFFFFF, 0.14f);
                c.line (xa, yBot - h, xb, yBot - h, 2, 0xFFFFFF, 0.85f);
                char dt[32];
                std::snprintf (dt, sizeof dt, "Duck -%.1f", dk);
                c.text (dt, xa, yBot - 52, xb - xa, 16, 10, true, Align::Center, 0xFFFFFF, 0.9f);
            }
        }
        if (mb)
        {
            char t[48];
            std::snprintf (t, sizeof t, "Band %d  -%.1f dB", b + 1, bandGr_[b]);
            if (x1 - x0 > 110) c.text (t, x0, yTop + 4, x1 - x0, 16, 10.5f, true, Align::Center, col);
            else { char t2[24]; std::snprintf (t2, sizeof t2, "B%d -%.1f", b + 1, bandGr_[b]); c.text (t2, x0, yTop + 4, x1 - x0, 16, 10, true, Align::Center, col); }
        }
    }

    // grid
    static const double fl[] = { 20, 30, 40, 50, 60, 70, 80, 90, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000, 9000, 10000, 20000 };
    for (double f : fl)
    {
        const float x = xOfFreq (f);
        const bool major = f == 20 || f == 100 || f == 1000 || f == 10000 || f == 20000;
        c.line (x, yTop, x, yBot, 1, major ? 0x2B2237 : 0x1B1626);
    }
    static const struct { double f; const char* t; } fLabels[] = { { 20, "20" }, { 50, "50" }, { 100, "100" }, { 250, "250" }, { 500, "500" }, { 1000, "1k" }, { 2000, "2k" }, { 5000, "5k" }, { 10000, "10k" }, { 20000, "20k" } };
    for (const auto& fl2 : fLabels) c.text (fl2.t, xOfFreq (fl2.f) - 20, yBot + 4, 40, 16, 10.5f, false, Align::Center, MUTED);
    for (float d = 0; d >= kGraphMinDb + 1; d -= 20)
    {
        const float y = yTop + (-d / -kGraphMinDb) * plot_.h;
        char t[16]; std::snprintf (t, sizeof t, "%.0f", d);
        c.line (plot_.x, y, plot_.x + plot_.w, y, 1, 0x1B1626);
        c.text (t, plot_.x + plot_.w + 4, y - 8, 32, 16, 10, false, Align::Left, 0x6A3A66);
    }

    // traces. Input behind (magenta), output in front (cyan).
    auto trace = [&] (const std::vector<float>& d, unsigned col)
    {
        std::vector<Pt> pts;
        pts.reserve (kPts + 2);
        bool any = false;
        for (int i = 0; i < kPts; ++i)
        {
            const float db = d[(size_t) i];
            if (db > -150.0f) any = true;
            const float y = plot_.y + std::min (1.0f, std::max (0.0f, -db / -kGraphMinDb)) * plot_.h;
            pts.push_back ({ plot_.x + plot_.w * (float) i / (kPts - 1), y });
        }
        if (!any) return;
        std::vector<Pt> poly = pts;
        poly.push_back ({ plot_.x + plot_.w, yBot });
        poly.push_back ({ plot_.x, yBot });
        c.fillPolygon (poly.data(), (int) poly.size(), col, 0.16f);
        c.polyline (pts.data(), (int) pts.size(), 1.6f, col, 0.95f);
    };
    trace (anaIn_, MAGENTA);
    trace (anaOut_, CYAN);

    // crossover lines (draggable)
    for (int i = 0; i < 3; ++i)
    {
        const float x = xOfFreq (edges[i + 1]);
        const bool hot = hoverHit_ >= 0 && hoverHit_ < (int) hits_.size() && hits_[(size_t) hoverHit_].kind == kXover && hits_[(size_t) hoverHit_].a == i;
        const bool dragging = drag_.kind == 5 && drag_.band == i;
        c.line (x, yTop, x, yBot, hot || dragging ? 2.5f : 1.5f, 0xFFFFFF, mb ? (hot || dragging ? 0.95f : 0.55f) : 0.18f);
        c.fillRect (x - 4, yBot - 14, 8, 14, 3, 0xFFFFFF, mb ? 0.8f : 0.25f);
        char t[24];
        const double f = edges[i + 1];
        if (f >= 1000) std::snprintf (t, sizeof t, "%.2g kHz", f / 1000.0); else std::snprintf (t, sizeof t, "%.0f Hz", f);
        if (mb || hot || dragging) c.text (t, x - 36, yBot - 32, 72, 16, 10.5f, true, Align::Center, 0xFFFFFF, 0.9f);
        addHit ({ x - 7, yTop, 14, plot_.h }, kXover, i);
    }
    c.popClip();
}

// ---------------------------------------------------------------------------------------------
// level history: what went in (magenta line), what came out (cyan), reduction hanging from the top

void LimUi::drawScope (Canvas& c)
{
    const Rect g { 16, 362, 860, 100 };
    c.fillRect (g.x, g.y, g.w, g.h, 10, BODY);
    c.strokeRect (g.x + .5f, g.y + .5f, g.w - 1, g.h - 1, 10, 1, EDGE);
    c.text ("Level history (about 8 seconds)", g.x + 14, g.y + 5, 300, 18, 10.5f, false, Align::Left, MUTED);
    const Rect p { g.x + 40, g.y + 24, g.w - 52, g.h - 32 };
    c.pushClip (g.x + 1, g.y + 1, g.w - 2, g.h - 2);
    const float lo = -36.0f;
    auto yOf = [&] (float db) { return p.y + (1.0f - (std::max (lo, std::min (0.0f, db)) - lo) / -lo) * p.h; };
    for (float d : { 0.0f, -12.0f, -24.0f, -36.0f })
    {
        char t[16]; std::snprintf (t, sizeof t, "%.0f", d);
        c.line (p.x, yOf (d), p.x + p.w, yOf (d), 1, d == 0 ? 0x3A3050 : 0x1B1626);
        c.text (t, g.x + 4, yOf (d) - 8, 30, 16, 10, false, Align::Right, MUTED);
    }
    lim::Meters* m = host_->meters();
    if (m)
    {
        const int n = lim::Meters::kHist;
        const uint32_t head = m->hHead.load (std::memory_order_acquire);
        std::vector<Pt> in, out, gr;
        in.reserve ((size_t) n); out.reserve ((size_t) n); gr.reserve ((size_t) n + 2);
        for (int i = 0; i < n; ++i)
        {
            const uint32_t idx = (head + (uint32_t) i) % (uint32_t) n;   // oldest first
            if (in.empty() && m->hIn[idx].load (std::memory_order_relaxed) < -119.0f && m->hOut[idx].load (std::memory_order_relaxed) < -119.0f) continue;   // nothing recorded yet
            const float x = p.x + p.w * (float) i / (float) (n - 1);
            in.push_back ({ x, yOf (m->hIn[idx].load (std::memory_order_relaxed)) });
            out.push_back ({ x, yOf (m->hOut[idx].load (std::memory_order_relaxed)) });
            const float r = std::min (1.0f, std::max (0.0f, m->hGr[idx].load (std::memory_order_relaxed) / 18.0f));
            gr.push_back ({ x, p.y + r * p.h });
        }
        if (gr.size() > 2)
        {
            std::vector<Pt> poly;
            poly.push_back ({ gr.front().x, p.y });
            for (auto& q : gr) poly.push_back (q);
            poly.push_back ({ gr.back().x, p.y });
            c.fillPolygon (poly.data(), (int) poly.size(), ORANGE, 0.30f);
            c.polyline (gr.data(), (int) gr.size(), 1.4f, ORANGE, 0.9f);
            c.polyline (in.data(), (int) in.size(), 1.5f, MAGENTA, 0.9f);
            c.polyline (out.data(), (int) out.size(), 1.8f, CYAN, 1.0f);
        }
        // ceiling line
        const float yc = yOf ((float) st_.ceilingDb);
        c.line (p.x, yc, p.x + p.w, yc, 1, YELLOW, 0.6f);
    }
    c.text ("Reduction", p.x + 4, p.y + 2, 70, 14, 9.5f, true, Align::Left, ORANGE);
    c.popClip();
}

// ---------------------------------------------------------------------------------------------
// meters and loudness

void LimUi::drawMeters (Canvas& c)
{
    const Rect r { 888, 64, 276, 398 };
    c.fillRect (r.x, r.y, r.w, r.h, 10, BODY);
    c.strokeRect (r.x + .5f, r.y + .5f, r.w - 1, r.h - 1, 10, 1, EDGE);
    lim::Meters* m = host_->meters();
    const float top = r.y + 30, bot = r.y + 218;
    auto yOf = [&] (float db) { return bot - (std::max (-48.0f, std::min (3.0f, db)) + 48.0f) / 51.0f * (bot - top); };
    auto bar = [&] (float x, float db, float hold, const char* label)
    {
        c.fillRect (x, top, 16, bot - top, 4, TRACK);
        const float y = yOf (db);
        for (float yy = bot; yy > y; yy -= 3)
        {
            const float lvl = (bot - yy) / (bot - top) * 51.0f - 48.0f;
            c.fillRect (x, yy - 2.2f, 16, 2.2f, 0, lvl > -0.5f ? ORANGE : (lvl > -12 ? YELLOW : GREEN));
        }
        c.line (x, yOf (hold), x + 16, yOf (hold), 2, 0xFFFFFF, 0.9f);
        c.text (label, x - 14, bot + 4, 44, 16, 10.5f, true, Align::Center, MUTED);
    };
    bar (r.x + 14, meterIn_, holdIn_, "IN");
    // the output bar follows the true peak
    const float tp = m ? m->outTruePeakDb.load() : -120.0f;
    bar (r.x + 52, meterOut_, std::max (holdOut_, tp), "OUT");
    // gain reduction, hanging from the top
    c.fillRect (r.x + 90, top, 16, bot - top, 4, TRACK);
    const float grH = std::min (1.0f, grShown_ / 18.0f) * (bot - top);
    c.fillRect (r.x + 90, top, 16, grH, 3, ORANGE, 0.9f);
    c.text ("GR", r.x + 76, bot + 4, 44, 16, 10.5f, true, Align::Center, MUTED);
    for (float d : { 0.0f, -12.0f, -24.0f, -48.0f })
    {
        char t[16]; std::snprintf (t, sizeof t, "%.0f", d);
        c.text (t, r.x + 32, yOf (d) - 8, 20, 16, 9, false, Align::Center, MUTED, 0.9f);
    }
    char t[48];
    std::snprintf (t, sizeof t, "-%.1f dB", grShown_);
    c.text (t, r.x + 62, bot + 20, 80, 16, 11, true, Align::Center, ORANGE);
    std::snprintf (t, sizeof t, "TP %s", tp > -100 ? "" : "--");
    if (tp > -100) std::snprintf (t, sizeof t, "TP %+.1f", tp);
    c.text (t, r.x + 20, bot + 20, 66, 16, 11, true, Align::Center, tp > (float) st_.ceilingDb + 0.05f ? ORANGE : TEXT);

    // loudness
    const float lx = r.x + 128;
    c.text ("LOUDNESS (LUFS)", lx, r.y + 8, 140, 16, 10.5f, true, Align::Left, MUTED);
    const float mom = m ? m->momentary.load() : -120.0f, st = m ? m->shortTerm.load() : -120.0f, in = m ? m->integrated.load() : -120.0f;
    const int win = plainInt (lim::pMeterWin);
    const float vals[3] = { mom, st, in };
    auto fmt = [&] (float v, char* b, size_t n) { if (v < -100) std::snprintf (b, n, "--"); else std::snprintf (b, n, "%.1f", v); };
    fmt (vals[win], t, sizeof t);
    c.text (t, lx, r.y + 26, 140, 54, 40, true, Align::Left, GREEN);
    for (int i = 0; i < 3; ++i)
    {
        char v[24]; fmt (vals[i], v, sizeof v);
        const Rect row { lx - 4, r.y + 84 + i * 26.0f, 148, 24 };
        const bool on = win == i;
        c.fillRect (row.x, row.y, row.w, row.h, 6, on ? CYAN : BODY, on ? 0.18f : 1.0f);
        c.strokeRect (row.x + .5f, row.y + .5f, row.w - 1, row.h - 1, 6, 1, on ? CYAN : EDGE);
        c.text (lim::kMeterWinNames[i], row.x + 8, row.y, 90, row.h, 11, on, Align::Left, on ? 0xFFFFFF : 0xB8B2C6);
        c.text (v, row.x + 80, row.y, 60, row.h, 12, true, Align::Right, on ? GREEN : TEXT);
        addHit (row, kSet, lim::pMeterWin, i);
    }
    chip (c, { lx - 4, r.y + 168, 72, 24 }, "Reset int.", false, CYAN, kAction, aResetInt, 0, false);
    chip (c, { lx + 72, r.y + 168, 72, 24 }, "Reset peak", false, CYAN, kAction, aResetPeak, 0, false);

    // facts
    const int lat = m ? m->latencySamples.load() : 0;
    const double fs = m ? m->sampleRate.load() : 48000.0;
    std::snprintf (t, sizeof t, "Latency %d samples (%.1f ms)", lat, 1000.0 * lat / fs);
    c.text (t, r.x + 14, r.y + 268, r.w - 28, 16, 11, false, Align::Left, TEXT);
    std::snprintf (t, sizeof t, "Oversampling %s", lim::kOsNames[std::min (3, std::max (0, st_.oversample))]);
    c.text (t, r.x + 14, r.y + 288, r.w - 28, 16, 11, false, Align::Left, MUTED);
    if (st_.autoGain && m)
    {
        std::snprintf (t, sizeof t, "Auto gain %+.1f dB", m->autoGainDb.load());
        c.text (t, r.x + 14, r.y + 308, r.w - 28, 16, 11, false, Align::Left, GREEN);
    }
    c.text ("Meters read after the limiter.", r.x + 14, r.y + 336, r.w - 28, 16, 10, false, Align::Left, 0x5A5368);
    c.text ("Right-click a knob to type a value.", r.x + 14, r.y + 354, r.w - 28, 16, 10, false, Align::Left, 0x5A5368);
    c.text ("Double-click resets it.", r.x + 14, r.y + 372, r.w - 28, 16, 10, false, Align::Left, 0x5A5368);
}

// ---------------------------------------------------------------------------------------------
// knob panels

void LimUi::drawSqueezePanel (Canvas& c)
{
    const Rect r { 16, 470, 400, 134 };
    panel (c, r, "LIMITER");
    const float cy = r.y + 82;
    knob (c, r.x + 36, cy, lim::pInput, "INPUT");
    knob (c, r.x + 102, cy, lim::pSqueeze, "SQUEEZE", false, ORANGE);
    knob (c, r.x + 168, cy, lim::pOutput, "OUTPUT");
    knob (c, r.x + 234, cy, lim::pCeiling, "CEILING", false, YELLOW);
    segmented (c, { r.x + 274, r.y + 32, 116, 26 }, lim::pMode, GREEN, ORANGE);
    cycleChip (c, { r.x + 274, r.y + 64, 116, 26 }, lim::pAuto, "Auto gain ", GREEN);
    cycleChip (c, { r.x + 274, r.y + 96, 116, 26 }, lim::pDelta, "Delta ", MAGENTA);
}

void LimUi::drawColorPanel (Canvas& c)
{
    const Rect r { 424, 470, 300, 134 };
    panel (c, r, "COLOR");
    const int type = plainInt (lim::pColorType);
    for (int i = 0; i < 6; ++i)
    {
        const Rect cr { r.x + 10 + (i % 2) * 100.0f, r.y + 36 + (i / 2) * 30.0f, 96, 26 };
        const bool on = type == i;
        c.fillRect (cr.x, cr.y, cr.w, cr.h, 7, on ? MAGENTA : BODY, on ? 0.25f : 1.0f);
        c.strokeRect (cr.x + .5f, cr.y + .5f, cr.w - 1, cr.h - 1, 7, 1, on ? MAGENTA : EDGE);
        c.text (lim::kColorNames[i], cr.x, cr.y, cr.w, cr.h, 11, on, Align::Center, on ? 0xFFFFFF : 0xB8B2C6);
        addHit (cr, kSet, lim::pColorType, i);
    }
    knob (c, r.x + 244, r.y + 82, lim::pColorAmt, "AMOUNT", false, MAGENTA);
}

// Sidechain duck: another track's level (the kick, say) pulls chosen bands down.
void LimUi::drawDuckPanel (Canvas& c)
{
    const Rect r { 732, 470, 432, 134 };
    panel (c, r, "DUCK");
    const bool on = st_.duckOn;
    ledChip (c, { r.x + 56, r.y + 4, 68, 22 }, "Duck", on, lim::pDuckOn);
    cycleChip (c, { r.x + 130, r.y + 4, 104, 22 }, lim::pDuckSrc, "Key: ", CYAN);
    ledChip (c, { r.x + 240, r.y + 4, 74, 22 }, "Listen", st_.duckListen, lim::pDuckListen);
    cycleChip (c, { r.x + 320, r.y + 4, 100, 22 }, lim::pDuckLook, "Look ", CYAN);
    // key level against the threshold
    const float bx = r.x + 14, bw = r.w - 28, by = r.y + 31;
    auto xOfDb = [&] (float db) { return bx + (std::max (-60.0f, std::min (0.0f, db)) + 60.0f) / 60.0f * bw; };
    c.fillRect (bx, by, bw, 4, 2, TRACK);
    if (keyShown_ > -60.0f) c.fillRect (bx, by, xOfDb (keyShown_) - bx, 4, 2, keyShown_ > (float) st_.duckThreshDb ? VIOLET : MUTED, 0.9f);
    c.line (xOfDb ((float) st_.duckThreshDb), by - 3, xOfDb ((float) st_.duckThreshDb), by + 7, 2, YELLOW, 0.9f);
    const float cy = r.y + 86;
    const bool dim = !on;
    struct K { int id; const char* label; unsigned col; };
    std::vector<K> ks = { { lim::pDuckDepth, "DEPTH", VIOLET }, { lim::pDuckThresh, "THRESH", YELLOW }, { lim::pDuckAttack, "ATTACK", VIOLET }, { lim::pDuckRelease, "RELEASE", VIOLET } };
    if (advOpen_) ks.push_back ({ lim::pDuckHold, "HOLD", VIOLET });
    ks.push_back ({ lim::pDuckKeyHpf, "KEY HPF", CYAN });
    ks.push_back ({ lim::pDuckKeyLpf, "KEY LPF", CYAN });
    const float step = ks.size() == 7 ? 58.0f : 66.0f, x0 = ks.size() == 7 ? 30.0f : 40.0f;
    for (size_t i = 0; i < ks.size(); ++i) knob (c, r.x + x0 + step * (float) i, cy, ks[i].id, ks[i].label, dim, ks[i].col);
}

void LimUi::drawMultibandPanel (Canvas& c)
{
    const Rect r { 16, 612, 640, 128 };
    panel (c, r, "MULTIBAND");
    cycleChip (c, { r.x + 120, r.y + 3, 110, 20 }, lim::pMbOn, "Multiband ", GREEN);
    c.text ("Right-click a split line in the graph to type a frequency.", r.x + 240, r.y + 6, 390, 18, 10, false, Align::Left, 0x5A5368);
    const bool dim = !st_.mbOn;
    for (int b = 0; b < 4; ++b)
    {
        const float x = r.x + 16 + b * 156.0f;
        char nm[40];
        if (b == 0) std::snprintf (nm, sizeof nm, "B1  20-%.0f Hz", plain (lim::pXo1));
        else if (b == 3) std::snprintf (nm, sizeof nm, "B4  %.0f Hz up", plain (lim::pXo3));
        else std::snprintf (nm, sizeof nm, "B%d  %.0f-%.0f Hz", b + 1, plain (lim::pXo1 + b - 1), plain (lim::pXo1 + b));
        c.text (nm, x, r.y + 26, 100, 16, 10.5f, true, Align::Left, kBandColours[b], dim ? 0.4f : 1.0f);
        ledChip (c, { x + 94, r.y + 23, 56, 20 }, "Duck", plain (lim::duckBandId (b)) > 0.5, lim::duckBandId (b));
        knob (c, x + 70, r.y + 86, lim::bandSqId (b), "SQUEEZE", dim, kBandColours[b]);
    }
}

void LimUi::drawAdvancedPanel (Canvas& c)
{
    const Rect r { 664, 612, 500, 128 };
    panel (c, r, "ADVANCED");
    const float cy = r.y + 84;
    knob (c, r.x + 32, cy, lim::pAttack, "ATTACK");
    knob (c, r.x + 96, cy, lim::pRelease, "RELEASE");
    if (advOpen_)
    {
        knob (c, r.x + 160, cy, lim::pKnee, "KNEE");
        knob (c, r.x + 224, cy, lim::pLink, "LINK");
        knob (c, r.x + 288, cy, lim::pSideHpf, "SIDE HPF");
        knob (c, r.x + 352, cy, lim::pCeilRel, "CEIL REL");
    }
    else c.text ("Knee, Link, Side HPF, Ceiling Release and Duck Hold are tucked away. Press More to show them.", r.x + 150, r.y + 50, 230, 50, 10.5f, false, Align::Left, 0x5A5368);
    cycleChip (c, { r.x + 396, r.y + 40, 96, 28 }, lim::pOversample, "OS ", CYAN);
    chip (c, { r.x + 396, r.y + 76, 96, 28 }, advOpen_ ? "Less" : "More", advOpen_, CYAN, kAction, aToggleAdv);
}

// ---------------------------------------------------------------------------------------------

void LimUi::drawOverlays (Canvas& c)
{
    if (flashTicks_ > 0 && !flash_.empty())
    {
        const float a = std::min (1.0f, flashTicks_ / 20.0f);
        c.fillRect (330, 372, 520, 28, 8, 0x1E1829, 0.95f * a);
        c.strokeRect (330.5f, 372.5f, 519, 27, 8, 1, YELLOW, a);
        c.text (flash_.c_str(), 330, 372, 520, 28, 12, true, Align::Center, TEXT, a);
    }
    if (menu_.open)
    {
        c.fillRect (menu_.r.x + 3, menu_.r.y + 4, menu_.r.w, menu_.r.h, 10, 0x000000, 0.35f);
        c.fillRect (menu_.r.x, menu_.r.y, menu_.r.w, menu_.r.h, 10, 0x1B1625);
        c.strokeRect (menu_.r.x + .5f, menu_.r.y + .5f, menu_.r.w - 1, menu_.r.h - 1, 10, 1, 0x4A3F5E);
        const int rows = (int) ((menu_.r.h - 8) / menu_.rowH);
        c.pushClip (menu_.r.x, menu_.r.y + 4, menu_.r.w, menu_.r.h - 8);
        for (int i = 0; i < rows; ++i)
        {
            const int idx = i + menu_.scroll;
            if (idx >= (int) menu_.items.size()) break;
            const auto& it = menu_.items[(size_t) idx];
            const Rect row { menu_.r.x + 4, menu_.r.y + 4 + i * menu_.rowH, menu_.r.w - 8, menu_.rowH };
            if (it.header) { c.text (it.label.c_str(), row.x + 8, row.y, row.w - 8, row.h, 10.5f, true, Align::Left, MUTED); continue; }
            const bool hot = row.has ((mx_ - ox_) / scale_, (my_ - oy_) / scale_);
            if (hot) c.fillRect (row.x, row.y + 1, row.w, row.h - 2, 6, CYAN, 0.18f);
            c.text (it.label.c_str(), row.x + 14, row.y, row.w - 14, row.h, 12.5f, false, Align::Left, hot ? 0xFFFFFF : TEXT);
            addHit (row, kMenuItem, idx);
        }
        c.popClip();
    }
    if (entry_.open)
    {
        c.fillRect (0, 0, kW, kH, 0, 0x000000, 0.55f);
        const Rect b { kW * 0.5f - 230, 230, 460, entry_.kind == 0 ? 210.0f : 170.0f };
        c.fillRect (b.x, b.y, b.w, b.h, 12, 0x1B1625);
        c.strokeRect (b.x + .5f, b.y + .5f, b.w - 1, b.h - 1, 12, 1.5f, CYAN, 0.8f);
        c.text (entry_.title.c_str(), b.x + 20, b.y + 12, b.w - 40, 26, 15, true, Align::Left, TEXT);
        c.fillRect (b.x + 20, b.y + 48, b.w - 40, 36, 8, BODY);
        c.strokeRect (b.x + 20.5f, b.y + 48.5f, b.w - 41, 35, 8, 1, CYAN, 0.6f);
        c.text ((entry_.text + "|").c_str(), b.x + 32, b.y + 48, b.w - 64, 36, 14, false, Align::Left, TEXT);
        float y = b.y + 96;
        if (entry_.kind == 0)
        {
            const auto& cats = lim::presetCategories();
            for (size_t i = 0; i < cats.size(); ++i)
            {
                Rect cr { b.x + 20 + (float) i * 70, y, 66, 26 };
                const bool on = cats[i] == entry_.category;
                c.fillRect (cr.x, cr.y, cr.w, cr.h, 7, on ? CYAN : BODY, on ? 0.25f : 1.0f);
                c.strokeRect (cr.x + .5f, cr.y + .5f, cr.w - 1, cr.h - 1, 7, 1, on ? CYAN : EDGE);
                c.text (cats[i].c_str(), cr.x, cr.y, cr.w, cr.h, 11, true, Align::Center, on ? 0xFFFFFF : 0xB8B2C6);
                addHit (cr, kAction, aEntryCategory, (int) i);
            }
            y += 38;
        }
        c.text (entry_.error.empty() ? entry_.hint.c_str() : entry_.error.c_str(), b.x + 20, y, b.w - 40, 20, 11.5f, false, Align::Left, entry_.error.empty() ? MUTED : ORANGE);
        chip (c, { b.x + b.w - 190, b.y + b.h - 44, 80, 30 }, "Cancel", false, ORANGE, kAction, aEntryCancel);
        chip (c, { b.x + b.w - 100, b.y + b.h - 44, 80, 30 }, "OK", true, CYAN, kAction, aEntryOk);
    }
}

void LimUi::paint (Canvas& c, float wpx, float hpx)
{
    scale_ = std::min (wpx / kW, hpx / kH);
    ox_ = (wpx - kW * scale_) * 0.5f;
    oy_ = (hpx - kH * scale_) * 0.5f;
    refreshSettings();
    hits_.clear();
    c.clear (BG);
    c.setTransform (scale_, ox_, oy_);
    c.fillRect (0, 0, kW, kH, 0, BG);
    drawHeader (c);
    drawGraph (c);
    drawScope (c);
    drawMeters (c);
    drawSqueezePanel (c);
    drawColorPanel (c);
    drawDuckPanel (c);
    drawMultibandPanel (c);
    drawAdvancedPanel (c);
    drawOverlays (c);
    drawFooter (c);
    hoverHit_ = hitTest (mx_, my_);
}

// ---------------------------------------------------------------------------------------------
// input

int LimUi::hitTest (float x, float y) const
{
    const Pt p = toLogical (x, y);
    for (int i = (int) hits_.size() - 1; i >= 0; --i)
    {
        const Hit& h = hits_[(size_t) i];
        if (!h.r.has (p.x, p.y)) continue;
        if (entry_.open && h.kind != kAction) continue;
        if (entry_.open && h.a != aEntryCategory && h.a != aEntryOk && h.a != aEntryCancel) continue;
        if (menu_.open && h.kind != kMenuItem) continue;
        return i;
    }
    return -1;
}

void LimUi::mouseDown (float x, float y, bool right, bool dbl, bool shift)
{
    mx_ = x; my_ = y;
    const Pt p = toLogical (x, y);
    if (menu_.open)
    {
        const int i = hitTest (x, y);
        const bool inside = menu_.r.has (p.x, p.y);
        if (i >= 0 && hits_[(size_t) i].kind == kMenuItem && !right)
        {
            const MenuItem it = menu_.items[(size_t) hits_[(size_t) i].a];
            menu_.open = false;
            perform (it.action, it.arg, false);
        }
        else if (!inside) menu_.open = false;
        return;
    }
    const int i = hitTest (x, y);
    if (entry_.open)
    {
        if (i >= 0) { const Hit h = hits_[(size_t) i]; perform (h.a, h.b, false); }
        return;
    }
    if (i < 0) return;
    const Hit h = hits_[(size_t) i];
    switch (h.kind)
    {
        case kKnob:
        {
            const lim::ParamSpec* s = lim::findSpec (h.a);
            if (!s) return;
            if (right) { openEntry (1, std::string ("Enter ") + s->title, lim::formatPlain (*s, plain (h.a)), h.a); return; }
            if (dbl)
            {
                host_->begin (h.a); host_->set (h.a, lim::defaultNorm (*s)); host_->end (h.a);
                host_->commitUndo();
                return;
            }
            host_->begin (h.a);
            drag_ = Drag { 1, h.a, y, x, host_->get (h.a), -1, false };
            break;
        }
        case kCycle: cycleParam (h.a, right ? -1 : 1); break;
        case kHistory:
            if (right) return;
            drag_ = Drag { 4, 0, y, x, 0, -1, false };
            seekFromX (x);
            break;
        case kSet: host_->begin (h.a); setPlain (h.a, h.b); host_->end (h.a); if (h.a != lim::pMeterWin) host_->commitUndo(); break;
        case kAction: perform (h.a, h.b, right); break;
        case kXover:
        {
            const int id = lim::pXo1 + h.a;
            const lim::ParamSpec* s = lim::findSpec (id);
            if (!s) return;
            if (right) { openEntry (1, std::string ("Enter ") + s->title, lim::formatPlain (*s, plain (id)), id); return; }
            if (dbl)
            {
                host_->begin (id); setPlain (id, clampCrossover (h.a, s->def)); host_->end (id);
                host_->commitUndo();
                return;
            }
            host_->begin (id);
            drag_ = Drag { 5, id, y, x, 0, h.a, false };
            break;
        }
        default: break;
    }
    (void) shift;
}

void LimUi::mouseMove (float x, float y, bool shift)
{
    mx_ = x; my_ = y;
    if (drag_.kind == 1)
    {
        const float dy = (drag_.y0 - y) / scale_;
        const double sens = shift ? 900.0 : 180.0;
        host_->set (drag_.id, std::max (0.0, std::min (1.0, drag_.n0 + dy / sens)));
        drag_.moved = true;
    }
    else if (drag_.kind == 4) seekFromX (x);
    else if (drag_.kind == 5)
    {
        const Pt p = toLogical (x, y);
        const double f = freqOfX (std::max (plot_.x, std::min (plot_.x + plot_.w, p.x)));
        setPlain (drag_.id, clampCrossover (drag_.band, f));
        drag_.moved = true;
    }
}

void LimUi::mouseUp (float x, float y)
{
    (void) x; (void) y;
    if (drag_.kind == 1 || drag_.kind == 5)
    {
        host_->end (drag_.id);
        host_->commitUndo();
    }
    drag_ = Drag();
}

void LimUi::wheel (float x, float y, float notches, bool shift)
{
    mx_ = x; my_ = y;
    if (menu_.open)
    {
        const int rows = (int) ((menu_.r.h - 8) / menu_.rowH);
        const int maxScroll = std::max (0, (int) menu_.items.size() - rows);
        menu_.scroll = std::max (0, std::min (maxScroll, menu_.scroll - (int) std::lround (notches * 3)));
        return;
    }
    if (entry_.open) return;
    const int i = hitTest (x, y);
    if (i < 0) return;
    const Hit h = hits_[(size_t) i];
    if (h.kind == kKnob)
    {
        const double n = std::max (0.0, std::min (1.0, host_->get (h.a) + notches * (shift ? 0.004 : 0.02)));
        host_->begin (h.a); host_->set (h.a, n); host_->end (h.a);
        host_->commitUndo();
    }
    else if (h.kind == kXover)
    {
        const int id = lim::pXo1 + h.a;
        host_->begin (id); setPlain (id, clampCrossover (h.a, plain (id) * std::pow (shift ? 1.01 : 1.05, notches))); host_->end (id);
        host_->commitUndo();
    }
    else if (h.kind == kCycle) cycleParam (h.a, notches > 0 ? 1 : -1);
}

void LimUi::character (unsigned cp)
{
    if (!entry_.open) return;
    if (cp < 32 || cp > 126) return;
    if (entry_.text.size() >= 40) return;
    const char ch = (char) cp;
    if (entry_.kind == 0 && !((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == ' ' || ch == '-' || ch == '_' || ch == '.')) return;
    if (entry_.kind == 1 && !entry_.touched) entry_.text.clear();   // typing replaces the shown value
    entry_.touched = true;
    entry_.text += ch;
    entry_.overwriteArmed = false;
    entry_.error.clear();
}

void LimUi::key (Key k)
{
    if (entry_.open)
    {
        if (k == Key::Enter) commitEntry();
        else if (k == Key::Escape) entry_.open = false;
        else if (k == Key::Backspace && !entry_.text.empty()) { entry_.text.pop_back(); entry_.overwriteArmed = false; entry_.error.clear(); }
        return;
    }
    if (menu_.open) { if (k == Key::Escape) menu_.open = false; return; }
    switch (k)
    {
        case Key::Undo: host_->undo(); break;
        case Key::Redo: host_->redo(); break;
        case Key::Left: stepPreset (-1); break;
        case Key::Right: stepPreset (1); break;
        default: break;
    }
}

}} // namespace liberty::ui
