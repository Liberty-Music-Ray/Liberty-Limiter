// Every factory preset must use real parameter ids, have a valid category and a unique name, and
// give finite audio that respects its ceiling.
#include <cmath>
#include <cstdio>
#include <random>
#include <set>
#include <vector>
#include "../source/dsp/engine.h"
#include "../source/presets.h"
using namespace liberty;
int main()
{
    int fails = 0, n = 0;
    std::set<std::string> names;
    const auto& cats = lim::presetCategories();
    for (const auto& p : lim::factoryPresets())
    {
        bool idsOk = true;
        for (const auto& kv : p.values) if (!lim::findSpec (kv.first)) idsOk = false;
        bool catOk = false;
        for (const auto& c : cats) if (c == p.category) catOk = true;
        const bool unique = names.insert (p.name).second;
        lim::Settings st = lim::defaultSettings();
        for (const auto& kv : p.values) lim::applyPlain (st, kv.first, kv.second);
        bool finite = true;
        double peak = 0;
        lim::Engine e; e.prepare (48000); e.setSettings (st);
        std::mt19937 rng (3); std::normal_distribution<float> nd (0, 0.12f);
        std::vector<float> l (512), r (512);
        for (int b = 0; b < 80; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double t = (b * 512 + i) / 48000.0;
                l[(size_t) i] = r[(size_t) i] = nd (rng) + 0.4f * (float) std::sin (2 * 3.14159265 * 55 * t);
            }
            e.process (l.data(), r.data(), 512);
            if (b < 20) continue; // settle
            for (int i = 0; i < 512; ++i)
            {
                if (!std::isfinite (l[(size_t) i]) || !std::isfinite (r[(size_t) i])) finite = false;
                peak = std::max (peak, (double) std::max (std::fabs (l[(size_t) i]), std::fabs (r[(size_t) i])));
            }
        }
        const double limit = std::pow (10.0, (st.ceilingDb + 0.7) / 20.0);
        const bool checkCeiling = !st.delta && !st.bypass;
        const bool ok = idsOk && catOk && unique && finite && (!checkCeiling || peak <= limit);
        std::printf ("%s  %-8s %-28s peak %.3f (limit %.3f)\n", ok ? "PASS" : "FAIL", p.category.c_str(), p.name.c_str(), peak, limit);
        fails += !ok; ++n;
    }
    std::printf ("%d presets, %d failures\n", n, fails);
    return fails ? 1 : 0;
}
