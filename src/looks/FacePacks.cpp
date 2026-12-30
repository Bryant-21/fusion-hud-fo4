#include "pch.h"
#include "looks/FacePacks.h"
#include "GameIDs.h"
#include "fusionframework/FileSize.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"
#include "hud/Settings.h"
#include "looks/Body.h"
#include "looks/BodyFiles.h"
#include "looks/core/FacePacks.h"

#include <RE/B/BGSChargenUtils.h>
#include <RE/B/BSFaceGenNiNode.h>
#include <RE/B/BSGeometry.h>
#include <RE/B/BSGraphics.h>
#include <RE/B/BSLightingShaderMaterialBase.h>
#include <RE/B/BSLightingShaderProperty.h>
#include <RE/B/BSResourceNiBinaryStream.h>
#include <RE/B/BSShaderManager.h>
#include <RE/B/BSShaderUtil.h>
#include <RE/B/BSTextureSet.h>
#include <RE/B/BSVisit.h>

#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

namespace fusionhud::looks::face {
    namespace {
        constexpr std::string_view kHairLookup = "actors\\character\\hair\\haircolor_lgrad_d.dds";
        constexpr std::int32_t kHaircut = 2;  // BGSChargenUtils::EditMode; the modes after it list no hair

        struct Lut {
            RE::NiPointer<RE::NiTexture> texture;
            std::string path;
        };
        struct Offer {
            RE::BGSColorForm* color;
            RE::TESRace* race;
            std::array<bool, 2> sexes;
        };
        // Not changed once the hooks are in: heads and faces are built off the main thread.
        // Never destroyed: the renderer is gone by the time statics are.
        auto& g_luts = *new std::unordered_map<std::uint32_t, Lut>;
        auto& g_hairLookup = *new RE::NiPointer<RE::NiTexture>;
        std::vector<Offer> g_offers;

        const Lut* LutOf(const RE::BGSColorForm* color) {
            const auto at = color ? g_luts.find(color->GetFormID()) : g_luts.end();
            return at == g_luts.end() ? nullptr : &at->second;
        }

        RE::BGSColorForm* HairColorOf(RE::TESNPC& npc) {
            REL::Relocation<RE::BGSColorForm* (*)(RE::TESNPC*)> get{ids::Face::GetHairColor};
            return get(&npc);
        }

        // Texture archives are not files to the stream.
        std::optional<std::uint64_t> ArchivedInfo(const std::string& path) {
            // BSTextureStreamer::NativeDesc is longer on AE than CommonLib's; NG keeps OG's.
            const bool og = !REX::FModule::IsRuntimeAE();
            alignas(8) std::array<std::byte, 0x88> desc{};
            *reinterpret_cast<std::uint16_t*>(&desc[og ? 0x0E : 0x10]) = og ? 24 : 32;  // where its chunks start
            const RE::BSResource::ID id(path.c_str());
            REL::Relocation<bool (*)(const RE::BSResource::ID*, void*)> get{ids::Face::GetTextureDesc};
            const bool found = get(&id, desc.data());
            reinterpret_cast<RE::BSFixedString*>(&desc[og ? 0x78 : 0x80])->~BSFixedString();
            if (!found) return std::nullopt;
            return *reinterpret_cast<const std::uint64_t*>(&desc[og ? 0x10 : 0x18]);
        }

        bool TextureExists(const std::string& path) {
            const auto full = "textures\\" + path;
            return fusionframework::files::Size(full.c_str()) || ArchivedInfo(full);
        }

        std::optional<TextureShape> ShapeOf(const std::string& path) {
            const auto full = "textures\\" + path;
            if (RE::BSResourceNiBinaryStream stream(full.c_str()); stream) {
                std::array<std::uint8_t, kDdsBytes> header{};
                const auto shape = ReadDds(std::span(header).first(stream.binary_read(header.data(), header.size())));
                // Closed half way, a packed file's background read would still write to the freed buffer.
                if (stream.stream->DoGetIsFromArchive())
                    for (std::array<std::uint8_t, 16384> rest; stream.binary_read(rest.data(), rest.size());) {}
                return shape;
            }
            constexpr std::uint64_t kCube = 1ull << 48;
            const auto info = ArchivedInfo(full);
            if (!info || *info & kCube) return std::nullopt;
            return TextureShape{.width = static_cast<std::uint16_t>(*info >> 16), .height = static_cast<std::uint16_t>(*info), .format = static_cast<std::uint8_t>(*info >> 40)};
        }

