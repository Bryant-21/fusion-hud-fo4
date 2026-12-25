#include "pch.h"
#include "core/ConditionFill.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/ConditionNumbers.h"
#include "pipboy/Parts.h"
#include "repair/core/RepairRules.h"

#include <array>
#include <optional>
#include <vector>

// The INV page's paperdoll shows a resist number per body part; a condition mod's CND (itemRow, list PIPBOY) draws as a
// bar by each one, the lowest of the worn pieces covering that part.
namespace fusionhud::pipboy::paperdoll {
namespace {
using Value = Scaleform::GFx::Value;
using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
Advance original{};
float sinceRefresh{};

constexpr auto kLayerName = "FusionHUD_CND";
constexpr auto kNumberName = "Number_tf";
constexpr double kBarWidth = 40;
constexpr std::uint32_t kBodyBit = 1u << 3;  // slot 33: outfits and underarmor, which count for every limb

// Bit n is biped slot 30 + n, as the paperdoll's own slots read them.
struct Region {
    const char* clip;
    std::uint32_t bits;
    bool body;
    bool beside;  // the bar goes right of the number: the tab names are close above the head's, the feet above the torso's
};
constexpr std::array kRegions{
    Region{"Head_Resist_mc", (1u << 0) | (1u << 1) | (1u << 2) | (1u << 16) | (1u << 17) | (1u << 19), false, true},
    Region{"Torso_Resist_mc", 1u << 11, true, true}, Region{"LArm_Resist_mc", 1u << 12, true, false},
    Region{"RArm_Resist_mc", 1u << 13, true, false},  Region{"LLeg_Resist_mc", 1u << 14, true, false},
    Region{"RLeg_Resist_mc", 1u << 15, true, false},
};

struct Worn {
    RE::TESBoundObject* object;
    const RE::ExtraDataList* extra;
    std::uint32_t stackIndex, bits;
};

std::vector<Worn> WornArmor(RE::PlayerCharacter& player)
{
    std::vector<Worn> worn;
    auto* inventory = player.inventoryList;
    if (!inventory) return worn;
    RE::BSAutoReadLock lock{inventory->rwLock};
    for (auto& item : inventory->data) {
        auto* armor = item.object ? item.object->As<RE::TESObjectARMO>() : nullptr;
        if (!armor) continue;
        std::uint32_t stackIndex{};
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++stackIndex)
            if (stack->IsEquipped())
                worn.push_back({item.object, stack->extra.get(), stackIndex, armor->bipedModelData.bipedObjectSlots});
    }
    return worn;
}

// Asked outside the inventory lock: providers select the stack themselves.
std::array<std::optional<float>, kRegions.size()> Conditions()
{
    std::array<std::optional<float>, kRegions.size()> lowest{};
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player) return lowest;
    std::optional<float> body;
    for (const auto& piece : WornArmor(*player)) {
        FUSIONHUD_ItemSubject subject{sizeof(subject), piece.object, piece.extra, player, nullptr, piece.stackIndex, 0,
                                      FUSIONHUD_LIST_PIPBOY};
        const auto condition = pull::ItemRowOf(subject).condition;
        if (!condition) continue;
        const auto lower = [&](std::optional<float>& slot) { slot = slot ? std::min(*slot, *condition) : *condition; };
        if (piece.bits & kBodyBit) lower(body);
        for (std::size_t i = 0; i < kRegions.size(); ++i)
            if (piece.bits & kRegions[i].bits) lower(lowest[i]);
    }
    for (std::size_t i = 0; i < kRegions.size(); ++i)
        if (!lowest[i] && kRegions[i].body) lowest[i] = body;
    return lowest;
}

double Number(const Value& object, const char* name)
{
    Value value;
    if (!object.IsObject() || !object.GetMember(name, &value)) return 0;
    return value.IsNumber() ? value.GetNumber() : value.IsInt() ? value.GetInt() : value.IsUInt() ? value.GetUInt() : 0;
}

bool Member(const Value& object, const char* name, Value& result)
{
    return object.IsObject() && object.GetMember(name, &result) && result.IsObject();
}

bool Find(Value& parent, const char* name, Value& child)
{
    const std::array<Value, 1> lookup{Value{name}};
    return parent.Invoke("getChildByName", &child, lookup) && child.IsDisplayObject();
}

Value Layer(Scaleform::GFx::Movie& movie, Value& parent)
{
    Value child;
    if (Find(parent, kLayerName, child)) return child;
    movie.CreateObject(&child, "flash.display.Sprite");
    if (!child.IsDisplayObject()) return {};
    child.SetMember("name", Value{kLayerName});
    child.SetMember("mouseEnabled", Value{false});
    child.SetMember("mouseChildren", Value{false});
    const std::array<Value, 1> args{child};
    if (!parent.Invoke("addChild", nullptr, args)) return {};
    return child;
}

