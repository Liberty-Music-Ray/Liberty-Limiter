// Offline preview: renders the Liberty Limiter window to PNG files with Cairo, so the layout can be
// checked without Windows. Development tool only; it is not part of the plugin.
#include <cairo.h>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>

#include "../source/dsp/engine.h"
#include "../source/history.h"
#include "../source/ui/ui_core.h"

using namespace liberty;

class CairoCanvas : public ui::Canvas
{
public:
    CairoCanvas (cairo_t* cr) : cr_ (cr) {}
    void setTransform (float s, float ox, float oy) override { cairo_identity_matrix (cr_); cairo_translate (cr_, ox, oy); cairo_scale (cr_, s, s); }
    void clear (unsigned c) override { col (c, 1); cairo_save (cr_); cairo_identity_matrix (cr_); cairo_paint (cr_); cairo_restore (cr_); }
    void fillRect (float x, float y, float w, float h, float r, unsigned c, float a) override { rr (x, y, w, h, r); col (c, a); cairo_fill (cr_); }
    void strokeRect (float x, float y, float w, float h, float r, float lw, unsigned c, float a) override { rr (x, y, w, h, r); col (c, a); cairo_set_line_width (cr_, lw); cairo_stroke (cr_); }
    void line (float x0, float y0, float x1, float y1, float w, unsigned c, float a) override { cairo_move_to (cr_, x0, y0); cairo_line_to (cr_, x1, y1); col (c, a); cairo_set_line_width (cr_, w); cairo_set_line_cap (cr_, CAIRO_LINE_CAP_ROUND); cairo_stroke (cr_); }
    void polyline (const ui::Pt* p, int n, float w, unsigned c, float a) override { if (n < 2) return; cairo_move_to (cr_, p[0].x, p[0].y); for (int i = 1; i < n; ++i) cairo_line_to (cr_, p[i].x, p[i].y); col (c, a); cairo_set_line_width (cr_, w); cairo_set_line_join (cr_, CAIRO_LINE_JOIN_ROUND); cairo_set_line_cap (cr_, CAIRO_LINE_CAP_ROUND); cairo_stroke (cr_); }
    void fillPolygon (const ui::Pt* p, int n, unsigned c, float a) override { if (n < 3) return; cairo_move_to (cr_, p[0].x, p[0].y); for (int i = 1; i < n; ++i) cairo_line_to (cr_, p[i].x, p[i].y); cairo_close_path (cr_); col (c, a); cairo_fill (cr_); }
    void fillCircle (float x, float y, float r, unsigned c, float a) override { cairo_new_path (cr_); cairo_arc (cr_, x, y, r, 0, 6.2831853); col (c, a); cairo_fill (cr_); }
    void strokeCircle (float x, float y, float r, float w, unsigned c, float a) override { cairo_new_path (cr_); cairo_arc (cr_, x, y, r, 0, 6.2831853); col (c, a); cairo_set_line_width (cr_, w); cairo_stroke (cr_); }
    void arc (float x, float y, float r, float a0, float a1, float w, unsigned c, float a) override { cairo_new_path (cr_); cairo_arc (cr_, x, y, r, a0 * 3.14159265 / 180, a1 * 3.14159265 / 180); col (c, a); cairo_set_line_width (cr_, w); cairo_set_line_cap (cr_, CAIRO_LINE_CAP_ROUND); cairo_stroke (cr_); }
    void text (const char* s, float x, float y, float w, float h, float size, bool bold, ui::Align al, unsigned c, float a) override
    {
        cairo_save (cr_);
        cairo_rectangle (cr_, x, y, w, h); cairo_clip (cr_);
        cairo_select_font_face (cr_, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size (cr_, size * 0.92);
        cairo_text_extents_t e; cairo_text_extents (cr_, s, &e);
        float tx = al == ui::Align::Left ? x : (al == ui::Align::Center ? x + (w - e.x_advance) * 0.5f : x + w - e.x_advance);
        cairo_move_to (cr_, tx, y + h * 0.5f + size * 0.33f);
        col (c, a); cairo_show_text (cr_, s);
        cairo_restore (cr_);
    }
    void drawImage (const unsigned int* argb, int w, int h, float x, float y, float dw, float dh, float a) override
    {
        cairo_surface_t* im = cairo_image_surface_create_for_data ((unsigned char*) argb, CAIRO_FORMAT_ARGB32, w, h, w * 4);
        cairo_save (cr_); cairo_translate (cr_, x, y); cairo_scale (cr_, dw / w, dh / h);
        cairo_set_source_surface (cr_, im, 0, 0); cairo_pattern_set_filter (cairo_get_source (cr_), CAIRO_FILTER_BEST);
        cairo_paint_with_alpha (cr_, a); cairo_restore (cr_); cairo_surface_destroy (im);
    }
    float textWidth (const char* s, float size, bool bold) override { cairo_select_font_face (cr_, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL); cairo_set_font_size (cr_, size * 0.92); cairo_text_extents_t e; cairo_text_extents (cr_, s, &e); return (float) e.x_advance; }
    void pushClip (float x, float y, float w, float h) override { cairo_save (cr_); cairo_rectangle (cr_, x, y, w, h); cairo_clip (cr_); }
    void popClip() override { cairo_restore (cr_); }
private:
    void col (unsigned c, float a) { cairo_set_source_rgba (cr_, ((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0, (c & 255) / 255.0, a); }
    void rr (float x, float y, float w, float h, float r)
    {
        cairo_new_path (cr_);
        if (r <= 0) { cairo_rectangle (cr_, x, y, w, h); return; }
        r = std::min (r, std::min (w, h) * 0.5f);
        cairo_arc (cr_, x + w - r, y + r, r, -1.5708, 0); cairo_arc (cr_, x + w - r, y + h - r, r, 0, 1.5708);
        cairo_arc (cr_, x + r, y + h - r, r, 1.5708, 3.14159); cairo_arc (cr_, x + r, y + r, r, 3.14159, 4.7124); cairo_close_path (cr_);
    }
    cairo_t* cr_;
};


class FakeHost : public ui::Host
{
public:
    FakeHost() { for (const auto& s : lim::allSpecs()) v_[s.id] = lim::defaultNorm (s); meters_ = std::make_shared<lim::Meters>(); hist_.reset (snap()); ab_.reset (snap()); }
    double get (int id) override { return v_[id]; }
    void begin (int) override {}
    void set (int id, double n) override { v_[id] = n; }
    void end (int) override {}
    lim::HistoryState snap() { lim::HistoryState s; for (const auto& sp : lim::allSpecs()) s.values.push_back (v_[sp.id]); s.name = name_; return s; }
    void load (const lim::HistoryState& s) { size_t k = 0; for (const auto& sp : lim::allSpecs()) v_[sp.id] = s.values[k++]; name_ = s.name; }
    void commitUndo() override { hist_.commit (snap()); }
    void undo() override { if (hist_.undo()) load (hist_.current()); }
    void redo() override { if (hist_.redo()) load (hist_.current()); }
    bool canUndo() override { return hist_.canUndo(); }
    bool canRedo() override { return hist_.canRedo(); }
    int historySize() override { return hist_.size(); }
    int historyPos() override { return hist_.position(); }
    void seekHistory (int i) override { if (hist_.seek (i)) load (hist_.current()); }
    int abSlot() override { return ab_.slot(); }
    void toggleAB() override { load (ab_.swap (snap())); hist_.rebase (snap()); }
    lim::History hist_; lim::AbSlots ab_;
    lim::Meters* meters() override { return meters_.get(); }
    void openUrl (const char* u) override { lastUrl = u; }
    std::string lastUrl;
    void applyPreset (const lim::Preset& p) override
    {
        for (const auto& s : lim::allSpecs()) v_[s.id] = lim::defaultNorm (s);
        for (const auto& kv : p.values) if (auto* s = lim::findSpec (kv.first)) v_[kv.first] = lim::normFromPlain (*s, kv.second);
        name_ = p.name;
        commitUndo();
    }
    lim::Preset currentPreset (const std::string& n, const std::string& c) override { lim::Preset p; p.name = n; p.category = c; return p; }
    std::string presetName() override { return name_; }
    void setPresetName (const std::string& n) override { name_ = n; }
    std::map<int, double> v_;
    std::shared_ptr<lim::Meters> meters_;
    std::string name_ = "Init";
};

static const int W = 1180, H = 770;

static void render (ui::LimUi& ui, int w, int h, const char* file)
{
    cairo_surface_t* surf = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, w, h);
    cairo_t* cr = cairo_create (surf);
    CairoCanvas canvas (cr);
    ui.paint (canvas, (float) w, (float) h);
    ui.paint (canvas, (float) w, (float) h); // second pass: hover state
    cairo_surface_write_to_png (surf, file);
    cairo_destroy (cr);
    cairo_surface_destroy (surf);
}

int main (int argc, char** argv)
{
    const char* outDir = argc > 1 ? argv[1] : ".";
    FakeHost host;
    auto m = host.meters_;
    // A dubstep-ish signal (sub tone, pink-ish noise, mids) through the real engine, so every meter has something to show.
    lim::Settings st = lim::defaultSettings();
    for (const auto& p : lim::factoryPresets()) if (p.category == "Dubstep") { for (const auto& kv : p.values) lim::applyPlain (st, kv.first, kv.second); host.applyPreset (p); break; }
    st.mbOn = true; st.inputDb = 9; st.squeeze = 0.6;
    for (auto& b : st.band) b.squeeze = 0.55;
    host.set (lim::pMbOn, 1.0);
    lim::Engine eng; eng.prepare (48000); eng.setMeters (m.get()); eng.setSettings (st);
    m->sampleRate.store (48000.0); m->latencySamples.store (eng.latency());
    std::mt19937 rng (7); std::normal_distribution<float> nd (0, 0.1f);
    float b0 = 0, b1 = 0, b2 = 0;
    std::vector<float> l (512), r (512);
    for (int blk = 0; blk < 700; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float w = nd (rng);
            b0 = 0.99765f * b0 + w * 0.0990460f; b1 = 0.96300f * b1 + w * 0.2965164f; b2 = 0.57000f * b2 + w * 1.0526913f;
            const double t = (blk * 512 + i) / 48000.0;
            const double env = 0.5 + 0.5 * std::sin (2 * 3.14159265 * 1.5 * t);
            float s = (b0 + b1 + b2 + w * 0.1842f) * 0.35f + (float) (0.35 * env) * (float) std::sin (2 * 3.14159265 * 45 * t) + 0.12f * (float) std::sin (2 * 3.14159265 * 180 * t) + 0.08f * (float) std::sin (2 * 3.14159265 * 1800 * t);
            l[(size_t) i] = r[(size_t) i] = s;
            m->inRing.push (s);
        }
        eng.process (l.data(), r.data(), 512);
        for (int i = 0; i < 512; ++i) m->outRing.push (l[(size_t) i]);
    }
    ui::LimUi ui (&host);
    for (int i = 0; i < 12; ++i) ui.tick();
    char path[512];
    std::snprintf (path, sizeof path, "%s/lim_main.png", outDir); render (ui, W, H, path);
    int fails = 0;
    auto check = [&] (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++fails; };
    auto paint2 = [&] { cairo_surface_t* s2 = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, W, H); cairo_t* c2 = cairo_create (s2); CairoCanvas cv (c2); ui.paint (cv, W, H); ui.paint (cv, W, H); cairo_destroy (c2); cairo_surface_destroy (s2); };
    auto plainOf = [&] (int id) { return lim::plainFromNorm (*lim::findSpec (id), host.get (id)); };
    // plot area is x 28..836 (860 - 12 - 40 wide), y 98..; x of a frequency:
    auto fx = [&] (double f) { return 28.0f + (float) (std::log (f / 20.0) / std::log (1000.0)) * 808.0f; };

