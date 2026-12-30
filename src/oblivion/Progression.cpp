#include "pch.h"
#include "oblivion/Progression.h"
#include "oblivion/B21ImperialCityProgressionAPI.h"
#include "legends/ChoiceView.h"
#include "legends/SkillRules.h"
#include "fusionframework/AlternateStart.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/Tasks.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/ProviderApi.h"
#include "hud/Providers.h"
#include "hud/UiText.h"
#include "messagebox/core/MessageBox.h"

#include <atomic>
#include <format>
#include <mutex>
#include <string>
#include <vector>

namespace fusionhud::oblivion {
namespace {
const B21IC_ProgressionApi* g_api{};

constexpr int kSpecializationCount = 3;

std::string Specialization(int index)
{
    switch (std::clamp(index, 0, kSpecializationCount - 1)) {
    case 0: return fusionhud::i18n::Text("$Combat", "Combat");
    case 1: return fusionhud::i18n::Text("$FusionHUD_Magic", "Magic");
    default: return fusionhud::i18n::Text("$FusionHUD_Stealth", "Stealth");
    }
}

std::string Tier(int mastery)
{
    switch (std::clamp(mastery, 0, 4)) {
    case 0: return fusionhud::i18n::Text("$FusionHUD_Novice", "Novice");
    case 1: return fusionhud::i18n::Text("$FusionHUD_Apprentice", "Apprentice");
    case 2: return fusionhud::i18n::Text("$FusionHUD_Journeyman", "Journeyman");
    case 3: return fusionhud::i18n::Text("$FusionHUD_Expert", "Expert");
    default: return fusionhud::i18n::Text("$Master", "Master");
    }
}

const char* Str(const char* text) { return text ? text : ""; }

struct Skill {
    std::string name, description, mastery;
    float value{}, base{}, experience{}, threshold{};
    int attribute{}, specialization{}, tier{};
    bool major{};
};
struct Attribute {
    std::string name;
    float value{}, base{};
    int bonus{};
};
struct Class {
    std::string name, description;
    B21IC_Class def{};
};
struct Choice {
    std::string name, description;
};
struct Data {
    bool active{}, characterPending{};
    std::array<Skill, B21IC_SKILL_COUNT> skills{};
    std::array<Attribute, B21IC_ATTRIBUTE_COUNT> attributes{};
    int pendingLevelUps{};
    std::vector<Class> classes;
    std::vector<Choice> races, birthsigns;
};

B21IC_Skill ReadSkill(std::uint32_t slot)
{
    B21IC_Skill out{};
    out.size = sizeof(out);
    g_api->skill(slot, &out);
    return out;
}

B21IC_Attribute ReadAttribute(std::uint32_t index)
{
    B21IC_Attribute out{};
    out.size = sizeof(out);
    g_api->attribute(index, &out);
    return out;
}

B21IC_Character ReadCharacter()
{
    B21IC_Character out{};
    out.size = sizeof(out);
    g_api->character(&out);
    return out;
}

// Main / UI thread: the API's state copied out for the render thread.
Data Read()
{
    Data data{.active = g_api->active() != 0, .characterPending = g_api->characterPending() != 0};
    for (std::uint32_t s = 0; s < B21IC_SKILL_COUNT; ++s) {
        const auto skill = ReadSkill(s);
        data.skills[s] = {Str(skill.name), Str(skill.description), Str(skill.masteryText), skill.value, skill.base, skill.experience,
                          skill.threshold, skill.attribute, skill.specialization, skill.mastery, skill.major != 0};
    }
    for (std::uint32_t a = 0; a < B21IC_ATTRIBUTE_COUNT; ++a) {
        const auto attribute = ReadAttribute(a);
        data.attributes[a] = {Str(attribute.name), attribute.value, attribute.base, attribute.bonus};
    }
    data.pendingLevelUps = ReadCharacter().pendingLevelUps;
    for (std::uint32_t i = 0, n = g_api->classCount(); i < n; ++i) {
        B21IC_Class cls{};
        cls.size = sizeof(cls);
        if (g_api->classAt(i, &cls)) data.classes.push_back({Str(cls.name), Str(cls.description), cls});
    }
    const auto choices = [](std::uint32_t count, auto at, std::vector<Choice>& out) {
        for (std::uint32_t i = 0; i < count; ++i) {
            B21IC_Choice choice{};
            choice.size = sizeof(choice);
            if (at(i, &choice)) out.push_back({Str(choice.name), Str(choice.description)});
        }
    };
    choices(g_api->raceCount(), g_api->raceAt, data.races);
    choices(g_api->birthsignCount(), g_api->birthsignAt, data.birthsigns);
    return data;
}

enum class Mode { LevelUp, Character };

struct Shared {
    std::uint64_t session{};
    Mode mode{};
    Data data;
};
std::mutex g_mutex;
Shared g_shared;

void Refresh()
{
    auto data = Read();
    std::lock_guard lock(g_mutex);
    g_shared.data = std::move(data);
}

std::atomic<bool> g_stepPending{};

void FinishStep()
{
    if (g_stepPending.exchange(false)) fusionframework::alternatestart::FinishCharacterStep();
}

std::string SkillList(const Data& data, const std::int32_t* majors)
{
    std::string text;
    for (std::size_t i = 0; i < B21IC_MAJOR_SKILLS; ++i) {
        const auto s = static_cast<std::size_t>(majors[i]);
        if (s < data.skills.size()) text += (text.empty() ? "" : ", ") + data.skills[s].name;
    }
    return text;
}

using legends::Toggle;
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
        Mode mode{};
        {
            std::lock_guard lock(g_mutex);
            if (g_shared.session != session_) {
                session_ = g_shared.session;
                s_ = {};
            }
            data = g_shared.data;
            mode = g_shared.mode;
        }
        s_.age += frame.deltaSeconds;
        s_.armed = s_.age >= messagebox::kArmSeconds && !s_.closing;
        fusionui::fo4::BeginMenu("##fusionhud-oblivion-progression", 0.0F, fusionui::fo4::kFo76Stage);
        if (mode == Mode::Character) Character(data);
        else LevelUp(data);
        fusionui::fo4::EndMenu();
    }

private:
    using Hint = fusionui::fo4::Hint;
    enum class Step { Race, Class, Specialization, Favored, Majors, Birthsign };

