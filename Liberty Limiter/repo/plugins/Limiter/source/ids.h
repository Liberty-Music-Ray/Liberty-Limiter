#pragma once

#include "pluginterfaces/base/funknown.h"
#include "public.sdk/source/vst/vstaudioeffect.h"

namespace Liberty { namespace Lim {

// Class IDs. They must never change after release.
static const Steinberg::FUID kProcessorUID (0x4C494245, 0x52545945, 0x51000002, 0x50524F43);
static const Steinberg::FUID kControllerUID (0x4C494245, 0x52545945, 0x51000002, 0x434F4E54);

constexpr const char* kPluginName = "Liberty Limiter";
constexpr const char* kPluginVersion = "0.3.0";
constexpr const char* kInstanceMessage = "LibertyLimiterInstance";

// Saved-state header. Parameters are stored as (id, normalised value) pairs, so a later
// version can add parameters without breaking older projects.
constexpr Steinberg::int32 kStateMagic = 0x314D494C; // "LIM1"
constexpr Steinberg::int32 kStateVersion = 1;

}} // namespace Liberty::Lim
