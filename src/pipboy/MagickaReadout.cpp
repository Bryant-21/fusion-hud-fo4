#include "pch.h"
#include "hud/Magicka.h"
#include "pipboy/Parts.h"

#include <array>
#include <cmath>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

// Magicka as text in the Pip-Boy's bottom bar while a magic mod turns the magicka bar on: beside AP on STAT, and in place
// of the weapon damage totals on a provider's ITEM tab.
namespace fusionhud::pipboy::magickareadout {
namespace {
using Value = Scaleform::GFx::Value;
using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
Advance original{};

std::mutex mutex;
std::optional<std::string> readout;

constexpr float kRefresh = 0.25F;
float untilRefresh{};
bool damageHidden{};
double fillWidth{};

constexpr auto kFieldName = "FusionHUD_Magicka";
// Info_mc's stock layout. Its backgrounds keep their size: a timeline clip a script has resized stops following the
// timeline, and the ITEM and DATA frames move these same ones.
constexpr double kXpMeterX = 309.55, kXpMeterScale = 1.362, kShortXpMeterScale = 0.4;
constexpr double kStatX = 407, kItemX = 408, kTextY = 4.9, kStatWidth = 188, kItemWidth = 380;

double Number(const Value& object, const char* name)
{
    Value value;
    if (!object.GetMember(name, &value)) return 0;
    return value.IsNumber() ? value.GetNumber() : value.IsInt() ? value.GetInt() : value.IsUInt() ? value.GetUInt() : 0;
}

bool Find(Value& parent, const char* name, Value& child)
{
    const std::array<Value, 1> lookup{Value{name}};
    return parent.Invoke("getChildByName", &child, lookup) && child.IsDisplayObject();
}

// Pipboy_Meter divides its fill by the meter's scale, so each of its redraws stretches the fill back to the full bar.
void KeepFillInside(Value& meter)
{
    Value fill;
    if (!meter.GetMember("Fill_mc", &fill) || !fill.IsDisplayObject()) return;
    const double drawn = Number(fill, "width");
    if (std::abs(drawn - fillWidth) < 0.1) return;
    fill.SetMember("width", Value{drawn * Number(meter, "scaleX") / kXpMeterScale});
    fillWidth = Number(fill, "width");
}

// embedFonts stays off: forced on, the Pip-Boy draws squares.
bool TextField(Scaleform::GFx::Movie& movie, Value& bar, Value& field)
{
    if (Find(bar, kFieldName, field)) return true;
    Value format;
    const std::array<Value, 3> look{Value{"$MAIN_Font_Bold"}, Value{30}, Value{0xffffffU}};
    movie.CreateObject(&format, "flash.text.TextFormat", look.data(), static_cast<std::uint32_t>(look.size()));
    movie.CreateObject(&field, "flash.text.TextField");
    if (!format.IsObject() || !field.IsDisplayObject()) return false;
    field.SetMember("name", Value{kFieldName});
    field.SetMember("defaultTextFormat", format);
    field.SetMember("autoSize", Value{"left"});
    field.SetMember("selectable", Value{false});
    field.SetMember("mouseEnabled", Value{false});
    field.SetMember("y", Value{kTextY});
    const std::array<Value, 1> args{field};
    return bar.Invoke("addChild", nullptr, args);
}

void Draw(Scaleform::GFx::Movie& movie, const std::optional<std::string>& text)
{
    Value bar, frame;
    if (!movie.GetVariable(&bar, "root.Menu_mc.BottomBar_mc.Info_mc") || !bar.IsDisplayObject()) return;
    const std::string_view page = bar.GetMember("currentLabel", &frame) && frame.IsString() ? frame.GetString() : "";

    double x = 0, width = 0;
    if (Value meter; page == "StatsPage" && Find(bar, "XPMeter_mc", meter) && std::abs(Number(meter, "x") - kXpMeterX) < 1) {
        if (text) {
            KeepFillInside(meter);
            meter.SetMember("scaleX", Value{kShortXpMeterScale});
        }
        else if (std::abs(Number(meter, "scaleX") - kShortXpMeterScale) < 0.01) meter.SetMember("scaleX", Value{kXpMeterScale});
        x = kStatX, width = kStatWidth;
    } else if (Value damage; page == "InvPage_Weapons" && Find(bar, "DMGDRWidget_mc", damage)) {
        const bool magicTab = text && itemtabs::ProviderTabShown();
        if (magicTab) damage.SetMember("visible", Value{false});
        else if (damageHidden) damage.SetMember("visible", Value{true});
        damageHidden = magicTab;
        if (magicTab) x = kItemX, width = kItemWidth;
    }

    Value field;
    if (!text || width == 0) {
        if (Find(bar, kFieldName, field)) field.SetMember("visible", Value{false});
        return;
    }
    if (!TextField(movie, bar, field)) return;
    field.SetMember("text", Value{text->c_str()});
    field.SetMember("scaleX", Value{1.0});
    if (const double drawn = Number(field, "width"); drawn > width) field.SetMember("scaleX", Value{width / drawn});
    field.SetMember("x", Value{x});
    field.SetMember("visible", Value{true});
}

void PipboyAdvance(RE::IMenu* base, float seconds, std::uint64_t time)
{
    original(base, seconds, time);
    if ((untilRefresh -= seconds) <= 0) {
        untilRefresh = kRefresh;
        // Providers answer about magicka on the game's task thread.
        F4SE::GetTaskInterface()->AddTask([] {
            auto now = magicka::Readout(RE::PlayerCharacter::GetSingleton());
            std::scoped_lock lock(mutex);
            readout = std::move(now);
        });
    }
    std::optional<std::string> text;
    {
        std::scoped_lock lock(mutex);
        text = readout;
    }
    if (base->uiMovie) Draw(*base->uiMovie, text);
}
}

void Install()
{
    if (original) return;
    ArmAndWrite(REL::Relocation<std::uintptr_t>{RE::VTABLE::PipboyMenu[0]}, 4, original, &PipboyAdvance);
}
}
