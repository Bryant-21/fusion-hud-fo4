#include "pch.h"
#include "legends/Skills.h"
#include "legends/B21LegendsSkillsAPI.h"
#include "legends/SkillRules.h"
#include "legends/ChoiceView.h"
#include "fusionframework/AlternateStart.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/Tasks.h"
#include "fusionui/fo4/Style.h"
#include "fnvui/FnvUi.h"
#include "hud/Client.h"
#include "hud/Keybinds.h"
#include "hud/ProviderApi.h"
#include "hud/UiText.h"
#include "hud/Providers.h"
#include "messagebox/core/MessageBox.h"
#include "styles/common/MenuParts.h"

#include <atomic>
#include <format>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace fusionhud::legends::skills {
namespace {
const B21LOTW_SkillsApi* g_api{};

struct Skill {
    std::string name, description;
    float value{}, base{};
    bool tagged{}, used{};
};
struct Perk {
    std::uint32_t formID{};
    std::string name, description, icon;  // icon: under Textures\, "" none
    int rank{}, maxRank{}, level{};
    bool trait{}, eligible{};
};
struct Data {
    int ruleset{}, maxSkill{100}, unspentPoints{}, unspentPerks{}, tagCount{}, maxTraits{}, level{1};
    std::array<Skill, kSkillSlots> skills{};
    std::vector<Perk> perks;
};

std::vector<PerkChoice> Choices(const Data& data)
{
    std::vector<PerkChoice> choices;
    for (const auto& perk : data.perks) choices.push_back({perk.rank, perk.maxRank, perk.trait, perk.eligible, perk.level});
    return choices;
}

bool ReadSkill(std::uint32_t slot, B21LOTW_Skill& out)
{
    out = {};
    out.size = sizeof(out);
    return g_api->skill(slot, &out) != 0;
}

bool ReadPerk(std::uint32_t index, B21LOTW_Perk& out)
{
    out = {};
    out.size = sizeof(out);
    return g_api->perk(index, &out) != 0;
}

const char* Str(const char* text) { return text ? text : ""; }

// Legends before API version 4 fills a shorter struct and leaves `icon` out.
std::string PerkIcon(const B21LOTW_Perk& perk)
{
    return perk.size >= offsetof(B21LOTW_Perk, icon) + sizeof(perk.icon) ? Str(perk.icon) : std::string{};
}

// Main / UI thread: the API's state copied out for the render thread.
Data Read()
{
    Data data{.ruleset = g_api->ruleset(),
              .maxSkill = g_api->maxSkill(),
              .unspentPoints = g_api->unspentSkillPoints(),
              .unspentPerks = g_api->unspentPerks(),
              .tagCount = g_api->tagSkillCount(),
              .maxTraits = g_api->maxTraits()};
    if (auto* player = RE::PlayerCharacter::GetSingleton()) data.level = player->GetLevel();
    B21LOTW_Skill skill{};
    for (std::uint32_t slot = 0; slot < kSkillSlots; ++slot)
        if (ReadSkill(slot, skill))
            data.skills[slot] = {Str(skill.name), Str(skill.description), skill.value, skill.base, skill.tagged != 0, skill.used != 0};
    B21LOTW_Perk perk{};
    for (std::uint32_t index = 0, count = g_api->perkCount(); index < count; ++index)
        if (ReadPerk(index, perk))
            data.perks.push_back({perk.formID, Str(perk.name), Str(perk.description), PerkIcon(perk), perk.rank, perk.maxRank, perk.level,
                                  perk.trait != 0, perk.eligible != 0});
    return data;
}

enum class Mode { LevelUp, Character, Browse };

struct Shared {
    std::uint64_t session{};
    std::uint64_t settled{};  // the last submit whose result is in `data`
    Mode mode{};
    Data data;
};
std::mutex g_mutex;
Shared g_shared;

// Legends applies choose* on its next frame, so the data is re-read for a few frames after a submit.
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

// The alternate start waits until FinishCharacterStep; this makes sure it is called exactly once per step.
std::atomic<bool> g_stepPending{};

void FinishStep()
{
    if (g_stepPending.exchange(false)) fusionframework::alternatestart::FinishCharacterStep();
}

std::string Number(float value) { return std::format("{:.0f}", value); }

class Menu final : public fusionhud::Client {
public:
    void OnContextCreated(const fusionui::FrameContext& frame) override
    {
        fusionui::fo4::InitContext();
        fusionui::icons::Load(frame.d3d);
    }

