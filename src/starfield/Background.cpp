#include "pch.h"
#include "starfield/Background.h"
#include "starfield/TraitRules.h"
#include "legends/ChoiceView.h"
#include "fusionframework/AlternateStart.h"
#include "fusionframework/FormLookup.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/Tasks.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/UiText.h"
#include "messagebox/core/MessageBox.h"

#include <array>
#include <atomic>
#include <format>
#include <mutex>
#include <string>
#include <vector>

namespace fusionhud::starfield {
namespace {
constexpr std::string_view kPlugin = "Starfield.esm";
constexpr std::size_t kTraitLimit = 3;

struct Background {
    std::uint32_t id{};
    std::array<std::uint32_t, 3> skills{};
};
// The conversion drops the skill list a background perk carries, so the three starting skills are named here.
constexpr std::array kBackgrounds{
    Background{0x22EC6E, {0x2C59DD, 0x27CBC1, 0x2CE2DD}}, Background{0x22EC6F, {0x2080FF, 0x2CFCAC, 0x22EC82}},
    Background{0x22EC70, {0x2CE2DD, 0x2CFCAB, 0x146C2C}}, Background{0x22EC71, {0x2CE2DF, 0x2CE29F, 0x22EC82}},
    Background{0x22EC72, {0x2C5560, 0x2CE29F, 0x2C555C}}, Background{0x22EC73, {0x28B853, 0x27CBC1, 0x2C5A94}},
    Background{0x22EC74, {0x2CFCB0, 0x2CFCB2, 0x28B853}}, Background{0x22EC75, {0x2C59D9, 0x2CFCAC, 0x2CE2C2}},
    Background{0x22EC76, {0x2CE2DD, 0x2CFCAB, 0x2C5A94}}, Background{0x22EC77, {0x2CE29F, 0x27CBC1, 0x2C59D9}},
    Background{0x22EC78, {0x27DF97, 0x2C59DF, 0x2C555B}}, Background{0x22EC79, {0x2C59DD, 0x2C5560, 0x27CBC1}},
    Background{0x22EC7A, {0x22EC82, 0x2CE2E2, 0x2C555C}}, Background{0x22EC7B, {0x22EC82, 0x2C5A8E, 0x2CE2E1}},
    Background{0x22EC7C, {0x2CE2DF, 0x2CE2E2, 0x2C59DD}}, Background{0x22EC7D, {0x2CFCB2, 0x2CE2E2, 0x2C555B}},
    Background{0x22EC7E, {0x2080FF, 0x2CE2DF, 0x2CE2E1}}, Background{0x22EC7F, {0x2C5A94, 0x2CFCB0, 0x28B853}},
    Background{0x22EC80, {0x2CFCAC, 0x2C5559, 0x146C2C}}, Background{0x22EC81, {0x2C59DF, 0x2CE2E2, 0x2CE2DD}},
    Background{0x2DFD1A, {0x2CE2E1, 0x2CFCAB, 0x2CFCAC}},
};

enum : int { kFaith = 1, kCompany, kHome, kGround };
constexpr std::array kTraits{
    Trait{0x227FDA},          Trait{0x227FD6}, Trait{0x227FD7, kCompany}, Trait{0x227FD5, kHome},  Trait{0x227FD8, kCompany},
    Trait{0x227FDE},          Trait{0x227FD3, kHome}, Trait{0x227FD2, kFaith}, Trait{0x227FD1, kFaith}, Trait{0x227FD0, kFaith},
    Trait{0x227FE2, kGround}, Trait{0x227FDF}, Trait{0x227FE0},           Trait{0x227FE1, kGround}, Trait{0x227FD4, kHome},
    Trait{0x227FD9},          Trait{0x227FDD},
};

struct Choice {
    std::string name, description;
};
struct Data {
    std::vector<Choice> backgrounds, traits;
};
std::mutex g_mutex;
Data g_data;
std::uint64_t g_session{};
std::atomic<bool> g_stepPending{};

RE::BGSPerk* Perk(std::uint32_t id) { return fusionframework::forms::LookupForm<RE::BGSPerk>(id, kPlugin); }

Choice Read(std::uint32_t id)
{
    auto* perk = Perk(id);
    if (!perk) return {};
    RE::BSString text;
    perk->GetDescription(text, perk);
    return {perk->GetFullName() ? perk->GetFullName() : "", text.c_str() ? text.c_str() : ""};
}

Data ReadAll()
{
    Data data;
    for (const auto& background : kBackgrounds) {
        auto choice = Read(background.id);
        std::string skills;
        for (const auto skill : background.skills) skills += (skills.empty() ? "" : ", ") + Read(skill).name;
        choice.description += "\n\n" + std::vformat(fusionhud::i18n::Text("$FusionHUD_StartingSkills", "Starting skills: {}"), std::make_format_args(skills));
        data.backgrounds.push_back(std::move(choice));
    }
    for (const auto& trait : kTraits) data.traits.push_back(Read(trait.id));
    return data;
}

void FinishStep()
{
    if (g_stepPending.exchange(false)) fusionframework::alternatestart::FinishCharacterStep();
}

namespace view = legends::view;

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
        {
            std::lock_guard lock(g_mutex);
            if (session_ != g_session) {
                session_ = g_session;
                s_ = {};
            }
            data = g_data;
        }
        s_.age += frame.deltaSeconds;
        fusionui::fo4::BeginMenu("##fusionhud-starfield-background", 0.0F, fusionui::fo4::kFo76Stage);
        if (s_.traits) TraitStep(data.traits);
        else BackgroundStep(data.backgrounds);
        fusionui::fo4::EndMenu();
    }

private:
    using Hint = fusionui::fo4::Hint;

