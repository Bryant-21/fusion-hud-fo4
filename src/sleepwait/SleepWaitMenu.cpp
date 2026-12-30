#include "pch.h"
#include "sleepwait/SleepWaitMenu.h"
#include "styles/common/SleepWait.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/ButtonBar.h"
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

        // SleepWaitMenu::fElapsedRestingSecs on OG, NG and AE: the next hour passes once it reaches 1, then it is 0 again.
        constexpr std::ptrdiff_t kElapsedRestingSecs = 0x100;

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
        std::vector<std::pair<Value, bool>> g_hidden;  // and whether the stock movie showed it
        std::optional<float> g_anchor;  // game hour the wait began
        float g_anchorRawDays{};
        Date g_anchorDay;
        int g_waitHours{};
        bool g_counting{};  // the game has begun the wait; a mod that keeps it running in menus passes Accept on some frames later
        float g_shown{};   // hours of the wait shown as passed
        bool g_stopping{};  // Cancel, or an interruption: the coming hour will not pass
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

        Date Today() {
            Date date;
            if (const auto* calendar = RE::Calendar::GetSingleton(); calendar && calendar->gameYear && calendar->gameMonth && calendar->gameDay)
                date = {.year = static_cast<int>(calendar->gameYear->value), .month = static_cast<int>(calendar->gameMonth->value), .day = static_cast<int>(calendar->gameDay->value)};
            return date;
        }

        // Survival wakes the player by bed, after a day at the most.
        int MaxDays(bool sleeping) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return sleeping && player && player->GetDifficultyLevel() >= RE::DifficultyLevel::kSurvival ? 0 : kMaxDays;
        }

        int HoursLeft() {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player ? static_cast<int>((player->sleepSeconds + 3599) / 3600) : 0;
        }

        float HoursPassed() {
            const auto* calendar = RE::Calendar::GetSingleton();
            if (!calendar || !g_anchor) return 0.0F;
            const float hours = (calendar->rawDaysPassed - g_anchorRawDays) * 24.0F + GameHour() - *g_anchor;
            return std::clamp(WholeMinutes(hours), 0.0F, static_cast<float>(g_waitHours));
        }

        float& ElapsedResting(RE::IMenu& menu) { return *reinterpret_cast<float*>(reinterpret_cast<std::uintptr_t>(&menu) + kElapsedRestingSecs); }

        // The title as Calendar::GetTimeDateString writes it; a 24-hour replacement movie's has no AM or PM. The stock movie's own
        // is written as the menu opens, and the clock moves on under a mod that keeps the game running in menus.
        std::string Title(const std::string& stock, const Date& day, float start, float shown) {
            const auto text = [](const char* name) -> std::string {
                auto* settings = RE::GameSettingCollection::GetSingleton();
                const auto* setting = settings ? settings->GetSetting(name) : nullptr;
                return setting ? std::string(setting->GetString()) : std::string();
            };
            const std::string am = text("sTimeAM"), pm = text("sTimePM");
            const float hour = Arrival(start, shown);
            auto clock = Clock(hour, true);
            const bool twelveHour = !am.empty() && !pm.empty() && (stock.find(am) != std::string::npos || stock.find(pm) != std::string::npos);
            clock = twelveHour ? clock.substr(0, clock.find(' ')) + (clock.ends_with("AM") ? am : pm) : Clock(hour, false);
            return std::format("{}    {}", ArrivalDate(day, start, shown), clock);
        }

        // The stock movie caps its count at 24 after each hour, and the menu compares that count to see the next hour pass.
        void RunLongWait(RE::IMenu& menu, int hoursLeft) {
            menu.menuObj.SetMember("hours", Value{hoursLeft});
            auto& elapsed = ElapsedResting(menu);
            elapsed = std::max(elapsed, 1.0F - HourPause(g_waitHours));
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

        // Every top-level clip but the sleep fade goes; works for replacement movies that keep a "Fade" child too. The stock
        // ButtonHintBar_mc starts invisible and shows itself on each redraw, the first of them before our first advance, so alpha
        // holds what `visible` cannot.
        void HideStock(Value& menuObj) {
            const int count = Int(menuObj, "numChildren", 0);
            for (int i = 0; i < count; ++i) {
                Value child, index{i};
                if (!menuObj.Invoke("getChildAt", &child, &index, 1) || !child.IsDisplayObject()) continue;
                Value name;
                if (child.GetMember("name", &name) && name.IsString() && std::string_view(name.GetString()).find("Fade") != std::string_view::npos) continue;
                const bool visible = Flag(child, "visible");
                Value alpha;
                if (!visible && child.GetMember("alpha", &alpha) && alpha.IsNumber() && alpha.GetNumber() == 0.0) continue;
                child.SetMember("alpha", Value{0.0});
                child.SetMember("visible", Value{false});
                g_hidden.emplace_back(child, visible);
            }
        }

        void ShowStock() {
            for (auto& [child, visible] : g_hidden) {
                child.SetMember("alpha", Value{1.0});
                child.SetMember("visible", Value{visible});
            }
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
            buttonbar::OwnHints(kMenu, true);
            std::lock_guard lock(g_mutex);
            ++g_shared.session;
            g_shared.startHours = Int(menu.menuObj, "hours", 1);
            g_shared.accept.reset();
            g_shared.cancel = false;
            spdlog::info("sleep / wait: native menu over {} ({})", kMenu, Flag(menu.menuObj, "sleeping") ? "sleep" : "wait");
        }

        void Refresh(RE::IMenu& menu, float delta) {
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
            if (hasCode && cancel) {
                g_stopping = true;
                code.Invoke("Cancel");
            } else if (hasCode && accept && !waiting) {
                // A preset's odd minutes pass first; Calendar::Update rolls the date over once the hour tops 24.
                if (auto* calendar = RE::Calendar::GetSingleton(); calendar && calendar->gameHour && accept->extra > 0.0F)
                    calendar->gameHour->value += accept->extra;
                // OnAccept reads `hours` and calls PlayerCharacter::Wait / Sleep with it.
                menuObj.SetMember("hours", Value{accept->Total()});
                g_anchor = GameHour();
                g_anchorDay = Today();
                if (const auto* calendar = RE::Calendar::GetSingleton()) g_anchorRawDays = calendar->rawDaysPassed;
                code.Invoke("Accept");
                g_waitHours = accept->Total();
                g_counting = false;
                g_shown = 0.0F;
                g_stopping = false;
            }
            const int left = g_anchor ? HoursLeft() : 0;
            if (left > 0) g_counting = true;
            if (g_anchor && g_counting) {
                // An interrupted wait has no hours left while the menu takes a last second to close.
                if (left == 0) g_stopping = true;
                else if (g_waitHours > kMaxHours) RunLongWait(menu, left);
                g_shown = g_stopping ? std::max(g_shown, HoursPassed()) : ShownHours(g_shown, HoursPassed(), std::max(1.0F - ElapsedResting(menu), 0.0F), delta);
            }
            HideStock(menuObj);

            const bool sleeping = Flag(menuObj, "sleeping");
            View view{.sleeping = sleeping,
                      .waiting = g_anchor.has_value(),
                      .now = GameHour(),
                      .anchor = g_anchor.value_or(GameHour()),
                      .waitHours = g_waitHours,
                      .elapsed = g_anchor ? g_shown : 0.0F,
                      .date = StockDate(menuObj),
                      .day = g_anchor ? g_anchorDay : Today(),
                      .maxDays = MaxDays(sleeping),
                      .light = Light(),
                      .dial = DialSetting()};
            if (view.date.empty()) view.date = Clock(view.now, true);
            else view.date = Title(view.date, view.day, view.anchor, view.elapsed);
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
                buttonbar::OwnHints(kMenu, false);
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
            Refresh(*menu, delta);
        }
    }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        fusionui::Register(g_client, {.name = "FusionHUDSleepWait", .modal = true, .pausesGame = false, .padPointer = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::SleepWaitMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceSleepWait);
        spdlog::info("sleep / wait: hooked to SleepWaitMenu ([SleepWait] bEnabled)");
    }
}