    void Draw(const fusionui::FrameContext& frame) override
    {
        d3d_ = frame.d3d;
        fusionui::icons::Load(frame.d3d);
        Data data;
        Mode mode{};
        std::uint64_t settled{};
        {
            std::lock_guard lock(g_mutex);
            if (g_shared.session != session_) {
                session_ = g_shared.session;
                s_ = {};
            }
            data = g_shared.data;
            mode = g_shared.mode;
            settled = g_shared.settled;
        }
        s_.age += frame.deltaSeconds;
        s_.armed = s_.age >= messagebox::kArmSeconds && !s_.closing;
        s_.busy = s_.submit > settled;
        if (data.unspentPoints != s_.lastUnspent) {
            s_.lastUnspent = data.unspentPoints;
            s_.points = {};
        }
        fusionui::fo4::BeginMenu("##fusionhud-legends-skills", 0.0F, fusionui::fo4::kFo76Stage);
        if (mode == Mode::Character) Character(data);
        else if (mode == Mode::Browse) Browse(data);
        else LevelUp(data);
        fusionui::fo4::EndMenu();
    }

private:
    using Hint = fusionui::fo4::Hint;

    void Close()
    {
        s_.closing = true;
        fusionui::Close(*this);
    }

    std::vector<std::uint32_t> UsedSlots(const Data& data) const
    {
        std::vector<std::uint32_t> slots;
        for (std::uint32_t slot = 0; slot < kSkillSlots; ++slot)
            if (data.skills[slot].used) slots.push_back(slot);
        return slots;
    }

    // FNV's level-up menu (levelup_menu.xml): the skill page, then Continue to the perk page when a perk is due. The
    // points are only spent with Done, together with the perk marked on the perk page, so Back returns to them unspent.
    void LevelUp(const Data& data)
    {
        const bool points = data.unspentPoints > 0, perks = data.unspentPerks > 0;
        if (!points && !perks) {
            if (!s_.busy && !s_.closing) Close();
            return;
        }
        if (!points) s_.showPerks = true;
        if (!perks) s_.showPerks = false;
        if (s_.showPerks) PerkStep(data, points);
        else AllocateStep(data, perks);
    }

    void AllocateStep(const Data& data, bool perks)
    {
        const auto slots = UsedSlots(data);
        const int remaining = data.unspentPoints - Spent(s_.points);
        view::AllocateScreen screen{.title = fusionhud::i18n::Text("$LEVEL UP", "LEVEL UP"),
                                    .status = std::vformat(fusionhud::i18n::Text("$FusionHUD_SkillPointsN", "Skill Points: {}"), std::make_format_args(remaining)),
                                    .continueLabel = perks ? fusionhud::i18n::Text("$FusionHUD_Continue", "Continue") : fusionhud::i18n::Text("$FusionHUD_Done", "Done"),
                                    .canReset = Spent(s_.points) > 0};
        bool addable = false;
        for (const auto slot : slots) {
            const auto& skill = data.skills[slot];
            const bool canAdd = CanAdd(s_.points, slot, skill.base, data.unspentPoints, data.maxSkill);
            addable = addable || canAdd;
            screen.rows.push_back({skill.name, static_cast<int>(skill.base) + s_.points[slot], skill.tagged, canAdd, CanRemove(s_.points, slot)});
        }
        // LUM_ContinueButton targets _CurrPoints == _MaxPoints: every point placed, or none left anywhere to place.
        screen.canContinue = !s_.busy && AllocationDone(remaining, addable);
        if (!slots.empty()) {
            const auto& skill = data.skills[slots[static_cast<std::size_t>(std::clamp(s_.selected, 0, static_cast<int>(slots.size()) - 1))]];
            screen.description = skill.tagged ? fusionhud::i18n::Text("$FusionHUD_TagSkill", "Tag skill.") + "\n\n" + skill.description : skill.description;
        }
        const auto input = view::DrawAllocate(screen, s_.selected, s_.armed);
        if (input.cancel) return Close();
        if (input.reset) s_.points = {};
        if (input.delta != 0 && input.row >= 0 && input.row < static_cast<int>(slots.size())) {
            const auto slot = slots[static_cast<std::size_t>(input.row)];
            if (input.delta > 0) ++s_.points[slot];
            else --s_.points[slot];
        }
        if (!input.next) return;
        if (perks) {
            s_.showPerks = true;
            s_.selected = 0;
        } else
            Commit(0);
    }

