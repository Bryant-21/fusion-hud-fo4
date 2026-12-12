#include "pch.h"
#include "looks/BodyMorphs.h"
#include "GameIDs.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"
#include "looks/Body.h"
#include "looks/BodyFiles.h"
#include "looks/core/BodyGen.h"

#include <RE/B/BSGeometry.h>
#include <RE/B/BSShaderResourceManager.h>
#include <RE/B/BSTriShape.h>
#include <RE/B/BSVisit.h>
#include <RE/N/NiNode.h>
#include <RE/N/NiStringExtraData.h>

#include <functional>
#include <mutex>
#include <random>
#include <set>

namespace fusionhud::looks::body::morphs {
    namespace {
        constexpr std::uint32_t kVersion = 1, kPowerArmorRace = 0x01D31E, kPlayer = 0x14;
        constexpr std::size_t kMaxCachedBytes = 256 << 20;

        bool g_installed{};
        MorphSliders g_sliders;
        Bodies g_bodies;
        MorphRecords g_absent;  // of characters whose plugin is not loaded: written back
        std::unordered_map<std::uint32_t, std::optional<ByName<float>>> g_unshown;  // what a script's change not shown yet replaced; none: some of it shows
        std::mutex g_mutex;     // all three: parts are also built off the main thread, and scripts run on their own

        struct Assigned {
            std::optional<bool> female;
            const RE::TESRace* race{};
            const RE::TESFile* file{};
            std::size_t line;
        };
        // Written once, before any body is built with them.
        gen::Files g_gen;
        std::unordered_map<std::uint32_t, std::array<std::ptrdiff_t, 2>> g_genForms;  // an NPC's last line of its own, by sex; -1: none
        std::vector<Assigned> g_genAll;

        std::ptrdiff_t LineOf(const RE::TESNPC& npc, bool female) {
            const auto own = g_genForms.find(npc.GetFormID());
            auto line = own == g_genForms.end() ? -1 : own->second[female];
            for (const auto& all : g_genAll | std::views::reverse) {
                if (static_cast<std::ptrdiff_t>(all.line) < line) break;
                if ((!all.female || *all.female == female) && (!all.race || all.race == npc.GetFormRace()) && (!all.file || all.file == npc.GetFile(0))) {
                    line = static_cast<std::ptrdiff_t>(all.line);
                    break;
                }
            }
            return line;
        }

        // A spawned character is made from another NPC, whose body it has.
        std::ptrdiff_t LineFor(const RE::TESNPC& npc, bool female) {
            const auto* at = &npc;
            for (int depth = 0; depth < 8; ++depth) {
                const auto* above = at->baseTemplateForm ? at->baseTemplateForm->As<RE::TESNPC>() : nullptr;
                if (!above) above = at->faceNPC;
                const bool spawned = at->GetFormID() >> 24 == 0xFF;
                if (!spawned || !above)
                    if (const auto line = LineOf(*at, female); line >= 0) return line;
                if (!above || above == at) return -1;
                at = above;
            }
            return -1;
        }

        const gen::Choice* ChoiceFor(const RE::TESObjectREFR& actor, const RE::TESNPC& npc) {
            if (g_gen.assignments.empty() || actor.GetFormID() == kPlayer) return nullptr;
            const auto line = LineFor(npc, npc.IsFemale());
            return line < 0 ? nullptr : &g_gen.assignments[static_cast<std::size_t>(line)].choice;
        }

        ByName<float> Rolled(const RE::TESObjectREFR& actor, const RE::TESNPC& npc) {
            const auto* choice = ChoiceFor(actor, npc);
            return choice ? gen::Roll(*choice, {gen::Seed(TextOf(&actor), npc.IsFemale())}) : ByName<float>{};
        }

        const RE::TESNPC* BaseOf(const RE::TESObjectREFR& actor) {
            const auto* base = actor.data.objectReference;
            return base ? base->As<RE::TESNPC>() : nullptr;
        }

        // g_mutex held. Null: none that is this character's.
        const MorphRecord* RecordOf(const RE::TESObjectREFR& actor, const RE::TESNPC& npc) {
            const auto at = g_bodies.find(actor.GetFormID());
            return at != g_bodies.end() && at->second.record.base == BaseText(actor, npc) ? &at->second.record : nullptr;
        }