        bool IsOurs(const RE::NiTexture* texture) {
            return std::ranges::any_of(g_luts, [&](const auto& lut) { return lut.second.texture.get() == texture; });
        }

        // Hair that uses another lookup texture than the game's is left alone.
        bool UsesHairLookup(const RE::BSLightingShaderMaterialBase& material) {
            const auto* texture = material.lookupTexture.get();
            if (!texture) return false;
            if (texture == g_hairLookup.get() || IsOurs(texture) || TexturePath(texture->GetName()) == kHairLookup) return true;
            const auto* file = material.textureSet ? material.textureSet->GetTextureFilename(RE::BSShaderProperty::TextureTypeEnum::kGreyscale) : nullptr;
            return file && TexturePath(file) == kHairLookup;
        }

        void Dye(RE::BSGeometry& shape, const RE::BGSColorForm* color) {
            constexpr std::int32_t kLighting = 8;
            auto* shader = static_cast<RE::BSShaderProperty*>(shape.properties[1].get());
            if (!shader || shader->QShader() != kLighting || !shader->material || shader->material->GetType() != RE::BSShaderMaterial::Type::kLighting) return;
            const auto* material = static_cast<RE::BSLightingShaderMaterialBase*>(shader->material);
            if (!UsesHairLookup(*material)) return;
            const auto* lut = LutOf(color);
            if (lut ? material->lookupTexture == lut->texture : !IsOurs(material->lookupTexture.get())) return;
            // Materials are shared between shapes that look the same; this makes a copy for this one.
            if (shader->material->hashKey != 0xFFFFFFFF) shader->SetMaterial(shader->material, true);
            auto* own = static_cast<RE::BSLightingShaderMaterialBase*>(shader->material);
            if (!own) return;
            own->lookupTexture = lut ? lut->texture : g_hairLookup;
            if (color && (color->flags & std::to_underlying(RE::BGSColorForm::Flags::kRemappingIndex))) own->lookupScale = color->remappingIndex;
            RE::BSShaderUtil::ClearRenderPasses(&shape);
        }

        using PrepareHeadPartFn = void (*)(RE::BSFaceGenNiNode*, RE::BGSHeadPart*, RE::TESNPC*, void*);
        PrepareHeadPartFn g_prepareHeadPart{};
        void PrepareHeadPart(RE::BSFaceGenNiNode* head, RE::BGSHeadPart* part, RE::TESNPC* npc, void* pending) {
            g_prepareHeadPart(head, part, npc, pending);
            if (!head || !part || !npc) return;
            auto* object = head->GetObjectByName(part->formEditorID);
            if (auto* shape = object ? object->IsGeometry() : nullptr) Dye(*shape, part->colorForm ? part->colorForm : HairColorOf(*npc));
        }

        void GatherOwnColors(const RE::BGSHeadPart* part, std::unordered_map<std::string_view, const RE::BGSColorForm*>& out, int depth = 0) {
            if (!part || depth > 4) return;
            if (part->colorForm) out.emplace(part->formEditorID, part->colorForm);
            for (const auto* extra : part->extraParts) GatherOwnColors(extra, out, depth + 1);
        }

        // An NPC whose head comes ready made does not go through PrepareHeadPart.
        using CreateHeadFn = void (*)(RE::TESNPC*, RE::NiPointer<RE::BSFaceGenNiNode>*, void*, bool, bool, void*);
        CreateHeadFn g_createHead{};
        void CreateHead(RE::TESNPC* npc, RE::NiPointer<RE::BSFaceGenNiNode>* head, void* handle, bool chargen, bool prepare, void* pending) {
            g_createHead(npc, head, handle, chargen, prepare, pending);
            auto* face = npc && head && *head ? npc->GetRootFaceNPC() : nullptr;
            if (!face) return;
            std::unordered_map<std::string_view, const RE::BGSColorForm*> colors;
            for (const auto* part : face->GetHeadParts()) GatherOwnColors(part, colors);
            const auto* own = HairColorOf(*face);
            RE::BSVisit::TraverseScenegraphGeometries(head->get(), [&](RE::BSGeometry* shape) {
                const auto at = colors.find(shape->name);
                Dye(*shape, at == colors.end() ? own : at->second);
                return RE::BSVisitControl::kContinue;
            });
        }

