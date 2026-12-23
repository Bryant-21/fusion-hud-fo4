#include "pch.h"
#include "looks/Body.h"
#include "GameIDs.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/Origins.h"
#include "fusionframework/Paths.h"
#include "fusionframework/Translations.h"
#include "looks/BodyFiles.h"
#include "looks/BodyOverlays.h"
#include "looks/FacePacks.h"

#include <RE/B/BSResourceNiBinaryStream.h>

#include <atomic>
#include <fstream>
#include <mutex>

namespace fusionhud::looks::body {
    namespace {
        // Reset3D's flags for the face: excluded, it rebuilds the body only.
        constexpr std::uint32_t kFaceFlags = 0xC;

        void Rebuild(RE::Actor& actor, std::uint32_t exclude) {
            using Fn = void (*)(RE::Actor*, bool, std::uint32_t, bool, std::uint32_t);
            REL::Relocation<Fn> reset{ids::Body::Reset3D};
            reset(&actor, false, 0, true, exclude);
        }

        using Biped = RE::BSTSmartPointer<RE::BipedAnim>;
        using AddToBiped = void (*)(const void*, RE::TESRace*, const Biped&, std::int32_t, std::uint16_t);
        AddToBiped g_addToBiped{};
        RE::ObjectRefHandle g_undressed;
        std::atomic<std::uint32_t> g_undressedBits;  // g_undressed for AddWorn: bodies are also built off the main thread
        bool g_canUndress{};

        void AddWorn(const void* armor, RE::TESRace* race, const Biped& biped, std::int32_t sex, std::uint16_t index) {
            const auto hidden = g_undressedBits.load(std::memory_order_relaxed);
            if (hidden && biped && biped->actorRef.get_handle() == hidden) return;
            g_addToBiped(armor, race, biped, sex, index);
        }

        constexpr std::uint32_t kVersion = 1;
        constexpr std::uint32_t kPowerArmorRace = 0x01D31E;
        constexpr std::uint32_t kFaceChange = 0x800, kBodyChange = 0x4000;  // TESNPC's change flags

        enum Area : std::size_t { kBody, kHands, kAreas };

        struct Worn {
            RE::TESObjectARMO* put{};  // null: the character's own meshes
            RE::TESObjectARMO* was{};
            RE::TESObjectARMO* own{};
            std::array<std::array<RE::BGSTextureSet*, 2>, kAreas> textures{};
            std::array<RE::BGSTextureSet*, 2> face{};
            std::vector<const RE::BGSHeadPart*> heads;  // the face parts of whole heads
        };
        Skins g_skins;
        bool g_canSkin{};
        Records g_records;
        std::vector<Record> g_absent;  // of characters whose plugin is not loaded: written back
        std::map<std::uint32_t, Worn> g_worn;
        bool g_looksMenu{};
        std::map<std::uint32_t, RE::TESObjectARMO*> g_ownSkins;  // what NPCs had before any save loaded; only with LooksMenu
        struct Shaped {
            std::uint32_t actor{};
            Shape shape{};
        };
        std::map<std::uint32_t, Shaped> g_shaped;
        Overlays g_overlays;
        bool g_canOverlay{};
        int g_lastUid{};
        std::map<std::uint32_t, decltype(Record::overlays)> g_overlaid;
        std::mutex g_wornMutex;  // g_worn's, g_shaped's and g_overlaid's writes, and the hooks' reads off the main thread

        using InitNakedFn = void (*)(RE::BipedAnim*, RE::TESRace*, RE::TESObjectARMO*, std::int32_t);
        InitNakedFn g_initNaked{};
        RE::BGSTextureSet* (*g_bodyTexture)(RE::TESNPC*){};

        std::optional<Worn> WornBy(const RE::TESForm* npc) {
            std::lock_guard lock(g_wornMutex);
            const auto found = npc ? g_worn.find(npc->GetFormID()) : g_worn.end();
            if (found == g_worn.end()) return std::nullopt;
            const auto& worn = found->second;
            // LooksMenu has put its own skin on since.
            if (const auto* character = g_looksMenu ? npc->As<RE::TESNPC>() : nullptr; character && character->formSkin != (worn.put ? worn.put : worn.own)) return std::nullopt;
            return worn;
        }

        // One created in play is taken to have its own.
        RE::TESObjectARMO* OwnSkin(const RE::TESNPC& npc) {
            if (npc.GetFormID() >> 24 == 0xFF) return npc.formSkin;
            const auto own = g_ownSkins.find(npc.GetFormID());
            return own == g_ownSkins.end() ? nullptr : own->second;
        }

        bool WearsLooksMenuSkin(const RE::TESNPC& npc) { return g_looksMenu && npc.formSkin && npc.formSkin != OwnSkin(npc); }

        bool Covers(const RE::TESObjectARMO& skin, RE::TESRace* race) {
            REL::Relocation<bool (*)(RE::TESObjectARMA*, RE::TESRace*)> useModel{ids::Body::UseModel};
            return std::ranges::any_of(skin.modelArray, [&](const auto& model) { return model.armorAddon && useModel(model.armorAddon, race); });
        }

        Area AreaOf(const RE::TESObjectARMA& addon) {
            constexpr std::uint32_t kTorsoSlot = 1u << 3, kHandSlots = 3u << 4;  // 33, 34 and 35
            const auto slots = addon.bipedModelData.bipedObjectSlots;
            return (slots & kHandSlots) && !(slots & kTorsoSlot) ? kHands : kBody;
        }

        RE::BGSTextureSet* TextureOf(const RE::TESObjectARMO& skin, Area area, std::size_t sex) {
            for (const auto& model : skin.modelArray)
                if (model.armorAddon && AreaOf(*model.armorAddon) == area)
                    if (auto* texture = model.armorAddon->skinTextures[sex] ? model.armorAddon->skinTextures[sex] : model.armorAddon->skinTextures[0]) return texture;
            return nullptr;
        }

        // A skin made for another race has no mesh for this one: its textures go on the race's own. That also keeps the
        // frame in power armour, whose race's skin it is. Clothes take the textures of the naked body under them.
        void InitNaked(RE::BipedAnim* biped, RE::TESRace* race, RE::TESObjectARMO* skin, std::int32_t sex) {
            const auto actor = biped ? biped->actorRef.get() : nullptr;
            const auto worn = actor ? WornBy(actor->data.objectReference) : std::nullopt;
            if (!worn || !race || !skin) return g_initNaked(biped, race, skin, sex);
            const bool powerArmor = race->formID == kPowerArmorRace;
            const RE::TESObjectARMO* textures = nullptr;
            if (skin == worn->put && race->formSkin && (powerArmor || !Covers(*skin, race))) textures = std::exchange(skin, race->formSkin);
            g_initNaked(biped, race, skin, sex);
            if (powerArmor) return;
            for (auto& object : biped->object) {
                if (!object.armorAddon || std::ranges::none_of(skin->modelArray, [&](const auto& model) { return model.armorAddon == object.armorAddon; })) continue;
                const auto area = AreaOf(*object.armorAddon);
                auto* texture = worn->textures[area][sex == 1];
                if (!texture && textures) texture = TextureOf(*textures, area, sex == 1);
                if (texture) object.skinTexture = texture;
            }
        }