    void Commit(std::uint32_t perk)
    {
        if (s_.busy) return;
        const auto chosen = s_.points;
        s_.marked = 0;
        Submit(++s_.submit, [chosen, perk] {
            if (Spent(chosen) > 0 && !g_api->allocate(chosen.data())) spdlog::warn("Legends skills: allocate refused");
            if (perk && !g_api->choosePerk(perk)) spdlog::warn("Legends skills: perk {:08X} refused", perk);
        });
    }

    // LUM_PerkList: selecting a perk marks it with a square (LUM_Template_ItemMarker) and Done takes the marked one.
    void PerkStep(const Data& data, bool points)
    {
        const auto choices = Choices(data);
        const auto order = PerkOrder(choices);
        if (std::ranges::none_of(order, [&](std::size_t i) { return data.perks[i].formID == s_.marked && data.perks[i].eligible; })) s_.marked = 0;
        view::Screen screen{.title = fusionhud::i18n::Text("$LEVEL UP", "LEVEL UP"),
                            .status = data.unspentPerks > 1 ? std::vformat(fusionhud::i18n::Text("$FusionHUD_SelectNPerks", "Select {} Perks"), std::make_format_args(data.unspentPerks))
                                                            : fusionhud::i18n::Text("$FusionHUD_SelectAPerk", "Select a Perk")};
        for (const auto index : order) {
            const auto& perk = data.perks[index];
            screen.rows.push_back({.label = perk.maxRank > 1 ? std::format("{} ({}/{})", perk.name, perk.rank, perk.maxRank) : perk.name,
                                   .dim = !perk.eligible,
                                   .checked = perk.formID == s_.marked});
        }
        const auto at = [&]() -> const Perk* {
            return order.empty() ? nullptr : &data.perks[order[static_cast<std::size_t>(std::clamp(s_.selected, 0, static_cast<int>(order.size()) - 1))]];
        };
        const auto* current = at();
        if (current) {
            const auto& choice = choices[order[static_cast<std::size_t>(std::clamp(s_.selected, 0, static_cast<int>(order.size()) - 1))]];
            screen.description = PerkStatus(choice, data.level) + "\n\n" + current->description;
            screen.icon = Icon(current->icon);
        } else
            screen.description = fusionhud::i18n::Text("$FusionHUD_NoPerkAtLevel", "No perk is available at this level.");
        const auto select = fusionhud::i18n::Text("$SelectL", "Select"), done = fusionhud::i18n::Text("$FusionHUD_Done", "Done"),
                   back = points ? fusionhud::i18n::Text("$FusionHUD_Back", "Back") : fusionhud::i18n::Text("$FusionHUD_Close", "Close");
        const auto nextKey = keybinds::KeyName("choiceNextKey");
        const std::array<Hint, 3> hints{{
            {FUSIONUI_PAD_A, "Enter", select.c_str(), current && current->eligible},
            {keybinds::Pad("choiceNextKey"), nextKey.c_str(), done.c_str(), s_.marked != 0 && !s_.busy},
            {FUSIONUI_PAD_B, "Tab", back.c_str()},
        }};
        const auto input = view::DrawChoice(screen, s_.selected, hints, s_.armed);
        if (input.cancel || input.hint == 2) {
            if (!points) return Close();
            s_.showPerks = false;
            s_.selected = 0;
            return;
        }
        current = at();
        if ((input.accept || input.hint == 0) && current) {
            switch (PickPerk(s_.marked, current->formID, current->eligible)) {
            case PerkPick::Mark: s_.marked = current->formID; break;
            case PerkPick::Commit: Commit(s_.marked); return;
            case PerkPick::None: break;
            }
        }
        if ((input.next || input.hint == 1) && s_.marked != 0) Commit(s_.marked);
    }