        std::set<std::tuple<const RE::TESRace*, bool, std::uint16_t>> g_makeup;  // what packs added: race, female, id
        constexpr std::uint32_t kGameFaceSize = 1024;
        std::uint32_t g_faceSize = kGameFaceSize;

        bool IsPackMakeup(const RE::TESNPC& npc, std::uint16_t id) { return g_makeup.contains({npc.formRace, npc.IsFemale(), id}); }

        // The game makes the face's three render targets at start and again with each new resolution, always at its own size.
        // With only the numbers in its table changed, it paints a quarter of the face over all of it: the textures must be made anew.
        void SizeFace() {
            constexpr std::uint32_t kFirst = 16, kTargets = 3;
            const std::span table{reinterpret_cast<RE::BSGraphics::RenderTargetProperties*>(&RE::BSFaceGenUtils::CustomizationTextureWidth()), kTargets};
            for (const auto& face : table)
                if (face.width != face.height || (face.width != kGameFaceSize && face.width != g_faceSize)) {
                    static std::once_flag once;
                    std::call_once(once, [] { spdlog::warn("looks menu: another mod sets the face texture size; left alone"); });
                    return;
                }
            if (table[0].width == g_faceSize) return;
            static REL::Relocation<void (*)(RE::BSGraphics::Renderer*, std::uint32_t)> destroy{ids::Face::DestroyRenderTarget};
            auto* const targets = RE::BSGraphics::RenderTargetManager::GetSingleton();
            for (std::uint32_t i = 0; i < kTargets; ++i) {
                auto wanted = table[i];
                wanted.width = wanted.height = g_faceSize;
                destroy(RE::BSGraphics::Renderer::GetSingleton(), targets->GetRenderTargetPlatformID(kFirst + i));
                targets->CreateRenderTarget(static_cast<RE::BSGraphics::RenderTargetID>(kFirst + i), &wanted, RE::BSGraphics::RenderTargetCreationMode::kPersistent);
            }
            spdlog::info("looks menu: faces are painted at {0}x{0}", g_faceSize);
        }

        // Each face shape paints skin of its own over the face's, through a mask and without a colour. The shape itself is a morph.
        constexpr std::size_t kLayers = 128, kStrengths = 2560 / sizeof(float);
        void HideShapeSkin(void* buffer) {
            constexpr std::uint32_t kMasked = 0x1, kColored = 0x10;
            const auto* flags = static_cast<const std::uint32_t*>(buffer);
            auto* strengths = static_cast<float*>(buffer) + kStrengths;
            for (std::size_t i = 0; i < kLayers; ++i)
                if ((flags[i] & (kMasked | kColored)) == kMasked) strengths[i] = 0;
        }

        // What the character has painted stays stored for its own face. The first layer is the head's own texture.
        void HidePaint(void* buffer, bool ownTexture) {
            std::fill_n(static_cast<float*>(buffer) + kStrengths + ownTexture, kLayers - ownTexture, 0.0F);
        }