// embedFonts stays off: forced on, the Pip-Boy draws squares.
bool NumberField(Scaleform::GFx::Movie& movie, Value& layer, Value& field)
{
    const bool reuse = Find(layer, kNumberName, field);
    Value format;
    const std::array<Value, 3> look{Value{"$MAIN_Font"}, Value{12}, Value{0xffffffU}};
    movie.CreateObject(&format, "flash.text.TextFormat", look.data(), static_cast<std::uint32_t>(look.size()));
    if (!reuse) movie.CreateObject(&field, "flash.text.TextField");
    if (!format.IsObject() || !field.IsDisplayObject()) return false;
    format.SetMember("align", Value{settings::ConditionAlignment(*settings::Effective())});
    field.SetMember("name", Value{kNumberName});
    field.SetMember("defaultTextFormat", format);
    if (reuse) return true;
    field.SetMember("selectable", Value{false});
    field.SetMember("mouseEnabled", Value{false});
    field.SetMember("width", Value{kBarWidth});
    field.SetMember("height", Value{20});
    const std::array<Value, 1> args{field};
    return layer.Invoke("addChild", nullptr, args);
}

void Rect(Value& graphics, double x, double y, double width, double height, double alpha, std::uint32_t color = 0xffffff)
{
    const std::array<Value, 2> fill{Value{color}, Value{alpha}};
    const std::array<Value, 4> bounds{Value{x}, Value{y}, Value{width}, Value{height}};
    graphics.Invoke("beginFill", nullptr, fill);
    graphics.Invoke("drawRect", nullptr, bounds);
    graphics.Invoke("endFill");
}

// White like the stock text, so the Pip-Boy colour tints it. Above 100% a thin line over the bar shows the extra. Fills
// from the right like the item card's meter, or both from the left with [PipboyList] sConditionDirection or [Status] bReverseBars.
void DrawBar(Scaleform::GFx::Movie& movie, Value& entry, bool beside, std::optional<float> condition, bool numbers, bool reversed)
{
    Value icon, bounds, layer = Layer(movie, entry), graphics;
    if (!layer.IsDisplayObject() || !Member(layer, "graphics", graphics)) return;
    graphics.Invoke("clear");
    Value field;
    if (Find(layer, kNumberName, field)) field.SetMember("visible", Value{false});
    if (!condition || !Member(entry, "Icon_mc", icon)) return;
    const std::array<Value, 1> space{entry};
    if (!icon.Invoke("getBounds", &bounds, space) || !bounds.IsObject()) return;
    numbers = numbers && NumberField(movie, layer, field);
    const double height = numbers ? 14 : 7;
    double x = Number(bounds, "x"), y = Number(bounds, "y") - height - 4;
    if (Value resist; beside && Member(entry, "Value_tf", resist)) {
        x = Number(resist, "x") + Number(resist, "textWidth") + 8;
        y = Number(bounds, "y") + (Number(bounds, "height") - height) / 2;
    }
    const double fill = std::clamp(*condition, 0.0F, 1.0F);
    // The number needs contrast over the full and the empty part.
    if (numbers) Rect(graphics, x, y, kBarWidth, height, 1.0, 0x333333);
    else Rect(graphics, x, y, kBarWidth, height, 0.3);
    const auto part = [&](double share, double top, double tall, double alpha) {
        const double width = kBarWidth * share;
        Rect(graphics, reversed ? x : x + kBarWidth - width, top, width, tall, alpha);
    };
    if (fill > 0) part(fill, y, height, numbers ? 0.35 : 1.0);
    if (*condition > 1.0F) part(std::min(*condition - 1.0F, 1.0F), y - 3, 2, 1.0);
    if (!numbers) return;
    field.SetMember("text", Value{repair::Percent(*condition).c_str()});
    field.SetMember("x", Value{x});
    // A text field keeps 2 units above its first line.
    field.SetMember("y", Value{y + (height - Number(field, "textHeight")) / 2 - 2});
    field.SetMember("visible", Value{true});
}

bool CurrentPage(RE::PipboyMenu& menu, Value& page)
{
    if (Member(menu.menuObj, "CurrentPage", page)) return true;
    Value root;
    return menu.uiMovie->GetVariable(&root, "root.Menu_mc") && Member(root, "CurrentPage", page);
}

void PipboyAdvance(RE::IMenu* base, float seconds, std::uint64_t time)
{
    original(base, seconds, time);
    sinceRefresh += seconds;
    if (sinceRefresh < 0.25F) return;
    sinceRefresh = 0;
    auto& menu = *static_cast<RE::PipboyMenu*>(base);
    Value page, doll;
    if (!menu.uiMovie || !CurrentPage(menu, page) || !Member(page, "PaperDoll_mc", doll)) return;
    const bool enabled = settings::Effective()->GetBool("PipboyList", "bPaperDollCondition", true);
    const bool numbers = settings::Effective()->GetBool("PipboyList", "bConditionNumbers", false);
    const bool reversed = conditionfill::Reversed(
        conditionfill::Parse(settings::Effective()->GetString("PipboyList", "sConditionDirection", "auto")), true,
        settings::Effective()->GetBool("Status", "bReverseBars", false));
    const auto conditions = enabled ? Conditions() : decltype(Conditions()){};
    for (std::size_t i = 0; i < kRegions.size(); ++i)
        if (Value entry; Member(doll, kRegions[i].clip, entry)) DrawBar(*menu.uiMovie, entry, kRegions[i].beside, conditions[i], numbers, reversed);
}
}

void Install()
{
    if (original) return;
    ArmAndWrite(REL::Relocation<std::uintptr_t>{RE::VTABLE::PipboyMenu[0]}, 4, original, &PipboyAdvance);
}
}