    bool Armed() const { return s_.age >= messagebox::kArmSeconds && !s_.submitted; }
    int Selected(const std::vector<Choice>& list) const { return std::clamp(s_.selected, 0, static_cast<int>(list.size()) - 1); }

    void BackgroundStep(const std::vector<Choice>& list)
    {
        view::Screen screen{.title = fusionhud::i18n::Text("$FusionHUD_Background", "Background"),
                            .status = fusionhud::i18n::Text("$FusionHUD_ChooseBackground", "Choose a Background")};
        for (const auto& choice : list) screen.rows.push_back({choice.name, {}});
        screen.description = list[static_cast<std::size_t>(Selected(list))].description;
        const auto choose = fusionhud::i18n::Text("$FusionHUD_Choose", "Choose");
        const std::array<Hint, 1> hints{{{FUSIONUI_PAD_A, "Enter", choose.c_str()}}};
        const auto input = view::Draw(screen, s_.selected, hints, Armed());
        if (!input.accept && input.hint != 0) return;
        s_.background = Selected(list);
        s_.selected = 0;
        s_.traits = true;
    }

    void TraitStep(const std::vector<Choice>& list)
    {
        const auto count = s_.picks.size(), limit = kTraitLimit;
        view::Screen screen{.title = fusionhud::i18n::Text("$FusionHUD_Traits", "Traits"),
                            .status = std::vformat(fusionhud::i18n::Text("$FusionHUD_ChooseUpToCount", "Choose up to {}: {} / {}"),
                                                   std::make_format_args(limit, count, limit))};
        for (std::size_t i = 0; i < list.size(); ++i)
            screen.rows.push_back({list[i].name, {}, false, true, std::ranges::contains(s_.picks, static_cast<int>(i))});
        screen.description = list[static_cast<std::size_t>(Selected(list))].description;
        const auto choose = fusionhud::i18n::Text("$FusionHUD_Choose", "Choose"), done = fusionhud::i18n::Text("$FusionHUD_Done", "Done"),
                   back = fusionhud::i18n::Text("$FusionHUD_Back", "Back");
        const std::array<Hint, 3> hints{{{FUSIONUI_PAD_A, "Enter", choose.c_str()}, {FUSIONUI_PAD_X, "R", done.c_str()}, {FUSIONUI_PAD_B, "Tab", back.c_str()}}};
        const auto input = view::Draw(screen, s_.selected, hints, Armed());
        if (input.cancel || input.hint == 2) {
            s_.traits = false;
            s_.selected = s_.background;
        } else if (input.next || input.hint == 1) {
            Submit();
        } else if (input.accept) {
            ToggleTrait(s_.picks, Selected(list), kTraits, kTraitLimit);
        }
    }

    void Submit()
    {
        s_.submitted = true;
        fusionui::QueueGameTask([background = kBackgrounds[static_cast<std::size_t>(s_.background)], picks = s_.picks, this] {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto add = [&](std::uint32_t id) {
                if (auto* perk = Perk(id); perk && player) player->AddPerk(perk, 0);
                else spdlog::warn("Starfield start: perk {:06X} is not in {}", id, kPlugin);
            };
            add(background.id);
            for (const auto skill : background.skills) add(skill);
            for (const int pick : picks) add(kTraits[static_cast<std::size_t>(pick)].id);
            spdlog::info("Starfield start: background {:06X}, {} traits", background.id, picks.size());
            fusionui::Close(*this);
            FinishStep();
        });
    }

    struct State {
        float age{};
        bool traits{}, submitted{};
        int selected{}, background{};
        std::vector<int> picks;
    };
    std::uint64_t session_{};
    State s_;
};
Menu g_menu;

// fusionui::Open can report success and still be refused; a character step that never shows must not hold the start.
void WatchStepOpen(int frames)
{
    F4SE::GetTaskInterface()->AddTask([frames] {
        if (!g_stepPending || fusionui::IsOpen(g_menu)) return;
        if (frames > 0) return WatchStepOpen(frames - 1);
        spdlog::warn("Starfield start: the background menu never opened; the start goes on");
        FinishStep();
    });
}

void OpenCharacterStep(std::string_view)
{
    g_stepPending = true;
    {
        auto data = ReadAll();
        std::lock_guard lock(g_mutex);
        g_data = std::move(data);
        ++g_session;
    }
    if (!fusionui::Open(g_menu)) {
        spdlog::warn("Starfield start: the background menu could not open; the start goes on");
        return FinishStep();
    }
    WatchStepOpen(120);
}
}

void Install()
{
    if (!Perk(kBackgrounds.front().id)) return;
    fusionui::Register(g_menu, {.name = "FusionHUDStarfieldBackground", .modal = true, .pausesGame = true});
    fusionframework::alternatestart::RegisterCharacterStep("tothestars.starfield", OpenCharacterStep);
}
}