    void Browse(const Data& data)
    {
        if (s_.levelUp) return LevelUp(data);
        const std::array<std::string, 3> pageNames{fusionhud::i18n::Text("$FusionHUD_SkillsTitle", "SKILLS"), fusionhud::i18n::Text("$PipboyPerksCategory", "PERKS"),
                                                   fusionhud::i18n::Text("$FusionHUD_TraitsTitle", "TRAITS")};
        const int pages = data.maxTraits > 0 ? 3 : 2;
        s_.page = std::min(s_.page, pages - 1);
        const bool pending = data.unspentPoints > 0 || data.unspentPerks > 0;
        view::Screen screen{.title = pageNames[static_cast<std::size_t>(s_.page)],
                            .status = pending ? std::vformat(fusionhud::i18n::Text("$FusionHUD_PointsAndPerksLeft", "{} POINTS  {} PERKS"),
                                                             std::make_format_args(data.unspentPoints, data.unspentPerks))
                                              : std::vformat(fusionhud::i18n::Text("$FusionHUD_LevelN", "LEVEL {}"), std::make_format_args(data.level))};
        std::vector<std::string> descriptions, icons;
        if (s_.page == 0) {
            const auto tagSkill = fusionhud::i18n::Text("$FusionHUD_TagSkill", "Tag skill.") + " ";
            const auto withEffects = fusionhud::i18n::Text("$FusionHUD_SkillBaseWithEffects", "Base {}, {} with effects.");
            for (const auto slot : UsedSlots(data)) {
                const auto& skill = data.skills[slot];
                screen.rows.push_back({.label = skill.name, .value = Number(skill.value), .checked = skill.tagged,
                                       .bar = std::clamp(skill.value / static_cast<float>(std::max(data.maxSkill, 1)), 0.0F, 1.0F)});
                auto status = skill.tagged ? tagSkill : std::string{};
                if (const auto base = Number(skill.base), value = Number(skill.value); value != base)
                    status += std::vformat(withEffects, std::make_format_args(base, value));
                descriptions.push_back(status.empty() ? skill.description : status + "\n\n" + skill.description);
            }
        } else {
            const bool traits = s_.page == 2;
            const auto choices = Choices(data);
            const auto rankLevel = fusionhud::i18n::Text("$FusionHUD_PerkRankLevel", "Rank {}/{}   Level {}");
            for (const auto index : BrowseOrder(choices, traits)) {
                const auto& perk = data.perks[index];
                screen.rows.push_back({.label = perk.name,
                                       .value = traits ? std::string{} : std::vformat(rankLevel, std::make_format_args(perk.rank, perk.maxRank, perk.level)),
                                       .dim = !traits && perk.rank == 0 && !perk.eligible,
                                       .checked = perk.rank > 0});
                descriptions.push_back(PerkStatus(choices[index], data.level) + "\n\n" + perk.description);
                icons.push_back(perk.icon);
            }
        }
        if (!descriptions.empty()) {
            const auto shown = static_cast<std::size_t>(std::clamp(s_.selected, 0, static_cast<int>(descriptions.size()) - 1));
            screen.description = descriptions[shown];
            if (shown < icons.size()) screen.icon = Icon(icons[shown]);
        }
        else screen.description = s_.page == 1 ? fusionhud::i18n::Text("$FusionHUD_NoPerks", "No perks.")
                                  : s_.page == 2 ? fusionhud::i18n::Text("$FusionHUD_NoTraits", "No traits.")
                                                 : std::string{};
        const int prev = (s_.page + pages - 1) % pages, next = (s_.page + 1) % pages;
        const auto levelUp = fusionhud::i18n::Text("$FusionHUD_LevelUp", "Level Up"), close = fusionhud::i18n::Text("$FusionHUD_Close", "Close");
        const std::array<Hint, 4> hints{{
            {FUSIONUI_PAD_A, "Enter", levelUp.c_str(), pending},
            {FUSIONUI_PAD_LB, "Left", pageNames[static_cast<std::size_t>(prev)].c_str()},
            {FUSIONUI_PAD_RB, "Right", pageNames[static_cast<std::size_t>(next)].c_str()},
            {FUSIONUI_PAD_B, "Tab", close.c_str()},
        }};
        const auto input = view::DrawChoice(screen, s_.selected, hints, s_.armed);
        if (input.cancel || input.hint == 3) return Close();
        const bool back = input.hint == 1 || input.dx < 0 || (s_.armed && ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false));
        if (back || input.hint == 2 || input.dx > 0 || (s_.armed && ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false))) {
            s_.page = back ? prev : next;
            s_.selected = 0;
            return;
        }
        if ((input.accept || input.hint == 0) && pending) {
            s_.levelUp = true;
            s_.selected = 0;
        }
    }

    void Character(const Data& data)
    {
        std::vector<std::size_t> traitPerks;
        for (std::size_t i = 0; i < data.perks.size(); ++i)
            if (data.perks[i].trait) traitPerks.push_back(i);
        const bool hasTraits = data.maxTraits > 0 && !traitPerks.empty();
        if (s_.traitStep && hasTraits) TraitStep(data, traitPerks);
        else TagStep(data, hasTraits);
    }

    void TagStep(const Data& data, bool hasTraits)
    {
        const auto slots = UsedSlots(data);
        std::array<bool, kSkillSlots> used{};
        for (const auto slot : slots) used[slot] = true;
        const auto tags = s_.tags.size();
        const int tagsLeft = std::max(data.tagCount - static_cast<int>(tags), 0);
        view::Screen screen{.title = std::vformat(fusionhud::i18n::Text("$FusionHUD_SkillsSelectedN", "SKILLS: {}/{} Selected"), std::make_format_args(tags, data.tagCount)),
                            .status = std::vformat(fusionhud::i18n::Text("$FusionHUD_TagsLeftN", "{} TAGS LEFT"), std::make_format_args(tagsLeft))};
        for (const auto slot : slots) {
            const auto& skill = data.skills[slot];
            const bool tagged = std::ranges::find(s_.tags, static_cast<std::int32_t>(slot)) != s_.tags.end();
            // Legends adds the tag bonus on confirm (fAVDTagSkillBonus 15), so the menu previews it.
            const float shown = tagged && !skill.tagged ? std::min(skill.base + 15.0F, static_cast<float>(data.maxSkill)) : skill.base;
            screen.rows.push_back({skill.name, Number(shown), false, true, tagged});
        }
        if (!slots.empty()) screen.description = data.skills[slots[static_cast<std::size_t>(std::clamp(s_.selected, 0, static_cast<int>(slots.size()) - 1))]].description;
        const bool valid = TagsValid(s_.tags, data.tagCount, used);
        const auto tag = fusionhud::i18n::Text("$FusionHUD_TagHint", "Tag"),
                   next = hasTraits ? fusionhud::i18n::Text("$FusionHUD_Next", "Next") : fusionhud::i18n::Text("$FusionHUD_Done", "Done");
        const auto nextKey = keybinds::KeyName("choiceNextKey");
        const std::array<Hint, 2> hints{{
            {FUSIONUI_PAD_A, "Enter", tag.c_str()},
            {keybinds::Pad("choiceNextKey"), nextKey.c_str(), next.c_str(), valid && !s_.submitted},
        }};
        const auto input = view::DrawChoice(screen, s_.selected, hints, s_.armed);
        if (input.accept && !slots.empty())
            Toggle(s_.tags, static_cast<std::int32_t>(slots[static_cast<std::size_t>(s_.selected)]), static_cast<std::size_t>(std::max(data.tagCount, 0)));
        if ((input.next || input.hint == 1) && valid) {
            if (hasTraits) {
                s_.traitStep = true;
                s_.selected = 0;
            } else
                Confirm();
        }
    }

    void TraitStep(const Data& data, const std::vector<std::size_t>& traitPerks)
    {
        const int traitsLeft = std::max(data.maxTraits - static_cast<int>(s_.traits.size()), 0);
        view::Screen screen{.title = fusionhud::i18n::Text("$FusionHUD_TraitsTitle", "TRAITS"),
                            .status = std::vformat(fusionhud::i18n::Text("$FusionHUD_TraitsLeftN", "{} TRAITS LEFT"), std::make_format_args(traitsLeft))};
        for (const auto index : traitPerks) {
            const auto& perk = data.perks[index];
            screen.rows.push_back({perk.name, {}, false, true, std::ranges::find(s_.traits, perk.formID) != s_.traits.end()});
        }
        const auto at = [&]() -> const Perk& {
            return data.perks[traitPerks[static_cast<std::size_t>(std::clamp(s_.selected, 0, static_cast<int>(traitPerks.size()) - 1))]];
        };
        screen.description = at().description;
        screen.icon = Icon(at().icon);
        const auto choose = fusionhud::i18n::Text("$FusionHUD_Choose", "Choose"), done = fusionhud::i18n::Text("$FusionHUD_Done", "Done"), back = fusionhud::i18n::Text("$FusionHUD_Back", "Back");
        const auto nextKey = keybinds::KeyName("choiceNextKey");
        const std::array<Hint, 3> hints{{
            {FUSIONUI_PAD_A, "Enter", choose.c_str()},
            {keybinds::Pad("choiceNextKey"), nextKey.c_str(), done.c_str(), !s_.submitted},
            {FUSIONUI_PAD_B, "Tab", back.c_str()},
        }};
        const auto input = view::DrawChoice(screen, s_.selected, hints, s_.armed);
        if (input.cancel || input.hint == 2) {
            s_.traitStep = false;
            s_.selected = 0;
            return;
        }
        if (input.accept) Toggle(s_.traits, at().formID, static_cast<std::size_t>(data.maxTraits));
        if (input.next || input.hint == 1) Confirm();
    }

    void Confirm()
    {
        if (s_.submitted) return;
        s_.submitted = true;
        fusionui::QueueGameTask([tags = s_.tags, traits = s_.traits, this] {
            if (!g_api->chooseCharacter(tags.data(), static_cast<std::uint32_t>(tags.size()), traits.data(), static_cast<std::uint32_t>(traits.size())))
                spdlog::warn("Legends skills: character choices refused; the start goes on without them");
            fusionui::Close(*this);
            FinishStep();
        });
    }

    struct State {
        std::uint64_t submit{};
        float age{};
        bool armed{}, busy{}, closing{}, showPerks{}, traitStep{}, submitted{}, levelUp{};
        int selected{}, lastUnspent{-1}, page{};
        std::uint32_t marked{};
        Points points{};
        std::vector<std::int32_t> tags;
        std::vector<std::uint32_t> traits;
    };
    // Render thread: the converted plugin's icon, read from its archives.
    ImTextureID Icon(const std::string& file) const { return d3d_ ? fnvui::Texture(d3d_, file) : ImTextureID{}; }

    std::uint64_t session_{};
    State s_;
    ID3D11Device* d3d_{};
};
Menu g_menu;