    void Close()
    {
        s_.closing = true;
        fusionui::Close(*this);
    }

    int Selected(std::size_t count) const { return std::clamp(s_.selected, 0, std::max(0, static_cast<int>(count) - 1)); }

    void Go(Step step)
    {
        s_.step = step;
        s_.selected = 0;
    }

    void LevelUp(const Data& data)
    {
        if (data.pendingLevelUps <= 0 || !data.active) {
            if (!s_.closing) Close();
            return;
        }
        std::size_t raisable{};
        for (const auto& attribute : data.attributes) raisable += attribute.base < 100.0F ? 1 : 0;
        const auto needed = std::min<std::size_t>(B21IC_ATTRIBUTE_PICKS, raisable);
        const auto pickedCount = s_.picks.size();
        view::Screen screen{.title = fusionhud::i18n::Text("$FusionHUD_LevelUp", "Level Up"),
                            .status = std::vformat(fusionhud::i18n::Text("$FusionHUD_ChooseAttributesCount", "Choose {} attributes: {} / {}"),
                                                   std::make_format_args(needed, pickedCount, needed))};
        for (std::size_t a = 0; a < data.attributes.size(); ++a) {
            const auto& attribute = data.attributes[a];
            const bool picked = std::ranges::find(s_.picks, static_cast<std::int32_t>(a)) != s_.picks.end();
            screen.rows.push_back({attribute.name, std::format("{:.0f}  x{}", attribute.base, attribute.bonus), attribute.base >= 100.0F, true, picked});
        }
        screen.description = fusionhud::i18n::Text("$FusionHUD_OblivionAttributeBonus", "The bonus of each attribute comes from the skill increases it governs since the last level.");
        const bool valid = s_.picks.size() == needed;
        const auto choose = fusionhud::i18n::Text("$FusionHUD_Choose", "Choose"), done = fusionhud::i18n::Text("$FusionHUD_Done", "Done");
        const std::array<Hint, 2> hints{{
            {FUSIONUI_PAD_A, "Enter", choose.c_str()},
            {FUSIONUI_PAD_X, "R", done.c_str(), valid && !s_.submitted},
        }};
        const auto input = view::Draw(screen, s_.selected, hints, s_.armed);
        const auto index = Selected(data.attributes.size());
        if (input.accept && data.attributes[static_cast<std::size_t>(index)].base < 100.0F) Toggle(s_.picks, static_cast<std::int32_t>(index), needed);
        if ((input.next || input.hint == 1) && valid && !s_.submitted) {
            s_.submitted = true;
            fusionui::QueueGameTask([picks = s_.picks] {
                if (!g_api->chooseAttributes(picks.data(), static_cast<std::uint32_t>(picks.size()))) spdlog::warn("Imperial City: attribute picks refused");
                Refresh();
            });
        }
    }