        ByName<float> ShownOn(const RE::TESObjectREFR& actor, const RE::TESNPC& npc) {
            {
                std::lock_guard lock(g_mutex);
                if (const auto unshown = g_unshown.find(actor.GetFormID()); unshown != g_unshown.end()) unshown->second.reset();
                if (const auto* record = RecordOf(actor, npc); record && record->set[npc.IsFemale()]) return Shown(record->values[npc.IsFemale()]);
            }
            return Rolled(actor, npc);
        }

        struct Files {
            std::mutex mutex;
            std::unordered_map<std::string, std::shared_ptr<const TriFile>> known;  // null: none, or no morph file
            std::set<std::string> warned;
            std::size_t bytes{};
        };
        Files& Cache() {
            static Files files;
            return files;
        }

        std::shared_ptr<const TriFile> FileAt(const std::string& path) {
            auto& cache = Cache();
            {
                std::lock_guard lock(cache.mutex);
                if (const auto at = cache.known.find(path); at != cache.known.end()) return at->second;
            }
            std::shared_ptr<const TriFile> file;
            if (const auto text = ReadGameFile("Meshes\\" + path, kMaxTriBytes)) {
                const auto bytes = std::as_bytes(std::span(*text));
                file = TriFile::Parse({bytes.begin(), bytes.end()});
            }
            if (!file) spdlog::info("looks menu: no body morphs in {}, which a mesh names", path);
            std::lock_guard lock(cache.mutex);
            if (cache.bytes > kMaxCachedBytes) cache.known.clear(), cache.bytes = 0;
            if (cache.known.try_emplace(path, file).second && file) cache.bytes += file->size();
            return file;
        }

        // The part is a clone nobody draws yet, but it shares its vertices with every other of that model.
        bool MoveShape(RE::BSGeometry& geometry, const TriFile& file, const TriFile::Shape& morphs, const ByName<float>& values, const std::string& path) {
            const auto* shape = geometry.IsTriShape();
            const auto* drawn = static_cast<const RE::BSGraphics::TriShape*>(geometry.rendererData);
            if (!shape || geometry.IsDynamicTriShape() || !geometry.skinInstance || !drawn) return false;
            const auto* vertices = drawn->vertexBuffer;
            auto* indices = drawn->indexBuffer;
            const auto desc = geometry.vertexDesc.desc;
            const std::size_t count = shape->numVertices, stride = VertexFormat(desc).stride, corners = std::size_t{shape->numTriangles} * 3;
            if (drawn->vertexDesc.desc != desc || !vertices || !vertices->data || vertices->invalidCpuData || vertices->dataSize < count * stride || !indices || !indices->data ||
                indices->invalidCpuData || indices->dataSize < corners * sizeof(std::uint16_t))
                return false;
            const auto offsets = file.Offsets(morphs, values, count);
            if (offsets.empty()) {
                if (morphs.vertices > count) {
                    auto& cache = Cache();
                    std::lock_guard lock(cache.mutex);
                    if (cache.warned.emplace(path + geometry.name.c_str()).second)
                        spdlog::warn("looks menu: {} was made for another mesh than the one installed ({} has {} vertices, it needs {}); build that body or outfit in BodySlide again",
                                     path, geometry.name.c_str(), count, morphs.vertices);
                }
                return false;
            }
            const auto moved = Moved({static_cast<const std::byte*>(vertices->data), count * stride}, desc, {static_cast<const std::uint16_t*>(indices->data), corners}, offsets);
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            auto* resources = RE::BSShaderResourceManager::GetSingleton();
            if (!moved || !renderer || !resources) return false;
            auto size = static_cast<std::uint32_t>(moved->size());
            auto* own = renderer->CreateTriShape(size, moved->data(), desc, indices);
            if (!own) return false;
            resources->DecRefTriShape(std::exchange(geometry.rendererData, own));
            float farthest = 0;
            for (const auto& offset : offsets) farthest = std::max(farthest, Dot(offset, offset));
            geometry.modelBound.fRadius += std::sqrt(farthest);
            return true;
        }

