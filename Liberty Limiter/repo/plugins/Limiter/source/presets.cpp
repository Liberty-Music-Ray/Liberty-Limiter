#include "presets.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace liberty { namespace lim {

namespace {

struct Builder
{
    Preset p;
    Builder (const char* cat, const char* name) { p.category = cat; p.name = name; p.factory = true; }
    Builder& set (int id, double v) { p.values.push_back ({ id, v }); return *this; }
    // Squeeze 0..1, Compress (0) or Limit (1).
    Builder& squeeze (double amount, int mode = 0) { return set (pSqueeze, amount).set (pMode, mode); }
    Builder& timing (double attackMs, double releaseScale = 1.0, double kneeDb = 12.0) { return set (pAttack, attackMs).set (pRelease, releaseScale).set (pKnee, kneeDb); }
    Builder& color (int type, double amount) { return set (pColorType, type).set (pColorAmt, amount); }
    Builder& ceiling (double db, double releaseMs = 80.0) { return set (pCeiling, db).set (pCeilRel, releaseMs); }
    Builder& autoGain() { return set (pAuto, 1); }
    // Makeup gain into the ceiling (the Output knob). Squeeze lowers the level; this brings it back up.
    Builder& makeup (double db) { return set (pOutput, db); }
    // Multiband: four squeeze amounts (0-50 Hz, 50-100 Hz, 100-250 Hz, 250 Hz and up).
    Builder& bands (double a, double b, double c, double d)
    {
        return set (pMbOn, 1).set (bandSqId (0), a).set (bandSqId (1), b).set (bandSqId (2), c).set (bandSqId (3), d);
    }
    // Sidechain duck. bands is a mask: bit 0 = band 1 (0-50 Hz) ... bit 3 = band 4 (250 Hz up).
    Builder& duck (double depthDb, double threshDb, int bandMask, double attackMs = 1.0, double releaseMs = 150.0, double holdMs = 20.0, int look = 1)
    {
        set (pDuckOn, 1).set (pDuckDepth, depthDb).set (pDuckThresh, threshDb).set (pDuckAttack, attackMs).set (pDuckRelease, releaseMs).set (pDuckHold, holdMs).set (pDuckLook, look);
        for (int b = 0; b < kBands; ++b) set (duckBandId (b), (bandMask >> b) & 1);
        return *this;
    }
    Builder& keyFilter (double hpf, double lpf) { return set (pDuckKeyHpf, hpf).set (pDuckKeyLpf, lpf); }
    Preset done() { return p; }
};

std::string sanitise (const std::string& s)
{
    std::string o;
    for (char c : s)
    {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_' || c == '.')
            o += c;
    }
    while (!o.empty() && (o.back() == ' ' || o.back() == '.')) o.pop_back();
    return o.empty() ? "Preset" : o;
}

std::string categoryFolder (const std::string& c)
{
    for (const auto& k : presetCategories()) if (k == c) return k;
    return "Custom";
}

} // namespace

const std::vector<std::string>& presetCategories()
{
    static const std::vector<std::string> v = { "Master", "Dubstep", "EDM", "Custom" };
    return v;
}

const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> v = []
    {
        std::vector<Preset> r;
        r.push_back (Builder ("Custom", "Init").done());
        // ---- Master: finishing the whole mix ---------------------------------------------
        r.push_back (Builder ("Master", "Gentle Glue").squeeze (0.25).timing (15, 1.0, 14).ceiling (-0.3).autoGain().done());
        r.push_back (Builder ("Master", "Clean Loud").squeeze (0.5, 1).timing (4, 0.8, 8).ceiling (-0.5).makeup (8).done());
        r.push_back (Builder ("Master", "Four Band Tame").squeeze (0.35).bands (0.35, 0.35, 0.3, 0.25).timing (10, 1.0, 12).ceiling (-0.3).done());
        // ---- Dubstep ---------------------------------------------------------------------
        r.push_back (Builder ("Dubstep", "Sub Control 4 Band").squeeze (0.5).bands (0.55, 0.5, 0.35, 0.2).timing (8, 0.8, 10).ceiling (-0.3).done());
        r.push_back (Builder ("Dubstep", "Heavy Wub Glue").squeeze (0.55).timing (6, 0.6, 10).color (0, 0.25).ceiling (-0.3).autoGain().done());
        r.push_back (Builder ("Dubstep", "Growl Crusher").squeeze (0.7, 1).timing (2, 0.5, 6).color (3, 0.35).ceiling (-0.5, 50).makeup (4.5).done());
        r.push_back (Builder ("Dubstep", "Riddim Tight").squeeze (0.6, 1).timing (1.5, 0.4, 6).bands (0.6, 0.55, 0.45, 0.35).ceiling (-0.3, 40).makeup (2).done());
        r.push_back (Builder ("Dubstep", "Drop Slam").squeeze (0.8, 1).timing (2, 0.6, 6).color (1, 0.3).ceiling (-0.2, 50).autoGain().done());
        r.push_back (Builder ("Dubstep", "Kick Ducks Sub").squeeze (0.3).bands (0.3, 0.3, 0.3, 0.3).duck (9, -30, 0b0011, 1.0, 140, 20).keyFilter (20, 200).ceiling (-0.3).done());
        r.push_back (Builder ("Dubstep", "Kick Ducks Low End").squeeze (0.35).bands (0.35, 0.35, 0.3, 0.2).duck (7, -30, 0b0111, 1.0, 120, 15).keyFilter (20, 250).ceiling (-0.3).done());
        r.push_back (Builder ("Dubstep", "Riddim Highs Duck").squeeze (0.4).bands (0.4, 0.4, 0.4, 0.4).duck (6, -32, 0b1000, 1.5, 90, 10).keyFilter (80, 8000).ceiling (-0.3).done());
        // ---- EDM -------------------------------------------------------------------------
        r.push_back (Builder ("Dubstep", "Wide Bass Room").squeeze (0.4).timing (8, 0.8, 10).color (5, 0.6).ceiling (-0.3).autoGain().done());
        r.push_back (Builder ("EDM", "Crystal Top").squeeze (0.35).timing (5, 0.6, 10).color (4, 0.5).ceiling (-0.3).autoGain().done());
        r.push_back (Builder ("EDM", "Festival Loud").squeeze (0.65, 1).timing (3, 0.7, 6).color (1, 0.2).ceiling (-0.3, 60).makeup (12).done());
        r.push_back (Builder ("EDM", "Pluck Glue").squeeze (0.4).timing (5, 0.6, 10).color (0, 0.15).ceiling (-0.3).done());
        return r;
    }();
    return v;
}

