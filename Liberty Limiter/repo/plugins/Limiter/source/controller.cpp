#include "controller.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#if SMTG_OS_WINDOWS
 #include "ui/ui_win.h"
#endif

#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstmessage.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace lim = liberty::lim;

namespace Liberty { namespace Lim {

namespace {

UnitID unitForId (int id)
{
    if (id >= 100 && id < 130) return 1;
    if (id >= 130 && id < 150) return 2;
    if (id >= 150 && id < 170) return 3;
    return 4;
}

bool isUiOnly (int id) { return id == lim::pMeterWin; }

class LimParam : public Parameter
{
public:
    LimParam (const lim::ParamSpec& s) : Parameter (makeInfo (s)), spec_ (s) {}

    void toString (ParamValue v, String128 out) const SMTG_OVERRIDE
    {
        UString (out, 128).fromAscii (lim::formatPlain (spec_, lim::plainFromNorm (spec_, v)).c_str());
    }
    bool fromString (const TChar* text, ParamValue& v) const SMTG_OVERRIDE
    {
        char ascii[128] = {};
        UString128 w (text);
        w.toAscii (ascii, 128);
        double plain = 0;
        if (!lim::parsePlain (spec_, ascii, plain)) return false;
        v = lim::normFromPlain (spec_, plain);
        return true;
    }
    ParamValue toPlain (ParamValue n) const SMTG_OVERRIDE { return lim::plainFromNorm (spec_, n); }
    ParamValue toNormalized (ParamValue p) const SMTG_OVERRIDE { return lim::normFromPlain (spec_, p); }

private:
    static ParameterInfo makeInfo (const lim::ParamSpec& s)
    {
        ParameterInfo info {};
        info.id = (ParamID) s.id;
        UString (info.title, 128).fromAscii (s.title.c_str());
        UString (info.shortTitle, 128).fromAscii (s.name.c_str());
        info.units[0] = 0;
        info.unitId = unitForId (s.id);
        info.defaultNormalizedValue = lim::defaultNorm (s);
        info.flags = 0;
        switch (s.kind)
        {
            case lim::Kind::Toggle: info.stepCount = 1; info.flags |= ParameterInfo::kIsList; break;
            case lim::Kind::List: info.stepCount = s.steps - 1; info.flags |= ParameterInfo::kIsList; break;
            case lim::Kind::Int: info.stepCount = s.steps - 1; break;
            default: info.stepCount = 0; break;
        }
        if (s.automatable) info.flags |= ParameterInfo::kCanAutomate;
        if (s.id == lim::pBypass) info.flags |= ParameterInfo::kIsBypass;
        return info;
    }
    lim::ParamSpec spec_;
};

} // namespace

tresult PLUGIN_API LimController::initialize (FUnknown* context)
{
    tresult r = EditControllerEx1::initialize (context);
    if (r != kResultOk) return r;

    // Build rule from the Live 12 tests: never expose more than 128 automatable parameters.
    if (lim::countAutomatable() > lim::kNumAutomatableMax) return kResultFalse;

    const char* unitNames[4] = { "Main", "Advanced", "Multiband", "Display" };
    for (int u = 0; u < 4; ++u)
    {
        String128 name {};
        UString (name, 128).fromAscii (unitNames[u]);
        addUnit (new Unit (name, (UnitID) (u + 1), kRootUnitId));
    }
    for (const auto& s : lim::allSpecs()) parameters.addParameter (new LimParam (s));
    hist_.reset ({ snapshot(), presetName_ });
    ab_.reset (hist_.current());
    return kResultOk;
}

tresult PLUGIN_API LimController::setComponentState (IBStream* state)
{
    if (!state) return kResultFalse;
    int32 magic = 0, version = 0, count = 0;
    if (state->read (&magic, sizeof (magic), nullptr) != kResultOk || magic != kStateMagic) return kResultFalse;
    if (state->read (&version, sizeof (version), nullptr) != kResultOk) return kResultFalse;
    if (state->read (&count, sizeof (count), nullptr) != kResultOk || count < 0 || count > 4096) return kResultFalse;
    for (int32 i = 0; i < count; ++i)
    {
        int32 id = 0;
        double v = 0;
        if (state->read (&id, sizeof (id), nullptr) != kResultOk) break;
        if (state->read (&v, sizeof (v), nullptr) != kResultOk) break;
        if (lim::indexOfId (id) >= 0) setParamNormalized ((ParamID) id, v);
    }
    hist_.rebase ({ snapshot(), presetName_ });
    return kResultOk;
}

tresult PLUGIN_API LimController::setState (IBStream* state)
{
    if (!state) return kResultFalse;
    int32 magic = 0, w = 0, h = 0;
    if (state->read (&magic, sizeof (magic), nullptr) != kResultOk || magic != kStateMagic) return kResultFalse;
    if (state->read (&w, sizeof (w), nullptr) != kResultOk || state->read (&h, sizeof (h), nullptr) != kResultOk) return kResultFalse;
    if (w >= 700 && w <= 4000 && h >= 420 && h <= 3000) { winW_ = w; winH_ = h; }
    return kResultOk;
}

tresult PLUGIN_API LimController::getState (IBStream* state)
{
    if (!state) return kResultFalse;
    const int32 magic = kStateMagic, w = winW_, h = winH_;
    state->write ((void*) &magic, sizeof (magic), nullptr);
    state->write ((void*) &w, sizeof (w), nullptr);
    state->write ((void*) &h, sizeof (h), nullptr);
    return kResultOk;
}

tresult PLUGIN_API LimController::notify (IMessage* message)
{
    if (!message) return kInvalidArgument;
    if (std::strcmp (message->getMessageID(), kInstanceMessage) == 0)
    {
        int64 id = 0;
        if (message->getAttributes()->getInt ("Id", id) == kResultOk) meters_ = lim::SharedRegistry::instance().find ((uint32_t) id);
        return kResultOk;
    }
    return EditControllerEx1::notify (message);
}

tresult PLUGIN_API LimController::setParamNormalized (ParamID id, ParamValue value)
{
    const tresult r = EditControllerEx1::setParamNormalized (id, value);
    if ((int) id == lim::pOversample || (int) id == lim::pDuckLook)
    {
        const int v = (int) std::floor (lim::plainFromNorm (*lim::findSpec ((int) id), value) + 0.5);
        int& last = (int) id == lim::pOversample ? lastOs_ : lastLook_;
        if (v != last)
        {
            last = v;
            if (meters_) (int) id == lim::pOversample ? meters_->oversampleIndex.store (v) : meters_->lookIndex.store (v);
            // Oversampling and look-ahead change the plugin delay: tell the host so it re-aligns the track.
            if (componentHandler) componentHandler->restartComponent (kLatencyChanged);
        }
    }
    return r;
}

IPlugView* PLUGIN_API LimController::createView (FIDString name)
{
#if SMTG_OS_WINDOWS
    if (name != nullptr && FIDStringsEqual (name, ViewType::kEditor)) return new LimView (this);
#else
    (void) name;
#endif
    return nullptr;
}

// ---- snapshots, undo, A/B, presets -----------------------------------------------------------

LimController::Snapshot LimController::snapshot()
{
    Snapshot s;
    for (const auto& spec : lim::allSpecs())
        if (!isUiOnly (spec.id)) s.push_back (getParamNormalized ((ParamID) spec.id));
    return s;
}

void LimController::applySnapshot (const Snapshot& s)
{
    size_t k = 0;
    for (const auto& spec : lim::allSpecs())
    {
        if (isUiOnly (spec.id)) continue;
        if (k >= s.size()) break;
        const double v = s[k++];
        if (std::fabs (getParamNormalized ((ParamID) spec.id) - v) > 1e-9)
        {
            beginEdit ((ParamID) spec.id);
            setParamNormalized ((ParamID) spec.id, v);
            performEdit ((ParamID) spec.id, v);
            endEdit ((ParamID) spec.id);
        }
    }
}

void LimController::commitUndoPoint() { hist_.commit ({ snapshot(), presetName_ }); }

void LimController::restoreFromHistory()
{
    applySnapshot (hist_.current().values);
    presetName_ = hist_.current().name;
}

void LimController::undo() { if (hist_.undo()) restoreFromHistory(); }
void LimController::redo() { if (hist_.redo()) restoreFromHistory(); }
void LimController::seekHistory (int index) { if (hist_.seek (index)) restoreFromHistory(); }

void LimController::toggleAB()
{
    // Each side keeps its own settings and its own preset name.
    const liberty::lim::HistoryState next = ab_.swap ({ snapshot(), presetName_ });
    applySnapshot (next.values);
    presetName_ = next.name;
    hist_.rebase ({ snapshot(), presetName_ });
}

void LimController::applyPreset (const lim::Preset& p)
{
    Snapshot s;
    for (const auto& spec : lim::allSpecs())
    {
        if (isUiOnly (spec.id)) continue;
        double v = spec.def;
        for (const auto& kv : p.values) if (kv.first == spec.id) v = kv.second;
        s.push_back (lim::normFromPlain (spec, v));
    }
    applySnapshot (s);
    presetName_ = p.name;
    commitUndoPoint();
}

lim::Preset LimController::currentAsPreset (const std::string& name, const std::string& category)
{
    lim::Preset p;
    p.name = name;
    p.category = category;
    for (const auto& spec : lim::allSpecs())
    {
        if (isUiOnly (spec.id)) continue;
        p.values.push_back ({ spec.id, lim::plainFromNorm (spec, getParamNormalized ((ParamID) spec.id)) });
    }
    return p;
}

}} // namespace Liberty::Lim
