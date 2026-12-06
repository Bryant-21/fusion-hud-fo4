#include "pch.h"
#include "inspect/GameCursor.h"
#include "inspect/core/GameCursorRules.h"
#include "hud/Client.h"
#include "hud/Settings.h"
#include "fusionui/Common.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo76/Theme.h"

#include <imgui.h>

#include <atomic>

namespace fusionhud::inspect::cursor {
    namespace {
        namespace menurefs = fusionui::fo4::menurefs;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);

        constexpr std::uint8_t kShared = 128;
        std::uint8_t g_owners{};
        std::atomic<bool> g_drawShared{};
        REL::Relocation<Advance> g_advance;

        void SetGameArrowVisible(bool visible) {
            const auto menu = RE::UI::GetSingleton() ? menurefs::Get("CursorMenu") : nullptr;
            if (!menu || !menu->uiMovie) return;
            for (const auto* path : {"root1", "root"}) {
                Scaleform::GFx::Value root;
                if (menu->uiMovie->GetVariable(&root, path) && (root.IsDisplayObject() || root.IsObject())) {
                    root.SetMember("visible", Scaleform::GFx::Value{visible});
                    return;
                }
            }
        }

        void DrawArrow(const fusionui::FrameContext& frame) {
            fusionui::common::DrawGameCursor(ImGui::GetForegroundDrawList(), {frame.cursorX, frame.cursorY},
                                             fusionui::fo76::theme::MenuInk(), ImGui::GetStyle().MouseCursorScale);
        }

        class Shared final : public Client {
        public:
            void Draw(const fusionui::FrameContext& frame) override {
                if (g_drawShared) DrawArrow(frame);
            }
        };
        Shared g_shared;
        Opener g_opener;

        void Release() {
            g_drawShared = false;
            if (fusionui::IsOpen(g_shared)) fusionui::Close(g_shared);
            g_opener = {};
            Cover(static_cast<Owner>(kShared), false);
        }

        // Runs while the CursorMenu is up, after FO4's own advance.
        void AdvanceCursor(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            if (!Replaces(settings::Standby(), menu->menuFlags.all(RE::UI_MENU_FLAGS::kCustomRendering), menu->customRendererName.c_str()))
                return Release();
            const bool modal = menurefs::IsOpen(RE::BSFixedString("FUSIONUI_CursorMenu")) ||
                               menurefs::IsOpen(RE::BSFixedString("FUSIONUI_PauseCursorMenu"));
            // The game's arrow goes only once ours is up.
            const bool up = g_opener.Step(g_shared) == Opener::State::Open;
            // Under a FusionUI modal the framework hides the arrow; showing it here would flash it for a frame.
            if (!modal) Cover(static_cast<Owner>(kShared), up);
            g_drawShared = DrawsReplacement(up, modal, g_owners & ~kShared);
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && event.menuName == RE::CursorMenu::MENU_NAME) Release();
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Cover(Owner owner, bool covering) {
        const auto before = g_owners;
        g_owners = covering ? (g_owners | owner) : (g_owners & ~owner);
        if (g_owners) SetGameArrowVisible(false);
        else if (before) SetGameArrowVisible(true);
    }

    void Draw(const fusionui::FrameContext& frame) {
        // The game shows no arrow for a controller either.
        if (frame.device != fusionui::Device::KeyboardMouse) return;
        DrawArrow(frame);
    }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        // It mirrors the game's arrow, which shows over the title and pause menus and through fades.
        fusionui::Register(g_shared, {.name = "FusionHUDGameCursor", .modal = false, .drawsDuringLoad = true, .opensAtTitle = true,
                                      .showsOverPauseMenu = true});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::CursorMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceCursor);
        spdlog::info("game cursor: FusionUI's arrow replaces the CursorMenu's on screen");
    }
}
