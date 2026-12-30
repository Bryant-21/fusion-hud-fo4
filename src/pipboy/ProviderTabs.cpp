#include "pch.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/ItemIcons.h"
#include "hud/Providers.h"
#include "pipboy/Parts.h"
#include "pipboy/core/HotkeyPads.h"
#include "pipboy/core/ProviderTabs.h"
#include "hud/InputHandlers.h"

// The keyboard reaches the tab movie directly; gamepad buttons come through here (Install).
namespace fusionhud::pipboy::providertabs {
namespace {
using Value = Scaleform::GFx::Value;
namespace menurefs = fusionui::fo4::menurefs;
constexpr const char* kFactoryPath = "root.FusionHUD.factory";

bool Strings(const Scaleform::GFx::FunctionHandler::Params& params, std::uint32_t count)
{
    if (params.argCount < count) return false;
    for (std::uint32_t i = 0; i < count; ++i)
        if (!params.args[i].IsString()) return false;
    return true;
}

std::uint32_t Index(const Value& value) { return value.IsNumber() && value.GetNumber() >= 0 ? static_cast<std::uint32_t>(value.GetNumber()) : 0; }

class TabsHandler : public Scaleform::GFx::FunctionHandler {
    void Call(const Params& params) override
    {
        if (!params.retVal) return;
        params.movie->CreateArray(params.retVal);
        for (const auto& tab : core::CollectTabs(providers::Snapshot())) {
            Value entry;
            params.movie->CreateObject(&entry);
            entry.SetMember("provider", Value(tab.provider.c_str()));
            entry.SetMember("id", Value(tab.id.c_str()));
            entry.SetMember("label", Value(tab.label.c_str()));
            entry.SetMember("inv", Value(tab.inv));
            entry.SetMember("invId", Value(tab.invId));
            entry.SetMember("filter", Value(tab.filter));
            params.retVal->PushBack(entry);
        }
    }
} g_tabs;

class TabHandler : public Scaleform::GFx::FunctionHandler {
    void Call(const Params& params) override
    {
        if (!params.retVal || !Strings(params, 2)) return;
        const auto content = core::CollectTab(providers::Snapshot(), params.args[0].GetString(), params.args[1].GetString(),
                                              params.argCount > 2 ? Index(params.args[2]) : 0);
        auto& movie = *params.movie;
        Value rows, lines, hints;
        movie.CreateArray(&rows);
        movie.CreateArray(&lines);
        movie.CreateArray(&hints);
        for (const auto& row : content.rows) {
            Value entry;
            movie.CreateObject(&entry);
            entry.SetMember("id", Value(row.id));
            entry.SetMember("text", Value(row.text.c_str()));
            entry.SetMember("indent", Value(row.indent));
            entry.SetMember("header", Value(row.header));
            entry.SetMember("equipped", Value(row.equipped));
            if (!row.icon.empty()) entry.SetMember("icon", Value(itemicons::GlyphKey(row.icon).c_str()));
            entry.SetMember("model", Value(row.model));
            rows.PushBack(entry);
        }
        for (const auto& line : content.lines) {
            Value entry;
            movie.CreateObject(&entry);
            entry.SetMember("text", Value(line.text.c_str()));
            entry.SetMember("meter", Value(static_cast<double>(line.meter)));
            entry.SetMember("marker", Value(static_cast<double>(line.marker)));
            entry.SetMember("value", Value(line.value.c_str()));
            lines.PushBack(entry);
        }
        for (const auto& hint : content.hints) {
            Value entry;
            movie.CreateObject(&entry);
            entry.SetMember("action", Value(hint.action.c_str()));
            entry.SetMember("key", Value(hint.key.c_str()));
            entry.SetMember("gamepad", Value(hint.gamepad.c_str()));
            entry.SetMember("label", Value(hint.label.c_str()));
            entry.SetMember("keyCode", Value(hint.keyCode));
            entry.SetMember("padCode", Value(hint.padCode));
            entry.SetMember("enabled", Value(hint.enabled));
            hints.PushBack(entry);
        }
        movie.CreateObject(params.retVal);
        params.retVal->SetMember("rows", rows);
        params.retVal->SetMember("lines", lines);
        params.retVal->SetMember("hints", hints);
    }
} g_tab;

class ActionHandler : public Scaleform::GFx::FunctionHandler {
    void Call(const Params& params) override
    {
        if (!Strings(params, 3)) return;
        core::SendTabAction(providers::Snapshot(), params.args[0].GetString(), params.args[1].GetString(), params.args[2].GetString(),
                            params.argCount > 3 ? Index(params.args[3]) : 0);
    }
} g_action;

// As PipboyInventoryMenu::LoadCurrentItem3D shows an inventory item.
class ModelHandler : public Scaleform::GFx::FunctionHandler {
    void Call(const Params& params) override
    {
        auto* manager = RE::PipboyManager::GetSingleton();
        auto* model = params.argCount > 0 ? RE::TESForm::GetFormByID(Index(params.args[0])) : nullptr;
        if (!manager || !model || !model->As<RE::TESBoundObject>()) return;
        manager->inv3DModelManager.EnableRendering("InventoryMenu");
        manager->inv3DModelManager.LoadInventoryItem(model, nullptr, 1);
    }
} g_model;

bool PadButton(RE::BS_BUTTON_CODE code)
{
    using enum RE::BS_BUTTON_CODE;
    switch (code) {
    case kAButton:
    case kBButton:
    case kXButton:
    case kYButton:
    case kLStick:
    case kRStick:
    case kLShoulder:
    case kRShoulder:
        return true;
    default:
        return false;
    }
}

// A gamepad press while a provider tab shows goes to factory.ProviderTabPad; the tab eats it when one of its keys uses it.
class PadInput : public RE::BSInputEventUser {
public:
    bool ShouldHandleEvent(const RE::InputEvent* event) override
    {
        const auto* button = event ? event->As<RE::ButtonEvent>() : nullptr;
        return button && button->device == RE::INPUT_DEVICE::kGamepad && PadButton(button->GetBSButtonCode());
    }