    void Character(const Data& data)
    {
        switch (s_.step) {
        case Step::Race:
            return Pick(fusionhud::i18n::Text("$FusionHUD_Race", "Race"), fusionhud::i18n::Text("$FusionHUD_ChooseRace", "Choose a Race"), data.races, Step::Class,
                        [this](int i) { s_.race = i; }, nullptr);
        case Step::Class: return ClassStep(data);
        case Step::Specialization: return SpecializationStep();
        case Step::Favored: return FavoredStep(data);
        case Step::Majors: return MajorsStep(data);
        case Step::Birthsign:
            return Pick(fusionhud::i18n::Text("$FusionHUD_Birthsign", "Birthsign"), fusionhud::i18n::Text("$FusionHUD_ChooseBirthsign", "Choose a Birthsign"),
                        data.birthsigns, Step::Birthsign, [this](int i) { s_.birthsign = i; Confirm(); }, &s_.back);
        }
    }

    template <class Take>
    void Pick(const std::string& title, const std::string& status, const std::vector<Choice>& list, Step next, Take take, Step* back)
    {
        view::Screen screen{.title = title, .status = status};
        for (const auto& choice : list) screen.rows.push_back({choice.name, {}});
        if (!list.empty()) screen.description = list[static_cast<std::size_t>(Selected(list.size()))].description;
        const auto choose = fusionhud::i18n::Text("$FusionHUD_Choose", "Choose"), backLabel = fusionhud::i18n::Text("$FusionHUD_Back", "Back");
        const std::array<Hint, 2> hints{{{FUSIONUI_PAD_A, "Enter", choose.c_str(), !list.empty() && !s_.submitted}, {FUSIONUI_PAD_B, "Tab", backLabel.c_str(), back != nullptr}}};
        const auto input = view::Draw(screen, s_.selected, hints, s_.armed);
        if (back && (input.cancel || input.hint == 1)) return Go(*back);
        if ((input.accept || input.hint == 0) && !list.empty() && !s_.submitted) {
            const int chosen = Selected(list.size());
            if (next != s_.step) Go(next);
            take(chosen);
        }
    }

