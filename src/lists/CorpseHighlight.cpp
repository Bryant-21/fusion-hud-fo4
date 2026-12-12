#include "pch.h"
#include "lists/CorpseHighlight.h"
#include "lists/AreaLoot.h"
#include "lists/Corpses.h"
#include "hud/Pull.h"
#include "hud/Style.h"
#include "fusionui/UiColors.h"
#include "fusionframework/Task.h"
#include "RE/H/HUDMenuUtils.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fusionhud::corpses::highlight {
namespace {
    constexpr float kLifetime = 3600.0F;  // re-applied if it lapses
    constexpr auto kPoll = std::chrono::milliseconds(500);

    std::atomic_bool g_enabled{};
    std::atomic_bool g_stopPending{};  // switched off: the next poll finishes every highlight
    std::atomic_bool g_inGame{};
    std::atomic<Unhighlight> g_mode{Unhighlight::kInspect};
    std::atomic<Filter> g_filter{Filter::kKills};
    std::mutex g_stateMutex;
    State g_state;

    // Game thread (the poll and the save/load messages).
    RE::TESEffectShader* g_template{};
    RE::TESEffectShader* g_normal{};
    RE::TESEffectShader* g_legendary{};
    Look g_look{};
    std::uint32_t g_hud{};
    std::unordered_map<RE::ShaderReferenceEffect*, RE::TESEffectShader*> g_saved;  // ours, swapped to the template for a save

    bool Ours(const RE::TESEffectShader* shader) { return shader && (shader == g_normal || shader == g_legendary); }

    template <class Fn>
    void ForEachOurs(Fn&& fn) {
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!lists || !g_normal) return;
        lists->ForEachShaderEffect([&](RE::ShaderReferenceEffect* effect) {
            if (Ours(effect->effectData)) fn(*effect);
            return RE::BSContainer::ForEachResult::kContinue;
        });
    }

    void StopAll() {
        ForEachOurs([](RE::ShaderReferenceEffect& effect) { effect.finished = true; });
    }

    void Tune(RE::TESEffectShader& shader, Look look, bool legendary) {
        shader.data = g_template->data;
        shader.textureShaderTexture.textureName = g_template->textureShaderTexture.textureName;
        shader.paletteTexture.textureName = g_template->paletteTexture.textureName;
        highlight::Tune(shader.data, look, legendary, g_hud);
    }

    // The rim colour is copied only when an effect starts, so a change finishes every highlight and the poll re-applies them.
    bool Prepare() {
        const auto look = LookFor(style::Family());
        // Not fusionui::common::HudColor(): on the game thread ImGui's current context is whichever one the render thread
        // holds right then, so it gave the default green or the real colour by turns and every poll re-tuned.
        const auto color = RE::HUDMenuUtils::GetGameplayHUDColor();
        const ImU32 main = fusionui::uicolors::Picked(fusionui::uicolors::Role::Main);
        const auto channel = [&](int shift) { return static_cast<float>(main >> shift & 0xFF) / 255.0F; };
        const auto hud = main ? FromUnit(channel(IM_COL32_R_SHIFT), channel(IM_COL32_G_SHIFT), channel(IM_COL32_B_SHIFT)) : FromUnit(color.r, color.g, color.b);
        if (g_normal && look == g_look && hud == g_hud) return true;
        auto* source = RE::TESForm::GetFormByID<RE::TESEffectShader>(TemplateFor(look));
        if (!source) {
            static bool logged = false;
            if (!std::exchange(logged, true)) spdlog::error("corpse highlight: template {:08X} missing from Fallout4.esm", TemplateFor(look));
            return false;
        }
        if (!g_normal) {
            auto* factory = RE::ConcreteFormFactory<RE::TESEffectShader>::GetFormFactory();
            g_normal = factory ? factory->Create() : nullptr;
            g_legendary = factory ? factory->Create() : nullptr;
            if (!g_normal || !g_legendary) {
                spdlog::error("corpse highlight: could not create effect shaders");
                g_normal = g_legendary = nullptr;
                return false;
            }
        } else
            StopAll();
        g_template = source;
        g_look = look;
        g_hud = hud;
        Tune(*g_normal, look, false);
        Tune(*g_legendary, look, true);
        spdlog::info("corpse highlight: shaders from {:08X} for look {}", TemplateFor(look), static_cast<int>(look));
        return true;
    }

    bool Legendary(RE::Actor& actor) {
        if (const auto info = pull::Actor(&actor); info.set & FUSIONHUD_ACTOR_STARS) return info.stars > 0;
        static auto* keyword = RE::TESForm::GetFormByID<RE::BGSKeyword>(kEncTypeLegendary);
        return keyword && actor.HasKeyword(keyword);
    }

    RE::ObjectRefHandle HandleOf(std::uint32_t bits) {
        RE::ObjectRefHandle handle;
        std::memcpy(&handle, &bits, sizeof(bits));
        return handle;
    }

    void Poll() {
        if (g_stopPending.exchange(false) || !g_enabled) {
            StopAll();
            return;
        }
        if (!g_inGame || !RE::ProcessLists::GetSingleton() || !Prepare()) return;
        const auto mode = g_mode.load();
        std::unordered_map<std::uint32_t, RE::TESEffectShader*> wanted;  // visual handle bits -> shader
        for (const auto& corpse : corpses::Highlighted(g_filter)) {
            {
                std::scoped_lock lock{g_stateMutex};
                if (g_state.Retired(corpse.actor, mode)) continue;
            }
            auto* actor = RE::TESForm::GetFormByID<RE::Actor>(corpse.actor);
            if (actor) wanted.emplace(corpse.visual, Legendary(*actor) ? g_legendary : g_normal);
        }
        std::unordered_set<std::uint32_t> active;
        ForEachOurs([&](RE::ShaderReferenceEffect& effect) {
            if (effect.finished) return;
            const auto target = effect.target.get_handle();
            const auto found = wanted.find(target);
            if (found == wanted.end() || found->second != effect.effectData)
                effect.finished = true;
            else
                active.insert(target);
        });
        for (const auto& [visual, shader] : wanted) {
            if (active.contains(visual)) continue;
            const auto ref = HandleOf(visual).get();
            if (ref && ref->Get3D()) ref->ApplyEffectShader(shader, kLifetime);
        }
    }

    class Takes final : public RE::BSTEventSink<RE::TESContainerChangedEvent> {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent& event,
                                              RE::BSTEventSource<RE::TESContainerChangedEvent>*) override {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            if (!g_enabled || !player || event.itemCount <= 0 || event.newContainerFormID != player->formID)
                return RE::BSEventNotifyControl::kContinue;
            auto* actor = RE::TESForm::GetFormByID<RE::Actor>(event.oldContainerFormID);
            if (!actor || !actor->IsDead(true)) return RE::BSEventNotifyControl::kContinue;
            std::scoped_lock lock{g_stateMutex};
            g_state.MarkLooted(actor->formID);
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    Takes g_takes;
}

