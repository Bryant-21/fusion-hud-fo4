#include "pch.h"
#include "looks/LooksMenu.h"
#include "looks/core/LooksPresets.h"
#include "looks/core/LooksRandom.h"
#include "styles/common/Looks.h"
#include "GameIDs.h"
#include "fusionframework/AlternateStart.h"
#include "fusionframework/Translations.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/Settings.h"

#include <mutex>
#include <random>

namespace fusionhud::looks {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        namespace menurefs = fusionui::fo4::menurefs;
        constexpr std::string_view kMenu = "LooksMenu";
        // LooksMenu::ChangesCanceled: the destructor reverts pChargenUtils[0] when set (OG and AE 1.11.240 read +0x206).
        constexpr std::size_t kChangesCanceled = 0x206;
        constexpr int kHoverFrames = 3;     // a pick stays "hovered" this long after the page's last Hover
        constexpr int kRefreshFrames = 30;  // lists are re-read this often anyway: queued changes land without an action
        constexpr std::uint32_t kUnset = 0xFFFFFFFE;

        // The movie's UndoType constants.
        enum Undo : std::uint32_t { kWeight = 0, kSculpt = 1, kHairColor = 2, kHairStyle = 3, kBeard = 4, kExtras = 5, kColor = 6, kMorphs = 7 };
        // NotifyForWittyBanter flavors the movie sends; regions carry their own.
        enum Banter : std::uint32_t { kGeneral = 0, kEyes = 1, kHair = 4, kBeardBanter = 5 };

        REL::Relocation<Advance> g_advance;

        struct Shared {
            std::uint64_t session{};
            View view;
            std::vector<Action> actions;  // from the render thread, applied in order
        };
        std::mutex g_mutex;
        Shared g_shared;

        // Main thread only.
        RE::IMenu* g_menu{};
        bool g_skip{};  // this open stays the stock menu's
        Opener g_opener;
        Tab g_tab = Tab::Presets;
        std::uint32_t g_selected = kNoRegion;
        std::uint32_t g_tinted = kUnset, g_seenLast = kUnset, g_seenType = kUnset;
        int g_hoverFrames{};
        bool g_sculpting{};
        bool g_endBodyPending{};  // EndBodyEdit refused while the body camera idle was still playing
        bool g_wantsName{};
        bool g_stale = true, g_wasLoading{};
        int g_frames{};
        View g_lists;  // the expensive parts of the view, re-read when stale
        std::vector<std::string> g_savedPresets;
        std::mt19937 g_rng{std::random_device{}()};

        bool Enabled() { return settings::Effective()->GetBool("LooksMenu", "bEnabled", true); }

        bool Blocked() {
            return menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() || menurefs::IsOpen<RE::MessageBoxMenu>();
        }

        template <class T>
        T& Global(const REL::VariantID& id) {
            return *REL::Relocation<T*>{id}.get();
        }

        RE::LooksMenu& Looks(RE::IMenu& menu) { return static_cast<RE::LooksMenu&>(menu); }
        RE::BGSChargenUtils* Chargen() { return RE::BGSChargenUtils::GetCurrent(); }
        EditMode CurrentEditMode() { return static_cast<EditMode>(std::min<std::uint32_t>(Global<std::uint32_t>(ids::LooksMenu::EditMode), 3)); }
        bool HasBodyEdit() { return CurrentEditMode() != EditMode::Haircut; }

        double Number(const Value& value, double fallback = 0.0) {
            if (value.IsNumber()) return value.GetNumber();
            if (value.IsUInt()) return value.GetUInt();
            if (value.IsInt()) return value.GetInt();
            return fallback;
        }
        double Number(const Value& object, const char* name, double fallback) {
            Value value;
            return object.GetMember(name, &value) ? Number(value, fallback) : fallback;
        }
        bool Flag(const Value& object, const char* name, bool fallback = false) {
            Value value;
            return object.GetMember(name, &value) && value.IsBoolean() ? value.GetBoolean() : fallback;
        }
        std::string Text(std::string_view text) { return text.starts_with('$') ? fusionframework::translations::Translate(text) : std::string(text); }
        std::string String(const Value& object, const char* name) {
            Value value;
            return object.GetMember(name, &value) && value.IsString() ? Text(value.GetString()) : std::string{};
        }
        // The codeobj's "none" indices are NaN bits or -1 as a uint.
        int Index(double value, std::size_t count) { return value >= 0.0 && value < static_cast<double>(count) ? static_cast<int>(value) : -1; }

        // LooksMenu::Call reads its arguments straight from the Value union and type-checks some: UInt args must be
        // std::uint32_t, Number args double, Bool args bool.
        template <class... Args>
        Value Call(RE::IMenu& menu, const char* function, const Args&... args) {
            Value code, result;
            if (!menu.menuObj.GetMember("BGSCodeObj", &code) || !code.IsObject()) return result;
            std::array<Value, sizeof...(Args)> values{Value(args)...};
            code.Invoke(function, &result, values.data(), values.size());
            return result;
        }

