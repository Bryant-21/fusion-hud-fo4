#include "pch.h"
#include "hud/Crosshair.h"
#include "hud/Settings.h"

namespace fusionhud::statushud {
namespace {
using Update = void (*)(RE::BSGFxDisplayObject*);
Update originalUpdate{};
struct CrosshairState {
    std::byte prefix[0x600];
    RE::BSFixedStringCS requestedState;
    RE::NiPoint2 visibleMinimum;
    RE::NiPoint2 visibleMaximum;
    float screenWidth;
    float minimumRadius;
    float maximumRadius;
    float spread;
};
static_assert(offsetof(CrosshairState, requestedState) == 0x600);
static_assert(offsetof(CrosshairState, spread) == 0x624);

void UpdateCrosshair(RE::BSGFxDisplayObject* object)
{
    originalUpdate(object);
    if (fusionhud::settings::Standby()) return;
    const auto& state = *reinterpret_cast<const CrosshairState*>(object);
    const auto radius = CrosshairRadius(state.visibleMinimum.x, state.visibleMaximum.x,
        state.screenWidth, state.spread, state.minimumRadius, state.maximumRadius, crosshairNoBloom);
    object->SetMember("B21RequestedState", Scaleform::GFx::Value{state.requestedState.c_str()});
    object->SetMember("B21RequestedRadius", Scaleform::GFx::Value{radius});
    Scaleform::GFx::Value visible, alpha;
    object->GetMember("visible", &visible);
    object->GetMember("alpha", &alpha);
    const auto shown = visible.IsBoolean() && visible.GetBoolean();
    const auto opacity = alpha.IsNumber() ? alpha.GetNumber() : -1;
    static std::string previous;
    static bool previousShown{}, previousValid{};
    static double previousOpacity{-1};
    static unsigned reports{};
    const std::string requested{state.requestedState.c_str()};
    const auto valid = radius >= 0;
    if ((requested != previous || shown != previousShown || valid != previousValid || (opacity > 0) != (previousOpacity > 0)) && reports < 128) {
        ++reports;
        spdlog::info("status HUD crosshair: requested={} visible={} alpha={} radius={} width={} spread={}",
            requested, shown, opacity, radius, state.screenWidth, state.spread);
    }
    previous = requested;
    previousShown = shown;
    previousValid = valid;
    previousOpacity = opacity;
}
}
void InstallCrosshairPresentation()
{
    if (originalUpdate) return;
    REL::Relocation<std::uintptr_t> table{RE::VTABLE::HUDCrosshair[0]};
    ArmAndWrite(table, 4, originalUpdate, &UpdateCrosshair);
}
}