    void ClassStep(const Data& data)
    {
        view::Screen screen{.title = fusionhud::i18n::Text("$FusionHUD_Class", "Class"), .status = fusionhud::i18n::Text("$FusionHUD_ChooseClass", "Choose a class")};
        for (const auto& cls : data.classes) screen.rows.push_back({cls.name, Specialization(cls.def.specialization)});
        screen.rows.push_back({fusionhud::i18n::Text("$FusionHUD_CustomClass", "Custom class..."), {}});
        const auto index = static_cast<std::size_t>(Selected(screen.rows.size()));
        if (index < data.classes.size()) {
            const auto& cls = data.classes[index];
            const auto& first = data.attributes[static_cast<std::size_t>(cls.def.favored[0]) % B21IC_ATTRIBUTE_COUNT].name;
            const auto& second = data.attributes[static_cast<std::size_t>(cls.def.favored[1]) % B21IC_ATTRIBUTE_COUNT].name;
            const auto majors = SkillList(data, cls.def.majors);
            screen.description = std::format("{}\n{}\n{}", cls.description,
                                             std::vformat(fusionhud::i18n::Text("$FusionHUD_FavoredPair", "Favored: {}, {}"), std::make_format_args(first, second)),
                                             std::vformat(fusionhud::i18n::Text("$FusionHUD_MajorSkillsList", "Major skills: {}"), std::make_format_args(majors)));
        } else {
            screen.description = fusionhud::i18n::Text("$FusionHUD_CustomClassHelp", "Choose a specialization, two favored attributes and seven major skills.");
        }
        const auto choose = fusionhud::i18n::Text("$FusionHUD_Choose", "Choose"), back = fusionhud::i18n::Text("$FusionHUD_Back", "Back");
        const std::array<Hint, 2> hints{{{FUSIONUI_PAD_A, "Enter", choose.c_str()}, {FUSIONUI_PAD_B, "Tab", back.c_str()}}};
        const auto input = view::Draw(screen, s_.selected, hints, s_.armed);
        if (input.cancel || input.hint == 1) return Go(Step::Race);
        if (input.accept || input.hint == 0) {
            s_.cls = static_cast<int>(index);
            s_.custom = index >= data.classes.size();
            s_.back = Step::Class;
            if (s_.custom) Go(Step::Specialization);
            else Go(Step::Birthsign);
        }
    }

    void SpecializationStep()
    {
        view::Screen screen{.title = fusionhud::i18n::Text("$FusionHUD_Specialization", "Specialization"),
                            .status = fusionhud::i18n::Text("$FusionHUD_SpecializationHelp", "Skills of the specialization start 5 higher and advance faster")};
        for (int i = 0; i < kSpecializationCount; ++i) screen.rows.push_back({Specialization(i), {}});
        const auto choose = fusionhud::i18n::Text("$FusionHUD_Choose", "Choose"), back = fusionhud::i18n::Text("$FusionHUD_Back", "Back");
        const std::array<Hint, 2> hints{{{FUSIONUI_PAD_A, "Enter", choose.c_str()}, {FUSIONUI_PAD_B, "Tab", back.c_str()}}};
        const auto input = view::Draw(screen, s_.selected, hints, s_.armed);
        if (input.cancel || input.hint == 1) return Go(Step::Class);
        if (input.accept || input.hint == 0) {
            s_.specialization = Selected(kSpecializationCount);
            Go(Step::Favored);
        }
    }

    void FavoredStep(const Data& data)
    {
        const auto favored = s_.favored.size();
        view::Screen screen{.title = fusionhud::i18n::Text("$FusionHUD_FavoredAttributes", "Favored Attributes"),
                            .status = std::vformat(fusionhud::i18n::Text("$FusionHUD_ChooseTwoCount", "Choose 2: {} / 2"), std::make_format_args(favored))};
        for (std::size_t a = 0; a < data.attributes.size(); ++a)
            screen.rows.push_back({data.attributes[a].name, {}, false, true, std::ranges::find(s_.favored, static_cast<std::int32_t>(a)) != s_.favored.end()});
        screen.description = fusionhud::i18n::Text("$FusionHUD_FavoredAttributesHelp", "Favored attributes start 5 higher.");
        const auto choose = fusionhud::i18n::Text("$FusionHUD_Choose", "Choose"), next = fusionhud::i18n::Text("$FusionHUD_Next", "Next"), back = fusionhud::i18n::Text("$FusionHUD_Back", "Back");
        const std::array<Hint, 3> hints{{{FUSIONUI_PAD_A, "Enter", choose.c_str()}, {FUSIONUI_PAD_X, "R", next.c_str(), s_.favored.size() == 2}, {FUSIONUI_PAD_B, "Tab", back.c_str()}}};
        const auto input = view::Draw(screen, s_.selected, hints, s_.armed);
        if (input.cancel || input.hint == 2) return Go(Step::Specialization);
        if (input.accept) Toggle(s_.favored, static_cast<std::int32_t>(Selected(data.attributes.size())), std::size_t{2});
        if ((input.next || input.hint == 1) && s_.favored.size() == 2) Go(Step::Majors);
    }

