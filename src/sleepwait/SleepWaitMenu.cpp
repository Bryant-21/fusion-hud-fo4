#include "pch.h"
#include "sleepwait/SleepWaitMenu.h"
#include "styles/common/SleepWait.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/Settings.h"

#include <mutex>
#include <optional>

namespace fusionhud::sleepwait {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        namespace menurefs = fusionui::fo4::menurefs;
        constexpr std::string_view kMenu = "SleepWaitMenu";

        REL::Relocation<Advance> g_advance;

        struct Shared {
            std::uint64_t session{};
            int startHours = kMinHours;
            View view;
            std::optional<Picker> accept;  // from the render thread: the wait to start
            bool cancel{};
        };
        std::mutex g_mutex;
        Shared g_shared;

        // Main thread only.
        RE::IMenu* g_menu{};
        bool g_skip{};             // this open stays the stock menu's
        std::vector<Value> g_hidden;
        std::optional<float> g_anchor;  // game hour the wait began
        int g_waitHours{};
        Opener g_opener;

        bool Enabled() { return settings::Effective()->GetBool("SleepWait", "bEnabled", true); }

        Dial DialSetting() {
            const auto value = settings::Effective()->GetString("SleepWait", "sDayDial", "auto");
            return value == "half" ? Dial::Half : value == "full" ? Dial::Full : value == "off" ? Dial::Off : Dial::Auto;
        }

        bool Blocked() {
            return menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() || menurefs::IsOpen<RE::MessageBoxMenu>();
        }

        bool Flag(const Value& object, const char* name) {
            Value value;
            return object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
        }

        int Int(const Value& object, const char* name, int fallback) {
            Value value;
            if (!object.GetMember(name, &value)) return fallback;
            return value.IsInt() ? value.GetInt() : value.IsUInt() ? static_cast<int>(value.GetUInt()) : value.IsNumber() ? static_cast<int>(value.GetNumber()) : fallback;
        }

        std::string StockDate(const Value& menuObj) {
            Value field, text;
            if (menuObj.GetMember("CurrentTime_tf", &field) && field.IsObject() && field.GetMember("text", &text) && text.IsString()) return text.GetString();
            return {};
        }

        float GameHour() {
            const auto* calendar = RE::Calendar::GetSingleton();
            return calendar && calendar->gameHour ? calendar->gameHour->value : 12.0F;
        }

        DayLight Light() {
            DayLight light;
            const auto* sky = RE::Sky::GetSingleton();
            if (const auto* climate = sky ? sky->currentClimate : nullptr) {
                // TNAM: sunrise / sunset begin and end in 10-minute steps.
                const auto hour = [](std::uint8_t tnam) { return tnam / 6.0F; };
                const float sunriseBegin = hour(climate->sunriseBegin), sunriseEnd = hour(climate->sunriseEnd);
                const float sunsetBegin = hour(climate->sunsetBegin), sunsetEnd = hour(climate->sunsetEnd);
                if (sunriseBegin < sunriseEnd && sunriseEnd < sunsetBegin && sunsetBegin < sunsetEnd && sunsetEnd <= 24.0F)
                    light = {.sunriseBegin = sunriseBegin, .sunriseEnd = sunriseEnd, .sunsetBegin = sunsetBegin, .sunsetEnd = sunsetEnd};
            }
            return light;
        }

        // Every top-level clip but the sleep fade goes; works for replacement movies that keep a "Fade" child too.
        void HideStock(Value& menuObj) {
            const int count = Int(menuObj, "numChildren", 0);
            for (int i = 0; i < count; ++i) {
                Value child, index{i};
                if (!menuObj.Invoke("getChildAt", &child, &index, 1) || !child.IsDisplayObject()) continue;
                Value name;
                if (child.GetMember("name", &name) && name.IsString() && std::string_view(name.GetString()).find("Fade") != std::string_view::npos) continue;
                if (!Flag(child, "visible")) continue;
                child.SetMember("visible", Value{false});
                g_hidden.push_back(child);
            }
        }

        void ShowStock() {
            for (auto& child : g_hidden) child.SetMember("visible", Value{true});
            g_hidden.clear();
        }