        RE::BGSTextureSet* BodyTexture(RE::TESNPC* npc) {
            const auto worn = WornBy(npc);
            auto* texture = worn ? worn->textures[kBody][npc->IsFemale()] : nullptr;
            return texture ? texture : g_bodyTexture(npc);
        }

        using BoneScales = RE::BSTHashMap<RE::BSFixedString, RE::NiPoint3>;
        BoneScales* (*g_boneScales)(RE::AIProcess*, RE::Actor*, bool, RE::NiAVObject*){};
        void (*g_scaleHead)(RE::TESNPC*, RE::ObjectRefHandle*, RE::NiAVObject*, const RE::NiPoint3*){};
        void (*g_fillBones)(const RE::TESNPC*, RE::NiAVObject*, BoneScales**, const RE::NiPoint3*){};
        bool g_canShape{};

        // FillBoneScaleMap knows only the NPC.
        thread_local const RE::TESObjectREFR* t_scaled{};
        struct Scaling {
            const RE::TESObjectREFR* before;
            explicit Scaling(const RE::TESObjectREFR* actor) : before(std::exchange(t_scaled, actor)) {}
            ~Scaling() { t_scaled = before; }
        };

        BoneScales* GetBoneScales(RE::AIProcess* process, RE::Actor* actor, bool recreate, RE::NiAVObject* root) {
            const Scaling scaling(actor);
            return g_boneScales(process, actor, recreate, root);
        }

        void ScaleHead(RE::TESNPC* npc, RE::ObjectRefHandle* handle, RE::NiAVObject* root, const RE::NiPoint3* weight) {
            const auto actor = handle->get();
            const Scaling scaling(actor.get());
            g_scaleHead(npc, handle, root, weight);
        }

        std::optional<Shape> ShapeOf(const RE::TESNPC& npc, const RE::TESObjectREFR& reference) {
            const auto* actor = reference.As<RE::Actor>();
            if (!actor || !actor->race || actor->race->formID == kPowerArmorRace) return std::nullopt;
            std::lock_guard lock(g_wornMutex);
            const auto shaped = g_shaped.find(npc.GetFormID());
            return shaped == g_shaped.end() || shaped->second.actor != actor->GetFormID() ? std::nullopt : std::optional(shaped->second.shape);
        }

        void FillBones(const RE::TESNPC* npc, RE::NiAVObject* root, BoneScales** map, const RE::NiPoint3* weight) {
            const auto shape = t_scaled ? ShapeOf(*npc, *t_scaled) : std::nullopt;
            if (!shape) return g_fillBones(npc, root, map, weight);
            // The engine leaves out a bone that keeps its size, as all do at the weight triangle's centre. Weights that do not
            // add up to 1 scale every bone's length by their sum, too little to see.
            auto uneven = weight ? *weight : npc->morphWeight;
            uneven.x += 1e-4F;
            g_fillBones(npc, root, map, &uneven);
            if (!*map) return;
            for (std::size_t i = 0; i < kShapes; ++i) {
                if ((*shape)[i] == 0) continue;
                const auto girth = Girth(i, (*shape)[i]);
                for (const auto* bone : kShapeBones[i].bones) {
                    const auto at = (*map)->find(bone);
                    if (at == (*map)->end()) continue;
                    at->second.y *= girth;
                    at->second.z *= girth;
                }
            }
        }

        void (*g_loadParts)(RE::BipedAnim*){};
        void (*g_dismember)(void*, const std::byte*){};

        std::vector<ShownOverlay> OverlaysOn(const RE::BipedAnim& biped) {
            constexpr std::uint32_t kAnyLimb = 26;
            std::vector<ShownOverlay> out;
            const auto reference = biped.actorRef.get();
            const auto* base = reference ? reference->data.objectReference : nullptr;
            const auto* npc = base ? base->As<RE::TESNPC>() : nullptr;
            if (!npc) return out;
            const bool female = npc->IsFemale();
            std::vector<PlacedOverlay> placed;
            {
                std::lock_guard lock(g_wornMutex);
                for (const auto id : {npc->GetFormID(), reference->GetFormID()})
                    if (const auto at = g_overlaid.find(id); at != g_overlaid.end()) placed.append_range(at->second[female]);
            }
            if (placed.empty()) return out;
            if (const auto* actor = reference->As<RE::Actor>(); actor && actor->race && actor->race->formID == kPowerArmorRace) return out;
            REL::Relocation<bool (*)(RE::TESObjectREFR*, std::uint32_t)> dismembered{ids::Body::GetDismembered};
            if (dismembered(reference.get(), kAnyLimb)) return out;
            for (auto& overlay : ByPriority(std::move(placed)))
                if (const auto* design = g_overlays.Find(overlay.id, female)) out.push_back({std::move(overlay), design});
            return out;
        }

        void LoadParts(RE::BipedAnim* biped) {
            g_loadParts(biped);
            DrawOverlays(*biped, OverlaysOn(*biped));
        }

        // Copies would keep showing the limb.
        void Dismember(void* manager, const std::byte* data) {
            constexpr std::ptrdiff_t kModelRoot = 0x48;
            if (auto* root = *reinterpret_cast<RE::NiNode* const*>(data + kModelRoot)) HideOverlays(*root);
            g_dismember(manager, data);
        }

        void WearOverlays(std::uint32_t formID, const Record& record) {
            std::lock_guard lock(g_wornMutex);
            if (record.overlays == decltype(record.overlays){}) g_overlaid.erase(formID);
            else g_overlaid.insert_or_assign(formID, record.overlays);
        }

        template <class T>
        T* FormOf(const FormRef& ref) {
            if (!ref.plugin.empty()) return fusionframework::forms::LookupForm<T>(ref.id, EnginePlugin(ref.plugin));
            auto* form = RE::TESForm::GetFormByID(ref.id);
            return form ? form->As<T>() : nullptr;
        }
        template <class T>
        T* FormOf(const std::string& text) {
            const auto ref = ParseForm(text);
            return ref ? FormOf<T>(*ref) : nullptr;
        }

        RE::BGSHeadPart* HeadPart(const RE::TESNPC& npc, RE::BGSHeadPart::HeadPartType type) {
            for (auto* head : npc.GetHeadParts(false))
                if (head && head->type == type) return head;
            return nullptr;
        }

        RE::BGSHeadPart* HeadPart(const RE::TESNPC& npc, std::size_t part) {
            using Type = RE::BGSHeadPart::HeadPartType;
            return HeadPart(npc, part == kFace ? Type::kFace : part == kHeadRear ? Type::kHeadRear : Type::kEyes);
        }

        void SwapHeadPart(RE::TESNPC& npc, RE::BGSHeadPart* from, RE::BGSHeadPart* to) {
            REL::Relocation<bool (*)(RE::TESNPC*, RE::BGSHeadPart*, bool, bool, bool)> add{ids::Body::AddHeadPart};
            if (from) npc.RemoveHeadPart(from, true);
            if (to) add(&npc, to, true, false, true);
        }

        void SetFaceTexture(RE::TESNPC& npc, RE::BGSTextureSet* texture) {
            REL::Relocation<void (*)(RE::TESNPC*, RE::BGSTextureSet*)> set{ids::Body::SetFaceDetails};
            set(&npc, texture);
        }