        // Brows are painted into the face.
        using StartFaceFn = bool (*)(RE::TESNPC&, RE::BSTArray<RE::BGSCharacterTint::Entry*>&, RE::BSFaceGenUtils::FaceGenData&, void*, std::uint32_t, bool);
        StartFaceFn g_startFace{};
        bool StartFace(RE::TESNPC& npc, RE::BSTArray<RE::BGSCharacterTint::Entry*>& tints, RE::BSFaceGenUtils::FaceGenData& data, void* buffer, std::uint32_t priority, bool max) {
            if (g_faceSize != kGameFaceSize) SizeFace();
            // The game has room for 128 layers, the skin's and the face shapes' included, and does not check.
            constexpr std::uint32_t kMaxTints = 96;
            const auto worn = [](const RE::BGSCharacterTint::Entry* tint) { return tint && tint->tintingValue; };
            RE::BSTArray<RE::BGSCharacterTint::Entry*> fewer;
            std::uint32_t count{};
            for (const auto* tint : tints) count += worn(tint);
            if (count > kMaxTints)
                for (auto* tint : tints)
                    if (worn(tint) && fewer.size() < kMaxTints) fewer.push_back(tint);
            const bool started = g_startFace(npc, count > kMaxTints ? fewer : tints, data, buffer, priority, max);
            if (body::WearsSkinFace(npc)) HideShapeSkin(buffer);
            if (body::WearsWholeHead(npc)) HidePaint(buffer, npc.headRelatedData && npc.headRelatedData->faceDetails);
            auto* face = npc.GetRootFaceNPC();
            const auto* lut = started && face ? LutOf(HairColorOf(*face)) : nullptr;
            if (lut && npc.formRace && TexturePath(npc.formRace->hairColorLookupTexture.textureName) == kHairLookup) {
                REL::Relocation<std::uint32_t (*)(const char*, void*, bool, bool, std::uint32_t, std::uint32_t, bool, bool, bool)> request{ids::Face::RequestTexture};
                request(lut->path.c_str(), &data.hairLookupTexture, true, false, 0, priority, false, true, true);
            }
            return started;
        }

        // At the calls: Tint Fix checks the function's first bytes and gives up when they are not the game's.
        void HookStartFace() {
            const auto start = REL::Relocation<std::uintptr_t>{ids::Face::StartFace}.address();
            const std::array sites{body::Site(ids::Face::PreloadPresets, ids::Face::kPreloadCallOg, ids::Face::kPreloadCallAe),
                                   body::Site(ids::Face::UpdatePendingFaces, ids::Face::kPendingCallOg, ids::Face::kPendingCallAe),
                                   body::Site(ids::Face::UpdatePendingFaces, ids::Face::kPendingCall2Og, ids::Face::kPendingCall2Ae),
                                   body::Site(ids::Face::GenerateFace, ids::Face::kGenerateCallOg, ids::Face::kGenerateCallAe)};
            if (!std::ranges::all_of(sites, [&](auto site) { return body::Calls(site, start); })) {
                spdlog::error("looks menu: the face calls differ from the verified runtime; faces are left to the game");
                return;
            }
            static REL::Trampoline trampoline{"FusionHUD_LooksFace"};
            trampoline.create(64);
            g_startFace = reinterpret_cast<StartFaceFn>(start);
            for (const auto site : sites) trampoline.write_call<5>(site, &StartFace);
        }

        // The game reads the region under the cursor at a head's texture coordinates and does not check that they are on
        // the mask. Off it there is no region.
        void GuardRegionPick() {
            constexpr std::array<std::uint8_t, 7> kStock{0x41, 0x03, 0xC9, 0x0F, 0xB6, 0x0C, 0x01};  // add ecx, r9d; movzx ecx, byte [rcx+rax]
            const auto site = body::Site(ids::Face::PickFaceRegion, ids::Face::kReadMaskOg, ids::Face::kReadMaskAe);
            if (std::memcmp(reinterpret_cast<const void*>(site), kStock.data(), kStock.size()) != 0) {
                spdlog::error("looks menu: the face region read differs from the verified runtime; not guarded");
                return;
            }
            std::array<std::uint8_t, 24> checked{
                0x41, 0x03, 0xC9,                    // add ecx, r9d
                0x4C, 0x8B, 0x95, 0, 0, 0, 0,        // mov r10, [rbp+mask]
                0x41, 0x3B, 0x4A, 0x10,              // cmp ecx, [r10+10h]: its size
                0x73, 0x05,                          // jae off
                0x0F, 0xB6, 0x0C, 0x01, 0xC3,        // movzx ecx, byte [rcx+rax]; ret
                0x33, 0xC9, 0xC3};                   // off: xor ecx, ecx; ret
            const auto mask = REX::FModule::IsRuntimeOG() ? ids::Face::kMaskArgumentOg : ids::Face::kMaskArgumentAe;
            std::memcpy(&checked[6], &mask, sizeof(mask));
            static REL::Trampoline trampoline{"FusionHUD_LooksPick"};
            trampoline.create(32);
            auto* code = static_cast<std::uint8_t*>(trampoline.allocate(checked.size()));
            std::memcpy(code, checked.data(), checked.size());
            std::array<std::uint8_t, kStock.size()> call{0xE8, 0, 0, 0, 0, 0x66, 0x90};
            const auto offset = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(code) - (site + 5));
            std::memcpy(&call[1], &offset, sizeof(offset));
            REL::WriteSafe(site, call.data(), call.size());
        }

