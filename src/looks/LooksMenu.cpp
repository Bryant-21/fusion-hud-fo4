#include "pch.h"
#include "looks/LooksMenu.h"
#include "looks/Body.h"
#include "looks/BodyFiles.h"
#include "looks/BodyMorphs.h"
#include "looks/core/BodyOverlays.h"
#include "looks/core/LooksFraming.h"
#include "looks/core/LooksPresets.h"
#include "looks/core/LooksRandom.h"
#include "looks/core/MenuChoice.h"
#include "looks/core/Origins.h"
#include "styles/common/Looks.h"
#include "GameIDs.h"
#include "fusionframework/AlternateStart.h"
#include "fusionframework/Api.h"
#include "fusionframework/contracts/FusionHUDLooks.h"
#include "fusionframework/Origins.h"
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
        constexpr auto kNoUndo = static_cast<RE::BGSChargenUtils::UndoType>(8);
        // NotifyForWittyBanter flavors the movie sends; regions carry their own.
        enum Banter : std::uint32_t { kGeneral = 0, kEyes = 1, kHair = 4, kBeardBanter = 5 };

        REL::Relocation<Advance> g_advance;
        void* (*g_destroy)(RE::IMenu*, std::uint32_t){};
        void (*g_thumbstick)(RE::BSInputEventUser*, const RE::ThumbstickEvent*){};
        std::atomic<bool> g_weightOpen{};  // the page's weight triangle, which the stock left stick moves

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
        std::optional<std::chrono::steady_clock::time_point> g_startBodyAt;  // when to try again to start the body edit
        bool g_endBodyPending{};  // EndBodyEdit refused while the body camera idle was still playing
        bool g_wantsName{};
        bool g_stale = true, g_wasLoading{};
        int g_frames{};
        View g_lists;  // the expensive parts of the view, re-read when stale
        int g_unframed{};
        RE::NiPointer<RE::NiAVObject> g_cameraBone;  // set while the camera is Fusion HUD's
        Tab g_cameraTab = Tab::Presets;
        std::vector<std::string> g_skinIds;
        std::vector<body::EyeChoice> g_skinEyes;
        struct PartList {
            std::vector<RE::BGSHeadPart*> own, shown;
        };
        std::map<std::pair<const RE::BGSChargenUtils*, int>, PartList> g_partLists;
        std::vector<std::uint32_t> g_tones;
        body::Records g_bodyBefore;
        std::vector<origins::Origin> g_origins;     // the plain human, then FusionFramework's; empty: no race to choose
        std::string g_originBefore;
        bool g_sexChanged{};
        std::optional<std::string> g_skinAfter;     // canceling a change of sex: the skin that goes on the face the game puts back
        struct OriginUndo {
            std::string key;
            origins::Parts parts;
            std::uint32_t tone;
            std::string skin;
        };
        std::optional<OriginUndo> g_originUndo;     // the race and head before the newest pick, while that is the newest change
        std::optional<std::string> g_skinUndo;
        std::vector<std::string> g_overlayIds;
        std::optional<std::vector<body::PlacedOverlay>> g_overlayUndo;
        std::string g_overlayTuned;  // whose sliders are moving: one undo takes them all back
        std::optional<body::Sliders> g_shapeUndo;
        std::optional<std::size_t> g_shaping;
        body::morphs::Bodies g_morphsBefore;
        std::vector<std::string> g_morphNames;
        std::optional<body::MorphValues> g_morphUndo;
        std::optional<int> g_morphing;
        bool g_morphPending{};
        std::uint64_t g_morphShown{};
        std::optional<std::pair<int, int>> g_coloring;
        std::vector<SavedPreset> g_savedPresets, g_looksMenuPresets;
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

        std::uint32_t TintOf(int group, int index);
        void WriteTint(int group, int index, std::uint32_t color, std::optional<float> value);

        // A wholesale change of the face meets the face without its skin, which goes back on the result. The race's look is
        // fitted to it and keeps the skin tone unless the change picked one of the race's.
        template <class Change>
        void KeepSkin(Change&& change) {
            auto* chargen = Chargen();
            auto* npc = chargen ? chargen->targetNPC : nullptr;
            const auto skin = npc ? body::SkinOf(*npc) : std::string{};
            const auto origin = npc ? body::OriginOf(*npc) : std::string{};
            const auto tone = origin.empty() ? 0 : TintOf(action::kSkinTone, 0);
            if (!skin.empty()) body::SetSkin(*npc, "");
            change();
            if (skin.empty() && origin.empty()) return;
            if (const auto* look = body::OriginLook(*npc)) {
                body::SetOrigin(*npc, origin);
                if (origins::ToneFor(*look, TintOf(action::kSkinTone, 0))) WriteTint(action::kSkinTone, 0, tone, {});
            }
            if (!skin.empty()) body::SetSkin(*npc, skin);
            chargen->needsFullUpdate = true;
        }

        void ChooseSkin(RE::IMenu& menu, const std::string& id) {
            auto* chargen = Chargen();
            if (!chargen || !chargen->targetNPC) return;
            body::SetSkin(*chargen->targetNPC, id);
            chargen->needsFullUpdate = true;
            MarkDirty(menu);
        }

        void PutOverlaysOn(RE::IMenu& menu, std::vector<body::PlacedOverlay> overlays) {
            auto* chargen = Chargen();
            if (!chargen || !chargen->targetNPC) return;
            body::SetOverlays(*chargen->targetNPC, std::move(overlays));
            chargen->needsFullUpdate = true;
            MarkDirty(menu);
        }

        template <class Change>
        void TuneOverlay(RE::IMenu& menu, const std::string& id, Change&& change) {
            auto* chargen = Chargen();
            if (!chargen || !chargen->targetNPC) return;
            auto overlays = body::OverlaysOf(*chargen->targetNPC);
            const auto at = body::FindPlaced(overlays, id);
            if (at == overlays.end()) return;
            if (std::exchange(g_overlayTuned, id) != id || !g_overlayUndo) g_overlayUndo = overlays;
            const bool tinted = body::Tinted(*at);
            change(*at);
            if (tinted && !body::Tinted(*at)) return PutOverlaysOn(menu, std::move(overlays));
            body::SetOverlays(*chargen->targetNPC, std::move(overlays));
            body::TuneOverlays(*chargen->targetNPC);
            MarkDirty(menu);
        }

        void ShapeBody(RE::IMenu& menu, const body::Sliders& sliders) {
            auto* chargen = Chargen();
            if (!chargen || !chargen->targetNPC || !chargen->targetActor) return;
            body::SetSliders(*chargen->targetNPC, *chargen->targetActor, sliders);
            chargen->needsBodyUpdate = true;
            MarkDirty(menu);
        }

        void MorphBody(RE::IMenu& menu, body::MorphValues values) {
            auto* chargen = Chargen();
            if (!chargen || !chargen->targetActor) return;
            body::morphs::SetValues(*chargen->targetActor, std::move(values));
            g_morphPending = true;
            MarkDirty(menu);
        }

        // Every part is built anew, so not every frame of a drag.
        void ShowMorphs() {
            constexpr std::uint64_t kEvery = 100;
            const auto now = ::GetTickCount64();
            if (!g_morphPending || now - g_morphShown < kEvery) return;
            g_morphPending = false;
            g_morphShown = now;
            if (auto* chargen = Chargen(); chargen && chargen->targetActor) body::morphs::Show(*chargen->targetActor);
        }

        using body::HasOrigins;

        void ReadOrigins() {
            g_origins.clear();
            g_originBefore.clear();
            if (!HasOrigins()) return;
            for (const auto& origin : fusionframework::origins::List()) {
                if (g_origins.empty()) g_origins.emplace_back();
                g_origins.push_back({origin.key, Text(origin.data.value("name", origin.key)), origin.plugin});
            }
            g_originBefore = fusionframework::origins::Current();
        }

        RE::PlayerCharacter* EditedPlayer(const RE::BGSChargenUtils& chargen);

        // The spouse in Vault 111 has no race to choose: the origin is the player's.
        bool CanChooseOrigin() {
            const auto* chargen = Chargen();
            return !g_origins.empty() && CurrentEditMode() == EditMode::Chargen && chargen && EditedPlayer(*chargen);
        }

        std::string OriginOf(const RE::TESNPC& npc) {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return HasOrigins() && player && player->GetNPC() == &npc ? fusionframework::origins::Current() : body::OriginOf(npc);
        }

        std::optional<origins::Tone> ToneNow(const RE::BGSChargenUtils& chargen) {
            const auto* palette = chargen.skinToneCustomizationPalette;
            return palette ? std::optional(origins::Tone{palette->uniqueID, TintOf(action::kSkinTone, 0)}) : std::nullopt;
        }

        bool WearOrigin(const std::string& key) {
            auto* chargen = Chargen();
            if (!chargen || !chargen->targetNPC) return false;
            auto& npc = *chargen->targetNPC;
            const auto before = body::OriginOf(npc);
            body::SetOrigin(npc, key, ToneNow(*chargen));
            // The engine's undo would bring back a place in the lists of the other race, or edit the face under a whole head.
            if (before != body::OriginOf(npc)) chargen->undoData.type = kNoUndo;
            if (before.empty() && body::OriginOf(npc).empty()) return false;
            return chargen->needsFullUpdate = chargen->needsCustomizationUpdate = true;
        }

        void ChooseOrigin(RE::IMenu& menu, const std::string& key) {
            const bool same = key == fusionframework::origins::Current();
            if (!same && !fusionframework::origins::Set(key)) return;
            const bool changed = WearOrigin(key);
            if (!same || changed) MarkDirty(menu);
        }

        const origins::Look* FixedLook() {
            const auto* chargen = Chargen();
            const auto* look = chargen && chargen->targetNPC ? body::OriginLook(*chargen->targetNPC) : nullptr;
            return look && look->fixed() ? look : nullptr;
        }

        OriginUndo OriginNow() {
            auto& npc = *Chargen()->targetNPC;
            return {OriginOf(npc), body::PartsOf(npc), TintOf(action::kSkinTone, 0), body::SkinOf(npc)};
        }

        void ChooseHead(RE::IMenu& menu, int index) {
            const auto* look = FixedLook();
            if (!look || index < 0 || index >= std::ssize(look->heads)) return;
            auto* chargen = Chargen();
            WriteTint(action::kSkinTone, 0, body::WearHead(*chargen->targetNPC, static_cast<std::size_t>(index)), {});
            chargen->needsFullUpdate = chargen->needsCustomizationUpdate = true;
            MarkDirty(menu);
        }

        void UndoOrigin(RE::IMenu& menu, const OriginUndo& undo) {
            ChooseOrigin(menu, undo.key);
            auto* chargen = Chargen();
            if (!chargen || !chargen->targetNPC) return;
            if (body::SkinOf(*chargen->targetNPC) != undo.skin) ChooseSkin(menu, undo.skin);
            if (body::PartsOf(*chargen->targetNPC) != undo.parts) {
                body::SetParts(*chargen->targetNPC, undo.parts);
                chargen->needsFullUpdate = true;
            }
            if (TintOf(action::kSkinTone, 0) != undo.tone) WriteTint(action::kSkinTone, 0, undo.tone, {});
        }

        Preset CaptureLook(const RE::TESNPC& npc) {
            auto preset = presets::Capture(npc);
            preset.skin = body::SkinOf(npc);
            if (CanChooseOrigin()) preset.origin = fusionframework::origins::Current();
            std::ranges::copy(body::SlidersOf(npc) | std::views::drop(body::kRegions), preset.shape.emplace().begin());
            if (const auto* chargen = Chargen(); chargen && chargen->targetActor && body::morphs::CanMorph(*chargen->targetActor)) {
                const auto own = body::OwnMorphs(body::morphs::ValuesOf(*chargen->targetActor));
                preset.morphValues.emplace(own.begin(), own.end());
            }
            if (body::CanOverlay()) {
                preset.overlays = body::OverlaysOf(npc);
                for (auto& overlay : *preset.overlays) overlay.uid = 0;
            }
            return preset;
        }

        void SyncParts();

        bool ApplyLook(RE::IMenu& menu, Preset preset) {
            auto* chargen = Chargen();
            auto* npc = chargen ? chargen->targetNPC : nullptr;
            // Nothing changes for a preset that will be refused.
            if (!npc || !presets::Fits(*npc, preset)) return presets::Apply(menu, preset);
            bool applied = false;
            // First: the look may have the race's parts.
            if (preset.origin && CanChooseOrigin()) ChooseOrigin(menu, *preset.origin);
            const auto origin = body::OriginOf(*npc);
            const bool ownTone = origin.empty() || preset.origin == origin;
            const auto tone = TintOf(action::kSkinTone, 0);
            SyncParts();
            body::Refit(*npc, preset);
            const auto* fixed = FixedLook();
            if (preset.skin) {
                body::SetSkin(*npc, *preset.skin);
                SyncParts();  // the look may have the skin's eyes
                applied = presets::Apply(menu, preset, !fixed);
            } else {
                KeepSkin([&] { applied = presets::Apply(menu, preset, !fixed); });
            }
            auto sliders = body::SlidersOf(*npc);
            std::ranges::copy(preset.bodyMorphs, sliders.begin());
            if (preset.shape) std::ranges::copy(*preset.shape, sliders.begin() + body::kRegions);
            if (applied) ShapeBody(menu, sliders);
            if (applied && preset.morphValues && chargen->targetActor && body::morphs::CanMorph(*chargen->targetActor)) {
                auto values = body::morphs::ValuesOf(*chargen->targetActor);
                body::SetOwnMorphs(values, {preset.morphValues->begin(), preset.morphValues->end()});
                MorphBody(menu, std::move(values));
            }
            if (applied && preset.overlays && body::CanOverlay()) PutOverlaysOn(menu, *preset.overlays);
            if (const auto head = body::HeadOf(*npc); applied && fixed && head >= 0)
                WriteTint(action::kSkinTone, 0, fixed->heads[static_cast<std::size_t>(head)].tone, {});
            else if (applied && !ownTone) WriteTint(action::kSkinTone, 0, tone, {});
            return applied;
        }

        void CommitCharacterPreset(RE::IMenu& menu, int index) {
            if (FixedLook()) return ChooseHead(menu, index);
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

        // Refused while the idle of another edit or of a switch of person still plays.
        void StartBodyEdit(RE::IMenu& menu) {
            g_startBodyAt.reset();
            const auto started = Call(menu, "StartBodyEdit");
            if (started.IsBoolean() && !started.GetBoolean()) g_startBodyAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
        }

        void SetTab(RE::IMenu& menu, Tab tab) {
            if (tab == g_tab) return;
            if (g_tab == Tab::Body) body::Dress();
            if (g_tab == Tab::Body && HasBodyEdit()) {
                Call(menu, "CreateSavePoint", std::uint32_t{kWeight});
                const auto ended = Call(menu, "EndBodyEdit");
                const bool started = !std::exchange(g_startBodyAt, std::nullopt);
                g_endBodyPending = started && ended.IsBoolean() && !ended.GetBoolean();
            }
            g_tab = tab;
            if (tab == Tab::Body && HasBodyEdit()) {
                // Still in the body edit the engine refused to end: starting another would replay the camera idle.
                if (!std::exchange(g_endBodyPending, false)) StartBodyEdit(menu);
                Call(menu, "CreateUndoPoint", std::uint32_t{kWeight});
            }
            if (tab == Tab::Face) Call(menu, "ClearPickData");
        }

        // BGSColorForm::color holds R, G, B bytes: IM_COL32 order once alpha is set. A remapping index (FO4's own hair colours)
        // looks up the hair gradient texture and has no colour of its own.
        std::uint32_t Swatch(const RE::BGSColorForm* form) {
            if (!form || (form->flags & std::to_underlying(RE::BGSColorForm::Flags::kRemappingIndex))) return 0;
            return (form->color & 0x00FFFFFF) | 0xFF000000;
        }

        const RE::BGSCharacterTint::Template::Palette* PaletteOf(int group, int index) {
            const auto* chargen = Chargen();
            if (!chargen) return nullptr;
            if (group == action::kSkinTone) return chargen->skinToneCustomizationPalette;
            const auto g = static_cast<std::uint32_t>(group), i = static_cast<std::uint32_t>(index);
            if (g >= chargen->faceExtraEntries.size() || !chargen->faceExtraEntries[g] || i >= chargen->faceExtraEntries[g]->size()) return nullptr;
            const auto* entry = (*chargen->faceExtraEntries[g])[i];
            return entry && RE::BGSCharacterTint::GetEntryType(entry->slot) == std::to_underlying(RE::BGSCharacterTint::EntryType::kPalette)
                       ? static_cast<const RE::BGSCharacterTint::Template::Palette*>(entry)
                       : nullptr;
        }

        RE::PlayerCharacter* EditedPlayer(const RE::BGSChargenUtils& chargen) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->GetNPC() == chargen.targetNPC ? player : nullptr;
        }

        RE::BGSCharacterTint::PaletteEntry* TintEntry(RE::BGSCharacterTint::Entries* entries, std::uint16_t id) {
            auto* entry = entries ? entries->GetEntryByID(static_cast<std::int16_t>(id)) : nullptr;
            return entry && entry->GetType() == RE::BGSCharacterTint::EntryType::kPalette ? static_cast<RE::BGSCharacterTint::PaletteEntry*>(entry) : nullptr;
        }

        RE::BGSCharacterTint::PaletteEntry* ShownTint(std::uint16_t id) {
            const auto* chargen = Chargen();
            if (!chargen || !chargen->targetNPC) return nullptr;
            const auto* player = EditedPlayer(*chargen);
            return TintEntry(player ? player->tintingData : chargen->targetNPC->tintingData, id);
        }

        std::uint32_t TintOf(int group, int index) {
            const auto* palette = PaletteOf(group, index);
            if (!palette) return 0;
            if (const auto* entry = ShownTint(palette->uniqueID)) return entry->tintingColor & 0xFFFFFF;
            const auto* form = palette->defaultIndex < palette->colorValues.size() ? palette->colorValues[palette->defaultIndex].color : nullptr;
            return Swatch(form) & 0xFFFFFF;
        }

        void WriteTint(int group, int index, std::uint32_t color, std::optional<float> value) {
            auto* chargen = Chargen();
            const auto* palette = PaletteOf(group, index);
            if (!chargen || !chargen->targetNPC || !palette) return;
            body::WriteTint(*chargen->targetNPC, palette->uniqueID, color, value, group == action::kSkinTone);
            chargen->needsCustomizationUpdate = true;
        }

        // No region in: ChangeColor then edits the skin tone, never the eyes.
        void ChooseTone(RE::IMenu& menu, int index) {
            if (g_tones.empty()) CallForRegion(menu, kNoRegion, "ChangeColor", static_cast<std::uint32_t>(index));
            else if (index >= 0 && index < static_cast<int>(g_tones.size())) WriteTint(action::kSkinTone, 0, g_tones[static_cast<std::size_t>(index)], {});
        }

        void SetCustomColor(RE::IMenu& menu, const action::SetCustomColor& a) {
            if (std::exchange(g_coloring, std::pair{a.group, a.index}) != std::pair{a.group, a.index})
                Call(menu, "CreateUndoPoint", std::uint32_t{kExtras});
            WriteTint(a.group, a.index, a.color & 0xFFFFFF, {});
            MarkDirty(menu);
        }

        void SetExtra(RE::IMenu& menu, int group, int index, float intensity) {
            const auto* palette = PaletteOf(group, index);
            const auto* entry = palette ? ShownTint(palette->uniqueID) : nullptr;
            std::optional<std::uint32_t> custom;
            if (entry && std::ranges::none_of(palette->colorValues, [&](const auto& value) { return value.color && value.color->color == entry->tintingColor; }))
                custom = entry->tintingColor;
            Edit(menu, kExtras, kNoRegion, kGeneral, [&] {
                Call(menu, "SetDetailIntensity", static_cast<std::uint32_t>(group), static_cast<std::uint32_t>(index), static_cast<double>(intensity));
                // SetFaceExtraIntensity gives an extra whose colour is not in its palette the default colour.
                if (custom && intensity > 0.0F) WriteTint(group, index, *custom, intensity);
            });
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
            if (roll.skinTone) ChooseTone(menu, *roll.skinTone);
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
            body::Dress();
            // V111: the codeobj's ChangeSex swaps the edited actor between the player and the spouse.
            if (Global<RE::Actor*>(ids::LooksMenu::Target2)) {
                const auto* before = Chargen();
                const bool body = g_tab == Tab::Body && HasBodyEdit();
                if (body) Call(menu, "CreateSavePoint", std::uint32_t{kWeight});
                // The tint stays on the head it was put on.
                Call(menu, "ClearBoneRegionTint");
                Global<std::uint32_t>(ids::LooksMenu::PickFaceType) = 0;
                g_hoverFrames = 0;
                g_tinted = kUnset;
                Call(menu, "ChangeSex");
                if (Chargen() != before) {
                    // The one switched to walks up to the mirror.
                    g_endBodyPending = false;
                    if (body) {
                        g_startBodyAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
                        Call(menu, "CreateUndoPoint", std::uint32_t{kWeight});
                    }
                }
            } else {
                auto* chargen = Chargen();
                if (!chargen || !chargen->targetNPC) return;
                const bool female = chargen->targetNPC->GetSex() == RE::SEX::kFemale;
                const auto& npc = *chargen->targetNPC;
                const auto origin = OriginOf(npc);
                const auto* look = FixedLook() ? nullptr : body::OriginLook(npc);
                const auto tone = look ? std::ranges::find(look->tones, TintOf(action::kSkinTone, 0)) - look->tones.begin() : 0;
                if (!origin.empty()) WearOrigin("");
                bool changed = false;
                KeepSkin([&] { changed = fusionframework::alternatestart::ChangeLooksMenuSex(menu, female ? 0 : 1); });
                if (!origin.empty()) WearOrigin(origin);
                if (const auto* now = body::OriginLook(npc); look && now && tone < std::min(std::ssize(look->tones), std::ssize(now->tones)))
                    WriteTint(action::kSkinTone, 0, now->tones[static_cast<std::size_t>(tone)], {});
                if (!changed) return;
                g_sexChanged = true;
                if (HasOrigins()) fusionframework::origins::Refresh();
                menu.menuObj.SetMember("isFemale", Value(!female));
                menu.menuObj.SetMember("currentActor", Value(std::uint32_t{0}));
            }
            g_selected = kNoRegion;
            g_stale = true;
        }

        void Cancel(RE::IMenu& menu) {
            if (HasOrigins() && fusionframework::origins::Current() != g_originBefore) fusionframework::origins::Set(g_originBefore);
            auto before = g_bodyBefore;
            // The game puts back the face of the last change of sex, without the race and the skin: they go on that one.
            if (const auto* chargen = Chargen(); g_sexChanged && chargen && chargen->targetNPC) {
                auto& record = before[chargen->targetNPC->GetFormID()];
                g_skinAfter = std::exchange(record.skin, {});
                record.face = {};
                record.origin = {};
            }
            body::morphs::Restore(g_morphsBefore);
            g_morphPending = false;
            body::Restore(before);  // before the destructor copies the cached face back
            *(reinterpret_cast<bool*>(&menu) + kChangesCanceled) = true;
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(kMenu, RE::UI_MESSAGE_TYPE::kHide);
        }

        bool Chooses(const Action& action, Feature feature) {
            const auto* choose = std::get_if<action::Choose>(&action);
            return choose && choose->feature == feature;
        }
        bool IsSkin(const Action& action) { return Chooses(action, Feature::Skin); }
        bool IsOverlay(const Action& action) {
            return std::holds_alternative<action::ToggleOverlay>(action) || std::holds_alternative<action::SetOverlay>(action) || std::holds_alternative<action::ResetOverlay>(action) ||
                   std::holds_alternative<action::OrderOverlay>(action);
        }

        void ApplyAction(RE::IMenu& menu, const Action& action) {
            const auto u = [](int value) { return static_cast<std::uint32_t>(value); };
            if (!std::holds_alternative<action::SetCustomColor>(action) && !std::holds_alternative<action::Hover>(action) &&
                !std::holds_alternative<action::Turn>(action))
                g_coloring.reset();
            if (!std::holds_alternative<action::Hover>(action) && !std::holds_alternative<action::Turn>(action) && !std::holds_alternative<action::SetTab>(action) &&
                !std::holds_alternative<action::SelectRegion>(action) && !std::holds_alternative<action::ToggleClothes>(action) &&
                !std::holds_alternative<action::Undo>(action))
            {
                if (!IsSkin(action)) g_skinUndo.reset();
                if (!IsOverlay(action)) g_overlayUndo.reset();
                if (!Chooses(action, Feature::Origin)) g_originUndo.reset();
                if (!std::holds_alternative<action::SetShape>(action)) g_shapeUndo.reset(), g_shaping.reset();
                if (!std::holds_alternative<action::SetMorph>(action)) g_morphUndo.reset(), g_morphing.reset();
            }
            std::visit(
                [&]<class T>(const T& a) {
                    if constexpr (std::is_same_v<T, action::SetTab>) {
                        SetTab(menu, a.tab);
                    } else if constexpr (std::is_same_v<T, action::SelectCharacterPreset>) {
                        if (FixedLook()) g_originUndo = OriginNow();
                        KeepSkin([&] { CommitCharacterPreset(menu, a.index); });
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
                        // The extras' undo point keeps every tint's colour; kColor's keeps a palette index, which a custom colour
                        // has not.
                        case Feature::SkinTone: Edit(menu, kExtras, kNoRegion, kGeneral, [&] { ChooseTone(menu, a.index); }); break;
                        case Feature::Morphs: {
                            if (g_selected == kNoRegion) break;
                            const auto* region = FindRegion(g_selected);
                            Edit(menu, kMorphs, g_selected, region ? region->banterFlavor : kGeneral,
                                 [&] { Call(menu, "ChangePreset", g_selected, u(a.index)); });
                            break;
                        }
                        case Feature::Extras: break;  // extras go through SetExtra
                        case Feature::Skin:
                            if (auto* chargen = Chargen(); chargen && chargen->targetNPC && a.index >= 0 && a.index < static_cast<int>(g_skinIds.size())) {
                                g_skinUndo = body::SkinOf(*chargen->targetNPC);
                                ChooseSkin(menu, g_skinIds[static_cast<std::size_t>(a.index)]);
                            }
                            break;
                        case Feature::Origin:
                            if (CanChooseOrigin() && a.index >= 0 && a.index < static_cast<int>(g_origins.size())) {
                                g_originUndo = OriginNow();
                                ChooseOrigin(menu, g_origins[static_cast<std::size_t>(a.index)].key);
                            }
                            break;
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
                            SetExtra(menu, a.group, a.index, std::clamp(a.intensity, 0.0F, 1.0F));
                        }
                    } else if constexpr (std::is_same_v<T, action::SetExtraColor>) {
                        Edit(menu, kExtras, kNoRegion, kGeneral, [&] { Call(menu, "SetDetailColor", u(a.group), u(a.index), a.color); });
                    } else if constexpr (std::is_same_v<T, action::SetCustomColor>) {
                        SetCustomColor(menu, a);
                    } else if constexpr (std::is_same_v<T, action::ClearExtras>) {
                        Edit(menu, kExtras, kNoRegion, kGeneral, [&] { Call(menu, "ClearDetails"); });
                    } else if constexpr (std::is_same_v<T, action::Hover>) {
                        if (FixedLook()) return;  // the engine would look for the human face's regions on it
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
                    } else if constexpr (std::is_same_v<T, action::SetShape> || std::is_same_v<T, action::ResetShape>) {
                        const auto* chargen = Chargen();
                        if (!chargen || !chargen->targetNPC) return;
                        const auto before = body::SlidersOf(*chargen->targetNPC);
                        body::Sliders sliders{};
                        if constexpr (std::is_same_v<T, action::SetShape>) {
                            if (a.slider >= body::kSliders) return;
                            if (std::exchange(g_shaping, a.slider) != a.slider) g_shapeUndo = before;
                            sliders = before;
                            sliders[a.slider] = body::ClampSlider(a.slider, a.value);
                        } else {
                            g_shapeUndo = before;
                        }
                        ShapeBody(menu, sliders);
                    } else if constexpr (std::is_same_v<T, action::SetMorph> || std::is_same_v<T, action::ResetMorphs>) {
                        const auto* chargen = Chargen();
                        if (!chargen || !chargen->targetActor) return;
                        const auto before = body::morphs::ValuesOf(*chargen->targetActor);
                        auto values = before;
                        if constexpr (std::is_same_v<T, action::SetMorph>) {
                            if (a.index < 0 || a.index >= static_cast<int>(g_morphNames.size())) return;
                            if (std::exchange(g_morphing, a.index) != a.index) g_morphUndo = before;
                            body::SetMorph(values, g_morphNames[static_cast<std::size_t>(a.index)], "", a.value);
                        } else {
                            g_morphUndo = before;
                            for (const auto& [name, value] : body::OwnMorphs(before))
                                if (a.group < 0 || static_cast<int>(body::GroupOf(name)) == a.group) body::SetMorph(values, name, "", 0);
                        }
                        MorphBody(menu, std::move(values));
                        g_stale = true;
                    } else if constexpr (std::is_same_v<T, action::ToggleClothes>) {
                        auto* chargen = Chargen();
                        if (body::Undressed()) body::Dress();
                        else if (g_tab == Tab::Body && chargen && chargen->targetActor) body::Undress(*chargen->targetActor);
                    } else if constexpr (std::is_same_v<T, action::ToggleOverlay>) {
                        auto* chargen = Chargen();
                        if (!chargen || !chargen->targetNPC || a.index < 0 || a.index >= static_cast<int>(g_overlayIds.size())) return;
                        g_overlayTuned.clear();
                        g_overlayUndo = body::OverlaysOf(*chargen->targetNPC);
                        PutOverlaysOn(menu, body::Toggled(*g_overlayUndo, g_overlayIds[static_cast<std::size_t>(a.index)]));
                    } else if constexpr (std::is_same_v<T, action::SetOverlay>) {
                        TuneOverlay(menu, a.placed.id, [&](auto& overlay) { overlay = body::Retuned(overlay, a.was, a.placed); });
                    } else if constexpr (std::is_same_v<T, action::ResetOverlay>) {
                        g_overlayTuned.clear();
                        TuneOverlay(menu, a.id, [](auto& overlay) { overlay.tint = {}, overlay.offset = {}, overlay.scale = {1, 1}; });
                        g_overlayTuned.clear();
                    } else if constexpr (std::is_same_v<T, action::OrderOverlay>) {
                        auto* chargen = Chargen();
                        if (!chargen || !chargen->targetNPC) return;
                        const auto before = body::OverlaysOf(*chargen->targetNPC);
                        auto after = body::Reordered(before, a.id, a.step);
                        if (after == body::ByPriority(before)) return;
                        g_overlayTuned.clear();
                        g_overlayUndo = before;
                        PutOverlaysOn(menu, std::move(after));
                    } else if constexpr (std::is_same_v<T, action::CommitName>) {
                        if (g_wantsName) CommitName(a.name);
                    } else if constexpr (std::is_same_v<T, action::ChangeSex>) {
                        ChangeSex(menu);
                    } else if constexpr (std::is_same_v<T, action::Randomize>) {
                        auto lists = g_lists;
                        // The skin comes off for the roll, and its eyes with it.
                        lists.eyes.entries.resize(lists.eyes.entries.size() - std::min(lists.eyes.entries.size(), g_skinEyes.size()));
                        const auto roll = looks::Randomize(a.parts, lists, g_rng, a.wild);
                        KeepSkin([&] { ApplyRoll(menu, roll); });
                    } else if constexpr (std::is_same_v<T, action::SavePreset>) {
                        auto* chargen = Chargen();
                        if (!chargen || !chargen->targetNPC) return;
                        if (!presets::Save(a.name, CaptureLook(*chargen->targetNPC))) spdlog::warn("looks menu: preset '{}' not saved", a.name);
                        g_savedPresets = presets::List(presets::kFolder);
                    } else if constexpr (std::is_same_v<T, action::LoadPreset>) {
                        const auto preset = presets::Load(a.preset);
                        if (!preset || !ApplyLook(menu, *preset)) spdlog::warn("looks menu: preset '{}' not applied", a.preset.name);
                        MarkDirty(menu);
                        RefreshRegions(menu);
                    } else if constexpr (std::is_same_v<T, action::DeletePreset>) {
                        if (!presets::Delete(a.preset)) spdlog::warn("looks menu: preset '{}' not deleted", a.preset.name);
                        g_savedPresets = presets::List(presets::kFolder);
                    } else if constexpr (std::is_same_v<T, action::Undo>) {
                        if (const auto origin = std::exchange(g_originUndo, std::nullopt)) {
                            UndoOrigin(menu, *origin);
                            return;
                        }
                        if (const auto skin = std::exchange(g_skinUndo, std::nullopt)) {
                            ChooseSkin(menu, *skin);
                            return;
                        }
                        g_overlayTuned.clear();
                        if (auto overlays = std::exchange(g_overlayUndo, std::nullopt)) {
                            PutOverlaysOn(menu, std::move(*overlays));
                            return;
                        }
                        g_morphing.reset();
                        if (auto morphs = std::exchange(g_morphUndo, std::nullopt)) {
                            MorphBody(menu, std::move(*morphs));
                            g_stale = true;
                            return;
                        }
                        g_shaping.reset();
                        if (const auto sliders = std::exchange(g_shapeUndo, std::nullopt)) {
                            ShapeBody(menu, *sliders);
                            return;
                        }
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

        RE::ThirdPersonState* AnimatedCamera(RE::PlayerCamera& camera) {
            return static_cast<RE::ThirdPersonState*>(camera.cameraStates[RE::CameraStates::kAnimated].get());
        }

        void SetCameraPose(RE::NiAVObject& bone, const framing::Pose& pose) {
            for (std::size_t row = 0; row < 3; ++row) bone.local.rotate[row] = {pose.rotate[row][0], pose.rotate[row][1], pose.rotate[row][2], 0.0F};
            bone.local.translate = {pose.translate[0], pose.translate[1], pose.translate[2]};
        }

        std::optional<framing::Pose> CameraPose(RE::PlayerCharacter& player) {
            if (g_tab == Tab::Body) return framing::BodyPose();
            const auto* root = player.Get3D(false);
            const auto* head = root ? const_cast<RE::NiAVObject*>(root)->GetObjectByName("HEAD") : nullptr;
            if (!head) return std::nullopt;
            const auto offset = head->world.translate - root->world.translate;
            std::array<float, 3> local{};
            for (std::size_t axis = 0; axis < 3; ++axis) {
                const auto& row = root->world.rotate[axis];
                local[axis] = offset.x * row.x + offset.y * row.y + offset.z * row.z;
            }
            return framing::FacePose(local);
        }

        // The script that opens the menu on a standing player (Vault 111's elevator) plays a camera idle and never
        // checks that it took: PlayerCamera::StartAnimatedMode ignores it during a camera transition, which leaves the
        // third-person camera wherever it was. An idle that starts later replaces the bone and drives the camera again.
        void FrameCharacter() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* animated = camera ? AnimatedCamera(*camera) : nullptr;
            if (!player || !animated || !camera->currentState) return;
            if (g_cameraBone && animated->animatedBone != g_cameraBone) g_cameraBone.reset();
            if (g_cameraBone) {
                if ((g_cameraTab == Tab::Body) == (g_tab == Tab::Body)) return;
                g_cameraTab = g_tab;
                if (const auto pose = CameraPose(*player)) SetCameraPose(*g_cameraBone, *pose);
                return;
            }
            const framing::Scene scene{.editsPlayer = Global<RE::Actor*>(ids::LooksMenu::Target1) == player,
                                       .seated = player->DoGetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal,
                                       .thirdPerson = camera->currentState->id == RE::CameraStates::k3rdPerson};
            g_unframed = framing::SettledFrames(scene, g_unframed);
            if (g_unframed < framing::kSettleFrames) return;
            g_unframed = 0;
            const auto pose = CameraPose(*player);
            if (!pose) return;
            g_cameraBone.reset(new RE::NiNode(0));
            g_cameraTab = g_tab;
            SetCameraPose(*g_cameraBone, *pose);
            animated->animatedBone = g_cameraBone;
            animated->animationBlend = animated->animationBlendDirection = 1.0F;
            camera->PushState(RE::CameraStates::kAnimated);
            const auto* process = player->currentProcess;
            const auto* idle = process && process->middleHigh ? process->middleHigh->currentIdle : nullptr;
            spdlog::info("looks menu: no camera from the game, framing the character (idle {:08X}, weapon drawn {}, sneaking {})",
                         idle ? idle->GetFormID() : 0, player->GetWeaponMagicDrawn(), player->IsSneaking());
        }

        void ReleaseCamera() {
            const auto bone = std::exchange(g_cameraBone, nullptr);
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* animated = camera ? AnimatedCamera(*camera) : nullptr;
            if (!bone || !animated || animated->animatedBone != bone) return;
            if (camera->currentState.get() == animated) camera->SetState(camera->PopState());
            else animated->animatedBone.reset();
        }

        // Actions that rebuild the face wholesale wait until FaceGen is idle, one per frame, so the next sees `loading`.
        bool Heavy(const Action& action) {
            return std::holds_alternative<action::SelectCharacterPreset>(action) || std::holds_alternative<action::Randomize>(action) ||
                   std::holds_alternative<action::LoadPreset>(action) || std::holds_alternative<action::ChangeSex>(action) ||
                   std::holds_alternative<action::Cancel>(action) || IsSkin(action) || Chooses(action, Feature::Origin) ||
                   std::holds_alternative<action::ToggleOverlay>(action) || std::holds_alternative<action::OrderOverlay>(action) ||
                   (std::holds_alternative<action::Undo>(action) && (g_skinUndo || g_originUndo || g_overlayUndo));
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
            if (FixedLook()) {
                g_hoverFrames = 0;
                g_tinted = kUnset;
                type = 0;
                return;
            }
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
                                             .palette = Palette(g, i, count),
                                             .tint = TintOf(static_cast<int>(g), static_cast<int>(i))});
                }
                groups.push_back(std::move(group));
            }
            return groups;
        }

        void ReadMorphs() {
            g_lists.morphs.clear();
            g_morphNames.clear();
            const auto* chargen = Chargen();
            if (!chargen || !chargen->targetNPC || !chargen->targetActor || !body::morphs::CanMorph(*chargen->targetActor)) return;
            const auto values = body::morphs::ValuesOf(*chargen->targetActor);
            for (const auto* slider : body::morphs::Sliders().For(chargen->targetNPC->IsFemale())) {
                auto name = body::Name(slider->name);
                if (name.starts_with('$')) name.erase(0, 1);  // no translation: the key is close to a name
                g_lists.morphs.push_back({std::move(name), static_cast<int>(body::GroupOf(slider->morph)), slider->low, slider->high, slider->step, body::MorphOf(values, slider->morph, "")});
                g_morphNames.push_back(slider->morph);
            }
        }

        // The race's parts and the worn skin's eyes join chargen's own lists, which the engine's setters and undo index.
        void SyncParts() {
            auto* chargen = Chargen();
            if (!chargen || !chargen->targetNPC) return;
            g_skinEyes.clear();
            for (int type = 0; type < static_cast<int>(std::size(chargen->headParts)); ++type) {
                auto& list = chargen->headParts[type];
                const std::vector<RE::BGSHeadPart*> now(list.begin(), list.end());
                auto& known = g_partLists[{chargen, type}];
                if (now != known.shown) known.own = now;
                known.shown = body::OriginParts(*chargen->targetNPC, type, known.own);
                if (type == std::to_underlying(HeadPart::Eyes))
                    for (auto& eye : body::EyeChoices(*chargen->targetNPC)) {
                        if (std::ranges::find(known.shown, eye.part) != known.shown.end()) continue;
                        known.shown.push_back(eye.part);
                        g_skinEyes.push_back(std::move(eye));
                    }
                if (known.shown == now) continue;
                list.clear();
                for (auto* part : known.shown) list.push_back(part);
            }
        }

        void ReadTones() {
            const auto* chargen = Chargen();
            const auto* look = chargen && chargen->targetNPC ? body::OriginLook(*chargen->targetNPC) : nullptr;
            g_tones = look ? look->tones : std::vector<std::uint32_t>{};
            if (g_tones.empty() || g_lists.skinTone.entries.empty()) return;
            g_lists.skinTone = {};
            const auto now = TintOf(action::kSkinTone, 0);
            for (const auto tone : g_tones) {
                const auto index = static_cast<int>(g_lists.skinTone.entries.size());
                if (tone == now) g_lists.skinTone.selected = index;
                g_lists.skinTone.entries.push_back({std::to_string(index + 1), tone == now, tone | 0xFF000000});
            }
        }

        void NameEyes(Choices& eyes) {
            if (eyes.entries.size() < g_skinEyes.size()) return;
            auto entry = eyes.entries.end() - static_cast<std::ptrdiff_t>(g_skinEyes.size());
            for (const auto& eye : g_skinEyes) {
                if (!eye.name.empty()) entry->text = eye.name;
                ++entry;
            }
        }

        void ReadLists(RE::IMenu& menu) {
            const auto feature = [](Feature f) { return static_cast<std::uint32_t>(std::to_underlying(f)); };
            SyncParts();
            g_lists.hair = Features(menu, feature(Feature::Hair));
            g_lists.hairColor = Features(menu, feature(Feature::HairColor));
            g_lists.beard = Features(menu, feature(Feature::Beard));
            g_lists.eyes = Features(menu, feature(Feature::Eyes));
            NameEyes(g_lists.eyes);
            g_lists.skinTone = Features(menu, feature(Feature::SkinTone));
            Swatches(g_lists.hairColor, g_lists.skinTone);
            ReadTones();
            g_lists.skin = {};
            g_skinIds.clear();
            g_lists.overlays.clear();
            g_overlayIds.clear();
            ReadMorphs();
            if (const auto* chargen = Chargen(); chargen && chargen->targetNPC) {
                const auto worn = body::SkinOf(*chargen->targetNPC);
                for (auto& choice : body::SkinChoices(*chargen->targetNPC)) {
                    if (g_skinIds.empty()) g_skinIds.emplace_back(), g_lists.skin.entries.push_back({Text("$None"), worn.empty()});
                    g_lists.skin.entries.push_back({std::move(choice.name), choice.id == worn});
                    g_skinIds.push_back(std::move(choice.id));
                }
                for (auto& choice : body::OverlayChoices(*chargen->targetNPC)) {
                    g_lists.overlays.push_back(std::move(choice.entry));
                    g_overlayIds.push_back(std::move(choice.id));
                }
            }
            g_lists.origin = {};
            if (const auto* chargen = Chargen(); CanChooseOrigin()) {
                const auto* race = chargen->targetNPC->GetFormRace();
                const auto human = race ? std::string(RE::TESFullName::GetFullName(*race)) : std::string{};
                g_origins.front().name = human.empty() ? Text("$None") : human;
                g_lists.origin = origins::List(g_origins, fusionframework::origins::Current());
            }
            g_lists.skinTint = TintOf(action::kSkinTone, 0);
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
            const auto* fixed = FixedLook();
            g_lists.fixedHead = fixed != nullptr;
            if (fixed) {
                g_selected = kNoRegion;
                g_lists.eyes = g_lists.skinTone = {};
                g_lists.extras.clear();
                g_lists.regions.clear();
                g_lists.regionPresets = {};
                g_lists.characterPresets.clear();
                for (std::size_t head = 1; head <= fixed->heads.size(); ++head) g_lists.characterPresets.push_back(std::to_string(head));
                g_lists.characterPreset = body::HeadOf(*Chargen()->targetNPC);
                if (g_tab == Tab::Face || g_tab == Tab::Extras) SetTab(menu, Tab::Presets);
            }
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
            view.looksMenuPresets = g_looksMenuPresets;
            view.hoveredRegion = g_hoverFrames > 0 ? Looks(menu).currentRegionID : kNoRegion;
            view.selectedRegion = g_selected;
            view.sculpting = g_sculpting;
            view.wantsName = g_wantsName;
            view.loading = loading;
            view.enableControls = Flag(menuObj, "enableControls", true);
            view.dirty = Flag(menuObj, "dirty");
            if (const auto* devices = RE::BSInputDeviceManager::GetSingleton()) {
                // By id, as LooksMenu::ShouldHandleEvent asks it: an input swapper mod redirects the engine's function.
                using Fn = bool (*)(const RE::BSInputDeviceManager*);
                static REL::Relocation<Fn> usingGamepad{RE::ID::BSInputDeviceManager::QUsingGamepad};
                view.gamepadConnected = usingGamepad(devices);
            }
            if (auto* chargen = Chargen(); chargen && chargen->targetNPC) {
                auto* npc = chargen->targetNPC;
                view.female = npc->GetSex() == RE::SEX::kFemale;
                if (const auto* race = npc->GetFormRace()) view.race = origins::NameOf(g_origins, OriginOf(*npc), RE::TESFullName::GetFullName(*race));
                using Fn = bool (*)(RE::NiPoint2*, const RE::NiPoint3*);
                REL::Relocation<Fn> convert{ids::ChargenUtils::ConvertWeightToTriangleCoord};
                RE::NiPoint2 point;
                convert(&point, &npc->morphWeight);
                view.weight = {point.x, point.y};
                view.undressed = body::Undressed();
                if (chargen->targetActor && body::CanShape(*chargen->targetActor)) view.shape = body::SlidersOf(*npc);
                view.canUndress = chargen->targetActor && body::CanUndress(*chargen->targetActor);
            }
            if (const auto* player = RE::PlayerCharacter::GetSingleton(); player && player->GetNPC())
                view.name = RE::TESFullName::GetFullName(*player->GetNPC());
            return view;
        }

        // A newer pick from the same list replaces one still waiting at the queue's tail (only the tail: a Morphs pick
        // belongs to the region selected before it).
        bool Supersedes(const Action& next, const Action& queued) {
            if (std::holds_alternative<action::SelectCharacterPreset>(next)) return std::holds_alternative<action::SelectCharacterPreset>(queued);
            if (const auto* shape = std::get_if<action::SetShape>(&next)) {
                const auto* waiting = std::get_if<action::SetShape>(&queued);
                return waiting && waiting->slider == shape->slider;
            }
            if (const auto* morph = std::get_if<action::SetMorph>(&next)) {
                const auto* waiting = std::get_if<action::SetMorph>(&queued);
                return waiting && waiting->index == morph->index;
            }
            if (const auto* overlay = std::get_if<action::SetOverlay>(&next)) {
                const auto* waiting = std::get_if<action::SetOverlay>(&queued);
                return waiting && waiting->placed.id == overlay->placed.id && body::Retuned(waiting->placed, overlay->was, overlay->placed) == overlay->placed;
            }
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
                g_weightOpen = page_.weightOpen;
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
            ReleaseCamera();
            body::Dress();
            g_unframed = 0;
            g_menu = nullptr;
            g_skip = false;
            g_opener = {};
            g_tab = Tab::Presets;
            g_selected = kNoRegion;
            g_tinted = g_seenLast = g_seenType = kUnset;
            g_hoverFrames = 0;
            g_sculpting = false;
            g_coloring.reset();
            g_originUndo.reset();
            g_skinUndo.reset();
            g_overlayUndo.reset();
            g_overlayTuned.clear();
            g_shapeUndo.reset();
            g_shaping.reset();
            g_morphUndo.reset();
            g_morphing.reset();
            g_morphPending = false;
            g_partLists.clear();
            g_tones.clear();
            g_weightOpen = false;
            g_endBodyPending = false;
            g_startBodyAt.reset();
            g_stale = true;
            g_wasLoading = false;
            g_frames = 0;
            g_lists = {};
        }

        // An alternate start's own character creation, which also names the character: vanilla names it on the Vault-Tec
        // clipboard, and the V111 mirror (two chargen actors) is vanilla. A start whose mod is gone is vanilla too.
        bool ConversionStart() {
            namespace start = fusionframework::alternatestart;
            return CurrentEditMode() == EditMode::Chargen && !Global<RE::Actor*>(ids::LooksMenu::Target2) &&
                   std::ranges::contains(start::Registered(), start::Selected(), &start::StartChoice::id);
        }

        bool LeftToLooksMenu() {
            const auto* chargen = Chargen();
            const choice::Scene scene{.looksMenuInstalled = body::LooksMenuInstalled(),
                                      .cbbe = body::CbbeInstalled(),
                                      .conversionStart = ConversionStart(),
                                      .convertedRace = chargen && chargen->targetNPC && body::OriginLook(*chargen->targetNPC)};
            const auto setting = settings::Effective()->GetString("LooksMenu", "sShowLooksMenu", "auto");
            const bool left = choice::UseLooksMenu(setting, scene);
            spdlog::info("looks menu: {} (sShowLooksMenu {}, LooksMenu installed {}, CBBE {}, conversion start {}, converted race {})",
                         left ? "left to LooksMenu" : "Fusion HUD's", setting, scene.looksMenuInstalled, scene.cbbe, scene.conversionStart,
                         scene.convertedRace);
            return left;
        }

        void Refresh(RE::IMenu& menu) {
            if (g_menu != &menu) {
                Reset();
                g_menu = &menu;
                g_skip = !Enabled() || !menu.menuObj.IsObject() || LeftToLooksMenu();
                if (g_skip) return;
                g_wantsName = ConversionStart();
                g_bodyBefore = body::All();
                g_morphsBefore = body::morphs::All();
                g_skinAfter.reset();
                g_sexChanged = false;
                ReadOrigins();
                g_savedPresets = presets::List(presets::kFolder);
                g_looksMenuPresets = presets::List(presets::kLooksMenuFolder);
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
            if (g_startBodyAt && std::chrono::steady_clock::now() >= *g_startBodyAt) StartBodyEdit(menu);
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
            ShowMorphs();
            FrameCharacter();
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

        // In its body mode, which turns the character on the right stick, the stock menu moves the weight on the left one.
        void Thumbstick(RE::BSInputEventUser* user, const RE::ThumbstickEvent* event) {
            constexpr std::int32_t kLeftStick = 11;
            if (g_menu && !g_skip && g_tab == Tab::Body && event->idCode == kLeftStick && !g_weightOpen) return;
            g_thumbstick(user, event);
        }

        // Finishing in Vault 111 as the woman, the destructor gives the man's face to his spouse and hers to the player. The
        // rest of her body follows, and his skin comes off before his face is copied.
        void* Destroy(RE::IMenu* menu, std::uint32_t flags) {
            // The player's sex, and so their race's height, may be another now.
            const auto destroy = [&] {
                auto* result = g_destroy(menu, flags);
                if (HasOrigins()) fusionframework::origins::Refresh();
                return result;
            };
            const auto* chargens = RE::BGSChargenUtils::GetInstances();
            auto *his = chargens[0], *hers = chargens[1];
            auto* swap = Global<RE::TESObjectREFR*>(ids::LooksMenu::SwapTarget);
            const bool canceled = *(reinterpret_cast<bool*>(menu) + kChangesCanceled);
            if (const auto skin = std::exchange(g_skinAfter, std::nullopt); skin && canceled && his && his->targetNPC) {
                auto& npc = *his->targetNPC;
                const auto origin = OriginOf(npc);
                const auto tone = ToneNow(*his);
                auto* result = destroy();
                body::SetOrigin(npc, origin, tone);
                if (!skin->empty()) body::SetSkin(npc, *skin);
                if (!skin->empty() || !body::OriginOf(npc).empty()) body::Rebuild(npc);
                return result;
            }
            if (canceled || RE::BGSChargenUtils::GetCurrentIndex() != 1 || !swap || !swap->As<RE::Actor>() || !his || !his->targetNPC || !his->targetActor || !hers ||
                !hers->targetNPC)
                return destroy();
            auto& npc = *his->targetNPC;
            auto& actor = *his->targetActor;
            const RE::NiPointer<RE::Actor> woman(hers->targetActor);
            const auto at = body::All().find(hers->targetNPC->GetFormID());
            const auto record = at == body::All().end() ? body::Record{} : at->second;
            const bool wore = !body::SkinOf(npc).empty();
            if (wore) body::SetSkin(npc, "");
            // The race is the player's: his look comes off the face the spouse gets and goes on the one the player gets.
            const auto origin = OriginOf(npc);
            body::SetOrigin(npc, "");
            const auto tone = origin.empty() ? std::nullopt : ToneNow(*hers);
            auto* result = destroy();
            body::Adopt(npc, actor, record);
            if (woman) body::morphs::Adopt(actor, *woman);
            body::SetOrigin(npc, origin, tone);
            if (wore || !origin.empty()) body::Rebuild(npc);
            return result;
        }

        // The original first: it regenerates the head, drains the engine's queued changes and sets visible every frame.
        void AdvanceLooks(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*menu);
        }

        bool CanEditActor(RE::Actor* actor) {
            constexpr std::uint32_t kHumanRace = 0x13746, kGhoulRace = 0xEAFB6;
            if (!actor || actor == RE::PlayerCharacter::GetSingleton() || actor->IsDead(true) || !actor->race) return false;
            const auto race = actor->race->GetFormID();
            return race == kHumanRace || race == kGhoulRace;
        }

        // Remake: the whole face and body, without the new character's change of sex and naming.
        bool EditActor(RE::Actor* actor) {
            auto* ui = RE::UI::GetSingleton();
            if (!CanEditActor(actor) || !ui || ui->GetMenuOpen(kMenu)) return false;
            using Fn = void (*)(RE::TESObjectREFR*, std::uint32_t, RE::TESObjectREFR*, RE::TESObjectREFR*, RE::TESObjectREFR*);
            REL::Relocation<Fn> show{ids::LooksMenu::Show};
            show(actor, static_cast<std::uint32_t>(EditMode::Remake), nullptr, nullptr, nullptr);
            return true;
        }

        constexpr FusionHUDLooks_Api kApi{sizeof(FusionHUDLooks_Api), CanEditActor, EditActor};
    }

    void Install() {
        fusionframework::api::Publish(kFusionHUDLooksApi, &kApi);
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        body::Install();
        body::morphs::Install();
        // padPointer off: the right stick keeps turning the head through the stock handler. While open, FusionUI's
        // modal holds ControlMap text entry on, so typing a name reaches no game control.
        fusionui::Register(g_client, {.name = "FusionHUDLooksMenu", .modal = true, .pausesGame = false, .padPointer = false, .capturesCharacters = true});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::LooksMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceLooks);
        ArmAndWrite(vtable, 0x00, g_destroy, &Destroy);
        ArmAndWrite(REL::Relocation<std::uintptr_t>{RE::VTABLE::LooksMenu[1]}, 0x04, g_thumbstick, &Thumbstick);
        spdlog::info("looks menu: hooked to LooksMenu ([LooksMenu] bEnabled)");
    }
}
