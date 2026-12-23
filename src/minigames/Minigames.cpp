#include "pch.h"
#include "minigames/Minigames.h"
#include "minigames/TableKit.h"
#include "minigames/TableView.h"
#include "legends/B21LegendsMinigamesAPI.h"
#include "fusionframework/Paths.h"
#include "fusionui/FusionUI.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/Keybinds.h"
#include "hud/UiText.h"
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

// The table games', Legends choice screens' and HUD layout editor's keys.
namespace fusionhud::keybinds {
void RegisterMenuKeys()
{
    using i18n::Text;
    const std::vector<std::string> tables{"Table games"}, choice{"Legends"}, editor{"HUD layout editor"};
    Add({"tableStandKey", Text("$FusionHUD_KeyTableStand", "Stand"), 'R', 0, FUSIONUI_PAD_X, tables, Text("$FusionHUD_KeyTableStandWhen", "Blackjack, a hand in play.")});
    Add({"tableDoubleKey", Text("$FusionHUD_KeyTableDouble", "Double Down"), 'T', 0, FUSIONUI_PAD_Y, tables, Text("$FusionHUD_KeyTableDoubleWhen", "Blackjack, when the hand may double.")});
    Add({"tableSplitKey", Text("$FusionHUD_KeyTableSplit", "Split"), 'Q', 0, FUSIONUI_PAD_LB, tables, Text("$FusionHUD_KeyTableSplitWhen", "Blackjack, when the hand may split.")});
    Add({"tableSpinKey", Text("$FusionHUD_KeyTableSpin", "Spin"), 'R', 0, FUSIONUI_PAD_X, tables, Text("$FusionHUD_KeyTableSpinWhen", "Roulette, with a bet placed.")});
    Add({"tableClearBetsKey", Text("$FusionHUD_KeyTableClearBets", "Clear Bets"), 'T', 0, FUSIONUI_PAD_Y, tables, Text("$FusionHUD_KeyTableClearBetsWhen", "Roulette.")});
    Add({"tableBetDownKey", Text("$FusionHUD_KeyTableBetDown", "Lower Bet"), 'Q', 0, FUSIONUI_PAD_LB, tables, Text("$FusionHUD_KeyTableBetDownWhen", "Roulette.")});
    Add({"tableBetUpKey", Text("$FusionHUD_KeyTableBetUp", "Raise Bet"), 'E', 0, FUSIONUI_PAD_RB, tables, Text("$FusionHUD_KeyTableBetUpWhen", "Roulette.")});
    Add({"tablePlayKey", Text("$FusionHUD_KeyTablePlay", "Play Caravan"), 'R', 0, FUSIONUI_PAD_X, tables, Text("$FusionHUD_KeyTablePlayWhen", "Caravan, building the deck; starts the game.")});
    Add({"tableDiscardKey", Text("$FusionHUD_KeyTableDiscard", "Discard"), 'R', 0, FUSIONUI_PAD_X, tables, Text("$FusionHUD_KeyTableDiscardWhen", "Caravan, your turn.")});
    Add({"tableDisbandKey", Text("$FusionHUD_KeyTableDisband", "Disband"), 'T', 0, FUSIONUI_PAD_Y, tables, Text("$FusionHUD_KeyTableDisbandWhen", "Caravan, your turn.")});
    Add({"choiceNextKey", Text("$FusionHUD_KeyChoiceNext", "Continue"), 'R', 0, FUSIONUI_PAD_X, choice, Text("$FusionHUD_KeyChoiceNextWhen", "A Legends of the Wasteland choice or allocation screen.")});
    Add({"choiceResetKey", Text("$FusionHUD_KeyChoiceReset", "Reset"), 'T', 0, FUSIONUI_PAD_Y, choice, Text("$FusionHUD_KeyChoiceResetWhen", "A Legends of the Wasteland allocation screen.")});
    Add({"serviceTabPrevKey", Text("$FusionHUD_KeyServicePrevTab", "Previous Tab"), 'C', 0, FUSIONUI_PAD_LB, {"Repair"}, Text("$FusionHUD_KeyServiceTabWhen", "A vendor's repair list, Fallout 76 styles.")});
    Add({"serviceTabNextKey", Text("$FusionHUD_KeyServiceNextTab", "Next Tab"), 'V', 0, FUSIONUI_PAD_RB, {"Repair"}, Text("$FusionHUD_KeyServiceTabWhen", "A vendor's repair list, Fallout 76 styles.")});
    Add({"layoutUndoKey", Text("$FusionHUD_KeyLayoutUndo", "Undo"), 'Z', 2, kNoPad, editor, Text("$FusionHUD_KeyLayoutWhen", "The layout editor.")});
    Add({"layoutRedoKey", Text("$FusionHUD_KeyLayoutRedo", "Redo"), 'Y', 2, kNoPad, editor, Text("$FusionHUD_KeyLayoutWhen", "The layout editor.")});
    Add({"layoutSaveKey", Text("$FusionHUD_KeyLayoutSave", "Save Layout"), 'S', 2, kNoPad, editor, Text("$FusionHUD_KeyLayoutSaveWhen", "The layout editor. Enter saves too.")});
    Add({"layoutHideKey", Text("$FusionHUD_KeyLayoutHide", "Show / Hide Piece"), 'V', 0, kNoPad, editor, Text("$FusionHUD_KeyLayoutSelectedWhen", "The layout editor, with pieces selected.")});
    Add({"layoutHideWhileEditingKey", Text("$FusionHUD_KeyLayoutHideWhileEditing", "Hide While Editing"), 'H', 0, kNoPad, editor, Text("$FusionHUD_KeyLayoutWhen", "The layout editor.")});
    Add({"layoutResetKey", Text("$FusionHUD_KeyLayoutReset", "Reset Piece"), 'R', 0, kNoPad, editor, Text("$FusionHUD_KeyLayoutSelectedWhen", "The layout editor, with pieces selected.")});
    Add({"layoutGridKey", Text("$FusionHUD_KeyLayoutGrid", "Grid"), 'G', 0, kNoPad, editor, Text("$FusionHUD_KeyLayoutWhen", "The layout editor.")});
}
}