        // ChangeColor, ChangePreset's customization branch, ChangePresetIntensity and CreateUndoPoint(MORPHS) read
        // LooksMenu::uiCurrentRegionID, which only the cursor pick sets: the page's region goes in for the call (Call is
        // synchronous) and the pick comes back after, so AdvanceMovie sees no region change.
        template <class... Args>
        Value CallForRegion(RE::IMenu& menu, std::uint32_t region, const char* function, const Args&... args) {
            auto& looks = Looks(menu);
            const auto pick = std::exchange(looks.currentRegionID, region);
            auto result = Call(menu, function, args...);
            looks.currentRegionID = pick;
            return result;
        }

        void RefreshRegions(RE::IMenu& menu) {
            Looks(menu).LoadCharacterParameters();  // InitializeBoneRegions
            g_stale = true;
        }

        void MarkDirty(RE::IMenu& menu) {
            menu.menuObj.SetMember("dirty", Value(true));
            g_stale = true;
        }

        const Region* FindRegion(std::uint32_t id) {
            for (const auto& region : g_lists.regions)
                if (region.id == id) return &region;
            return nullptr;
        }

        // One stock edit: undo point, change, save point, dirty and the banter MQ101 listens for.
        template <class Change>
        void Edit(RE::IMenu& menu, Undo undo, std::uint32_t region, std::uint32_t banter, Change&& change) {
            auto& looks = Looks(menu);
            const auto pick = std::exchange(looks.currentRegionID, region);
            if (region == kNoRegion) Call(menu, "CreateUndoPoint", std::uint32_t{undo});
            else Call(menu, "CreateUndoPoint", std::uint32_t{undo}, region);
            change();
            if (region == kNoRegion) Call(menu, "CreateSavePoint", std::uint32_t{undo});
            else Call(menu, "CreateSavePoint", std::uint32_t{undo}, region);
            looks.currentRegionID = pick;
            MarkDirty(menu);
            Call(menu, "NotifyForWittyBanter", banter);
        }

        void ChangeEyes(RE::IMenu& menu, int index) {
            using Fn = bool (*)(RE::LooksMenu*, std::uint32_t, std::uint32_t);
            REL::Relocation<Fn> change{ids::LooksMenu::ChangeHeadPart};
            change(&Looks(menu), std::to_underlying(HeadPart::Eyes), static_cast<std::uint32_t>(index));
        }

        void CommitCharacterPreset(RE::IMenu& menu, int index) {
            using Fn = void (*)(RE::LooksMenu*, std::uint32_t);
            REL::Relocation<Fn> commit{ids::LooksMenu::CommitCharacterPresetChange};
            commit(&Looks(menu), static_cast<std::uint32_t>(index));  // also re-runs InitializeBoneRegions
            menu.menuObj.SetMember("dirty", Value(false));
            g_stale = true;
        }

        void SculptAxis(RE::IMenu& menu, const action::SculptAxis& sculpt) {
            Call(menu, sculpt.slider ? "ChangeBoneRegionMorphSlider" : "ChangeBoneRegionAxis", sculpt.region, sculpt.axis,
                 static_cast<double>(std::clamp(sculpt.value, -1.0F, 1.0F)));
        }

        void SetTab(RE::IMenu& menu, Tab tab) {
            if (tab == g_tab) return;
            if (g_tab == Tab::Body && HasBodyEdit()) {
                Call(menu, "CreateSavePoint", std::uint32_t{kWeight});
                const auto ended = Call(menu, "EndBodyEdit");
                g_endBodyPending = ended.IsBoolean() && !ended.GetBoolean();
            }
            g_tab = tab;
            if (tab == Tab::Body && HasBodyEdit()) {
                // Still in the body edit the engine refused to end: starting another would replay the camera idle.
                if (!std::exchange(g_endBodyPending, false)) Call(menu, "StartBodyEdit");
                Call(menu, "CreateUndoPoint", std::uint32_t{kWeight});
            }
            if (tab == Tab::Face) Call(menu, "ClearPickData");
        }