    void MajorsStep(const Data& data)
    {
        const auto required = static_cast<std::size_t>(B21IC_MAJOR_SKILLS), chosen = s_.majors.size();
        view::Screen screen{.title = fusionhud::i18n::Text("$FusionHUD_MajorSkills", "Major Skills"),
                            .status = std::vformat(fusionhud::i18n::Text("$FusionHUD_ChooseNCount", "Choose {}: {} / {}"), std::make_format_args(required, chosen, required))};
        for (std::size_t s = 0; s < data.skills.size(); ++s)
            screen.rows.push_back({data.skills[s].name, Specialization(data.skills[s].specialization), false, true,
                                   std::ranges::find(s_.majors, static_cast<std::int32_t>(s)) != s_.majors.end()});
        screen.description = data.skills[static_cast<std::size_t>(Selected(data.skills.size()))].description;
        const bool valid = s_.majors.size() == B21IC_MAJOR_SKILLS;
        const auto choose = fusionhud::i18n::Text("$FusionHUD_Choose", "Choose"), next = fusionhud::i18n::Text("$FusionHUD_Next", "Next"), back = fusionhud::i18n::Text("$FusionHUD_Back", "Back");
        const std::array<Hint, 3> hints{{{FUSIONUI_PAD_A, "Enter", choose.c_str()}, {FUSIONUI_PAD_X, "R", next.c_str(), valid}, {FUSIONUI_PAD_B, "Tab", back.c_str()}}};
        const auto input = view::Draw(screen, s_.selected, hints, s_.armed);
        if (input.cancel || input.hint == 2) return Go(Step::Favored);
        if (input.accept) Toggle(s_.majors, static_cast<std::int32_t>(Selected(data.skills.size())), std::size_t{B21IC_MAJOR_SKILLS});
        if ((input.next || input.hint == 1) && valid) {
            s_.back = Step::Majors;
            Go(Step::Birthsign);
        }
    }

    void Confirm()
    {
        if (s_.submitted) return;
        s_.submitted = true;
        B21IC_Class custom{};
        custom.size = sizeof(custom);
        // shortcut: no text entry, so a custom class keeps Oblivion's default name.
        custom.name = "Adventurer";
        custom.specialization = s_.specialization;
        if (s_.custom) {
            std::ranges::copy(s_.favored, custom.favored);
            std::ranges::copy(s_.majors, custom.majors);
        }
        fusionui::QueueGameTask([custom, s = s_, this] {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetNPC() : nullptr;
            const std::uint32_t sex = npc && npc->GetSex() == RE::SEX::kFemale ? 1 : 0;
            const auto classIndex = s.custom ? UINT32_MAX : static_cast<std::uint32_t>(s.cls);
            if (!g_api->chooseCharacter(static_cast<std::uint32_t>(s.race), sex, classIndex, &custom, static_cast<std::uint32_t>(s.birthsign)))
                spdlog::warn("Imperial City: character choices refused; the start goes on without them");
            fusionui::Close(*this);
            FinishStep();
        });
    }

    struct State {
        float age{};
        bool armed{}, closing{}, submitted{}, custom{};
        int selected{}, race{}, cls{}, specialization{}, birthsign{};
        Step step{Step::Race}, back{Step::Class};
        std::vector<std::int32_t> picks, favored, majors;
    };
    std::uint64_t session_{};
    State s_;
};
Menu g_menu;

bool OpenMenu(Mode mode)
{
    auto data = Read();
    {
        std::lock_guard lock(g_mutex);
        ++g_shared.session;
        g_shared.mode = mode;
        g_shared.data = std::move(data);
    }
    return fusionui::Open(g_menu);
}

void OpenLevelUp()
{
    if (g_stepPending || fusionui::IsOpen(g_menu) || !g_api->active() || ReadCharacter().pendingLevelUps <= 0) return;
    if (!OpenMenu(Mode::LevelUp)) spdlog::warn("Imperial City: the level-up menu could not open; another window holds focus");
}