        void MovePart(const RE::BipedAnim& biped, RE::NiNode& part) {
            const auto* extra = part.GetExtraData("BODYTRI");
            const auto* type = extra ? extra->GetRTTI() : nullptr;
            if (!type || std::string_view(type->GetName()) != "NiStringExtraData") return;
            const auto reference = biped.actorRef.get();
            const auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            const auto* npc = actor ? BaseOf(*actor) : nullptr;
            if (!npc || !actor->race || actor->race->formID == kPowerArmorRace) return;
            const auto values = ShownOn(*actor, *npc);
            if (values.empty()) return;
            const auto path = TriPath(static_cast<const RE::NiStringExtraData*>(extra)->GetValue().c_str());
            const auto file = path.empty() ? nullptr : FileAt(path);
            if (!file) return;
            std::set<std::string_view> done;
            std::size_t shapes{};
            RE::BSVisit::TraverseScenegraphGeometries(&part, [&](RE::BSGeometry* geometry) {
                const std::string_view name(geometry->name.c_str());
                if (const auto* morphs = file->Find(name); morphs && done.insert(name).second) shapes += MoveShape(*geometry, *file, *morphs, values, path);
                return RE::BSVisitControl::kContinue;
            });
            static std::once_flag logged;
            if (shapes) std::call_once(logged, [&] { spdlog::info("looks menu: first body morphed: {} of {:08X}, {} shapes", path, actor->GetFormID(), shapes); });
        }

        RE::NiAVObject* (*g_apply)(RE::BipedAnim*, RE::NiNode*, std::int32_t, bool){};

        RE::NiAVObject* Apply(RE::BipedAnim* biped, RE::NiNode* part, std::int32_t slot, bool firstPerson) {
            if (biped && part && slot >= 0) MovePart(*biped, *part);
            return g_apply(biped, part, slot, firstPerson);
        }

        std::uint32_t FormIDOf(const std::string& text) {
            const auto ref = ParseForm(text);
            return !ref ? 0 : ref->plugin.empty() ? ref->id : fusionframework::forms::LookupFormID(ref->id, body::EnginePlugin(ref->plugin));
        }

        void AssignList(const RE::TESForm* form, std::optional<bool> female, std::size_t line, std::set<const RE::TESForm*>& seen) {
            if (!form || !seen.insert(form).second) return;
            if (form->Is(RE::ENUM_FORM_ID::kNPC_)) {
                auto& lines = g_genForms.try_emplace(form->GetFormID(), std::array<std::ptrdiff_t, 2>{-1, -1}).first->second;
                for (std::size_t sex = 0; sex < 2; ++sex)
                    if (!female || *female == (sex == 1)) lines[sex] = static_cast<std::ptrdiff_t>(line);
            } else if (const auto* list = form->As<RE::TESLevCharacter>(); list && list->leveledLists) {
                for (std::size_t i = 0; i < list->baseListCount; ++i) AssignList(list->leveledLists[i].form, female, line, seen);
            }
        }

        void ReadBodyGen() {
            constexpr auto kLoose = "Data/F4SE/Plugins/F4EE/BodyGen/Loose";
            const auto templates = [](std::string_view text) { return g_gen.ReadTemplates(text), true; };
            const auto assignments = [](std::string_view text) { return g_gen.ReadAssignments(text), true; };
            ReadPluginPacks("BodyGen", "templates.ini", templates);
            ReadPluginPacks("BodyGen", "morphs.ini", assignments);
            ReadFolder(kLoose, L"_templates.ini", templates);
            ReadFolder(kLoose, L"_morphs.ini", assignments);
            if (g_gen.assignments.empty()) return;
            std::map<std::string, const RE::TESRace*> races;
            if (auto* data = RE::TESDataHandler::GetSingleton())
                for (const auto* race : data->GetFormArray<RE::TESRace>())
                    if (race) races.emplace(Lower(race->GetFormEditorID()), race);
            for (std::size_t line = 0; line < g_gen.assignments.size(); ++line) {
                const auto& target = g_gen.assignments[line].target;
                if (target.form) {
                    std::set<const RE::TESForm*> seen;
                    AssignList(fusionframework::forms::LookupForm(target.form, target.plugin), target.female, line, seen);
                    continue;
                }
                Assigned all{.female = target.female, .line = line};
                if (!target.plugin.empty() && !(all.file = fusionframework::forms::LoadedFile(target.plugin))) continue;
                if (!target.race.empty()) {
                    const auto race = races.find(Lower(target.race));
                    if (race == races.end()) continue;
                    all.race = race->second;
                }
                g_genAll.push_back(all);
            }
        }