        // A Roll applies in a fixed order: preset, head parts, hair colour, skin, region presets, sculpt, extras, weight;
        // then the bone regions are re-read.
        void ApplyRoll(RE::IMenu& menu, const Roll& roll) {
            const auto u = [](int value) { return static_cast<std::uint32_t>(value); };
            if (roll.characterPreset) CommitCharacterPreset(menu, *roll.characterPreset);
            if (roll.hair) Call(menu, "ChangeHairStyle", u(*roll.hair));
            if (roll.beard) Call(menu, "ChangeBeard", u(*roll.beard));
            if (roll.eyes) ChangeEyes(menu, *roll.eyes);
            if (roll.hairColor) Call(menu, "ChangeHairColor", u(*roll.hairColor));
            if (roll.skinTone) CallForRegion(menu, kNoRegion, "ChangeColor", u(*roll.skinTone));
            for (const auto& preset : roll.regionPresets) {
                CallForRegion(menu, preset.region, "ChangePreset", preset.region, u(preset.index));
                if (preset.intensity) CallForRegion(menu, preset.region, "ChangePresetIntensity", static_cast<double>(*preset.intensity));
            }
            for (const auto& sculpt : roll.sculpt) SculptAxis(menu, sculpt);
            if (roll.clearExtras) Call(menu, "ClearDetails");
            for (const auto& extra : roll.extras) {
                Call(menu, "SetDetailIntensity", u(extra.group), u(extra.index), static_cast<double>(extra.intensity));
                if (extra.color) Call(menu, "SetDetailColor", u(extra.group), u(extra.index), *extra.color);
            }
            if (roll.weight) Call(menu, "WeightPointChange", static_cast<double>(roll.weight->x), static_cast<double>(roll.weight->y));
            MarkDirty(menu);
            RefreshRegions(menu);
        }

        float IniFloat(const char* name) {
            auto* ini = RE::INISettingCollection::GetSingleton();
            const auto* setting = ini ? ini->GetSetting(name) : nullptr;
            return setting ? setting->GetFloat() : 0.0F;
        }

        // The stock right-drag speeds (HandleEvent MouseMove): pixels scaled by fLooksMenu*MouseScale.
        void Turn(RE::IMenu& menu, const action::Turn& turn) {
            if (g_tab == Tab::Body && HasBodyEdit()) {
                REL::Relocation<void (*)(RE::LooksMenu*, float)> move{ids::LooksMenu::MoveAroundBody};
                move(&Looks(menu), -IniFloat("fLooksMenuBodyMouseScale:Interface") * turn.yaw);
                return;
            }
            REL::Relocation<bool (*)(RE::LooksMenu*, float, float)> move{ids::LooksMenu::MoveHead};
            move(&Looks(menu), IniFloat("fLooksMenuHeadMouseYawScale:Interface") * turn.yaw, -IniFloat("fLooksMenuHeadMousePitchScale:Interface") * turn.pitch);
        }