        const origins::Look* LookOf(const std::string& key, bool female);

        bool WearSkin(RE::TESNPC& npc, const Record& record) {
            const auto* skin = g_canSkin ? g_skins.Find(record.skin) : nullptr;
            const auto* look = g_canSkin ? LookOf(record.origin.key, npc.IsFemale()) : nullptr;
            auto* own = look ? FormOf<RE::TESObjectARMO>(look->skin) : nullptr;
            if (!skin && !own && !(look && look->fixed())) return false;
            Worn worn{.put = skin && skin->armor ? FormOf<RE::TESObjectARMO>(*skin->armor) : own, .was = npc.formSkin, .own = OwnSkin(npc)};
            for (const auto& head : look ? look->heads : std::vector<origins::Look::Head>{})
                worn.heads.push_back(FormOf<RE::BGSHeadPart>(origins::OwnOfType(head.parts, origins::kFacePart)));
            // Off LooksMenu's meshes, so that LooksMenu putting them back is noticed.
            if (const auto* race = npc.GetFormRace(); !worn.put && WearsLooksMenuSkin(npc)) worn.put = worn.own ? worn.own : race ? race->formSkin : nullptr;
            for (std::size_t sex = 0; skin && sex < 2; ++sex) {
                if (skin->body[sex]) worn.textures[kBody][sex] = FormOf<RE::BGSTextureSet>(*skin->body[sex]);
                if (skin->hands[sex]) worn.textures[kHands][sex] = FormOf<RE::BGSTextureSet>(*skin->hands[sex]);
                if (const auto& face = skin->face[kTexture][sex]) worn.face[sex] = FormOf<RE::BGSTextureSet>(*face);
                // The rear of the head (UsesBodyTexture) asks the NPC for its body texture, never the skin's meshes.
                for (const auto area : {kBody, kHands})
                    if (!worn.textures[area][sex] && worn.put) worn.textures[area][sex] = TextureOf(*worn.put, area, sex);
            }
            std::lock_guard lock(g_wornMutex);
            g_worn.insert_or_assign(npc.GetFormID(), worn);
            if (worn.put) npc.formSkin = worn.put;
            return true;
        }

        void TakeSkinOff(std::uint32_t formID, RE::TESNPC* npc) {
            std::lock_guard lock(g_wornMutex);
            const auto worn = g_worn.find(formID);
            if (worn == g_worn.end()) return;
            if (npc && worn->second.put && npc->formSkin == worn->second.put) npc->formSkin = worn->second.was;
            g_worn.erase(worn);
        }

        std::optional<FormRef> FaceRef(const Skin& skin, std::size_t part, bool female) {
            if (part != kEyes) return skin.face[part][female];
            return skin.eyes[female].empty() ? std::nullopt : std::optional(skin.eyes[female].front().form);
        }

        // Morphs and sculpting stay. The game saves the face itself.
        void PutFaceOn(RE::TESNPC& npc, Record& record) {
            const auto* skin = g_canSkin ? g_skins.Find(record.skin) : nullptr;
            if (!skin) return;
            for (std::size_t part = 0; part < kParts; ++part) {
                const auto ref = FaceRef(*skin, part, npc.IsFemale());
                if (!ref) continue;
                if (part == kTexture) {
                    auto* texture = FormOf<RE::BGSTextureSet>(*ref);
                    if (!texture) continue;
                    record.face[part] = {TextOf(npc.headRelatedData ? npc.headRelatedData->faceDetails : nullptr), TextOf(texture)};
                    SetFaceTexture(npc, texture);
                } else {
                    auto* head = FormOf<RE::BGSHeadPart>(*ref);
                    auto* current = HeadPart(npc, part);
                    if (!head || !current || head == current || head->type != current->type) continue;
                    record.face[part] = {TextOf(current), TextOf(head)};
                    SwapHeadPart(npc, current, head);
                }
                npc.AddChange(kFaceChange);
            }
        }

        bool IsEyeOf(const Skin& skin, const RE::TESNPC& npc, const RE::BGSHeadPart* part) {
            return std::ranges::any_of(skin.eyes[npc.IsFemale()], [&](const auto& eye) { return FormOf<RE::BGSHeadPart>(eye.form) == part; });
        }

        // Only what is still the skin's: the player may have picked another since.
        void PutFaceBack(RE::TESNPC& npc, Record& record) {
            const auto* skin = g_skins.Find(record.skin);
            for (std::size_t part = 0; part < kParts; ++part) {
                const auto swap = std::exchange(record.face[part], {});
                if (swap.put.empty()) continue;
                if (part == kTexture) {
                    if (npc.headRelatedData && TextOf(npc.headRelatedData->faceDetails) == swap.put) SetFaceTexture(npc, FormOf<RE::BGSTextureSet>(swap.was));
                } else if (auto* current = HeadPart(npc, part)) {
                    const bool ours = TextOf(current) == swap.put || (part == kEyes && skin && IsEyeOf(*skin, npc, current));
                    if (auto* was = ours ? FormOf<RE::BGSHeadPart>(swap.was) : nullptr) SwapHeadPart(npc, current, was);
                }
                npc.AddChange(kFaceChange);
            }
        }

        std::string FaceTextureOf(const RE::TESNPC& npc) { return TextOf(npc.headRelatedData ? npc.headRelatedData->faceDetails : nullptr); }

        origins::Look Loaded(origins::Look look) {
            const auto part = [](std::string& form) { return !(form = TextOf(FormOf<RE::BGSHeadPart>(form))).empty(); };
            look.face = TextOf(FormOf<RE::BGSTextureSet>(look.face));
            std::erase_if(look.parts, [&](auto& form) { return !part(form); });
            std::erase_if(look.replace, [&](auto& replace) { return !part(replace.first) || !part(replace.second); });
            look.skin = TextOf(FormOf<RE::TESObjectARMO>(look.skin));
            std::erase_if(look.heads, [&](auto& head) {
                for (auto& [type, form] : head.parts) {
                    const auto* loaded = FormOf<RE::BGSHeadPart>(form);
                    if (!loaded) return true;
                    type = static_cast<int>(loaded->type.get());
                    form = TextOf(loaded);
                }
                return origins::OwnOfType(head.parts, origins::kFacePart).empty();
            });
            for (const auto& head : look.heads) {
                look.tones.push_back(head.tone);
                for (const auto& [type, form] : head.parts)
                    if (!look.has(form)) look.parts.push_back(form);
            }
            return look;
        }

        const origins::Look* LookOf(const std::string& key, bool female) {
            if (key.empty()) return nullptr;
            static const auto looks = [] {
                std::map<std::string, std::array<origins::Look, 2>> out;
                if (!HasOrigins()) return out;
                for (const auto& origin : fusionframework::origins::List())
                    for (std::size_t sex = 0; auto& look : origins::ParseLooks(origin.data)) out[origin.key][sex++] = Loaded(std::move(look));
                return out;
            }();
            const auto at = looks.find(key);
            return at == looks.end() || at->second[female].empty() ? nullptr : &at->second[female];
        }