        // g_mutex held.
        MorphValues Current(const RE::Actor& actor, const RE::TESNPC& npc, bool female) {
            MorphValues out;
            if (const auto* record = RecordOf(actor, npc); record && record->set[female]) out = record->values[female];
            else if (female == npc.IsFemale()) SetOwnMorphs(out, Rolled(actor, npc));
            return out;
        }

        // g_mutex held.
        void Put(const RE::Actor& actor, const RE::TESNPC& npc, bool female, MorphValues values) {
            auto& body = g_bodies[actor.GetFormID()];
            if (body.actor.empty() || !RecordOf(actor, npc)) body = {TextOf(&actor), {.base = BaseText(actor, npc)}};
            body.record.set[female] = !values.empty() || (female == npc.IsFemale() && ChoiceFor(actor, npc));
            body.record.values[female] = std::move(values);
            if (body.record.Empty()) g_bodies.erase(actor.GetFormID());
        }

        // g_mutex held, before a script's change.
        void NoteShown(const RE::Actor& actor, const RE::TESNPC& npc) { g_unshown.try_emplace(actor.GetFormID(), Shown(Current(actor, npc, npc.IsFemale()))); }

        void Change(RE::Actor* actor, bool female, const std::function<void(MorphValues&)>& change) {
            const auto* npc = actor ? BaseOf(*actor) : nullptr;
            if (!npc) return;
            std::lock_guard lock(g_mutex);
            const auto before = Current(*actor, *npc, female);
            auto values = before;
            change(values);
            if (values == before) return;
            NoteShown(*actor, *npc);
            Put(*actor, *npc, female, std::move(values));
        }

        MorphValues ScriptValues(RE::Actor* actor, bool female) {
            const auto* npc = actor ? BaseOf(*actor) : nullptr;
            if (!npc) return {};
            std::lock_guard lock(g_mutex);
            return Current(*actor, *npc, female);
        }

        void Update(RE::Actor* actor) {
            const auto* npc = actor ? BaseOf(*actor) : nullptr;
            if (!npc) return;
            {
                std::lock_guard lock(g_mutex);
                const auto before = g_unshown.extract(actor->GetFormID());
                if (!before || (before.mapped() && *before.mapped() == Shown(Current(*actor, *npc, npc->IsFemale())))) return;
            }
            F4SE::GetTaskInterface()->AddTask([actor = RE::NiPointer<RE::Actor>(actor)] { Show(*actor); });
        }

        // Takes the values off; `roll`: for a body of BodyGen's the character has not had yet.
        void Reset(RE::Actor* actor, bool female, bool roll) {
            const auto* npc = actor ? BaseOf(*actor) : nullptr;
            if (!npc) return;
            std::lock_guard lock(g_mutex);
            NoteShown(*actor, *npc);
            MorphValues values;
            if (const auto* choice = roll ? ChoiceFor(*actor, *npc) : nullptr) SetOwnMorphs(values, gen::Roll(*choice, {std::random_device{}()}));
            Put(*actor, *npc, female, std::move(values));
        }
    }