        class Menu final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                View view;
                {
                    std::lock_guard lock(g_mutex);
                    if (g_shared.session != session_) {
                        session_ = g_shared.session;
                        picker_ = {};
                        picker_.Set(g_shared.startHours);
                    }
                    view = g_shared.view;
                }
                fusionui::fo4::BeginMenu("##fusionhud-sleep-wait", 0.0F, fusionui::fo4::kFo76Stage);
                const auto outcome = sleepwait::Menu(view, picker_);
                fusionui::fo4::EndMenu();
                if (outcome == Outcome::None) return;
                std::lock_guard lock(g_mutex);
                if (outcome == Outcome::Accept) g_shared.accept = picker_;
                else g_shared.cancel = true;
            }

        private:
            std::uint64_t session_{};
            Picker picker_;
        };
        Menu g_client;

        void Reset() {
            fusionui::Close(g_client);
            g_hidden.clear();
            g_menu = nullptr;
            g_skip = false;
            g_anchor.reset();
            g_opener = {};
        }

        void Begin(RE::IMenu& menu) {
            Reset();
            g_menu = &menu;
            g_skip = !Enabled() || !menu.menuObj.IsObject();
            if (g_skip) return;
            HideStock(menu.menuObj);
            std::lock_guard lock(g_mutex);
            ++g_shared.session;
            g_shared.startHours = Int(menu.menuObj, "hours", 1);
            g_shared.accept.reset();
            g_shared.cancel = false;
            spdlog::info("sleep / wait: native menu over {} ({})", kMenu, Flag(menu.menuObj, "sleeping") ? "sleep" : "wait");
        }

        void Refresh(RE::IMenu& menu) {
            if (g_menu != &menu) Begin(menu);
            if (g_skip) return;
            auto& menuObj = menu.menuObj;
            Value code;
            const bool hasCode = menuObj.GetMember("BGSCodeObj", &code) && code.IsObject();
            std::optional<Picker> accept;
            bool cancel{};
            {
                std::lock_guard lock(g_mutex);
                accept = std::exchange(g_shared.accept, std::nullopt);
                cancel = std::exchange(g_shared.cancel, false);
            }
            const bool waiting = Flag(menuObj, "waiting") || g_anchor;
            if (hasCode && cancel) code.Invoke("Cancel");
            else if (hasCode && accept && !waiting) {
                // A preset's odd minutes pass first; Calendar::Update rolls the date over once the hour tops 24.
                if (auto* calendar = RE::Calendar::GetSingleton(); calendar && calendar->gameHour && accept->extra > 0.0F)
                    calendar->gameHour->value += accept->extra;
                // OnAccept reads `hours` and calls PlayerCharacter::Wait / Sleep with it.
                menuObj.SetMember("hours", Value{accept->hours});
                g_anchor = GameHour();
                g_waitHours = accept->hours;
                code.Invoke("Accept");
            }
            if (g_hidden.empty()) HideStock(menuObj);

            View view{.sleeping = Flag(menuObj, "sleeping"),
                      .waiting = g_anchor.has_value(),
                      .now = GameHour(),
                      .anchor = g_anchor.value_or(GameHour()),
                      .waitHours = g_waitHours,
                      .remaining = std::clamp(Int(menuObj, "hours", 0), 0, g_waitHours),
                      .date = StockDate(menuObj),
                      .light = Light(),
                      .dial = DialSetting()};
            if (view.date.empty()) view.date = Clock(view.now, true);
            {
                std::lock_guard lock(g_mutex);
                g_shared.view = std::move(view);
            }
            if (Blocked()) {
                fusionui::Close(g_client);
                g_opener = {};
                return;
            }
            if (g_opener.Step(g_client) == Opener::State::Failed) {
                spdlog::warn("sleep / wait: FusionUI could not open the menu; using the stock one");
                ShowStock();
                fusionui::Close(g_client);
                g_skip = true;
            }
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (event.menuName == kMenu) {
                    // Hidden before the stock menu's first frame draws; its first advance would be a frame late.
                    if (const auto menu = event.opening ? menurefs::Get(kMenu) : nullptr) Begin(*menu);
                    else Reset();
                }
                // The menu stops advancing under the pause menu and console, so Refresh's Blocked() never runs; it reopens after.
                if (event.opening && (event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME)) fusionui::Close(g_client), g_opener = {};
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void AdvanceSleepWait(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*menu);
        }
    }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_client, {.name = "FusionHUDSleepWait", .modal = true, .pausesGame = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::SleepWaitMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceSleepWait);
        spdlog::info("sleep / wait: hooked to SleepWaitMenu ([SleepWait] bEnabled)");
    }
}