        // What hides a part or a tint from the menu; the game still keeps back what does not fit the race or the sex.
        class Unlocked {
        public:
            explicit Unlocked(const RE::TESNPC* npc) {
                const auto config = settings::Effective();
                if (config->GetBool("LooksMenu", "bUnlockParts", false))
                    for (auto* part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>())
                        if (part) Open(part->chargenConditions);
                const auto* race = npc ? npc->formRace : nullptr;
                const auto* face = race ? race->faceRelatedData[npc->IsFemale()] : nullptr;
                if (!face || !face->tintingTemplate || !config->GetBool("LooksMenu", "bUnlockMakeup", false)) return;
                for (auto* group : face->tintingTemplate->groups)
                    if (group)
                        for (auto* entry : group->entries)
                            if (entry) Open(entry->chargenConditions);
            }
            ~Unlocked() {
                for (const auto& [condition, head] : conditions_) condition->head = head;
            }
            Unlocked(const Unlocked&) = delete;

        private:
            void Open(RE::TESCondition& condition) {
                if (auto* head = std::exchange(condition.head, nullptr)) conditions_.emplace_back(&condition, head);
            }
            std::vector<std::pair<RE::TESCondition*, RE::TESConditionItem*>> conditions_;
        };

        using InitializeFn = void (*)(RE::BGSChargenUtils*, RE::TESObjectREFR*, std::int32_t);
        InitializeFn g_initialize{};
        void Initialize(RE::BGSChargenUtils* chargen, RE::TESObjectREFR* vendor, std::int32_t mode) {
            {
                const Unlocked unlocked(chargen->targetActor ? chargen->targetActor->GetNPC() : chargen->targetNPC);
                g_initialize(chargen, vendor, mode);
            }
            auto* npc = chargen->targetNPC;
            if (!npc || mode > kHaircut) return;
            for (const auto& offer : g_offers)
                if (offer.race == npc->formRace && offer.sexes[npc->IsFemale()] && std::ranges::find(chargen->hairColors, offer.color) == chargen->hairColors.end())
                    chargen->hairColors.push_back(offer.color);
        }

