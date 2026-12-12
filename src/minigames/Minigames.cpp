#include "pch.h"
#include "minigames/Minigames.h"
#include "minigames/TableKit.h"
#include "minigames/TableView.h"
#include "legends/B21LegendsMinigamesAPI.h"
#include "fusionframework/Paths.h"
#include "fusionui/FusionUI.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/ProviderApi.h"
#include "hud/Providers.h"
#include "messagebox/core/MessageBox.h"

#include <string>

namespace fusionhud::minigames {
namespace {
const B21LOTW_MinigamesApi* g_api{};

// Everything below runs on the render thread except Advance; the Legends API is thread safe.
class Table final : public fusionhud::Client {
public:
    void OnContextCreated(const fusionui::FrameContext&) override
    {
        fusionui::fo4::InitContext();
        table::Release();
    }

    void OnDeviceLost() override { table::Release(); }

    void OnFocusChanged(bool focused) override
    {
        if (!focused) return;
        state_ = {};
        age_ = 0;
        refused_ = false;
    }

    void Draw(const fusionui::FrameContext& frame) override
    {
        table::Begin(frame.d3d, fusionframework::paths::GameRoot() / "Data");
        // The snapshot also lets the opponent take its due move, so it is read every frame; that move can grow it
        // between the size query and the read.
        auto needed = g_api->snapshot(nullptr, 0);
        for (int tries = 0; tries < 3; ++tries) {
            text_.resize(needed);
            const auto got = g_api->snapshot(text_.data(), needed);
            if (got <= needed) break;
            needed = got;
        }
        if (std::string_view(text_.c_str()) != last_) {
            last_ = text_.c_str();
            session_ = nlohmann::json::parse(last_, nullptr, false);
        }
        age_ += frame.deltaSeconds;
        if (!session_.is_object() || session_.value("game", 0) == B21LOTW_MG_NONE) {
            fusionui::Close(*this);
            return;
        }
        // The dim stays: the tables have no backing panel, so the cards and chips would sit straight on the live world.
        fusionui::fo4::BeginMenu("##fusionhud-minigames", 0.65F, fusionui::fo4::kFo76Stage);
        view::Intent intent;
        try {
            intent = view::Draw(session_, state_, frame.deltaSeconds, age_ >= messagebox::kArmSeconds, refused_);
        } catch (const nlohmann::json::exception& e) {
            // A field of a type this build does not read: leave the table, as the player could no longer.
            spdlog::error("Legends minigames: snapshot unreadable ({}); left the table", e.what());
            intent = {.leave = true};
        }
        fusionui::fo4::EndMenu();
        refused_ = false;
        if (intent.leave) {
            g_api->close();
            fusionui::Close(*this);
        } else if (intent.action != 0) {
            refused_ = g_api->act(intent.action, intent.a, intent.b, intent.c, intent.d) == 0;
        }
    }

private:
    std::string text_, last_;
    nlohmann::json session_;
    view::State state_;
    float age_{};
    bool refused_{};
};
Table g_table;

// A game a converted script opened shows once the player is back in gameplay (dialogue has closed).
void Advance(void*, const FUSIONHUD_Tick* tick, FUSIONHUD_Overlays*)
{
    if (!tick || !tick->gameplay || fusionui::IsOpen(g_table) || g_api->game() == B21LOTW_MG_NONE) return;
    if (!fusionui::Open(g_table)) spdlog::warn("Legends minigames: the table could not open; another window holds focus");
}
}

void Install()
{
    g_api = providerapi::Resolve<B21LOTW_MinigamesApi>("B21_LegendsOfTheWasteland.dll", "B21LOTW_GetMinigamesApi",
                                                       B21LOTW_MINIGAMES_API_VERSION);
    if (!g_api) return;
    fusionui::Register(g_table, {.name = "FusionHUDLegendsMinigames", .modal = true, .pausesGame = true});
    FUSIONHUD_Provider provider{};
    provider.size = sizeof(provider);
    provider.name = "FusionHUD.LegendsMinigames";
    provider.advance = Advance;
    providers::Register(&provider);
    spdlog::info("Legends of the Wasteland minigames: Caravan and casino tables registered");
}
}
