#include "pch.h"
#include "skyrim/Progression.h"
#include "skyrim/B21NorthernFablesProgressionAPI.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/Tasks.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/ProviderApi.h"
#include "hud/Providers.h"
#include "hud/UiText.h"
#include "messagebox/core/MessageBox.h"
#include "styles/common/SkyrimProgression.h"

#include <atomic>
#include <format>
#include <mutex>
#include <string>

namespace fusionhud::skyrim {
namespace {
const B21NF_ProgressionApi* g_api{};

bool Active() { return g_api && g_api->active() != 0; }

const char* Str(const char* text) { return text ? text : ""; }

bool ReadSkill(std::uint32_t index, B21NF_Skill& out)
{
    out = {};
    out.size = sizeof(out);
    return g_api->skill(index, &out) != 0;
}

bool ReadCharacter(B21NF_Character& out)
{
    out = {};
    out.size = sizeof(out);
    return g_api->character(&out) != 0;
}

// Main / UI thread: the API's state copied out for the render thread.
Data Read()
{
    Data data;
    if (B21NF_Character c{}; ReadCharacter(c)) data.character = {c.level, c.experience, c.threshold, c.perkPoints, c.pendingLevelUps};
    B21NF_Skill s{};
    for (std::uint32_t index = 0, count = g_api->skillCount(); index < count; ++index) {
        auto& skill = data.skills.emplace_back();
        if (!ReadSkill(index, s)) continue;
        skill = {Str(s.name), Str(s.description), s.value, s.base, s.experience, s.threshold, s.legendary, s.canMakeLegendary != 0, {}};
        for (std::uint32_t n = 0; n < s.nodeCount; ++n) {
            B21NF_PerkNode p{};
            p.size = sizeof(p);
            auto& node = skill.nodes.emplace_back();
            if (!g_api->perkNode(index, n, &p)) continue;
            node = {Str(p.name), Str(p.description), p.x, p.y, {}, p.rank, p.maxRank, p.requiredSkill, p.eligible != 0};
            if (p.children) node.children.assign(p.children, p.children + p.childCount);
        }
    }
    return data;
}

struct Shared {
    std::uint64_t session{};
    std::uint64_t settled{};  // the last submit whose result is in `data`
    State start;
    Data data;
};
std::mutex g_mutex;
Shared g_shared;

// Northern Fables applies choose* on its next frame, so the data is re-read for a few frames after a submit.
constexpr int kSettleFrames = 5;

void Refresh(int frames, std::uint64_t submit)
{
    auto data = Read();
    {
        std::lock_guard lock(g_mutex);
        g_shared.data = std::move(data);
        if (frames == 0) g_shared.settled = std::max(g_shared.settled, submit);
    }
    if (frames > 0) F4SE::GetTaskInterface()->AddTask([frames, submit] { Refresh(frames - 1, submit); });
}

template <class Call>
void Submit(std::uint64_t submit, Call call)
{
    fusionui::QueueGameTask([submit, call] {
        call();
        Refresh(kSettleFrames, submit);
    });
}

class Menu final : public fusionhud::Client {
public:
    void OnContextCreated(const fusionui::FrameContext& frame) override
    {
        fusionui::fo4::InitContext();
        fusionui::icons::Load(frame.d3d);
    }