    // 1. the default splits are the ones asked for
    check (std::fabs (plainOf (lim::pXo1) - 50) < 0.01 && std::fabs (plainOf (lim::pXo2) - 100) < 0.01 && std::fabs (plainOf (lim::pXo3) - 250) < 0.01, "splits default to 50 / 100 / 250 Hz");
    // 2. drag a crossover line in the graph
    paint2();
    ui.mouseDown (fx (100), 200, false, false, false); ui.mouseMove (fx (140), 200, false); ui.mouseUp (0, 0);
    check (plainOf (lim::pXo2) > 125 && plainOf (lim::pXo2) < 160, "dragging the second split line moves it");
    // 3. splits cannot cross
    paint2();
    ui.mouseDown (fx (plainOf (lim::pXo2)), 200, false, false, false); ui.mouseMove (fx (30), 200, false); ui.mouseUp (0, 0);
    check (plainOf (lim::pXo2) > plainOf (lim::pXo1) * 1.2, "a split cannot be dragged past its neighbour");
    // 4. double click resets a split
    paint2();
    ui.mouseDown (fx (plainOf (lim::pXo3)), 200, false, true, false); ui.mouseUp (0, 0);
    check (std::fabs (plainOf (lim::pXo3) - 250) < 0.5, "double-click on a split resets it");
    // 5. knob drag and reset (Squeeze knob)
    paint2();
    const double s0 = plainOf (lim::pSqueeze);
    ui.mouseDown (16 + 102, 470 + 82, false, false, false); ui.mouseMove (16 + 102, 470 + 82 - 40, false); ui.mouseUp (0, 0);
    check (plainOf (lim::pSqueeze) > s0 + 0.1, "dragging the Squeeze knob up raises it");
    paint2();
    ui.mouseDown (16 + 102, 470 + 82, false, true, false); ui.mouseUp (0, 0);
    check (std::fabs (plainOf (lim::pSqueeze) - 0.35) < 1e-6, "double-click resets the Squeeze knob");
    // 6. colour type buttons
    paint2();
    ui.mouseDown (424 + 10 + 100 + 48, 470 + 36 + 30 + 13, false, false, false);
    check ((int) (plainOf (lim::pColorType) + 0.5) == 3, "colour type chip selects Fold");
    paint2();
    ui.mouseDown (424 + 10 + 48, 470 + 36 + 60 + 13, false, false, false);
    check ((int) (plainOf (lim::pColorType) + 0.5) == 4, "colour type chip selects Crystalize");
    paint2();
    ui.mouseDown (424 + 10 + 100 + 48, 470 + 36 + 60 + 13, false, false, false);
    check ((int) (plainOf (lim::pColorType) + 0.5) == 5, "colour type chip selects Ripple");
    paint2();
    ui.mouseDown (424 + 10 + 100 + 48, 470 + 36 + 30 + 13, false, false, false);
    // 7. mode switch and a toggle chip
    paint2();
    ui.mouseDown (16 + 274 + 90, 470 + 32 + 13, false, false, false);
    check (plainOf (lim::pMode) > 0.5, "Compress/Limit switch selects Limit");
    paint2();
    ui.mouseDown (16 + 274 + 58, 470 + 64 + 13, false, false, false);
    check (plainOf (lim::pAuto) > 0.5, "Auto gain chip turns on");
    // 8. loudness window selector, reset buttons
    paint2();
    ui.mouseDown (888 + 124 + 60, 64 + 84 + 26 + 12, false, false, false);
    check (plainOf (lim::pMeterWin) > 0.5 && plainOf (lim::pMeterWin) < 1.5, "clicking Short-term selects it");
    paint2();
    ui.mouseDown (888 + 124 + 20, 64 + 168 + 12, false, false, false);
    check (m->resetIntegrated.load(), "Reset int. asks the engine to restart the integrated reading");
    ui.mouseDown (888 + 124 + 100, 64 + 168 + 12, false, false, false);
    check (m->resetPeak.load(), "Reset peak asks the engine to clear the true-peak hold");
    // 8b. duck controls
    paint2();
    check (plainOf (lim::pDuckOn) < 0.5, "duck starts off");
    ui.mouseDown (732 + 56 + 30, 470 + 4 + 11, false, false, false);
    check (plainOf (lim::pDuckOn) > 0.5, "Duck chip turns the duck on");
    paint2();
    check (plainOf (lim::duckBandId (2)) < 0.5 && plainOf (lim::duckBandId (0)) > 0.5, "duck defaults: bands 1 and 2 on, 3 and 4 off");
    ui.mouseDown (16 + 16 + 2 * 156 + 100 + 20, 612 + 25 + 9, false, false, false);
    check (plainOf (lim::duckBandId (2)) > 0.5, "the Band 3 Duck chip switches that band on");
    paint2();
    const double dd0 = plainOf (lim::pDuckDepth);
    ui.mouseDown (732 + 30, 470 + 86, false, false, false); ui.mouseMove (732 + 30, 470 + 86 - 40, false); ui.mouseUp (0, 0);
    check (plainOf (lim::pDuckDepth) > dd0 + 2, "dragging the Depth knob up deepens the duck");
    ui.mouseDown (732 + 130 + 40, 470 + 4 + 11, false, false, false);
    check (plainOf (lim::pDuckSrc) > 0.5, "Key chip switches to the internal key");
    ui.mouseDown (732 + 130 + 40, 470 + 4 + 11, false, false, false);
    ui.mouseDown (732 + 320 + 40, 470 + 4 + 11, false, false, false);
    check (plainOf (lim::pDuckLook) > 0.5, "Look chip cycles the look-ahead");
    m->duckDb[0].store (6.0f); m->duckDb[1].store (6.0f); m->keyDb.store (-12.0f);
    for (int i = 0; i < 4; ++i) ui.tick();
    host.set (lim::pMbOn, 1.0);
    std::snprintf (path, sizeof path, "%s/lim_duck.png", outDir); render (ui, W, H, path);
    // 8c. Advanced toggle
    paint2();
    ui.mouseDown (664 + 396 + 40, 612 + 76 + 14, false, false, false);
    paint2();
    std::snprintf (path, sizeof path, "%s/lim_advanced.png", outDir); render (ui, W, H, path);
    const double kneeBefore = plainOf (lim::pKnee);
    ui.mouseDown (664 + 160, 612 + 84, false, true, false); ui.mouseUp (0, 0);
    check (std::fabs (plainOf (lim::pKnee) - 12.0) < 1e-6 && kneeBefore >= 0, "More shows the hidden knobs (Knee resets to its default)");
    ui.mouseDown (664 + 396 + 40, 612 + 76 + 14, false, false, false);
    // 9. right click opens the typed entry for a knob
    paint2();
    ui.mouseDown (16 + 234, 470 + 82, true, false, false);
    check (ui.textEntryOpen(), "right-click on Ceiling opens value entry");
    for (char ch : std::string ("-1.5")) ui.character ((unsigned) ch);
    paint2();
    std::snprintf (path, sizeof path, "%s/lim_entry.png", outDir); render (ui, W, H, path);
    ui.key (ui::Key::Enter);
    check (std::fabs (plainOf (lim::pCeiling) + 1.5) < 0.01, "typing -1.5 sets the ceiling to -1.5 dB");
    // 10. preset browser, save, link
    paint2();
    ui.mouseDown (338, 25, false, false, false);
    paint2();
    std::snprintf (path, sizeof path, "%s/lim_presets.png", outDir); render (ui, W, H, path);
    ui.key (ui::Key::Escape);
    paint2();
    ui.mouseDown (650, 25, false, false, false);
    check (ui.textEntryOpen(), "Save opens the name box");
    ui.key (ui::Key::Escape);
    paint2();
    ui.mouseDown (984 + 60, 746 + 10, false, false, false);
    check (host.lastUrl == "https://hyperfollow.com/LibertyMusicRay", "logo button opens the HyperFollow page");
    // 11. history slider and per-slot A/B names
    {
        const size_t before = (size_t) host.historySize();
        const lim::Preset* pa = nullptr; const lim::Preset* pb = nullptr;
        for (const auto& p : lim::factoryPresets()) { if (!pa) pa = &p; else if (!pb && p.name != pa->name) pb = &p; }
        host.applyPreset (*pa); host.applyPreset (*pb);
        paint2();
        check ((size_t) host.historySize() == before + 2, "each preset click is a step in the history");
        const float hx0 = 692.0f, hw = 170.0f;
        ui.mouseDown (hx0 + hw, 52, false, false, false); ui.mouseMove (hx0, 52, false); ui.mouseUp (0, 0);
        check (host.historyPos() == 0, "dragging the history slider to the left end goes to the oldest step");
        ui.mouseDown (hx0, 52, false, false, false); ui.mouseMove (hx0 + hw, 52, false); ui.mouseUp (0, 0);
        check (host.historyPos() == host.historySize() - 1 && host.presetName() == pb->name, "dragging right restores the newest step");
        host.applyPreset (*pa);
        paint2();
        ui.mouseDown (715, 25, false, false, false);
        check (host.abSlot() == 1, "A/B switches to B");
        host.applyPreset (*pb);
        paint2();
        ui.mouseDown (715, 25, false, false, false);
        check (host.abSlot() == 0 && host.presetName() == pa->name, "back on A, the preset name is A's own");
    }
    // 12. multiband off look, small window
    host.set (lim::pMbOn, 0.0);
    for (int i = 0; i < 3; ++i) ui.tick();
    std::snprintf (path, sizeof path, "%s/lim_fullband.png", outDir); render (ui, W, H, path);
    std::snprintf (path, sizeof path, "%s/lim_small.png", outDir); render (ui, 700, 500, path);
    std::printf ("%d failures\n", fails);
    return fails ? 1 : 0;
}