// UI or main thread.
bool OpenMenu(Mode mode)
{
    auto data = Read();
    {
        std::lock_guard lock(g_mutex);
        ++g_shared.session;
        g_shared.settled = 0;
        g_shared.mode = mode;
        g_shared.data = std::move(data);
    }
    return fusionui::Open(g_menu);
}

bool Pending() { return g_api->unspentSkillPoints() > 0 || g_api->unspentPerks() > 0; }

void OpenLevelUp()
{
    if (g_stepPending || fusionui::IsOpen(g_menu) || g_api->ruleset() == B21LOTW_RULESET_NONE || !Pending()) return;
    if (!OpenMenu(Mode::LevelUp)) spdlog::warn("Legends skills: the level-up menu could not open; another window holds focus");
}

// fusionui::Open can report success and still be refused; a character step that never shows must not hold the start.
void WatchStepOpen(int frames)
{
    F4SE::GetTaskInterface()->AddTask([frames] {
        if (!g_stepPending || fusionui::IsOpen(g_menu)) return;
        if (frames > 0) return WatchStepOpen(frames - 1);
        spdlog::warn("Legends skills: the character menu never opened; the start goes on");
        FinishStep();
    });
}

void OpenCharacterStep(std::string_view id)
{
    spdlog::info("Legends skills: character step for {}", id);
    // Legends' sPerkSystem = "fo4" reports no ruleset: no tag skills or traits to pick.
    if (g_api->ruleset() == B21LOTW_RULESET_NONE) return fusionframework::alternatestart::FinishCharacterStep();
    g_stepPending = true;
    fusionui::Close(g_menu);
    if (!OpenMenu(Mode::Character)) {
        spdlog::warn("Legends skills: the character menu could not open; the start goes on");
        FinishStep();
        return;
    }
    WatchStepOpen(120);
}