        void CommitName(const std::string& name) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetNPC() : nullptr;
            if (!npc || name.empty() || name.size() > 160 || name.find_first_not_of(" \t\r\n") == std::string::npos) return;
            RE::TESFullName::SetFullName(*npc, name);
            using Event = RE::SPECIALMenuEvent::NameChangedEvent;
            const REL::Relocation<RE::BSTEventSource<Event>* (*)()> events{ids::CharacterCreation::NameEvents};
            events()->Notify(Event{name.c_str(), true});
            spdlog::info("looks menu: character name committed");
        }

        void ChangeSex(RE::IMenu& menu) {
            if (CurrentEditMode() != EditMode::Chargen) return;
            // V111: the codeobj's ChangeSex swaps the edited actor between the player and the spouse.
            if (Global<RE::Actor*>(ids::LooksMenu::Target2)) {
                Call(menu, "ChangeSex");
            } else {
                auto* chargen = Chargen();
                if (!chargen || !chargen->targetNPC) return;
                const bool female = chargen->targetNPC->GetSex() == RE::SEX::kFemale;
                if (!fusionframework::alternatestart::ChangeLooksMenuSex(menu, female ? 0 : 1)) return;
                menu.menuObj.SetMember("isFemale", Value(!female));
                menu.menuObj.SetMember("currentActor", Value(std::uint32_t{0}));
            }
            g_selected = kNoRegion;
            g_stale = true;
        }

        void Cancel(RE::IMenu& menu) {
            *(reinterpret_cast<bool*>(&menu) + kChangesCanceled) = true;
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(kMenu, RE::UI_MESSAGE_TYPE::kHide);
        }

        void ApplyAction(RE::IMenu& menu, const Action& action) {
            const auto u = [](int value) { return static_cast<std::uint32_t>(value); };
            std::visit(
                [&]<class T>(const T& a) {
                    if constexpr (std::is_same_v<T, action::SetTab>) {
                        SetTab(menu, a.tab);
                    } else if constexpr (std::is_same_v<T, action::SelectCharacterPreset>) {
                        CommitCharacterPreset(menu, a.index);
                    } else if constexpr (std::is_same_v<T, action::Choose>) {
                        switch (a.feature) {
                        case Feature::Hair: Edit(menu, kHairStyle, kNoRegion, kHair, [&] { Call(menu, "ChangeHairStyle", u(a.index)); }); break;
                        case Feature::HairColor: Edit(menu, kHairColor, kNoRegion, kHair, [&] { Call(menu, "ChangeHairColor", u(a.index)); }); break;
                        case Feature::Beard: Edit(menu, kBeard, kNoRegion, kBeardBanter, [&] { Call(menu, "ChangeBeard", u(a.index)); }); break;
                        // BGSChargenUtils::CreatePoint(COLOR) snapshots the eyes only for the eye region, else the skin tone.
                        case Feature::Eyes: {
                            const auto eyes = std::ranges::find(g_lists.regions, HeadPart::Eyes, &Region::headPart);
                            Edit(menu, kColor, eyes != g_lists.regions.end() ? eyes->id : kNoRegion, kEyes, [&] { ChangeEyes(menu, a.index); });
                            break;
                        }
                        // No region in: ChangeColor then edits the skin tone, never the eyes.
                        case Feature::SkinTone: Edit(menu, kColor, kNoRegion, kGeneral, [&] { Call(menu, "ChangeColor", u(a.index)); }); break;
                        case Feature::Morphs: {
                            if (g_selected == kNoRegion) break;
                            const auto* region = FindRegion(g_selected);
                            Edit(menu, kMorphs, g_selected, region ? region->banterFlavor : kGeneral,
                                 [&] { Call(menu, "ChangePreset", g_selected, u(a.index)); });
                            break;
                        }
                        case Feature::Extras: break;  // extras go through SetExtra
                        }
                    } else if constexpr (std::is_same_v<T, action::SetIntensity>) {
                        if (g_selected == kNoRegion) return;
                        CallForRegion(menu, g_selected, "ChangePresetIntensity", static_cast<double>(std::clamp(a.value, 0.01F, 1.0F)));
                        MarkDirty(menu);
                    } else if constexpr (std::is_same_v<T, action::SetExtra>) {
                        if (a.preview) {
                            if (a.intensity > 0.0F) Call(menu, "SetDetailIntensity", u(a.group), u(a.index), static_cast<double>(a.intensity), true);
                            else Call(menu, "ClearTemporaryDetail", u(a.group));
                        } else {
                            Call(menu, "ClearTemporaryDetail", u(a.group));
                            Edit(menu, kExtras, kNoRegion, kGeneral,
                                 [&] { Call(menu, "SetDetailIntensity", u(a.group), u(a.index), static_cast<double>(std::clamp(a.intensity, 0.0F, 1.0F))); });
                        }
                    } else if constexpr (std::is_same_v<T, action::SetExtraColor>) {
                        Call(menu, "SetDetailColor", u(a.group), u(a.index), a.color);
                        MarkDirty(menu);
                    } else if constexpr (std::is_same_v<T, action::ClearExtras>) {
                        Edit(menu, kExtras, kNoRegion, kGeneral, [&] { Call(menu, "ClearDetails"); });
                    } else if constexpr (std::is_same_v<T, action::Hover>) {
                        using Fn = void (*)(RE::LooksMenu*, float, float);
                        REL::Relocation<Fn> move{ids::LooksMenu::MoveSculptCursor};
                        move(&Looks(menu), a.x, a.y);
                        g_hoverFrames = kHoverFrames;
                    } else if constexpr (std::is_same_v<T, action::SelectRegion>) {
                        g_selected = a.id;
                        g_stale = true;
                    } else if constexpr (std::is_same_v<T, action::Turn>) {
                        Turn(menu, a);
                    } else if constexpr (std::is_same_v<T, action::Sculpting>) {
                        if (a.active == g_sculpting || g_selected == kNoRegion) return;
                        g_sculpting = a.active;
                        if (a.active) {
                            Call(menu, "CreateUndoPoint", std::uint32_t{kSculpt}, g_selected);
                            Call(menu, "SetSculptMode", true);
                        } else {
                            Call(menu, "SetSculptMode", false);
                            Call(menu, "CreateSavePoint", std::uint32_t{kSculpt}, g_selected);
                            MarkDirty(menu);
                            RefreshRegions(menu);
                        }
                    } else if constexpr (std::is_same_v<T, action::SculptAxis>) {
                        SculptAxis(menu, a);
                    } else if constexpr (std::is_same_v<T, action::SetWeight>) {
                        Call(menu, "WeightPointChange", static_cast<double>(a.point.x), static_cast<double>(a.point.y));
                        MarkDirty(menu);
                    } else if constexpr (std::is_same_v<T, action::CommitName>) {
                        if (g_wantsName) CommitName(a.name);
                    } else if constexpr (std::is_same_v<T, action::ChangeSex>) {
                        ChangeSex(menu);
                    } else if constexpr (std::is_same_v<T, action::Randomize>) {
                        ApplyRoll(menu, looks::Randomize(a.parts, g_lists, g_rng, a.wild));
                    } else if constexpr (std::is_same_v<T, action::SavePreset>) {
                        auto* chargen = Chargen();
                        if (!chargen || !chargen->targetNPC) return;
                        if (!presets::Save(a.name, presets::Capture(*chargen->targetNPC))) spdlog::warn("looks menu: preset '{}' not saved", a.name);
                        g_savedPresets = presets::List();
                    } else if constexpr (std::is_same_v<T, action::LoadPreset>) {
                        const auto preset = presets::Load(a.name);
                        if (!preset || !presets::Apply(menu, *preset)) spdlog::warn("looks menu: preset '{}' not applied", a.name);
                        MarkDirty(menu);
                        RefreshRegions(menu);
                    } else if constexpr (std::is_same_v<T, action::DeletePreset>) {
                        if (!presets::Delete(a.name)) spdlog::warn("looks menu: preset '{}' not deleted", a.name);
                        g_savedPresets = presets::List();
                    } else if constexpr (std::is_same_v<T, action::Undo>) {
                        Call(menu, "UndoLastAction");
                        RefreshRegions(menu);
                    } else if constexpr (std::is_same_v<T, action::Confirm> || std::is_same_v<T, action::Cancel>) {
                        // The destructor never ends a body edit (no to-mirror idle, no LooksMenuEvent 11): the stock movie
                        // only closes from START. Leave the Body tab first; the next press closes.
                        if (g_tab == Tab::Body && HasBodyEdit()) SetTab(menu, Tab::Presets);
                        else if constexpr (std::is_same_v<T, action::Confirm>) Call(menu, "ConfirmAndCloseMenu");  // stock "$Confirm character" box
                        else Cancel(menu);
                    }
                },
                action);
        }

        // Actions that rebuild the face wholesale wait until FaceGen is idle, one per frame, so the next sees `loading`.
        bool Heavy(const Action& action) {
            return std::holds_alternative<action::SelectCharacterPreset>(action) || std::holds_alternative<action::Randomize>(action) ||
                   std::holds_alternative<action::LoadPreset>(action) || std::holds_alternative<action::ChangeSex>(action) ||
                   std::holds_alternative<action::Cancel>(action);
        }

        bool HideStock(RE::IMenu& menu) {
            auto& menuObj = menu.menuObj;
            Value code;
            if (!menuObj.GetMember("BGSCodeObj", &code) || !code.IsObject()) return false;
            // alpha, not children: the movie's UpdateButtons rewrites its children's visibility on most setters. The
            // engine resets confirmClose on RESHOW; it gates onKeyDown and ProcessUserEvent.
            menuObj.SetMember("alpha", Value(0.0));
            menuObj.SetMember("confirmClose", Value(true));
            menuObj.SetMember("mouseChildren", Value(false));
            // START (0) ignores raw clicks and the wheel; BODY (2) keeps the stock right-stick / right-drag body turn.
            // AdvanceMovie writes 1 or 4 after every pick, and the menuMode setter's UpdateButtons ends sculpt mode.
            const auto mode = static_cast<std::uint32_t>(g_tab == Tab::Body && HasBodyEdit() ? 2 : 0);
            if (Number(menuObj, "menuMode", 0.0) != mode) {
                menuObj.SetMember("menuMode", Value(mode));
                if (g_sculpting) Call(menu, "SetSculptMode", true);
            }
            return true;
        }

        void ShowStock(RE::IMenu& menu) {
            menu.menuObj.SetMember("alpha", Value(1.0));
            menu.menuObj.SetMember("confirmClose", Value(false));
            menu.menuObj.SetMember("mouseChildren", Value(true));
        }

        // The engine re-tints on every pick change (AdvanceMovie steps 4-5); the page's region goes back on top.
        void Tint(RE::IMenu& menu) {
            auto& looks = Looks(menu);
            auto& type = Global<std::uint32_t>(ids::LooksMenu::PickFaceType);
            if (g_hoverFrames > 0 && --g_hoverFrames == 0) type = 0;  // the cursor left the head: drop the pick next frame
            const auto hovered = g_hoverFrames > 0 ? looks.currentRegionID : kNoRegion;
            // A hovered region shows on every head tab (a click there opens it on Face); the selection only on Face.
            const bool head = g_tab != Tab::Hair && g_tab != Tab::Body;
            const auto target = !head ? kNoRegion : hovered != kNoRegion ? hovered : g_tab == Tab::Face ? g_selected : kNoRegion;
            if (target == g_tinted && looks.lastRegionID == g_seenLast && type == g_seenType) return;
            if (target == kNoRegion) Call(menu, "ClearBoneRegionTint");
            else Call(menu, "HighlightBoneRegion", target);
            g_tinted = target;
            g_seenLast = looks.lastRegionID;
            g_seenType = type;
        }

        Choices Features(RE::IMenu& menu, std::uint32_t feature, std::optional<std::uint32_t> arg = {}) {
            Choices out;
            if (!menu.uiMovie) return out;
            Value list;
            menu.uiMovie->CreateArray(&list);
            const auto selected = arg ? Call(menu, "GetFeatureData", list, feature, *arg) : Call(menu, "GetFeatureData", list, feature);
            const auto count = list.IsArray() ? list.GetArraySize() : 0;
            for (std::uint32_t i = 0; i < count; ++i) {
                Value item;
                if (list.GetElement(i, &item) && item.IsObject()) out.entries.push_back({String(item, "text"), Flag(item, "applied")});
            }
            out.selected = Index(Number(selected, -1.0), out.entries.size());
            return out;
        }

        std::vector<Region> Regions(RE::IMenu& menu) {
            std::vector<Region> regions;
            Value all, mine;
            if (!menu.menuObj.GetMember("FacialBoneRegions", &all) || !all.IsArray() || !all.GetElement(RE::BGSChargenUtils::GetCurrentIndex(), &mine) ||
                !mine.IsArray())
                return regions;
            for (std::uint32_t i = 0, n = mine.GetArraySize(); i < n; ++i) {
                Value item;
                if (!mine.GetElement(i, &item) || !item.IsObject()) continue;
                Region region{.id = static_cast<std::uint32_t>(Number(item, "regionID", kNoRegion)),
                              .name = String(item, "name"),
                              .banterFlavor = static_cast<std::uint32_t>(Number(item, "banterFlavor", 0.0)),
                              .presetCount = static_cast<int>(Number(item, "presetCount", 0.0)),
                              .presetIntensity = static_cast<float>(Number(item, "presetIntensity", -1.0)),
                              .presetsSupportIntensity = Flag(item, "presetsSupportIntensity"),
                              // InitializeBoneRegions writes presetsSupportIntensity for morph groups only.
                              .customization = item.HasMember("presetCount") && !item.HasMember("presetsSupportIntensity"),
                              .presetGroup = String(item, "associatedPresetGroup")};
                region.presetIndex = Index(Number(item, "presetIndex", -1.0), static_cast<std::size_t>(std::max(region.presetCount, 0)));
                if (item.HasMember("headPart")) region.headPart = static_cast<HeadPart>(static_cast<int>(Number(item, "headPart", -1.0)));
                Value axes;
                if (item.GetMember("axisArray", &axes) && axes.IsArray()) {
                    for (std::uint32_t j = 0, m = axes.GetArraySize(); j < m; ++j) {
                        Value axis;
                        if (!axes.GetElement(j, &axis) || !axis.IsObject() || !axis.HasMember("axisIndex")) continue;  // {} = invalid axis
                        const bool slider = Flag(axis, "isSlider");
                        region.axes.push_back({.button = static_cast<std::uint32_t>(Number(axis, "buttonMapping", 0.0)),
                                               .axis = static_cast<std::uint32_t>(Number(axis, "axisIndex", 0.0)),
                                               .slider = slider,
                                               .value = static_cast<float>(Number(axis, slider ? "axisSliderValue" : "axisScalingValue", 0.0))});
                    }
                }
                regions.push_back(std::move(region));
            }
            return regions;
        }

        // BGSColorForm::color holds R, G, B bytes: IM_COL32 order once alpha is set. A remapping index (FO4's own hair colours)
        // looks up the hair gradient texture and has no colour of its own.
        std::uint32_t Swatch(const RE::BGSColorForm* form) {
            if (!form || (form->flags & std::to_underlying(RE::BGSColorForm::Flags::kRemappingIndex))) return 0;
            return (form->color & 0x00FFFFFF) | 0xFF000000;
        }

        // GetFeatureData lists hair colours as chargen->hairColors and skin tones as the skin palette's colorValues, in order.
        void Swatches(Choices& hairColor, Choices& skinTone) {
            const auto* chargen = Chargen();
            if (!chargen) return;
            for (std::uint32_t i = 0; i < hairColor.entries.size() && i < chargen->hairColors.size(); ++i)
                hairColor.entries[i].color = Swatch(chargen->hairColors[i]);
            if (const auto* palette = chargen->skinToneCustomizationPalette)
                for (std::uint32_t i = 0; i < skinTone.entries.size() && i < palette->colorValues.size(); ++i)
                    skinTone.entries[i].color = Swatch(palette->colorValues[i].color);
        }

        // GetDetailColorCount is the palette's colorValues size, non-zero for palette entries only; the colour index walks it.
        std::vector<std::uint32_t> Palette(std::uint32_t group, std::uint32_t index, int count) {
            std::vector<std::uint32_t> out;
            const auto* chargen = Chargen();
            if (count <= 0 || !chargen || group >= chargen->faceExtraEntries.size() || !chargen->faceExtraEntries[group]) return out;
            const auto& entries = *chargen->faceExtraEntries[group];
            if (index >= entries.size() || !entries[index]) return out;
            const auto& colors = static_cast<const RE::BGSCharacterTint::Template::Palette*>(entries[index])->colorValues;
            for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(count) && i < colors.size(); ++i) out.push_back(Swatch(colors[i].color));
            return out;
        }

        std::vector<ExtraGroup> Extras(RE::IMenu& menu) {
            std::vector<ExtraGroup> groups;
            const auto names = Features(menu, std::to_underlying(Feature::Extras), kNoRegion);
            for (std::uint32_t g = 0; g < names.entries.size(); ++g) {
                ExtraGroup group{.name = names.entries[g].text};
                const auto entries = Features(menu, std::to_underlying(Feature::Extras), g);
                for (std::uint32_t i = 0; i < entries.entries.size(); ++i) {
                    const auto count = static_cast<int>(Number(Call(menu, "GetDetailColorCount", g, i)));
                    // GetFaceExtraIntensity reads -1 for an applied on/off-only extra (template flag bit 0).
                    const auto intensity = static_cast<float>(Number(Call(menu, "GetDetailIntensity", g, i)));
                    group.entries.push_back({.name = entries.entries[i].text,
                                             .intensity = intensity < 0.0F ? 1.0F : intensity,
                                             .colorCount = count,
                                             .color = static_cast<std::uint32_t>(Number(Call(menu, "GetDetailColor", g, i))),
                                             .palette = Palette(g, i, count)});
                }
                groups.push_back(std::move(group));
            }
            return groups;
        }

        void ReadLists(RE::IMenu& menu) {
            const auto feature = [](Feature f) { return static_cast<std::uint32_t>(std::to_underlying(f)); };
            g_lists.hair = Features(menu, feature(Feature::Hair));
            g_lists.hairColor = Features(menu, feature(Feature::HairColor));
            g_lists.beard = Features(menu, feature(Feature::Beard));
            g_lists.eyes = Features(menu, feature(Feature::Eyes));
            g_lists.skinTone = Features(menu, feature(Feature::SkinTone));
            Swatches(g_lists.hairColor, g_lists.skinTone);
            g_lists.extras = Extras(menu);
            g_lists.regions = Regions(menu);
            g_lists.regionPresets = g_selected != kNoRegion ? Features(menu, feature(Feature::Morphs), g_selected) : Choices{};
            g_lists.characterPresets.clear();
            if (const auto* chargen = Chargen(); chargen && chargen->characterPresets) {
                for (const auto* npc : *chargen->characterPresets) {
                    auto name = npc ? std::string(RE::TESFullName::GetFullName(*npc)) : std::string{};
                    g_lists.characterPresets.push_back(name.empty() ? std::to_string(g_lists.characterPresets.size() + 1) : std::move(name));
                }
            }
            g_lists.characterPreset = Index(Number(Call(menu, "GetLastCharacterPreset"), -1.0), g_lists.characterPresets.size());
            g_stale = false;
        }

        View BuildView(RE::IMenu& menu) {
            const auto& menuObj = menu.menuObj;
            const bool loading = Flag(menuObj, "loading");
            if (g_wasLoading && !loading) g_stale = true;  // queued changes landed
            g_wasLoading = loading;
            if (++g_frames % kRefreshFrames == 0) g_stale = true;
            if (g_stale) ReadLists(menu);

            View view = g_lists;
            view.editMode = CurrentEditMode();
            view.tab = g_tab;
            view.canChangeSex = view.editMode == EditMode::Chargen;
            view.spouseSwap = Global<RE::Actor*>(ids::LooksMenu::Target2) != nullptr;
            view.savedPresets = g_savedPresets;
            view.hoveredRegion = g_hoverFrames > 0 ? Looks(menu).currentRegionID : kNoRegion;
            view.selectedRegion = g_selected;
            view.sculpting = g_sculpting;
            view.wantsName = g_wantsName;
            view.loading = loading;
            view.enableControls = Flag(menuObj, "enableControls", true);
            view.dirty = Flag(menuObj, "dirty");
            if (const auto* devices = RE::BSInputDeviceManager::GetSingleton()) view.gamepadConnected = devices->IsGamepadConnected();
            if (auto* chargen = Chargen(); chargen && chargen->targetNPC) {
                auto* npc = chargen->targetNPC;
                view.female = npc->GetSex() == RE::SEX::kFemale;
                if (const auto* race = npc->GetFormRace()) view.race = RE::TESFullName::GetFullName(*race);
                using Fn = bool (*)(RE::NiPoint2*, const RE::NiPoint3*);
                REL::Relocation<Fn> convert{ids::ChargenUtils::ConvertWeightToTriangleCoord};
                RE::NiPoint2 point;
                convert(&point, &npc->morphWeight);
                view.weight = {point.x, point.y};
            }
            if (const auto* player = RE::PlayerCharacter::GetSingleton(); player && player->GetNPC())
                view.name = RE::TESFullName::GetFullName(*player->GetNPC());
            return view;
        }

        // A newer pick from the same list replaces one still waiting at the queue's tail (only the tail: a Morphs pick
        // belongs to the region selected before it).
        bool Supersedes(const Action& next, const Action& queued) {
            if (std::holds_alternative<action::SelectCharacterPreset>(next)) return std::holds_alternative<action::SelectCharacterPreset>(queued);
            const auto* a = std::get_if<action::Choose>(&next);
            const auto* b = std::get_if<action::Choose>(&queued);
            return a && b && a->feature == b->feature;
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
                        page_ = {};
                    }
                    view = g_shared.view;
                }
                fusionui::fo4::BeginMenu("##fusionhud-looks", 0.0F, fusionui::fo4::kFo76Stage);
                auto actions = looks::Menu(view, page_);
                fusionui::fo4::EndMenu();
                if (actions.empty()) return;
                std::lock_guard lock(g_mutex);
                if (g_shared.session != session_) return;  // drawn for a menu that closed meanwhile
                for (auto& action : actions) {
                    if (!g_shared.actions.empty() && Supersedes(action, g_shared.actions.back())) g_shared.actions.pop_back();
                    g_shared.actions.push_back(std::move(action));
                }
            }

        private:
            std::uint64_t session_{};
            Page page_;
        };
        Menu g_client;

        void Reset() {
            fusionui::Close(g_client);
            g_menu = nullptr;
            g_skip = false;
            g_opener = {};
            g_tab = Tab::Presets;
            g_selected = kNoRegion;
            g_tinted = g_seenLast = g_seenType = kUnset;
            g_hoverFrames = 0;
            g_sculpting = false;
            g_endBodyPending = false;
            g_stale = true;
            g_wasLoading = false;
            g_frames = 0;
            g_lists = {};
        }

        // An alternate start's own character creation names the character here; vanilla names it on the Vault-Tec
        // clipboard, and the V111 mirror (two chargen actors) is vanilla.
        bool WantsName() {
            return CurrentEditMode() == EditMode::Chargen && !Global<RE::Actor*>(ids::LooksMenu::Target2) &&
                   fusionframework::alternatestart::Selected() != fusionframework::alternatestart::kVanilla;
        }

        void Refresh(RE::IMenu& menu) {
            if (g_menu != &menu) {
                Reset();
                g_menu = &menu;
                g_skip = !Enabled() || !menu.menuObj.IsObject();
                if (g_skip) return;
                g_wantsName = WantsName();
                g_savedPresets = presets::List();
                std::lock_guard lock(g_mutex);
                ++g_shared.session;
                g_shared.actions.clear();
            }
            if (g_skip) return;
            if (!HideStock(menu)) {
                spdlog::info("looks menu: the movie has no BGSCodeObj (a replacement LooksMenu); left to it");
                g_skip = true;
                return;
            }
            std::vector<Action> actions;
            {
                std::lock_guard lock(g_mutex);
                actions = std::exchange(g_shared.actions, {});
            }
            if (g_endBodyPending && g_tab != Tab::Body) {
                const auto ended = Call(menu, "EndBodyEdit");
                g_endBodyPending = ended.IsBoolean() && !ended.GetBoolean();
            }
            const bool loading = Flag(menu.menuObj, "loading");
            std::size_t applied = 0;
            for (; applied < actions.size(); ++applied) {
                if (Heavy(actions[applied])) {
                    if (loading) break;
                    ApplyAction(menu, actions[applied++]);
                    break;
                }
                ApplyAction(menu, actions[applied]);
            }
            if (applied < actions.size()) {
                std::lock_guard lock(g_mutex);
                g_shared.actions.insert(g_shared.actions.begin(), std::make_move_iterator(actions.begin() + static_cast<std::ptrdiff_t>(applied)),
                                        std::make_move_iterator(actions.end()));
            }
            Tint(menu);
            auto view = BuildView(menu);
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
                spdlog::warn("looks menu: FusionUI could not open the menu; using the stock one");
                ShowStock(menu);
                fusionui::Close(g_client);
                g_skip = true;
            }
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && event.menuName == kMenu) Reset();
                // LooksMenu stops advancing under the pause menu, so Refresh's Blocked() check never runs there: the modal
                // would keep the input over the pause menu. Step aside now; Refresh reopens once LooksMenu advances again.
                else if (event.opening && g_menu && !g_skip &&
                         (event.menuName == "PauseMenu" || event.menuName == "Console" || event.menuName == "MessageBoxMenu")) {
                    fusionui::Close(g_client);
                    g_opener = {};
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // The original first: it regenerates the head, drains the engine's queued changes and sets visible every frame.
        void AdvanceLooks(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*menu);
        }
    }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        // padPointer off: the right stick keeps turning the head through the stock handler. While open, FusionUI's
        // modal holds ControlMap text entry on, so typing a name reaches no game control.
        fusionui::Register(g_client, {.name = "FusionHUDLooksMenu", .modal = true, .pausesGame = false, .padPointer = false, .capturesCharacters = true});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::LooksMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceLooks);
        spdlog::info("looks menu: hooked to LooksMenu ([LooksMenu] bEnabled)");
    }
}
