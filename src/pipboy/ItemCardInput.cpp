#include "pch.h"
#include "fusionui/fo4/MenuRefs.h"
#include "pipboy/Parts.h"
#include "hud/InputHandlers.h"

#include <RE/T/ThumbstickEvent.h>
#include <cmath>

namespace fusionhud::pipboy {
namespace {
using Value = Scaleform::GFx::Value;
namespace menurefs = fusionui::fo4::menurefs;

bool ScrollCard(int delta, bool pointer)
{
    const auto menu = RE::UI::GetSingleton() ? menurefs::Get<RE::PipboyMenu>() : nullptr;
    if (!menu || !menu->OnStack() || menu->disableInputCounter || menu->showingModalMessage || menu->pipboyHiddenByAnotherMenu ||
        !menu->IsMenuDisplayEnabled() || !menu->inputEventHandlingEnabled || !menu->uiMovie)
        return false;
    Value factory, handled;
    if (!menu->uiMovie->GetVariable(&factory, "root.FusionHUD.factory") || !factory.IsObject()) return false;
    Value args[]{Value(delta), Value(pointer)};
    return factory.Invoke("ScrollItemCard", &handled, args, 2) && handled.IsBoolean() && handled.GetBoolean();
}

class ItemCardInput : public RE::BSInputEventUser {
public:
    bool ShouldHandleEvent(const RE::InputEvent* event) override
    {
        if (!event) return false;
        if (const auto* stick = event->As<RE::ThumbstickEvent>()) return stick->QIDCode() == RE::ThumbstickEvent::kRight;
        const auto* button = event->As<RE::ButtonEvent>();
        return button && button->device == RE::INPUT_DEVICE::kMouse &&
               (button->GetBSButtonCode() == RE::BS_BUTTON_CODE::kWheelUp || button->GetBSButtonCode() == RE::BS_BUTTON_CODE::kWheelDown);
    }

    void OnButtonEvent(const RE::ButtonEvent* event) override
    {
        if (!event || event->disabled || !event->QPressed()) return;
        if (ScrollCard(event->GetBSButtonCode() == RE::BS_BUTTON_CODE::kWheelUp ? 1 : -1, true))
            const_cast<RE::ButtonEvent*>(event)->disabled = true;
    }

    void OnThumbstickEvent(const RE::ThumbstickEvent* event) override
    {
        if (!event || event->disabled || std::abs(event->yValue) < 0.5f || std::abs(event->yValue) < std::abs(event->xValue)) return;
        if (ScrollCard(event->yValue > 0 ? 1 : -1, false)) const_cast<RE::ThumbstickEvent*>(event)->disabled = true;
    }
};
}

bool InstallItemCardInput()
{
    auto* controls = RE::MenuControls::GetSingleton();
    if (!controls) return false;
    static ItemCardInput input;
    inputhandlers::Register(&input);
    return true;
}
}
