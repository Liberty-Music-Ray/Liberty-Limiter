#pragma once
// Windows plugin view for Liberty Limiter: a child window drawn with Direct2D and DirectWrite.
#include "public.sdk/source/common/pluginview.h"

namespace Liberty { namespace Lim {

class LimController;

class LimView : public Steinberg::CPluginView
{
public:
    explicit LimView (LimController* controller);
    ~LimView() override;

    Steinberg::tresult PLUGIN_API isPlatformTypeSupported (Steinberg::FIDString type) override;
    Steinberg::tresult PLUGIN_API onSize (Steinberg::ViewRect* newSize) override;
    Steinberg::tresult PLUGIN_API canResize() override { return Steinberg::kResultTrue; }
    Steinberg::tresult PLUGIN_API checkSizeConstraint (Steinberg::ViewRect* rect) override;
    void attachedToParent() override;
    void removedFromParent() override;

private:
    struct Impl;
    Impl* impl = nullptr;
};

}} // namespace Liberty::Lim