        template <class Read>
        void ForEachPack(std::string_view folder, std::string_view name, Read&& read) {
            const auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) return;
            for (const auto* list : {&data->compiledFileCollection.files, &data->compiledFileCollection.smallFiles})
                for (const auto* file : *list) {
                    if (!file) continue;
                    const auto path = std::format("F4SE\\Plugins\\F4EE\\{}\\{}\\{}", folder, file->GetFilename(), name);
                    const auto text = body::ReadGameFile(path, body::kMaxPackBytes);
                    if (text && !read(file->GetFilename(), *text)) spdlog::warn("looks menu: {} is not a pack; ignored", path);
                }
        }

        RE::TESRace* RaceOf(std::string_view lower) {
            for (auto* race : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESRace>())
                if (race && body::Lower(race->formEditorID) == lower) return race;
            return nullptr;
        }

        void ReadHairColors() {
            std::unordered_map<std::string, RE::NiPointer<RE::NiTexture>> textures;
            const auto load = [&](const std::string& path) {
                const auto [at, added] = textures.try_emplace(path);
                if (added && TextureExists(path)) RE::BSShaderManager::GetTexture(path.c_str(), true, at->second, false, true, true);
                if (added && !at->second) spdlog::warn("looks menu: hair colour texture {} not found", path);
                return at->second;
            };
            ForEachPack("LUTs", "haircolors.json", [&](std::string_view plugin, std::string_view text) {
                const auto pack = ParseHairColors(text);
                if (!pack) return false;
                for (const auto& entry : *pack) {
                    auto* color = fusionframework::forms::LookupForm<RE::BGSColorForm>(entry.form, plugin);
                    auto texture = color ? load(entry.lut) : nullptr;
                    if (!texture) continue;
                    g_luts.try_emplace(color->GetFormID(), Lut{std::move(texture), entry.lut});
                    for (const auto& name : entry.races)
                        if (auto* race = RaceOf(name)) g_offers.push_back({color, race, entry.sexes});
                }
                return true;
            });
            if (g_luts.empty()) return;
            RE::BSShaderManager::GetTexture(std::string(kHairLookup).c_str(), true, g_hairLookup, false, true, true);
        }

        using Template = RE::BGSCharacterTint::Template::Entry;
        using Palette = RE::BGSCharacterTint::Template::Palette;
        using TextureSet = RE::BGSCharacterTint::Template::TextureSet;
        using Groups = RE::BGSCharacterTint::Template::Groups;

        TintType TypeOf(const Template& entry) { return face::TypeOf(entry.slot.underlying()); }

        // The shapes of the race's own textures: makeup masks, then the skin's diffuse, normal and specular, under the makeup's.
        using Shapes = std::array<std::optional<TextureShape>, 4>;
        Shapes OwnShapes(const Groups& groups, const RE::BGSTextureSet* skin) {
            Shapes out;
            const auto learn = [&](std::size_t i, std::string_view file) {
                if (const auto path = out[i] ? std::string{} : TexturePath(file); !path.empty()) out[i] = ShapeOf(path);
            };
            if (skin)
                for (const auto& [i, texture] : {std::pair{1, 0}, std::pair{2, 1}, std::pair{3, 7}}) learn(i, skin->textures[texture].textureName);
            for (const auto* group : groups.groups)
                if (group)
                    for (const auto* entry : group->entries) {
                        if (!entry) continue;
                        if (TypeOf(*entry) == TintType::kPalette) learn(0, static_cast<const Palette*>(entry)->maskTextureName);
                        if (TypeOf(*entry) != TintType::kTextureSet) continue;
                        const auto* set = static_cast<const TextureSet*>(entry);
                        learn(1, set->diffuseTexture);
                        learn(2, set->normalTexture);
                        learn(3, set->specularTexture);
                    }
            return out;
        }

        // Empty: yes. Else why not.
        std::string Fits(const Tint& tint, const Shapes& own) {
            const std::size_t first = tint.type == TintType::kTextureSet ? 1 : 0;
            for (std::size_t i = 0; i < tint.textures.size(); ++i) {
                const auto& path = tint.textures[i];
                if (!path) continue;
                const auto shape = path->empty() ? std::nullopt : ShapeOf(*path);
                if (!shape) return std::format("its texture {} is missing or of a wrong kind", *path);
                const auto& want = own[first + i];
                if (!want) return "the race has no makeup of its kind";
                if (*shape != *want)
                    return std::format("{} is {}x{} in format {}, the game's are {}x{} in format {}", *path, shape->width, shape->height, shape->format, want->width, want->height, want->format);
            }
            return {};
        }

        // Of the tint's own type.
        void Fill(Template& entry, const Tint& tint) {
            if (tint.name) entry.name = std::string_view(*tint.name);
            if (tint.flags) entry.flags = *tint.flags;
            if (tint.type == TintType::kPalette) {
                auto& palette = static_cast<Palette&>(entry);
                if (tint.textures[0]) palette.maskTextureName = tint.textures[0]->c_str();
                for (const auto& color : tint.colors) {
                    auto* form = fusionframework::forms::LookupForm<RE::BGSColorForm>(color.form.id, color.form.plugin);
                    if (!form || std::ranges::any_of(palette.colorValues, [&](const auto& value) { return value.swatchID == color.id; })) continue;
                    palette.colorValues.push_back({form, color.alpha, static_cast<RE::BGSCharacterTint::BlendOp>(color.blend), color.id});
                }
            } else if (tint.type == TintType::kTextureSet) {
                auto& set = static_cast<TextureSet&>(entry);
                if (tint.textures[0]) set.diffuseTexture = tint.textures[0]->c_str();
                if (tint.textures[1]) set.normalTexture = tint.textures[1]->c_str();
                if (tint.textures[2]) set.specularTexture = tint.textures[2]->c_str();
                if (tint.blend) set.blendOp = static_cast<RE::BGSCharacterTint::BlendOp>(*tint.blend);
                if (tint.value) set.defaultValue = *tint.value;
            }
        }

        // Empty: done. Else why not.
        std::string AddTint(RE::TESRace& race, bool female, Groups& groups, const Tint& tint, const Shapes& own) {
            RE::BGSCharacterTint::Template::Group* group{};
            for (auto* candidate : groups.groups)
                if (!group && candidate && (tint.group ? candidate->id == tint.group : !tint.groupName.empty() && body::Lower(candidate->name.QString()) == tint.groupName)) group = candidate;
            if (!group) return "no such category";
            for (auto* other : groups.groups) {
                if (!other) continue;
                for (auto* entry : other->entries) {
                    if (!entry || entry->uniqueID != tint.id) continue;
                    if (other != group) return "its id is taken";
                    if (TypeOf(*entry) != tint.type) return "the one it changes is of another type";
                    auto why = Fits(tint, own);
                    if (why.empty()) Fill(*entry, tint);
                    return why;
                }
            }
            if (tint.type == TintType::kMask) return "the game draws no masks";
            if (!tint.slot || *tint.slot == kSkinToneSlot || face::TypeOf(*tint.slot) != tint.type) return "its slot is for another type";
            if (std::ranges::none_of(tint.textures, [](const auto& path) { return path.has_value(); })) return "it has no texture";
            if (tint.type == TintType::kPalette &&
                std::ranges::none_of(tint.colors, [](const auto& color) { return fusionframework::forms::LookupForm<RE::BGSColorForm>(color.form.id, color.form.plugin) != nullptr; }))
                return "none of its colours is loaded";
            if (auto why = Fits(tint, own); !why.empty()) return why;
            Template* entry;
            if (tint.type == TintType::kPalette) entry = Palette::Create(tint.id);
            else entry = TextureSet::Create(tint.id);
            if (!entry) return "out of memory";
            entry->slot = static_cast<RE::BGSCharacterTint::EntrySlot>(*tint.slot);
            Fill(*entry, tint);
            // Every face of the race starts with an entry's default, which for a palette is its first colour's.
            if (tint.type == TintType::kTextureSet) static_cast<TextureSet*>(entry)->defaultValue = 0;
            else if (auto& colors = static_cast<Palette*>(entry)->colorValues; colors[0].value > 0) {
                const auto first = colors[0];
                colors.push_back(first);
                std::ranges::rotate(colors.begin(), colors.end() - 1, colors.end());
                colors[0].value = 0;
            }
            group->entries.push_back(entry);
            g_makeup.emplace(&race, female, tint.id);
            return {};
        }

        void AddGroup(Groups& groups, const TintGroup& added) {
            using Group = RE::BGSCharacterTint::Template::Group;
            std::uint32_t last{};
            for (auto* group : groups.groups) {
                if (!group) continue;
                last = std::max(last, group->chargenIndex);
                if (group->id != added.id) continue;
                group->name = std::string_view(added.name);
                return;
            }
            auto* memory = RE::malloc(sizeof(Group));
            if (!memory) return;
            std::memset(memory, 0, sizeof(Group));
            auto* group = new (memory) Group{};
            group->name = std::string_view(added.name);
            group->id = added.id;
            group->chargenIndex = last + 1;
            groups.groups.push_back(group);
        }

        template <class Use>
        void ForEachSex(const std::string& name, Use&& use) {
            auto* race = RaceOf(name);
            for (const bool female : {false, true})
                if (auto* face = race ? race->faceRelatedData[female] : nullptr; face && face->tintingTemplate) use(*race, female, *face->tintingTemplate);
        }

        void ReadMakeup() {
            ForEachPack("Tints", "categories.json", [](std::string_view, std::string_view text) {
                const auto pack = ParseTints(text);
                if (!pack) return false;
                for (const auto& block : *pack)
                    ForEachSex(block.race, [&](RE::TESRace&, bool female, Groups& groups) {
                        for (const auto& group : block.groups)
                            if (group.sexes[female]) AddGroup(groups, group);
                    });
                return true;
            });
            std::map<const Groups*, Shapes> shapes;  // the game's, before any pack's
            ForEachPack("Tints", "templates.json", [&](std::string_view plugin, std::string_view text) {
                const auto pack = ParseTints(text);
                if (!pack) return false;
                std::size_t added{};
                std::vector<std::string> refused;
                for (const auto& block : *pack)
                    ForEachSex(block.race, [&](RE::TESRace& race, bool female, Groups& groups) {
                        const auto [own, first] = shapes.try_emplace(&groups);
                        if (first) own->second = OwnShapes(groups, race.faceRelatedData[female]->defaultFaceDetailsTextureSet);
                        for (const auto& tint : block.tints) {
                            if (!tint.sexes[female]) continue;
                            if (const auto why = AddTint(race, female, groups, tint, own->second); why.empty()) ++added;
                            else refused.push_back(std::format("{}: {}", tint.id, why));
                        }
                    });
                spdlog::info("looks menu: {} makeup entries from {}, {} refused", added, plugin, refused.size());
                for (std::size_t i = 0; i < std::min<std::size_t>(refused.size(), 10); ++i) spdlog::warn("looks menu: makeup {}", refused[i]);
                return true;
            });
        }
    }

    bool HasMakeup() { return !g_makeup.empty(); }

    std::vector<body::Makeup> KeptMakeup(const RE::TESNPC& npc, const std::vector<body::Makeup>& before) {
        std::vector<body::Makeup> worn;
        if (npc.tintingData)
            for (auto* tint : npc.tintingData->entriesA) {
                if (!tint || !tint->tintingValue || !IsPackMakeup(npc, tint->idLink)) continue;
                body::Makeup makeup{.id = tint->idLink, .value = tint->tintingValue};
                if (tint->GetType() == RE::BGSCharacterTint::EntryType::kPalette) {
                    const auto* palette = static_cast<RE::BGSCharacterTint::PaletteEntry*>(tint);
                    makeup.color = palette->tintingColor;
                    makeup.swatch = palette->swatchID;
                }
                worn.push_back(makeup);
            }
        return body::KeptMakeup(before, std::move(worn), [&](std::uint16_t id) { return IsPackMakeup(npc, id); });
    }

    bool RestoreMakeup(RE::TESNPC& npc, const std::vector<body::Makeup>& kept) {
        bool changed{};
        auto* player = RE::PlayerCharacter::GetSingleton();
        for (const auto& makeup : kept) {
            const auto id = static_cast<std::int16_t>(makeup.id);
            if (!makeup.value || !IsPackMakeup(npc, makeup.id)) continue;
            const auto wear = [&](auto* owner) {
                // The game gives a loaded face every entry of its race, those not saved at nothing.
                const auto* on = owner->tintingData ? owner->tintingData->GetEntryByID(id) : nullptr;
                if (on && on->tintingValue) return;
                owner->SetTintingData(id, static_cast<float>(makeup.value) / 100.0F, makeup.color);
                auto* tint = owner->tintingData ? owner->tintingData->GetEntryByID(id) : nullptr;
                if (!tint) return;
                tint->tintingValue = makeup.value;
                if (tint->GetType() == RE::BGSCharacterTint::EntryType::kPalette) static_cast<RE::BGSCharacterTint::PaletteEntry*>(tint)->swatchID = makeup.swatch;
                changed = true;
            };
            wear(&npc);
            if (player && player->GetNPC() == &npc) wear(player);
        }
        if (changed) npc.AddChange(0x800);  // the face
        return changed;
    }

    void Install() {
        HookStartFace();
        GuardRegionPick();
        if (body::LooksMenuRuns()) return;
        fusionframework::hooks::Install({ids::Face::InitializeChargen, reinterpret_cast<void*>(&Initialize), reinterpret_cast<void**>(&g_initialize)}, "looks menu lists");
        ReadHairColors();
        ReadMakeup();
        if (settings::Effective()->GetString("LooksMenu", "sFaceTextures", "1024") == "2048") g_faceSize = 2048;
        if (g_luts.empty()) return;
        const std::array hooks{
            fusionframework::hooks::Hook{ids::Face::PrepareHeadPartForShaders, reinterpret_cast<void*>(&PrepareHeadPart), reinterpret_cast<void**>(&g_prepareHeadPart)},
            fusionframework::hooks::Hook{ids::Face::CreateHead, reinterpret_cast<void*>(&CreateHead), reinterpret_cast<void**>(&g_createHead)}};
        if (fusionframework::hooks::Install(hooks, "looks menu hair colours")) spdlog::info("looks menu: {} hair colours in packs", g_luts.size());
    }
}