    void Draw(const fusionui::FrameContext& frame) override
    {
        fusionui::icons::Load(frame.d3d);
        Data data;
        std::uint64_t settled{};
        {
            std::lock_guard lock(g_mutex);
            if (g_shared.session != session_) {
                session_ = g_shared.session;
                state_ = g_shared.start;
                age_ = 0;
                closing_ = false;
            }
            data = g_shared.data;
            settled = g_shared.settled;
        }
        age_ += frame.deltaSeconds;
        const bool armed = age_ >= messagebox::kArmSeconds && !closing_;
        fusionui::fo4::BeginMenu("##fusionhud-skyrim-progression", 0.0F, fusionui::fo4::kFo76Stage);
        const auto intent = skyrim::Draw(data, state_, armed, submit_ > settled);
        fusionui::fo4::EndMenu();
        if (closing_) return;
        if (intent.close) {
            closing_ = true;
            fusionui::Close(*this);
            return;
        }
        const auto skill = static_cast<std::uint32_t>(state_.skill);
        if (intent.attribute >= 0)
            Submit(++submit_, [attribute = intent.attribute] {
                if (!g_api->chooseAttribute(attribute)) spdlog::warn("Northern Fables progression: attribute {} refused", attribute);
            });
        if (intent.perk >= 0)
            Submit(++submit_, [skill, node = static_cast<std::uint32_t>(intent.perk)] {
                if (!g_api->choosePerk(skill, node)) spdlog::warn("Northern Fables progression: perk node {} of skill {} refused", node, skill);
            });
        if (intent.legendary)
            Submit(++submit_, [skill] {
                if (!g_api->makeLegendary(skill)) spdlog::warn("Northern Fables progression: legendary skill {} refused", skill);
            });
    }

private:
    std::uint64_t session_{}, submit_{};
    State state_;
    float age_{};
    bool closing_{};
};
Menu g_menu;

// UI or main thread.
void Open(State start)
{
    if (fusionui::IsOpen(g_menu)) return;
    auto data = Read();
    {
        std::lock_guard lock(g_mutex);
        ++g_shared.session;
        g_shared.settled = 0;
        g_shared.start = start;
        g_shared.data = std::move(data);
    }
    if (!fusionui::Open(g_menu)) spdlog::warn("Northern Fables progression: the menu could not open; another window holds focus");
}

void OpenLevelUp()
{
    B21NF_Character character{};
    if (Active() && ReadCharacter(character) && character.pendingLevelUps > 0) Open({.screen = Screen::LevelUp});
}

std::atomic<bool> g_rebase{true};
std::uint64_t g_seenLevel{}, g_seenSkill{};  // UI thread
std::atomic<bool> g_chartOpened{};

void Message(const std::string& text) { RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, false, false); }

void Advance(void*, const FUSIONHUD_Tick* tick, FUSIONHUD_Overlays*)
{
    if (!Active()) return;
    const auto level = g_api->levelUpSequence(), skill = g_api->skillIncreaseSequence();
    if (g_rebase.exchange(false)) g_seenLevel = level, g_seenSkill = skill;
    if (!tick || !tick->gameplay) return;
    if (g_chartOpened.exchange(false)) {
        B21NF_Character character{};
        Open({.screen = ReadCharacter(character) && character.pendingLevelUps > 0 ? Screen::LevelUp : Screen::Skills});
    }
    // The ring holds the last 16; older ones are gone.
    for (auto sequence = std::max(g_seenSkill, skill > 16 ? skill - 16 : 0) + 1; sequence <= skill; ++sequence) {
        std::uint32_t index{};
        float newLevel{};
        B21NF_Skill info{};
        if (g_api->skillIncrease(sequence, &index, &newLevel) && ReadSkill(index, info)) {
            const auto* name = Str(info.name);
            Message(std::vformat(fusionhud::i18n::Text("$FusionHUD_SkillIncreasedTo", "{} increased to {:.0f}"), std::make_format_args(name, newLevel)));
        }
    }
    g_seenSkill = skill;
    if (level == g_seenLevel) return;
    g_seenLevel = level;
    Message(fusionhud::i18n::Text("$FusionHUD_LevelUpLabel", "Level up"));
    OpenLevelUp();
}

class PipboyWatch final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
    {
        if (event.opening && event.menuName == "PipboyMenu") F4SE::GetTaskInterface()->AddTask(OpenLevelUp);
        // FusionFramework [PerkSystem] skyrim = "own": Fallout 4's perk chart gives way to the skills menu.
        if (event.opening && event.menuName == "LevelUpMenu" && g_api->ownsPerkChart()) {
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::BSFixedString{"LevelUpMenu"}, RE::UI_MESSAGE_TYPE::kHide);
                // Advance opens the skills menu in gameplay only: left open, the Pip-Boy would make its LEVEL UP key look dead.
                queue->AddMessage(RE::PipboyMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            }
            g_chartOpened = true;
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};
PipboyWatch g_pipboyWatch;

constexpr std::uint32_t kLevelUpRow = 1000;

void Tabs(void*, FUSIONHUD_PipboyTabListSink* sink)
{
    if (!Active()) return;
    const auto label = fusionhud::i18n::Text("$FusionHUD_SkillsTab", "SKILLS");
    const FUSIONHUD_PipboyTab tab{sizeof(FUSIONHUD_PipboyTab), "nfskills", label.c_str()};
    sink->add(sink->host, &tab);
}

void Row(FUSIONHUD_PipboyTabSink* sink, std::uint32_t id, const std::string& text)
{
    const FUSIONHUD_PipboyTabRow row{sizeof(FUSIONHUD_PipboyTabRow), id, text.c_str(), 0, 0};
    sink->row(sink->host, &row);
}

void Line(FUSIONHUD_PipboyTabSink* sink, const std::string& text, float meter = -1.0F)
{
    const FUSIONHUD_PipboyTabLine line{sizeof(FUSIONHUD_PipboyTabLine), text.c_str(), meter, -1.0F};
    sink->line(sink->host, &line);
}

// Rows: a level-up row while one waits, then each skill (id index + 1) with its level; the selected one's text and
// progress below. Accept or the hint opens that skill's constellation.
void Tab(void*, const char* tab, std::uint32_t selected, FUSIONHUD_PipboyTabSink* sink)
{
    if (!Active() || std::string_view(tab) != "nfskills") return;
    B21NF_Character character{};
    ReadCharacter(character);
    if (character.pendingLevelUps > 0)
        Row(sink, kLevelUpRow, std::vformat(fusionhud::i18n::Text("$FusionHUD_LevelUpToChoose", "Level up: {} to choose"), std::make_format_args(character.pendingLevelUps)));
    B21NF_Skill skill{};
    const auto legendaryRow = fusionhud::i18n::Text("$FusionHUD_LegendarySkillRow", "{}: {:.0f} (Legendary)");
    for (std::uint32_t index = 0, count = g_api->skillCount(); index < count; ++index)
        if (ReadSkill(index, skill)) {
            const auto* name = Str(skill.name);
            Row(sink, index + 1, skill.legendary > 0 ? std::vformat(legendaryRow, std::make_format_args(name, skill.base)) : std::format("{}: {:.0f}", name, skill.base));
        }
    const auto perks = fusionhud::i18n::Text("$FusionHUD_Perks", "Perks");
    const FUSIONHUD_PipboyTabHint hint{sizeof(hint), "perks", "R", "Y", perks.c_str(), 82, 0x18000, 1};
    sink->hint(sink->host, &hint);
    if (selected == kLevelUpRow) Line(sink, fusionhud::i18n::Text("$FusionHUD_ChooseHealthMagickaStamina", "Choose Health, Magicka or Stamina."));
    else if (selected > 0 && ReadSkill(selected - 1, skill)) {
        Line(sink, Str(skill.description));
        Line(sink, std::vformat(fusionhud::i18n::Text("$FusionHUD_LevelFloat", "Level {:.0f}"), std::make_format_args(skill.base)),
             skill.threshold > 0 ? std::clamp(skill.experience / skill.threshold, 0.0F, 1.0F) : 1.0F);
        if (skill.legendary > 0) Line(sink, std::vformat(fusionhud::i18n::Text("$FusionHUD_LegendaryN", "Legendary {}"), std::make_format_args(skill.legendary)));
    }
    Line(sink, std::vformat(fusionhud::i18n::Text("$FusionHUD_PerksToIncrease", "Perks to increase: {}"), std::make_format_args(character.perkPoints)));
}

void TabAction(void*, const char* tab, const char* action, std::uint32_t row)
{
    if (!Active() || std::string_view(tab) != "nfskills") return;
    const std::string_view what(action);
    if (what != "accept" && what != "perks") return;
    if (row == kLevelUpRow) return OpenLevelUp();
    if (row > 0 && row <= g_api->skillCount()) Open({.screen = Screen::Tree, .skill = static_cast<int>(row - 1)});
    else Open({.screen = Screen::Skills});
}
}

void Install()
{
    g_api = providerapi::Resolve<B21NF_ProgressionApi>("B21_NorthernFables.dll", "B21NF_GetProgressionApi", B21NF_PROGRESSION_API_VERSION);
    if (!g_api) return;
    fusionui::Register(g_menu, {.name = "FusionHUDSkyrimProgression", .modal = true, .pausesGame = true});
    FUSIONHUD_Provider provider{};
    provider.size = sizeof(provider);
    provider.name = "FusionHUD.SkyrimProgression";
    provider.advance = Advance;
    provider.pipboyTabs = Tabs;
    provider.pipboyTab = Tab;
    provider.pipboyTabAction = TabAction;
    providers::Register(&provider);
    if (auto* ui = RE::UI::GetSingleton()) ui->RegisterSink<RE::MenuOpenCloseEvent>(&g_pipboyWatch);
    spdlog::info("Northern Fables progression: skills tab, perk constellations and level-up menu registered");
}

void AfterLoad() { g_rebase = true; }
}