        void Replace(RE::TESNPC& npc, const origins::Replacements& replacements) {
            for (const auto& [from, to] : replacements) {
                auto *worn = FormOf<RE::BGSHeadPart>(from), *part = FormOf<RE::BGSHeadPart>(to);
                if ((!worn && !part) || (worn && part && part->type != worn->type)) continue;
                SwapHeadPart(npc, worn, part);
                npc.AddChange(kFaceChange);
            }
        }

        // For a look that is no longer there to take off. The game drops the parts of a plugin that is gone from a save.
        void Recover(RE::TESNPC& npc, const origins::Worn& worn) {
            Replace(npc, origins::Recover(worn, PartsOf(npc, true)));
            if (const auto texture = FaceTextureOf(npc); texture.empty() || origins::Orphaned(worn, texture))
                SetFaceTexture(npc, FormOf<RE::BGSTextureSet>(worn.texture));
        }

        void LoseOrigin(RE::TESNPC& npc, Record& record) {
            Recover(npc, record.origin);
            if (const auto& tone = record.origin.tone) WriteTint(npc, tone->id, tone->color, {}, false);
            npc.AddChange(kFaceChange);
            ForgetOrigin(record, [](const std::string& form) {
                const auto ref = ParseForm(form);
                return ref && FormOf<RE::TESForm>(*ref);
            });
        }

        void WearShape(std::uint32_t formID, const Record& record) {
            // Its form may not be loaded yet.
            const auto ref = record.shape != Shape{} ? ParseForm(record.actor) : std::nullopt;
            const auto actor = !ref ? 0 : ref->plugin.empty() ? ref->id : fusionframework::forms::LookupFormID(ref->id, EnginePlugin(ref->plugin));
            std::lock_guard lock(g_wornMutex);
            if (actor) g_shaped.insert_or_assign(formID, Shaped{actor, record.shape});
            else g_shaped.erase(formID);
        }

        void SetShape(const RE::TESNPC& npc, const std::string& actor, const Shape& shape) {
            const auto formID = npc.GetFormID();
            auto& record = g_records[formID];
            record.npc = TextOf(&npc);
            record.shape = shape;
            record.actor = shape == Shape{} ? std::string{} : actor;
            WearShape(formID, record);
            if (record.Empty()) g_records.erase(formID);
        }

        bool Offered(const Skin& skin, const RE::TESNPC& npc) {
            if (!skin.races.empty() && std::ranges::none_of(skin.races, [&](const auto& race) { return FormOf<RE::TESRace>(race) == npc.GetFormRace(); })) return false;
            return !skin.own ||
                   std::ranges::all_of(Plugins(skin), [](const auto& plugin) { return fusionframework::forms::LoadedFile(EnginePlugin(plugin)) != nullptr; });
        }

        void ReadPacks() {
            ReadLooksMenuPacks("Skin", "skin.json", [](std::string_view text) { return g_skins.Merge(text); });
            ReadFolder("Data/F4SE/Plugins/FusionHUD/Skins", L".json", [](std::string_view text) { return g_skins.Merge(text, true); });
            if (g_canOverlay) ReadLooksMenuPacks("Overlays", "overlays.json", [](std::string_view text) { return g_overlays.Merge(text); });
            spdlog::info("looks menu: {} skins and {} overlays in packs", g_skins.size(), g_overlays.size());
        }
    }

    std::string TextOf(const RE::TESForm* form) {
        if (!form) return {};
        const auto id = form->GetFormID();
        const auto* file = form->GetFile(0);
        if (id >> 24 == 0xFF || !file) return FormText({.id = id});
        return FormText({.plugin = PluginText(file->GetFilename()), .id = id & (file->IsLight() ? 0xFFFu : 0xFFFFFFu)});
    }

    std::string BaseText(const RE::TESObjectREFR& actor, const RE::TESNPC& npc) {
        if (actor.GetFormID() >> 24 != 0xFF) return {};
        const auto* at = &npc;
        for (int depth = 0; depth < 8 && at->GetFormID() >> 24 == 0xFF; ++depth) {
            const auto* above = at->baseTemplateForm ? at->baseTemplateForm->As<RE::TESNPC>() : nullptr;
            if (!above) above = at->faceNPC;
            if (!above) break;
            at = above;
        }
        return TextOf(at);
    }

    namespace {
        std::string Recode(std::string_view text, UINT from, UINT to) {
            if (std::ranges::all_of(text, [](unsigned char c) { return c < 0x80; })) return std::string(text);
            const int size = static_cast<int>(text.size());
            const int wide = MultiByteToWideChar(from, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
            if (wide <= 0) return {};
            std::wstring buffer(static_cast<std::size_t>(wide), L'\0');
            MultiByteToWideChar(from, MB_ERR_INVALID_CHARS, text.data(), size, buffer.data(), wide);
            // UTF-8 takes no default character; the code page would put '?' for what it can't hold.
            const DWORD flags = to == CP_UTF8 ? 0 : WC_NO_BEST_FIT_CHARS;
            BOOL lossy = FALSE;
            BOOL* const lossyOut = to == CP_UTF8 ? nullptr : &lossy;
            const int narrow = WideCharToMultiByte(to, flags, buffer.data(), wide, nullptr, 0, nullptr, lossyOut);
            if (narrow <= 0 || lossy) return {};
            std::string out(static_cast<std::size_t>(narrow), '\0');
            WideCharToMultiByte(to, flags, buffer.data(), wide, out.data(), narrow, nullptr, nullptr);
            return out;
        }
    }

    std::string PluginText(std::string_view engineName) { return Recode(engineName, CP_ACP, CP_UTF8); }
    std::string EnginePlugin(std::string_view text) { return Recode(text, CP_UTF8, CP_ACP); }

    std::string Name(const std::string& name) { return name.starts_with('$') ? fusionframework::translations::Translate(name) : name; }

    std::optional<std::string> ReadGameFile(const std::string& path, std::size_t limit) {
        RE::BSResourceNiBinaryStream stream(path.c_str());
        if (!stream) return std::nullopt;
        std::string text;
        char buffer[1 << 14];
        while (const auto read = stream.binary_read(buffer, sizeof(buffer))) {
            text.append(buffer, read);
            if (text.size() > limit) return std::nullopt;
        }
        return text;
    }

    static void Merge(std::string_view name, std::string_view text, const MergeText& merge) {
        if (!merge(text)) spdlog::warn("looks menu: {} is not a pack; ignored", name);
    }

    void ReadFolder(std::string_view folder, std::wstring_view ending, const MergeText& merge) {
        namespace fs = std::filesystem;
        std::vector<fs::path> files;
        std::error_code error;
        for (fs::directory_iterator it(fusionframework::paths::GameRoot() / fs::path(folder), error), end; !error && it != end; it.increment(error)) {
            std::error_code status;
            const auto name = it->path().filename().wstring();
            if (name.size() >= ending.size() && _wcsnicmp(name.c_str() + name.size() - ending.size(), ending.data(), ending.size()) == 0 && it->is_regular_file(status)) files.push_back(it->path());
        }
        std::ranges::sort(files);
        for (const auto& path : files) {
            std::error_code status;
            if (const auto size = fs::file_size(path, status); status || size > kMaxPackBytes) continue;
            std::ifstream file(path, std::ios::binary);
            Merge(std::format("a file in {}", folder), std::string(std::istreambuf_iterator<char>(file), {}), merge);
        }
    }