std::atomic<bool> g_rebase{true};
std::uint64_t g_seen{};  // UI thread
std::atomic<bool> g_chartOpened{};
constexpr std::string_view kPerkChart = "LevelUpMenu";

// [Skills] bLegacyPerksOnly: Fallout 4's perk chart (level-up or STAT) gives way to this menu.
class PerkChartWatch final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
    {
        if (!event.opening || event.menuName != kPerkChart || !g_api->legacyPerksOnly()) return RE::BSEventNotifyControl::kContinue;
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            queue->AddMessage(RE::BSFixedString{kPerkChart}, RE::UI_MESSAGE_TYPE::kHide);
            // Advance opens this menu in gameplay only: left open, the Pip-Boy would make its LEVEL UP key look dead.
            queue->AddMessage(RE::PipboyMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
        }
        g_chartOpened = true;
        return RE::BSEventNotifyControl::kContinue;
    }
};

// A level-up Legends counted opens the menu once the player is back in gameplay.
void Advance(void*, const FUSIONHUD_Tick* tick, FUSIONHUD_Overlays*)
{
    if (g_api->ruleset() == B21LOTW_RULESET_NONE) return;
    // A save that adopted a ruleset has no start step: ask for its tag skills and traits once gameplay runs.
    if (g_api->characterPending() && !g_stepPending && tick && tick->gameplay && !fusionui::IsOpen(g_menu)) OpenMenu(Mode::Character);
    if (tick && tick->gameplay && g_chartOpened.exchange(false) && !g_stepPending && !fusionui::IsOpen(g_menu))
        OpenMenu(Pending() ? Mode::LevelUp : Mode::Browse);
    const auto sequence = g_api->levelUpSequence();
    if (g_rebase.exchange(false)) g_seen = sequence;
    if (sequence == g_seen || !tick || !tick->gameplay) return;
    g_seen = sequence;
    OpenLevelUp();
}