// fusionui::Open can report success and still be refused; a character step that never shows must not hold the start.
void WatchStepOpen(int frames)
{
    F4SE::GetTaskInterface()->AddTask([frames] {
        if (!g_stepPending || fusionui::IsOpen(g_menu)) return;
        if (frames > 0) return WatchStepOpen(frames - 1);
        spdlog::warn("Imperial City: the character menu never opened; the start goes on");
        FinishStep();
    });
}

void OpenCharacterStep(std::string_view id)
{
    spdlog::info("Imperial City: character step for {}", id);
    g_stepPending = true;
    fusionui::Close(g_menu);
    if (!g_api->characterPending() || !OpenMenu(Mode::Character)) {
        spdlog::warn("Imperial City: no character step (Oblivion rules off or the menu could not open); the start goes on");
        FinishStep();
        return;
    }
    WatchStepOpen(120);
}

std::atomic<bool> g_rebase{true};
std::uint64_t g_seen{};

// A level-up opens the menu once the player is back in gameplay (after waking).
void Advance(void*, const FUSIONHUD_Tick* tick, FUSIONHUD_Overlays*)
{
    if (!g_api->active()) return;
    const auto sequence = g_api->levelUpSequence();
    if (g_rebase.exchange(false)) g_seen = sequence;
    if (sequence == g_seen || !tick || !tick->gameplay) return;
    g_seen = sequence;
    OpenLevelUp();
}

constexpr std::uint32_t kLevelUpRow = 1000, kCharacterRow = 1001;