    void ReadPluginPacks(std::string_view folder, std::string_view name, const MergeText& merge) {
        if (const auto* data = RE::TESDataHandler::GetSingleton())
            for (const auto* list : {&data->compiledFileCollection.files, &data->compiledFileCollection.smallFiles})
                for (const auto* file : *list) {
                    if (!file) continue;
                    const auto path = std::format("F4SE\\Plugins\\F4EE\\{}\\{}\\{}", folder, file->GetFilename(), name);
                    if (const auto text = ReadGameFile(path, kMaxPackBytes)) Merge(path, *text, merge);
                }
    }

    void ReadLooksMenuPacks(std::string_view folder, std::string_view name, const MergeText& merge) {
        ReadPluginPacks(folder, name, merge);
        ReadFolder(std::format("Data/F4SE/Plugins/F4EE/{}/Loose", folder), L".json", merge);
    }

    template <class Visit>
    void EachActor(const RE::TESNPC& npc, Visit&& visit) {
        const auto offer = [&](RE::Actor* actor) {
            if (actor && actor->GetNPC() == &npc) visit(*actor);
        };
        offer(RE::PlayerCharacter::GetSingleton());
        if (auto* lists = RE::ProcessLists::GetSingleton())
            for (const auto& handle : lists->highActorHandles)
                if (const auto actor = handle.get(); actor && actor.get() != RE::PlayerCharacter::GetSingleton()) offer(actor.get());
    }

    void Rebuild(const RE::TESNPC& npc) {
        EachActor(npc, [](RE::Actor& actor) { Rebuild(actor, 0); });
    }

    std::vector<SkinChoice> SkinChoices(const RE::TESNPC& npc) {
        std::vector<SkinChoice> out;
        if (const auto* look = OriginLook(npc); !g_canSkin || (look && look->fixed())) return out;
        // LooksMenu offers its packs itself and would put its own choice back on every load. One worn stays, to be taken off.
        const auto worn = SkinOf(npc);
        for (const auto* skin : g_skins.For(npc.IsFemale()))
            if (Offered(*skin, npc) && (skin->own || skin->id == worn || !LooksMenuRuns())) out.push_back({skin->id, Name(skin->name)});
        return out;
    }

    bool HasSkin(const RE::TESNPC& npc, std::string_view id) {
        return g_canSkin && std::ranges::any_of(g_skins.For(npc.IsFemale()), [&](const auto* skin) { return skin->id == id && Offered(*skin, npc); });
    }

    std::vector<EyeChoice> EyeChoices(const RE::TESNPC& npc) {
        std::vector<EyeChoice> out;
        const auto* skin = g_canSkin ? g_skins.Find(SkinOf(npc)) : nullptr;
        if (!skin) return out;
        for (const auto& eye : skin->eyes[npc.IsFemale()]) {
            auto* part = FormOf<RE::BGSHeadPart>(eye.form);
            if (part && part->type == RE::BGSHeadPart::HeadPartType::kEyes) out.push_back({part, Name(eye.name)});
        }
        return out;
    }

    std::string SkinOf(const RE::TESNPC& npc) {
        const auto at = g_records.find(npc.GetFormID());
        return at == g_records.end() ? std::string{} : at->second.skin;
    }

    void SetSkin(RE::TESNPC& npc, const std::string& id) {
        if (const auto* look = OriginLook(npc); look && look->fixed() && !id.empty()) return;
        const auto formID = npc.GetFormID();
        auto& record = g_records[formID];
        record.npc = TextOf(&npc);
        TakeSkinOff(formID, &npc);
        PutFaceBack(npc, record);
        const auto* skin = g_skins.Find(id);
        record.skin = skin ? skin->id : id;
        if (record.Empty()) {
            g_records.erase(formID);
            return;
        }
        WearSkin(npc, record);
        PutFaceOn(npc, record);
    }

    // Calling a missing import of a delay-loaded DLL crashes.
    bool HasOrigins() {
        static const bool has = [] {
            const auto framework = ::GetModuleHandleW(L"FusionFramework.dll");
            return framework && ::GetProcAddress(framework, "?Refresh@origins@fusionframework@@YAXXZ");
        }();
        return has;
    }

    std::string OriginOf(const RE::TESNPC& npc) {
        const auto at = g_records.find(npc.GetFormID());
        return at == g_records.end() ? std::string{} : at->second.origin.key;
    }

    const origins::Look* OriginLook(const RE::TESNPC& npc) { return LookOf(OriginOf(npc), npc.IsFemale()); }

    origins::Parts PartsOf(const RE::TESNPC& npc, bool listed) {
        origins::Parts out;
        const auto add = [&](const auto& parts) {
            for (const auto* part : parts)
                if (part && !part->IsExtraPart() && part->type != RE::BGSHeadPart::HeadPartType::kMisc && std::ranges::find(out, static_cast<int>(part->type.get()), &origins::Part::type) == out.end())
                    out.push_back({static_cast<int>(part->type.get()), TextOf(part)});
        };
        add(npc.GetHeadParts(false));
        if (listed) return out;
        // A character without a part of some kind has its race's.
        const auto* race = npc.GetFormRace();
        const auto* face = race ? race->faceRelatedData[npc.IsFemale()] : nullptr;
        if (face && face->headParts) add(*face->headParts);
        return out;
    }

    void SetParts(RE::TESNPC& npc, const origins::Parts& parts) {
        Replace(npc, origins::Changes(PartsOf(npc), parts));
    }

    int HeadOf(const RE::TESNPC& npc) {
        const auto* look = OriginLook(npc);
        return look ? origins::HeadOf(*look, PartsOf(npc)) : -1;
    }

    std::uint32_t WearHead(RE::TESNPC& npc, std::size_t head) {
        const auto& chosen = OriginLook(npc)->heads.at(head);
        Replace(npc, origins::PutHeadOn(*OriginLook(npc), chosen, PartsOf(npc), true));
        return chosen.tone;
    }