    bool RegisterScript(RE::BSScript::IVirtualMachine* vm) {
        // Not LooksMenuInstalled(): no plugin is loaded yet.
        if (GetModuleHandleW(L"f4ee.dll")) return true;
        using Global = std::monostate;
        using Text = RE::BSFixedString;
        constexpr auto kScript = "BodyGen";
        vm->BindNativeMethod(kScript, "SetMorph", +[](Global, RE::Actor* actor, bool female, Text morph, RE::BGSKeyword* keyword, float value) {
            Change(actor, female, [&](auto& values) { SetMorph(values, morph.c_str(), TextOf(keyword), value); });
        });
        vm->BindNativeMethod(kScript, "GetMorph", +[](Global, RE::Actor* actor, bool female, Text morph, RE::BGSKeyword* keyword) {
            return MorphOf(ScriptValues(actor, female), morph.c_str(), TextOf(keyword));
        });
        vm->BindNativeMethod(kScript, "RemoveMorphsByName", +[](Global, RE::Actor* actor, bool female, Text morph) {
            Change(actor, female, [&](auto& values) {
                if (const auto at = values.find(morph.c_str()); at != values.end()) values.erase(at);
            });
        });
        vm->BindNativeMethod(kScript, "RemoveMorphsByKeyword", +[](Global, RE::Actor* actor, bool female, RE::BGSKeyword* keyword) {
            Change(actor, female, [&](auto& values) { RemoveKeyword(values, TextOf(keyword)); });
        });
        vm->BindNativeMethod(kScript, "RemoveAllMorphs", +[](Global, RE::Actor* actor, bool female) { Reset(actor, female, false); });
        vm->BindNativeMethod(kScript, "GetKeywords", +[](Global, RE::Actor* actor, bool female, Text morph) {
            std::vector<RE::BGSKeyword*> out;
            const auto values = ScriptValues(actor, female);
            if (const auto at = values.find(morph.c_str()); at != values.end())
                for (const auto& keyword : at->second | std::views::keys) {
                    auto* form = keyword.empty() ? nullptr : RE::TESForm::GetFormByID<RE::BGSKeyword>(FormIDOf(keyword));
                    if (form || keyword.empty()) out.push_back(form);
                }
            return out;
        });
        vm->BindNativeMethod(kScript, "GetMorphs", +[](Global, RE::Actor* actor, bool female) {
            std::vector<Text> out;
            for (const auto& morph : ScriptValues(actor, female) | std::views::keys) out.emplace_back(morph);
            return out;
        });
        vm->BindNativeMethod(kScript, "RegenerateMorphs", +[](Global, RE::Actor* actor, bool update) {
            const auto* npc = actor ? BaseOf(*actor) : nullptr;
            if (!npc) return;
            Reset(actor, npc->IsFemale(), true);
            if (update) Update(actor);
        });
        vm->BindNativeMethod(kScript, "UpdateMorphs", +[](Global, RE::Actor* actor) { Update(actor); });
        vm->BindNativeMethod(kScript, "ClearAll", +[](Global) {
            std::lock_guard lock(g_mutex);
            for (const auto id : g_bodies | std::views::keys)
                if (const auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id))
                    if (const auto* npc = BaseOf(*actor)) NoteShown(*actor, *npc);
            g_bodies.clear();
            g_absent.clear();
        });
        const auto wear = [](RE::Actor* actor, std::string id) {
            F4SE::GetTaskInterface()->AddTask([actor = RE::NiPointer<RE::Actor>(actor), id = std::move(id)] {
                auto* npc = actor->GetNPC();
                if (!npc || SkinOf(*npc) == id) return;
                SetSkin(*npc, id);
                Rebuild(*npc);
            });
        };
        static constexpr auto kWear = wear;
        vm->BindNativeMethod(kScript, "SetSkinOverride", +[](Global, RE::Actor* actor, Text id) {
            const auto* npc = actor ? actor->GetNPC() : nullptr;
            if (!npc || !HasSkin(*npc, id.c_str())) return false;
            kWear(actor, id.c_str());
            return true;
        });
        vm->BindNativeMethod(kScript, "RemoveSkinOverride", +[](Global, RE::Actor* actor) {
            if (!actor || !actor->GetNPC()) return false;
            kWear(actor, "");
            return true;
        });
        return true;
    }

    bool CanMorph(const RE::Actor& actor) { return g_installed && !RE::PowerArmor::ActorInPowerArmor(actor); }

    const MorphSliders& Sliders() { return g_sliders; }

    MorphValues ValuesOf(const RE::Actor& actor) {
        const auto* npc = BaseOf(actor);
        if (!npc) return {};
        std::lock_guard lock(g_mutex);
        return Current(actor, *npc, npc->IsFemale());
    }

    void SetValues(const RE::Actor& actor, MorphValues values) {
        const auto* npc = BaseOf(actor);
        if (!npc) return;
        std::lock_guard lock(g_mutex);
        Put(actor, *npc, npc->IsFemale(), std::move(values));
    }

    void Show(RE::Actor& actor) {
        if (!CanMorph(actor) || !actor.Get3D() || (actor.GetFormID() != kPlayer && actor.IsDead(true))) return;
        constexpr std::uint32_t kFaceFlags = 0xC;
        // All parts, as for a change of sex: else the engine keeps those that stay the same, meshes and all.
        REL::Relocation<void (*)(RE::Actor*, bool, std::uint32_t, bool, std::uint32_t)> reset{ids::Body::Reset3D};
        reset(&actor, true, 0, true, kFaceFlags);
    }

    Bodies All() {
        std::lock_guard lock(g_mutex);
        return g_bodies;
    }

    void Restore(const Bodies& bodies) {
        std::set<std::uint32_t> changed;
        {
            std::lock_guard lock(g_mutex);
            const auto differ = [&](const Bodies& a, const Bodies& b) {
                for (const auto& [id, body] : a)
                    if (const auto at = b.find(id); at == b.end() || at->second.record != body.record) changed.insert(id);
            };
            differ(g_bodies, bodies);
            differ(bodies, g_bodies);
            g_bodies = bodies;
        }
        for (const auto id : changed)
            if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id)) Show(*actor);
    }

    void Adopt(RE::Actor& player, const RE::Actor& woman) {
        {
            std::lock_guard lock(g_mutex);
            const auto hers = g_bodies.find(woman.GetFormID());
            if (hers == g_bodies.end() || hers->second.record.values[1].empty()) return;
            const auto values = hers->second.record.values[1];
            auto& body = g_bodies[player.GetFormID()];
            body.actor = TextOf(&player);
            body.record.values[1] = values;
            body.record.set[1] = true;
        }
        Show(player);
    }

    void Save(const F4SE::SerializationInterface* serial) {
        auto records = g_absent;
        {
            std::lock_guard lock(g_mutex);
            for (const auto& [id, body] : g_bodies) records[body.actor] = body.record;
        }
        if (records.empty()) return;
        const auto text = EncodeMorphs(records);
        if (text.size() > kMaxMorphRecordBytes || !serial->OpenRecord(kCosaveRecord, kVersion) ||
            !serial->WriteRecordData(text.data(), static_cast<std::uint32_t>(text.size())))
            spdlog::error("looks menu: could not save body morphs");
    }

    void Load(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length) {
        std::string text(version == kVersion && length <= kMaxMorphRecordBytes ? length : 0, '\0');
        auto records = !text.empty() && serial->ReadRecordData(text.data(), length) == length ? DecodeMorphs(text) : std::nullopt;
        if (!records) {
            spdlog::error("looks menu: invalid co-save record; characters have no body morphs");
            return;
        }
        std::lock_guard lock(g_mutex);
        for (auto& [actor, record] : *records) {
            if (const auto id = FormIDOf(actor)) g_bodies[id] = {actor, std::move(record)};
            else g_absent.emplace(actor, std::move(record));
        }
    }

    void Revert() {
        std::lock_guard lock(g_mutex);
        g_bodies.clear();
        g_absent.clear();
        g_unshown.clear();
    }

    void AfterLoad() {
        std::vector<std::uint32_t> shown;
        {
            std::lock_guard lock(g_mutex);
            for (auto& [id, body] : g_bodies) {
                shown.push_back(id);
                for (auto& values : body.record.values) {
                    std::set<std::string> gone;
                    for (const auto& set : values | std::views::values)
                        for (const auto& keyword : set | std::views::keys)
                            if (!keyword.empty() && !RE::TESForm::GetFormByID<RE::BGSKeyword>(FormIDOf(keyword))) gone.insert(keyword);
                    for (const auto& keyword : gone) RemoveKeyword(values, keyword);
                }
            }
        }
        // Bodies built before the co-save was read.
        for (const auto id : shown)
            if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id)) Show(*actor);
    }

    void Install() {
        static bool tried{};
        if (std::exchange(tried, true)) return;
        if (GetModuleHandleW(L"f4ee.dll")) {
            spdlog::info("looks menu: body morphs left to LooksMenu");
            return;
        }
        const auto site = REL::Relocation<std::uintptr_t>{ids::Body::LoadBipedParts}.address() +
                          (REX::FModule::IsRuntimeOG() ? ids::Body::kApplySkinnedCallOg : ids::Body::kApplySkinnedCallAe);
        const auto target = REL::Relocation<std::uintptr_t>{ids::Body::ApplySkinnedObjects}.address();
        if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8 || site + 5 + *reinterpret_cast<const std::int32_t*>(site + 1) != target) {
            spdlog::error("looks menu: the body-part call differs from the verified runtime; no body morphs");
            return;
        }
        ReadLooksMenuPacks("Sliders", "sliders.json", [](std::string_view text) { return g_sliders.Merge(text); });
        ReadBodyGen();
        g_installed = fusionframework::hooks::Install(fusionframework::hooks::Hook{target, reinterpret_cast<void*>(&Apply), reinterpret_cast<void**>(&g_apply)}, "looks menu body morphs");
        spdlog::info("looks menu: {} body morph sliders, {} BodyGen lines", g_sliders.size(), g_gen.assignments.size());
    }
}