void Tabs(void*, FUSIONHUD_PipboyTabListSink* sink)
{
    if (!g_api->active()) return;
    const auto add = [&](const char* id, const char* label) {
        const FUSIONHUD_PipboyTab tab{sizeof(FUSIONHUD_PipboyTab), id, label};
        sink->add(sink->host, &tab);
    };
    add("obskills", fusionhud::i18n::Text("$FusionHUD_SkillsTab", "SKILLS").c_str());
    add("obattributes", fusionhud::i18n::Text("$FusionHUD_AttributesTab", "ATTRIBUTES").c_str());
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

void SkillsTab(std::uint32_t selected, FUSIONHUD_PipboyTabSink* sink)
{
    const auto majorRow = fusionhud::i18n::Text("$FusionHUD_MajorSkillRow", "{} (Major): {:.0f}");
    for (std::uint32_t s = 0; s < B21IC_SKILL_COUNT; ++s) {
        const auto skill = ReadSkill(s);
        const auto* name = Str(skill.name);
        Row(sink, s + 1, skill.major ? std::vformat(majorRow, std::make_format_args(name, skill.value)) : std::format("{}: {:.0f}", name, skill.value));
    }
    if (selected == 0 || selected > B21IC_SKILL_COUNT) return;
    const auto skill = ReadSkill(selected - 1);
    Line(sink, Str(skill.description));
    const auto tier = Tier(skill.mastery);
    Line(sink, std::vformat(skill.major ? fusionhud::i18n::Text("$FusionHUD_SkillTierMajor", "{} ({:.0f}, base {:.0f}), major skill")
                                        : fusionhud::i18n::Text("$FusionHUD_SkillTier", "{} ({:.0f}, base {:.0f})"),
                            std::make_format_args(tier, skill.value, skill.base)));
    if (*Str(skill.masteryText)) Line(sink, Str(skill.masteryText));
    if (skill.threshold > 0.0F) {
        const float next = skill.base + 1.0F;
        Line(sink, std::vformat(fusionhud::i18n::Text("$FusionHUD_ProgressTo", "Progress to {:.0f}"), std::make_format_args(next)),
             std::clamp(skill.experience / skill.threshold, 0.0F, 1.0F));
    }
}

void AttributesTab(std::uint32_t selected, FUSIONHUD_PipboyTabSink* sink)
{
    const auto character = ReadCharacter();
    if (character.pendingLevelUps > 0) {
        Row(sink, kLevelUpRow, fusionhud::i18n::Text("$FusionHUD_OblivionLevelUpRow", "Level up: choose 3 attributes"));
        const auto label = fusionhud::i18n::Text("$FusionHUD_LevelUp", "Level Up");
        const FUSIONHUD_PipboyTabHint hint{sizeof(hint), "levelup", "R", "Y", label.c_str(), 82, 0x18000, 1};
        sink->hint(sink->host, &hint);
    }
    Row(sink, kCharacterRow, std::format("{} {} - {}", Str(character.race), Str(character.className), Str(character.birthsign)));
    for (std::uint32_t a = 0; a < B21IC_ATTRIBUTE_COUNT; ++a) {
        const auto attribute = ReadAttribute(a);
        Row(sink, a + 1, std::format("{}: {:.0f}  x{}", Str(attribute.name), attribute.value, attribute.bonus));
    }
    if (selected == kLevelUpRow) Line(sink, fusionhud::i18n::Text("$FusionHUD_RaiseThreeAttributes", "Raise three attributes."));
    else if (selected == kCharacterRow) {
        Line(sink,
             std::vformat(character.majorIncreases >= character.levelThreshold
                              ? fusionhud::i18n::Text("$FusionHUD_OblivionLevelProgressSleep", "Level {}: major skill increases {:.0f} / {:.0f} - sleep to level up")
                              : fusionhud::i18n::Text("$FusionHUD_OblivionLevelProgress", "Level {}: major skill increases {:.0f} / {:.0f}"),
                          std::make_format_args(character.level, character.majorIncreases, character.levelThreshold)),
             std::clamp(character.majorIncreases / std::max(character.levelThreshold, 1.0F), 0.0F, 1.0F));
        Line(sink, std::vformat(fusionhud::i18n::Text("$FusionHUD_OblivionVitals", "Health {:.0f}  Magicka {:.0f}  Fatigue {:.0f}  Encumbrance {:.0f}"),
                                std::make_format_args(character.health, character.magicka, character.fatigue, character.encumbrance)));
    } else if (selected > 0 && selected <= B21IC_ATTRIBUTE_COUNT) {
        const auto attribute = ReadAttribute(selected - 1);
        Line(sink, std::vformat(fusionhud::i18n::Text("$FusionHUD_OblivionAttributeDetail",
                                                "{:.0f} (base {:.0f}); {} governed skill increases this level: x{} at the next level-up"),
                                std::make_format_args(attribute.value, attribute.base, attribute.increases, attribute.bonus)));
    }
}

void Tab(void*, const char* tab, std::uint32_t selected, FUSIONHUD_PipboyTabSink* sink)
{
    if (!g_api->active()) return;
    const std::string_view id(tab);
    if (id == "obskills") SkillsTab(selected, sink);
    else if (id == "obattributes") AttributesTab(selected, sink);
}

void TabAction(void*, const char* tab, const char* action, std::uint32_t row)
{
    const std::string_view id(tab), what(action);
    if (id == "obattributes" && (what == "levelup" || (what == "accept" && row == kLevelUpRow))) OpenLevelUp();
}
}

void Install()
{
    g_api = providerapi::Resolve<B21IC_ProgressionApi>("B21_ImperialCity.dll", "B21IC_GetProgressionApi", B21IC_PROGRESSION_API_VERSION);
    if (!g_api) return;
    fusionui::Register(g_menu, {.name = "FusionHUDOblivionProgression", .modal = true, .pausesGame = true});
    FUSIONHUD_Provider provider{};
    provider.size = sizeof(provider);
    provider.name = "FusionHUD.OblivionProgression";
    provider.advance = Advance;
    provider.pipboyTabs = Tabs;
    provider.pipboyTab = Tab;
    provider.pipboyTabAction = TabAction;
    providers::Register(&provider);
    fusionframework::alternatestart::RegisterCharacterStep("imperialcity.oblivion", OpenCharacterStep);
    spdlog::info("Imperial City progression: tabs, level-up menu and character step registered");
}

void AfterLoad() { g_rebase = true; }
}