    void SetOrigin(RE::TESNPC& npc, const std::string& key, std::optional<origins::Tone> tone) {
        const auto formID = npc.GetFormID();
        auto worn = g_records.contains(formID) ? g_records[formID].origin : origins::Worn{};
        const auto* look = LookOf(key, npc.IsFemale());
        if (!look && worn.key.empty()) return;
        const auto skin = SkinOf(npc);
        auto* eyes = HeadPart(npc, kEyes);
        const auto* pack = g_skins.Find(skin);
        const bool skinEyes = pack && IsEyeOf(*pack, npc, eyes);
        if (!skin.empty()) SetSkin(npc, "");
        if (!worn.key.empty() && worn.key != key) {
            if (const auto* old = LookOf(worn.key, npc.IsFemale())) {
                const auto parts = PartsOf(npc);
                Replace(npc, origins::TakeOff(*old, worn.own, parts));
                if (old->changesFace()) SetFaceTexture(npc, FormOf<RE::BGSTextureSet>(origins::OwnTexture(*old, worn, parts, FaceTextureOf(npc))));
            } else Recover(npc, worn);
            if (worn.tone) {
                WriteTint(npc, worn.tone->id, worn.tone->color, {}, true);
                tone = worn.tone;
            }
            worn = {};
        }
        if (look) {
            const auto parts = PartsOf(npc);
            const bool untouched = worn.key.empty() || (look->fixed() && !worn.tone && origins::OwnFaceOn(worn.own, parts));
            worn.own = origins::OwnParts(*look, worn.own, parts);
            Replace(npc, origins::PutOn(*look, parts));
            if (look->changesFace()) {
                worn.texture = origins::OwnTexture(*look, worn, parts, FaceTextureOf(npc));
                SetFaceTexture(npc, FormOf<RE::BGSTextureSet>(look->face));
            }
            if (tone && untouched && !look->tones.empty()) {
                worn.tone = tone;
                if (const auto color = origins::ToneFor(*look, tone->color)) WriteTint(npc, tone->id, *color, {}, true);
            }
            worn.key = key;
        }
        npc.AddChange(kFaceChange);
        auto& record = g_records[formID];
        record.npc = TextOf(&npc);
        record.origin = std::move(worn);
        TakeSkinOff(formID, &npc);
        if (skin.empty() || (look && look->fixed())) {
            if (record.Empty()) g_records.erase(formID);
            else WearSkin(npc, record);
            return;
        }
        // The skin brings its first eyes; the player may have picked others.
        if (!skinEyes) eyes = HeadPart(npc, kEyes);
        SetSkin(npc, skin);
        if (auto* put = HeadPart(npc, kEyes); eyes && put && put != eyes) SwapHeadPart(npc, put, eyes);
    }

    std::vector<RE::BGSHeadPart*> OriginParts(const RE::TESNPC& npc, int type, const std::vector<RE::BGSHeadPart*>& list) {
        const auto* look = OriginLook(npc);
        if (!look || (list.empty() && !look->fixed())) return list;
        auto offered = list;
        if (look->fixed()) std::erase_if(offered, [](const auto* part) { return part != nullptr; });
        return origins::Offered(
            *look, offered, [](const RE::BGSHeadPart& part) { return TextOf(&part); },
            [&](const std::string& form) -> RE::BGSHeadPart* {
                auto* part = form.empty() ? nullptr : FormOf<RE::BGSHeadPart>(form);
                return part && static_cast<int>(part->type.get()) == type ? part : nullptr;
            });
    }

    void Refit(const RE::TESNPC& npc, Preset& preset) {
        const auto* look = OriginLook(npc);
        if (!look) return;
        if (look->fixed()) std::erase_if(preset.headParts, [&](const auto& part) { return !look->has(TextOf(FormOf<RE::BGSHeadPart>(part.form))); });
        if (look->changesFace()) preset.complexion = {};
        for (auto& part : preset.headParts) {
            if (part.form.plugin.empty()) continue;
            if (const auto to = ParseForm(origins::Refitted(*look, TextOf(FormOf<RE::BGSHeadPart>(part.form))))) part.form = *to;
        }
    }

    void WriteTint(RE::TESNPC& npc, std::uint16_t id, std::uint32_t color, std::optional<float> value, bool add) {
        const auto write = [&](auto* owner) {
            auto* entry = owner->tintingData ? owner->tintingData->GetEntryByID(static_cast<std::int16_t>(id)) : nullptr;
            if (!entry || entry->GetType() != RE::BGSCharacterTint::EntryType::kPalette) {
                if (add) owner->SetTintingData(static_cast<std::int16_t>(id), 1.0F, color);
                return;
            }
            static_cast<RE::BGSCharacterTint::PaletteEntry*>(entry)->tintingColor = color;
            if (value) entry->tintingValue = static_cast<std::uint8_t>(std::lround(*value * 100.0F));
        };
        write(&npc);
        if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->GetNPC() == &npc) write(player);
        npc.AddChange(kFaceChange);
    }

    bool CanShape(const RE::Actor& actor) { return g_canShape && !RE::PowerArmor::ActorInPowerArmor(actor); }

    Sliders SlidersOf(const RE::TESNPC& npc) {
        Sliders sliders{};
        if (const auto* regions = npc.morphRegionSliderValues)
            for (std::uint32_t i = 0; i < regions->size() && i < kRegions; ++i) sliders[i] = (*regions)[i];
        if (const auto at = g_records.find(npc.GetFormID()); at != g_records.end()) std::ranges::copy(at->second.shape, sliders.begin() + kRegions);
        return sliders;
    }

    void SetSliders(RE::TESNPC& npc, const RE::Actor& actor, const Sliders& sliders) {
        REL::Relocation<void (*)(RE::TESNPC*, std::uint32_t, float)> set{ids::Body::SetBodyMorphRegionValue};
        for (std::uint32_t i = 0; i < kRegions; ++i) set(&npc, i, sliders[i]);
        npc.AddChange(kBodyChange);
        Shape shape{};
        std::copy_n(sliders.begin() + kRegions, kShapes, shape.begin());
        SetShape(npc, TextOf(&actor), shape);
    }

    bool CanOverlay() { return g_canOverlay; }

    std::vector<OverlayChoice> OverlayChoices(const RE::TESNPC& npc) {
        std::vector<OverlayChoice> out;
        if (!g_canOverlay) return out;
        auto placed = OverlaysOf(npc);
        for (const auto* overlay : g_overlays.For(npc.IsFemale())) {
            OverlayEntry entry{.text = Name(overlay->name), .tintable = overlay->tintable, .transformable = overlay->transformable};
            if (const auto on = FindPlaced(placed, overlay->id); on != placed.end()) entry.applied = true, entry.placed = *on;
            out.push_back({overlay->id, std::move(entry)});
        }
        return out;
    }

