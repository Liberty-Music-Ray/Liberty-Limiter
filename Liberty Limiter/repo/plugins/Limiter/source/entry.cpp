#include "controller.h"
#include "ids.h"
#include "processor.h"

#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

// Called by the platform entry point when the library loads and unloads.
bool InitModule () { return true; }
bool DeinitModule () { return true; }

BEGIN_FACTORY_DEF ("Liberty Music Ray", "https://hyperfollow.com/LibertyMusicRay", "")

    DEF_CLASS2 (INLINE_UID_FROM_FUID (Liberty::Lim::kProcessorUID),
                PClassInfo::kManyInstances,
                kVstAudioEffectClass,
                Liberty::Lim::kPluginName,
                Vst::kDistributable,
                PlugType::kFxDynamics,
                Liberty::Lim::kPluginVersion,
                kVstVersionString,
                Liberty::Lim::LimProcessor::createInstance)

    DEF_CLASS2 (INLINE_UID_FROM_FUID (Liberty::Lim::kControllerUID),
                PClassInfo::kManyInstances,
                kVstComponentControllerClass,
                "Liberty Limiter Controller",
                0,
                "",
                Liberty::Lim::kPluginVersion,
                kVstVersionString,
                Liberty::Lim::LimController::createInstance)

END_FACTORY