std::string userPresetFolder()
{
    fs::path base;
#if defined(_WIN32)
    const char* a = std::getenv ("APPDATA");
    base = a ? fs::path (a) : fs::temp_directory_path();
    base /= "Liberty/Limiter/Presets";
#else
    const char* h = std::getenv ("HOME");
    base = h ? fs::path (h) : fs::temp_directory_path();
    base /= ".config/Liberty/Limiter/Presets";
#endif
    std::error_code ec;
    fs::create_directories (base, ec);
    return base.string();
}

static fs::path presetPath (const std::string& category, const std::string& name)
{
    return fs::path (userPresetFolder()) / categoryFolder (category) / (sanitise (name) + ".lpreset");
}

bool userPresetExists (const std::string& category, const std::string& name)
{
    std::error_code ec;
    return fs::exists (presetPath (category, name), ec);
}

bool saveUserPreset (const Preset& p, bool overwrite, std::string* error)
{
    std::error_code ec;
    const fs::path path = presetPath (p.category, p.name);
    if (fs::exists (path, ec) && !overwrite) { if (error) *error = "exists"; return false; }
    fs::create_directories (path.parent_path(), ec);
    std::ofstream f (path, std::ios::trunc);
    if (!f) { if (error) *error = "could not write the file"; return false; }
    f << "LibertyLimiter-Preset 1\n";
    f << "name=" << p.name << "\n";
    f << "category=" << categoryFolder (p.category) << "\n";
    f.precision (10);
    for (const auto& v : p.values) f << v.first << "=" << v.second << "\n";
    return (bool) f;
}

bool deleteUserPreset (const Preset& p)
{
    std::error_code ec;
    return fs::remove (presetPath (p.category, p.name), ec);
}

std::vector<Preset> loadUserPresets()
{
    std::vector<Preset> out;
    std::error_code ec;
    const fs::path root (userPresetFolder());
    for (auto it = fs::recursive_directory_iterator (root, ec); !ec && it != fs::recursive_directory_iterator(); it.increment (ec))
    {
        if (!it->is_regular_file() || it->path().extension() != ".lpreset") continue;
        std::ifstream f (it->path());
        std::string line;
        if (!std::getline (f, line) || line.rfind ("LibertyLimiter-Preset", 0) != 0) continue;
        Preset p;
        p.factory = false;
        p.category = "Custom";
        p.name = it->path().stem().string();
        while (std::getline (f, line))
        {
            const auto eq = line.find ('=');
            if (eq == std::string::npos) continue;
            const std::string k = line.substr (0, eq), v = line.substr (eq + 1);
            if (k == "name") p.name = v;
            else if (k == "category") p.category = categoryFolder (v);
            else
            {
                char* end = nullptr;
                const long id = std::strtol (k.c_str(), &end, 10);
                if (end != k.c_str() && findSpec ((int) id)) p.values.push_back ({ (int) id, std::strtod (v.c_str(), nullptr) });
            }
        }
        out.push_back (std::move (p));
    }
    std::sort (out.begin(), out.end(), [] (const Preset& a, const Preset& b) { return a.category == b.category ? a.name < b.name : a.category < b.category; });
    return out;
}

}} // namespace liberty::lim

