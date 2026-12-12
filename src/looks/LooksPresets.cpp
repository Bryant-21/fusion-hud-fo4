#include "pch.h"
#include "GameIDs.h"
#include "looks/core/LooksPresets.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Paths.h"
#include "looks/BodyFiles.h"
#include "core/PathText.h"

#include <fstream>
#include <system_error>

namespace fusionhud::looks::presets {
    namespace {
        namespace fs = std::filesystem;
        using HeadPartType = RE::BGSHeadPart::HeadPartType;
        constexpr std::uint32_t kFaceChange = 0x800, kBodyChange = 0x4000;  // TESNPC change flags the chargen update reads
        constexpr int kHeadPartTypes = 10;

        bool SamePlugin(std::string_view a, std::string_view b) {
            return std::ranges::equal(a, b, [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
        }

        FormRef RefOf(const RE::TESForm* form, int index) {
            FormRef ref;
            ref.index = index;
            if (!form) return ref;
            const auto* file = form->GetFile(0);
            if (!file || form->GetFormID() >> 24 == 0xFF) return ref;
            ref.plugin = body::PluginText(file->filename);
            ref.id = form->GetFormID() & (file->IsLight() ? 0xFFF : 0xFFFFFF);
            return ref;
        }

        template <class List>
        int IndexOf(const List& list, const RE::TESForm* form) {
            for (std::uint32_t i = 0; i < list.size(); ++i)
                if (list[i] == form) return static_cast<int>(i);
            return -1;
        }

        // The chargen state of the edited actor, or null outside the LooksMenu.
        RE::BGSChargenUtils* Chargen() { return RE::BGSChargenUtils::GetCurrent(); }

        // Index into `list` of the form `ref` names, or -1 when its plugin is not loaded / the form is not offered. A ref
        // without a plugin falls back to its saved list index.
        template <class T, class List>
        int Resolve(const FormRef& ref, const List& list, std::string_view what) {
            if (ref.plugin.empty()) return ref.index >= 0 && ref.index < static_cast<int>(list.size()) ? ref.index : -1;
            auto* form = fusionframework::forms::LookupForm<T>(ref.id, body::EnginePlugin(ref.plugin));
            if (!form) {
                spdlog::warn("looks preset: {} {}:{:06X} skipped, plugin not loaded or form missing", what, ref.plugin, ref.id);
                return -1;
            }
            const int index = IndexOf(list, form);
            if (index < 0) spdlog::warn("looks preset: {} {}:{:06X} skipped, not offered for this race and sex", what, ref.plugin, ref.id);
            return index;
        }

        void ApplyTints(RE::BGSCharacterTint::Entries* entries, const Preset& preset) {
            if (!entries) return;
            for (auto* entry : entries->entriesA) {
                if (!entry) continue;
                const auto tint = std::ranges::find(preset.tints, entry->idLink, &Preset::Tint::id);
                if (tint == preset.tints.end()) continue;
                entry->tintingValue = static_cast<std::uint8_t>(tint->value);
                if (entry->GetType() == RE::BGSCharacterTint::EntryType::kPalette) {
                    auto* palette = static_cast<RE::BGSCharacterTint::PaletteEntry*>(entry);
                    palette->tintingColor = tint->color;
                    palette->swatchID = static_cast<std::uint16_t>(std::max(tint->swatch, 0));
                }
            }
        }

        fs::path FolderPath(std::string_view folder) { return fusionframework::paths::GameRoot() / fs::path(folder); }

        bool HasExtension(const fs::path& file, const wchar_t* extension) { return _wcsicmp(file.extension().c_str(), extension) == 0; }
    }

    Preset Capture(const RE::TESNPC& npc) {
        Preset preset;
        const auto* chargen = Chargen();
        if (chargen && chargen->targetNPC != &npc) chargen = nullptr;

        const auto* race = npc.GetFormRace();
        preset.race = RefOf(race, -1);
        preset.female = npc.IsFemale();

        // Chargen edits the head part types it offers a list for; without it, the three the stock menu always edits.
        const auto edited = [&](int type) {
            return chargen ? !chargen->headParts[type].empty() : type == 2 || type == 3 || type == 4;
        };
        for (const auto* part : npc.GetHeadParts(false)) {
            if (!part || part->IsExtraPart()) continue;
            const int type = static_cast<int>(part->type.get());
            if (type < 0 || type >= kHeadPartTypes || !edited(type)) continue;
            if (std::ranges::any_of(preset.headParts, [&](const auto& have) { return have.type == type; })) continue;
            preset.headParts.push_back({type, RefOf(part, chargen ? IndexOf(chargen->headParts[type], part) : -1)});
        }

        if (const auto* head = npc.headRelatedData) {
            preset.hairColor = RefOf(head->hairColor, chargen ? IndexOf(chargen->hairColors, head->hairColor) : -1);
            preset.complexion = RefOf(head->faceDetails, chargen && chargen->complexions ? IndexOf(*chargen->complexions, head->faceDetails) : -1);
        }

        if (npc.morphSliderValues)
            for (auto it = npc.morphSliderValues->begin(); it != npc.morphSliderValues->end(); ++it) preset.morphs.push_back({it->first, it->second});
        std::ranges::sort(preset.morphs, {}, &Preset::Morph::key);

        if (npc.facialBoneRegionSliderValues)
            for (auto it = npc.facialBoneRegionSliderValues->begin(); it != npc.facialBoneRegionSliderValues->end(); ++it) {
                const auto& xf = it->second;
                preset.regions.push_back({it->first, {xf.position.x, xf.position.y, xf.position.z}, {xf.rotation.x, xf.rotation.y, xf.rotation.z},
                                          {xf.scale.x, xf.scale.y, xf.scale.z}});
            }
        std::ranges::sort(preset.regions, {}, &Preset::RegionTransform::region);

        if (npc.morphRegionSliderValues)
            for (std::uint32_t i = 0; i < preset.bodyMorphs.size() && i < npc.morphRegionSliderValues->size(); ++i)
                preset.bodyMorphs[i] = (*npc.morphRegionSliderValues)[i];
        preset.weight = {npc.morphWeight.x, npc.morphWeight.y, npc.morphWeight.z};

        if (npc.tintingData)
            for (auto* entry : npc.tintingData->entriesA) {
                if (!entry) continue;
                Preset::Tint tint;
                tint.id = entry->idLink;
                tint.value = entry->tintingValue;
                if (entry->GetType() == RE::BGSCharacterTint::EntryType::kPalette) {
                    const auto* palette = static_cast<const RE::BGSCharacterTint::PaletteEntry*>(entry);
                    tint.color = palette->tintingColor;
                    tint.swatch = palette->swatchID;
                }
                preset.tints.push_back(tint);
            }
        return preset;
    }

    bool Fits(const RE::TESNPC& npc, const Preset& preset) {
        const auto race = RefOf(npc.GetFormRace(), -1);
        return preset.female == npc.IsFemale() && (preset.race.empty() || (SamePlugin(race.plugin, preset.race.plugin) && race.id == preset.race.id));
    }

    bool Apply(RE::IMenu& looksMenu, const Preset& preset, bool face) {
        auto* chargen = Chargen();
        auto* npc = chargen ? chargen->targetNPC : nullptr;
        if (!npc) {
            spdlog::warn("looks preset: no edited character, nothing applied");
            return false;
        }

        if (!Fits(*npc, preset)) {
            spdlog::warn("looks preset: refused, it is for a different race or sex than the edited character");
            return false;
        }

        auto& menu = static_cast<RE::LooksMenu&>(looksMenu);

        // Head parts through the menu's own ChangeHeadPart, which keeps the NPC's part list and the chargen state in step.
        const REL::Relocation<bool (*)(RE::LooksMenu*, int, std::uint32_t)> changeHeadPart{ids::LooksMenu::ChangeHeadPart};
        auto headParts = preset.headParts;
        bool missingPart = false;
        for (auto& part : headParts) {
            if (part.type >= 0) continue;
            if (const auto* form = fusionframework::forms::LookupForm<RE::BGSHeadPart>(part.form.id, body::EnginePlugin(part.form.plugin))) {
                part.type = static_cast<int>(form->type.get());
            } else {
                spdlog::warn("looks preset: head part {}:{:06X} skipped, plugin not loaded or form missing", part.form.plugin, part.form.id);
                missingPart = true;
            }
        }
        for (int type = 0; type < kHeadPartTypes; ++type) {
            const auto& list = chargen->headParts[type];
            if (list.empty()) continue;
            const auto saved = std::ranges::find(headParts, type, &Preset::HeadPartRef::type);
            int index = -1;
            if (saved != headParts.end()) index = Resolve<RE::BGSHeadPart>(saved->form, list, "head part");
            // The list's "$None" entry; a missing part may belong in any slot the preset leaves empty.
            else if (!missingPart) index = IndexOf(list, nullptr);
            if (index >= 0) changeHeadPart(&menu, type, static_cast<std::uint32_t>(index));
        }

        if (auto* head = npc->headRelatedData) {
            if (const auto index = Resolve<RE::BGSColorForm>(preset.hairColor, chargen->hairColors, "hair colour"); index >= 0)
                head->hairColor = chargen->hairColors[index];
            const REL::Relocation<std::uint32_t*> editMode{ids::LooksMenu::EditMode};
            if (*editMode <= 1 && chargen->complexions)
                if (const auto index = Resolve<RE::BGSTextureSet>(preset.complexion, *chargen->complexions, "complexion"); index >= 0)
                    head->faceDetails = (*chargen->complexions)[index];
        }

        if (preset.weight != std::array<float, 3>{}) npc->morphWeight = {preset.weight[0], preset.weight[1], preset.weight[2]};

        if (face) {
            if (npc->morphSliderValues) {
                std::vector<std::uint32_t> stale;
                for (auto it = npc->morphSliderValues->begin(); it != npc->morphSliderValues->end(); ++it) stale.push_back(it->first);
                for (const auto key : stale) npc->SetMorphSliderValue(key, 0.0F);
            }
            for (const auto& morph : preset.morphs) npc->SetMorphSliderValue(morph.key, morph.value);

            if (npc->facialBoneRegionSliderValues) {
                std::vector<std::uint32_t> stale;
                for (auto it = npc->facialBoneRegionSliderValues->begin(); it != npc->facialBoneRegionSliderValues->end(); ++it)
                    if (std::ranges::none_of(preset.regions, [&](const auto& region) { return region.region == it->first; })) stale.push_back(it->first);
                for (const auto key : stale) npc->facialBoneRegionSliderValues->erase(key);
            }
            // The game multiplies the regions by the NPC's intensity, which a save does not hold.
            const auto own = npc->GetFacialBoneMorphIntensity();
            const auto scale = preset.intensity && own > 0.0F ? *preset.intensity / own : 1.0F;
            for (const auto& region : preset.regions) {
                RE::BGSCharacterMorph::Transform xf;
                xf.position = {region.position[0] * scale, region.position[1] * scale, region.position[2] * scale};
                xf.rotation = {region.rotation[0] * scale, region.rotation[1] * scale, region.rotation[2] * scale};
                xf.scale = {region.scale[0] * scale, region.scale[1] * scale, region.scale[2] * scale};
                npc->SetFacialBoneRegionTransform(region.region, xf);
            }

            // The player keeps its own copy of the tints beside the NPC's. SetTintingData adds or (value 0) removes an
            // entry the race's template offers, as the chargen extras setters do, so extras on and off match the preset;
            // ApplyTints then copies the exact value, colour and swatch.
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (player && player->GetNPC() != npc) player = nullptr;
            std::vector<std::uint16_t> stale;
            for (auto* entries : {npc->tintingData, player ? player->tintingData : nullptr})
                if (entries)
                    for (const auto* entry : entries->entriesA)
                        if (entry && std::ranges::find(preset.tints, entry->idLink, &Preset::Tint::id) == preset.tints.end()) stale.push_back(entry->idLink);
            const auto set = [&](std::uint16_t id, float value, std::uint32_t color) {
                npc->SetTintingData(static_cast<std::int16_t>(id), value, color);
                if (player) player->SetTintingData(static_cast<std::int16_t>(id), value, color);
            };
            for (const auto id : stale) set(id, 0.0F, 0xFFFFFFFF);
            for (const auto& tint : preset.tints) set(static_cast<std::uint16_t>(tint.id), static_cast<float>(tint.value) / 100.0F, tint.color);
            ApplyTints(npc->tintingData, preset);
            if (player && player->tintingData != npc->tintingData) ApplyTints(player->tintingData, preset);
        }

        chargen->needsFullUpdate = true;
        npc->AddChange(kFaceChange | kBodyChange);
        menu.LoadCharacterParameters();
        return true;
    }

    std::vector<SavedPreset> List(std::string_view folder) {
        std::vector<SavedPreset> out;
        std::error_code error;
        for (fs::directory_iterator it(FolderPath(folder), error), end; !error && it != end; it.increment(error)) {
            const auto& file = it->path();
            std::error_code status;
            if (!(HasExtension(file, L".json") || (folder == kFolder && HasExtension(file, L".toml"))) || !it->is_regular_file(status)) continue;
            try {
                const auto name = file.stem().u8string();
                out.push_back({std::string(name.begin(), name.end()), file});
            } catch (const std::system_error&) {
                // A name that is not valid Unicode.
            }
        }
        std::ranges::sort(out, {}, &SavedPreset::name);
        return out;
    }

    bool Save(std::string_view name, const Preset& preset) {
        const auto clean = SanitizeName(name);
        // A std::string path would be read in the ANSI code page.
        const auto json = clean ? pathtext::FromUtf8(*clean + ".json") : fs::path{};
        if (json.empty()) return false;
        const auto folder = FolderPath(kFolder);
        if (!fusionframework::config::WriteFile(folder / json, Serialize(preset))) return false;
        std::error_code error;
        fs::remove(folder / fs::path(json).replace_extension(".toml"), error);
        return true;
    }

    bool Delete(const SavedPreset& saved) {
        std::error_code error;
        return saved.file.parent_path() == FolderPath(kFolder) && fs::is_regular_file(saved.file, error) && fs::remove(saved.file, error);
    }

    std::optional<Preset> Load(const SavedPreset& saved) {
        std::optional<Preset> preset;
        try {
            std::error_code error;
            if (const auto size = fs::file_size(saved.file, error); !error && size <= kMaxTextBytes) {
                std::ifstream file(saved.file, std::ios::binary);
                const std::string text(std::istreambuf_iterator<char>(file), {});
                preset = HasExtension(saved.file, L".toml") ? ParseToml(text) : Parse(text);
            }
        } catch (const std::exception&) {
        }
        if (!preset) spdlog::warn("looks preset: '{}' is missing, too large or not a look", saved.name);
        return preset;
    }
}