constexpr const char* kHotkey = "legends";

void Hotkeys(void*, FUSIONHUD_PipboyHotkeySink* sink)
{
    if (g_api->ruleset() == B21LOTW_RULESET_NONE) return;
    const auto label = Pending() ? fusionhud::i18n::Text("$FusionHUD_SkillsPerksLevelUp", "Skills & Perks (Level Up)")
                                 : fusionhud::i18n::Text("$FusionHUD_SkillsPerks", "Skills & Perks");
    const auto key = keybinds::KeyName("skillsPerksKey");
    const FUSIONHUD_PipboyHotkey hotkey{sizeof(hotkey), kHotkey, key.c_str(), label.c_str(), 1, FUSIONHUD_HOTKEY_STAT | FUSIONHUD_HOTKEY_AFTER_CLOSE,
                                        static_cast<std::uint32_t>(keybinds::Key("skillsPerksKey").first)};
    sink->add(sink->host, &hotkey);
}

// After the Pip-Boy has closed (AFTER_CLOSE).
void Hotkey(void*, const char* id)
{
    if (!id || std::string_view(id) != kHotkey || g_stepPending || fusionui::IsOpen(g_menu) || g_api->ruleset() == B21LOTW_RULESET_NONE) return;
    if (!OpenMenu(Mode::Browse)) spdlog::warn("Legends skills: the skills menu could not open; another window holds focus");
}
}

void Install()
{
    g_api = providerapi::Resolve<B21LOTW_SkillsApi>("B21_LegendsOfTheWasteland.dll", "B21LOTW_GetSkillsApi", 3u);  // 4 adds perk icons, read when present
    if (!g_api) return;
    fusionui::Register(g_menu, {.name = "FusionHUDLegendsSkills", .modal = true, .pausesGame = true});
    FUSIONHUD_Provider provider{};
    provider.size = sizeof(provider);
    provider.name = "FusionHUD.LegendsSkills";
    provider.advance = Advance;
    provider.pipboyHotkeys = Hotkeys;
    provider.pipboyHotkey = Hotkey;
    providers::Register(&provider);
    static PerkChartWatch chartWatch;
    if (auto* ui = RE::UI::GetSingleton()) ui->RegisterSink<RE::MenuOpenCloseEvent>(&chartWatch);
    fusionframework::alternatestart::RegisterCharacterStep("legends.fnv", OpenCharacterStep);
    fusionframework::alternatestart::RegisterCharacterStep("legends.fo3", OpenCharacterStep);
    spdlog::info("Legends of the Wasteland skills: Skills & Perks STAT hint, level-up menu and character step registered");
}

void AfterLoad() { g_rebase = true; }

bool ShowLevelUp()
{
    if (!g_api) return false;
    F4SE::GetTaskInterface()->AddTask(OpenLevelUp);
    return true;
}
}