void Configure(bool enabled, Unhighlight mode, Filter filter) {
    g_mode = mode;
    g_filter = filter;
    if (g_enabled.exchange(enabled) && !enabled) g_stopPending = true;
    corpses::Track(enabled, enabled ? arealoot::Distance() : 0.0F);
}

void OnDeath(std::uint32_t actor) {
    std::scoped_lock lock{g_stateMutex};
    g_state.RecordDeath(actor);
}

void Inspected(RE::Actor& actor) {
    if (!g_enabled) return;
    {
        std::scoped_lock lock{g_stateMutex};
        g_state.MarkInspected(actor.formID);
    }
    if (g_mode != Unhighlight::kInspect) return;
    ForEachOurs([&](RE::ShaderReferenceEffect& effect) {
        const auto target = effect.target.get();
        if (target && corpses::ResolveActor(*target) == &actor) effect.finished = true;
    });
}

void Install() {
    if (const auto source = RE::TESContainerChangedEvent::GetEventSource()) source->RegisterSink(&g_takes);
    fusionframework::task::Every(kPoll, [] { return g_enabled || g_stopPending; }, Poll);
}

void BeforeLoad() {
    g_inGame = false;
    {
        std::scoped_lock lock{g_stateMutex};
        g_state.Clear();
    }
    g_saved.clear();
    StopAll();
}

void AfterLoad() { g_inGame = true; }

// Saves write each temp effect's shader by form ID (ShaderReferenceEffect::SaveGame -> SaveFormID(pEffectData)), and a
// runtime copy has none. On load (ShaderReferenceEffect::LoadGame) GetFormByNumericID gives null, and
// ReferenceEffect::FinishLoadGame -> ShaderReferenceEffect::Update reaches TESEffectShader::GetFullEffectTime(null), which
// dereferences it. So for the save each of ours carries its vanilla template, finished (bFinished is saved too), and
// gets its own shader back afterwards.
void BeforeSave() {
    if (!g_template) return;
    ForEachOurs([](RE::ShaderReferenceEffect& effect) {
        if (!effect.finished) g_saved.emplace(&effect, effect.effectData);
        effect.effectData = g_template;
        effect.finished = true;
    });
}

void AfterSave() {
    if (g_saved.empty()) return;
    auto* lists = RE::ProcessLists::GetSingleton();
    if (lists)
        lists->ForEachShaderEffect([](RE::ShaderReferenceEffect* effect) {
            if (const auto found = g_saved.find(effect); found != g_saved.end() && effect->effectData == g_template) {
                effect->effectData = found->second;
                effect->finished = false;
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });
    g_saved.clear();
}
}