    void TuneOverlays(const RE::TESNPC& npc) {
        if (!g_canOverlay) return;
        const auto tune = [](RE::BipedAnim* biped) {
            if (biped) body::TuneOverlays(*biped, OverlaysOn(*biped));
        };
        EachActor(npc, [&](RE::Actor& actor) { tune(actor.biped.get()); });
        if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->GetNPC() == &npc) tune(player->firstPersonBipedAnim.get());
    }

    std::vector<PlacedOverlay> OverlaysOf(const RE::TESNPC& npc) {
        const auto at = g_records.find(npc.GetFormID());
        return at == g_records.end() ? std::vector<PlacedOverlay>{} : at->second.overlays[npc.IsFemale()];
    }

    void SetOverlays(const RE::TESNPC& npc, std::vector<PlacedOverlay> overlays) {
        const auto formID = npc.GetFormID();
        auto& record = g_records[formID];
        record.npc = TextOf(&npc);
        record.overlays[npc.IsFemale()] = std::move(overlays);
        WearOverlays(formID, record);
        if (record.Empty()) g_records.erase(formID);
    }

    namespace {
        const RE::TESForm& OverlayOwner(const RE::Actor& actor) {
            const auto* npc = actor.GetNPC();
            const bool alone = npc && (&actor == RE::PlayerCharacter::GetSingleton() || npc->IsUnique() || npc->GetFormID() >> 24 == 0xFF);
            if (alone) return *npc;
            return actor;
        }
    }

    std::vector<PlacedOverlay> OverlaysOf(const RE::Actor& actor, bool female) {
        const auto at = g_records.find(OverlayOwner(actor).GetFormID());
        if (!g_canOverlay || at == g_records.end()) return {};
        auto& overlays = at->second.overlays[female];
        Number(overlays, g_lastUid);
        return overlays;
    }

    int SetOverlays(const RE::Actor& actor, bool female, std::vector<PlacedOverlay> overlays) {
        const auto& owner = OverlayOwner(actor);
        const auto formID = owner.GetFormID();
        Number(overlays, g_lastUid);
        const int last = overlays.empty() ? -1 : overlays.back().uid;
        auto& record = g_records[formID];
        record.npc = TextOf(&owner);
        record.reference = &owner == &actor;
        const auto* npc = actor.GetNPC();
        record.base = record.reference && npc ? BaseText(actor, *npc) : std::string{};
        record.overlays[female] = std::move(overlays);
        WearOverlays(formID, record);
        if (record.Empty()) g_records.erase(formID);
        return last;
    }

    bool IsOverlay(std::string_view id, bool female) { return g_overlays.Find(id, female) != nullptr; }

    void ClearOverlays() {
        for (auto& record : g_absent) record.overlays = {};
        std::erase_if(g_absent, [](const auto& record) { return record.Empty(); });
        for (auto& [formID, record] : g_records) {
            record.overlays = {};
            WearOverlays(formID, record);
        }
        std::erase_if(g_records, [](const auto& item) { return item.second.Empty(); });
    }

    void RebuildOverlays(RE::Actor& actor) {
        if (actor.Get3D()) Rebuild(actor, kFaceFlags);
    }

    const Records& All() { return g_records; }

    void Adopt(RE::TESNPC& npc, const RE::Actor& actor, const Record& given) {
        const auto formID = npc.GetFormID();
        const auto record = GivenTo(given, TextOf(&npc), TextOf(&actor));
        const bool changed = g_records.erase(formID) || !record.Empty();
        WearShape(formID, record);
        WearOverlays(formID, record);
        WearSkin(npc, record);
        if (!record.Empty()) g_records.emplace(formID, record);
        if (changed) Rebuild(npc);
    }

    void Restore(const Records& records) {
        auto wanted = records;
        for (const auto& [formID, record] : g_records) wanted[formID];
        for (const auto& [formID, want] : wanted) {
            auto* npc = RE::TESForm::GetFormByID<RE::TESNPC>(formID);
            const auto at = g_records.find(formID);
            const auto now = at == g_records.end() ? Record{} : at->second;
            if (!npc || now == want) continue;
            const bool origin = now.origin.key != want.origin.key;
            if (origin) SetOrigin(*npc, want.origin.key);
            const bool skin = now.skin != want.skin, shape = now.shape != want.shape || now.actor != want.actor, overlays = now.overlays != want.overlays;
            if (skin) SetSkin(*npc, want.skin);
            if (shape) SetShape(*npc, want.actor, want.shape);
            WearOverlays(formID, want);
            if (want.Empty()) g_records.erase(formID);
            else g_records.insert_or_assign(formID, want);
            if (origin || skin || shape || overlays) Rebuild(*npc);
        }
    }

    void Save(const F4SE::SerializationInterface* serial) {
        auto records = g_absent;
        auto present = g_records;
        if (face::HasMakeup())
            for (auto* npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
                if (!npc) continue;
                const auto at = present.find(npc->GetFormID());
                if (at == present.end() && !npc->tintingData) continue;
                auto makeup = face::KeptMakeup(*npc, at == present.end() ? std::vector<Makeup>{} : at->second.makeup);
                if (at == present.end() && makeup.empty()) continue;
                auto& record = present[npc->GetFormID()];
                record.npc = TextOf(npc);
                record.makeup = std::move(makeup);
                if (record.Empty()) present.erase(npc->GetFormID());
            }
        for (const auto& [formID, record] : present) records.push_back(record);
        if (const auto dropped = Fit(records)) spdlog::warn("looks menu: {} characters' bodies left out of the save, past its {} MiB", dropped, kMaxRecordBytes >> 20);
        const auto text = Encode(records);
        if (!serial->OpenRecord(kCosaveRecord, kVersion) || !serial->WriteRecordData(text.data(), static_cast<std::uint32_t>(text.size())))
            spdlog::error("looks menu: could not save the characters' bodies");
    }

    void Load(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length) {
        std::string text(version == kVersion && length <= kMaxRecordBytes ? length : 0, '\0');
        if (text.empty() || serial->ReadRecordData(text.data(), length) != length) {
            spdlog::error("looks menu: invalid co-save record; characters have their own skins");
            return;
        }
        if (auto records = Decode(text)) g_absent = std::move(*records);
        else spdlog::error("looks menu: corrupt co-save record; characters have their own skins");
    }

    void Revert() {
        while (!g_worn.empty()) {
            const auto formID = g_worn.begin()->first;
            TakeSkinOff(formID, RE::TESForm::GetFormByID<RE::TESNPC>(formID));
        }
        // A new game keeps the forms as they are in memory: a skin's face parts would stay on the next character.
        for (auto& [formID, record] : g_records)
            if (auto* npc = RE::TESForm::GetFormByID<RE::TESNPC>(formID)) PutFaceBack(*npc, record);
        {
            std::lock_guard lock(g_wornMutex);
            g_shaped.clear();
            g_overlaid.clear();
        }
        g_records.clear();
        g_absent.clear();
        g_lastUid = 0;
        // A load can tear the menu down on the Body tab with no close event; the handle would leave that actor bare.
        g_undressedBits = 0;
        g_undressed = {};
    }

    void AfterLoad() {
        for (auto& record : std::exchange(g_absent, {})) {
            // A plugin's reference may be in a cell not loaded yet; one created in play that is not there is gone for good.
            if (const auto ref = record.reference ? ParseForm(record.npc) : std::nullopt) {
                const auto formID = ref->plugin.empty() ? ref->id : fusionframework::forms::LookupFormID(ref->id, EnginePlugin(ref->plugin));
                if (!formID) {
                    g_absent.push_back(std::move(record));
                    continue;
                }
                auto* form = RE::TESForm::GetFormByID(formID);
                auto* actor = form ? form->As<RE::Actor>() : nullptr;
                if (!actor && ref->plugin.empty()) continue;
                if (const auto* npc = actor ? actor->GetNPC() : nullptr; ref->plugin.empty()) {
                    const auto base = npc ? BaseText(*actor, *npc) : std::string{};
                    if (!npc || !SameSpawn(record, base)) continue;
                    record.base = base;
                }
                WearOverlays(formID, record);
                if (actor && g_canOverlay) RebuildOverlays(*actor);
                g_records.insert_or_assign(formID, std::move(record));
                continue;
            }
            auto* npc = FormOf<RE::TESNPC>(record.npc);
            if (!npc) {
                // One created in play is gone for good, and its id goes to another.
                if (!ParseForm(record.npc)->plugin.empty()) g_absent.push_back(std::move(record));
                continue;
            }
            WearShape(npc->GetFormID(), record);
            WearOverlays(npc->GetFormID(), record);
            if (const auto& key = record.origin.key; !key.empty() && !LookOf(key, npc->IsFemale())) {
                LoseOrigin(*npc, record);
                Rebuild(*npc);
                if (record.Empty()) continue;
            }
            const bool makeup = face::RestoreMakeup(*npc, record.makeup);
            // LooksMenu may have put its skin on already.
            if ((!WearsLooksMenuSkin(*npc) && WearSkin(*npc, record)) || makeup || record.shape != Shape{} || (g_canOverlay && record.overlays != decltype(record.overlays){})) Rebuild(*npc);
            g_records.insert_or_assign(npc->GetFormID(), std::move(record));
        }
    }

    std::uintptr_t Site(REL::VariantID function, std::ptrdiff_t og, std::ptrdiff_t ae) {
        return REL::Relocation<std::uintptr_t>{function}.address() + (REX::FModule::IsRuntimeOG() ? og : ae);
    }

    bool Calls(std::uintptr_t site, std::uintptr_t target) {
        return *reinterpret_cast<const std::uint8_t*>(site) == 0xE8 && site + 5 + *reinterpret_cast<const std::int32_t*>(site + 1) == target;
    }

    bool WearsSkinFace(const RE::TESNPC& npc) {
        const auto worn = WornBy(&npc);
        const auto* texture = worn ? worn->face[npc.IsFemale()] : nullptr;
        return texture && npc.headRelatedData && npc.headRelatedData->faceDetails == texture;
    }

    bool WearsWholeHead(const RE::TESNPC& npc) {
        const auto worn = WornBy(&npc);
        const auto* face = worn && !worn->heads.empty() ? HeadPart(npc, kFace) : nullptr;
        return face && std::ranges::find(worn->heads, face) != worn->heads.end();
    }

    bool LooksMenuRuns() { return GetModuleHandleW(L"f4ee.dll") != nullptr; }

    // The plugin loads the archive that holds its menu.
    bool LooksMenuInstalled() {
        static const bool installed = LooksMenuRuns() && fusionframework::forms::LoadedFile("LooksMenu.esp");
        return installed;
    }

    bool CbbeInstalled() { return fusionframework::forms::LoadedFile("CBBE.esp") != nullptr; }

    bool CanUndress(const RE::Actor& actor) { return g_canUndress && !RE::PowerArmor::ActorInPowerArmor(actor); }
    bool Undressed() { return g_undressedBits != 0; }

    void Undress(RE::Actor& actor) {
        if (!CanUndress(actor)) return;
        g_undressed = actor.GetHandle();
        g_undressedBits = g_undressed.get_handle();
        Rebuild(actor, kFaceFlags);
    }

    void Dress() {
        if (!g_undressedBits.exchange(0)) return;
        const auto reference = std::exchange(g_undressed, {}).get();
        if (auto* actor = reference ? reference->As<RE::Actor>() : nullptr) Rebuild(*actor, kFaceFlags);
    }

    void Install() {
        static bool installed{};
        if (std::exchange(installed, true)) return;
        const auto site = Site(ids::Body::InitWornStacks, ids::Body::kAddToBipedCallOg, ids::Body::kAddToBipedCallAe);
        const auto target = REL::Relocation<std::uintptr_t>{ids::Body::AddToBiped}.address();
        if (Calls(site, target)) {
            static REL::Trampoline trampoline{"FusionHUD_LooksBody"};
            trampoline.create(64);
            g_addToBiped = reinterpret_cast<AddToBiped>(target);
            trampoline.write_call<5>(site, &AddWorn);
            g_canUndress = true;
        } else {
            spdlog::error("looks menu: the worn-armour call differs from the verified runtime; clothes stay on");
        }
        const auto naked = REL::Relocation<std::uintptr_t>{ids::Body::InitNaked}.address();
        if (Calls(Site(ids::Body::InitParts, ids::Body::kInitNakedCallOg, ids::Body::kInitNakedCallAe), naked) &&
            Calls(Site(ids::Body::PrepareHeadPart, ids::Body::kBodyTextureCallOg, ids::Body::kBodyTextureCallAe),
                  REL::Relocation<std::uintptr_t>{ids::Body::GetBodyTextureSet}.address()))
        {
            const std::array hooks{
                fusionframework::hooks::Hook{ids::Body::InitNaked, reinterpret_cast<void*>(&InitNaked), reinterpret_cast<void**>(&g_initNaked)},
                fusionframework::hooks::Hook{ids::Body::GetBodyTextureSet, reinterpret_cast<void*>(&BodyTexture), reinterpret_cast<void**>(&g_bodyTexture)}};
            g_canSkin = fusionframework::hooks::Install(hooks, "looks menu skins");
        } else spdlog::error("looks menu: the naked-body calls differ from the verified runtime; no skins");
        const auto fill = REL::Relocation<std::uintptr_t>{ids::Body::FillBoneScaleMap}.address();
        if (Calls(Site(ids::Body::GetBoneScaleMap, ids::Body::kFillBonesCallOg, ids::Body::kFillBonesCallAe), fill) &&
            Calls(Site(ids::Body::ScaleHeadBones, ids::Body::kFillHeadCallOg, ids::Body::kFillHeadCallAe), fill))
        {
            const std::array hooks{
                fusionframework::hooks::Hook{ids::Body::FillBoneScaleMap, reinterpret_cast<void*>(&FillBones), reinterpret_cast<void**>(&g_fillBones)},
                fusionframework::hooks::Hook{ids::Body::GetBoneScaleMap, reinterpret_cast<void*>(&GetBoneScales), reinterpret_cast<void**>(&g_boneScales)},
                fusionframework::hooks::Hook{ids::Body::ScaleHeadBones, reinterpret_cast<void*>(&ScaleHead), reinterpret_cast<void**>(&g_scaleHead)}};
            g_canShape = fusionframework::hooks::Install(hooks, "looks menu body shape");
        } else spdlog::error("looks menu: the bone-scale calls differ from the verified runtime; no body sliders");
        // Tattoo packs are drawn for CBBE's texture layout. LooksMenu draws its own.
        if (!CbbeInstalled() || LooksMenuRuns()) spdlog::info("looks menu: no overlays (CBBE {}, LooksMenu {})", CbbeInstalled(), LooksMenuRuns());
        else if (Calls(Site(ids::Body::ReplaceRefModel, ids::Body::kLoadPartsCallOg, ids::Body::kLoadPartsCallAe),
                  REL::Relocation<std::uintptr_t>{ids::Body::LoadBipedParts}.address()) &&
            Calls(Site(ids::Body::DismemberBodyPart, ids::Body::kQueueDismemberCallOg, ids::Body::kQueueDismemberCallAe),
                  REL::Relocation<std::uintptr_t>{ids::Body::QueueDismemberment}.address()))
        {
            const std::array hooks{
                fusionframework::hooks::Hook{ids::Body::LoadBipedParts, reinterpret_cast<void*>(&LoadParts), reinterpret_cast<void**>(&g_loadParts)},
                fusionframework::hooks::Hook{ids::Body::QueueDismemberment, reinterpret_cast<void*>(&Dismember), reinterpret_cast<void**>(&g_dismember)}};
            g_canOverlay = fusionframework::hooks::Install(hooks, "looks menu overlays");
        } else spdlog::error("looks menu: the body-part calls differ from the verified runtime; no overlays");
        g_looksMenu = LooksMenuRuns();
        if (g_looksMenu)
            for (const auto* npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>())
                if (npc && npc->formSkin) g_ownSkins.emplace(npc->GetFormID(), npc->formSkin);
        ReadPacks();
        face::Install();
    }
}