    void OnButtonEvent(const RE::ButtonEvent* event) override
    {
        if (!event || event->disabled) return;
        const auto code = static_cast<std::uint32_t>(event->GetBSButtonCode());
        // Events come every frame a button is held: the press acts once.
        if (!held_.Take(code, event->QJustPressed(), event->QReleased())) {
            if (!event->QJustPressed() || !Send(code)) return;
            held_.Fired(code, false);
        }
        const_cast<RE::ButtonEvent*>(event)->disabled = true;
    }

private:
    static bool Send(std::uint32_t code)
    {
        const auto menu = RE::UI::GetSingleton() ? menurefs::Get<RE::PipboyMenu>() : nullptr;
        if (!menu || !menu->OnStack() || menu->disableInputCounter || menu->showingModalMessage || menu->pipboyHiddenByAnotherMenu ||
            !menu->IsMenuDisplayEnabled() || !menu->inputEventHandlingEnabled || !menu->uiMovie)
            return false;
        Value factory, handled, arg(code);
        return menu->uiMovie->GetVariable(&factory, kFactoryPath) && factory.IsObject() && factory.Invoke("ProviderTabPad", &handled, &arg, 1) &&
               handled.IsBoolean() && handled.GetBoolean();
    }

    hotkeypads::Swallow held_;
};
}

namespace {
// `field`: the hints' "keyCode" or "padCode".
std::vector<std::uint32_t> ShownCodes(const char* field)
{
    std::vector<std::uint32_t> codes;
    const auto menu = RE::UI::GetSingleton() ? menurefs::Get<RE::PipboyMenu>() : nullptr;
    Value factory, shown;
    const Value arg(field);
    if (!menu || !menu->OnStack() || !menu->uiMovie || !menu->uiMovie->GetVariable(&factory, kFactoryPath) || !factory.IsObject() ||
        !factory.Invoke("ProviderTabCodes", &shown, &arg, 1) || !shown.IsArray())
        return codes;
    for (std::uint32_t i = 0; i < shown.GetArraySize(); ++i) {
        Value code;
        if (!shown.GetElement(i, &code)) continue;
        if (code.IsUInt()) codes.push_back(code.GetUInt());
        else if (code.IsInt() && code.GetInt() > 0) codes.push_back(static_cast<std::uint32_t>(code.GetInt()));
        else if (code.IsNumber() && code.GetNumber() > 0) codes.push_back(static_cast<std::uint32_t>(code.GetNumber()));
    }
    return codes;
}
}

std::vector<std::uint32_t> ShownKeys() { return ShownCodes("keyCode"); }
std::vector<std::uint32_t> ShownPads() { return ShownCodes("padCode"); }

void Bind(Scaleform::GFx::Movie& movie, Scaleform::GFx::Value& code)
{
    const std::array<std::pair<const char*, Scaleform::GFx::FunctionHandler*>, 4> calls{
        {{"providerTabs", &g_tabs}, {"providerTab", &g_tab}, {"providerTabAction", &g_action}, {"providerModel", &g_model}}};
    for (const auto& [name, handler] : calls) {
        Value function;
        movie.CreateFunction(&function, handler);
        code.SetMember(name, function);
    }
}

void Install()
{
    static bool installed{};
    if (installed) return;
    auto* controls = RE::MenuControls::GetSingleton();
    if (!controls) {
        spdlog::error("Pip-Boy provider tabs: MenuControls missing; gamepad keys off");
        return;
    }
    static PadInput input;
    inputhandlers::Register(&input);
    installed = true;
}
}
