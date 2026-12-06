#include "pch.h"
#include "GameIDs.h"
#include "looks/core/LooksPresets.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Paths.h"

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
            ref.plugin = file->filename;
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
            auto* form = fusionframework::forms::LookupForm<T>(ref.id, ref.plugin);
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

        fs::path Folder() { return fusionframework::paths::GameRoot() / fs::path(kFolder); }

        fs::path FileFor(std::string_view name) {
            const auto clean = SanitizeName(name);
            return clean ? Folder() / (*clean + ".toml") : fs::path{};
        }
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
            if (!part) continue;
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

    bool Apply(RE::IMenu& looksMenu, const Preset& preset) {
        auto* chargen = Chargen();
        auto* npc = chargen ? chargen->targetNPC : nullptr;
        if (!npc) {
            spdlog::warn("looks preset: no edited character, nothing applied");
            return false;
        }

        const auto race = RefOf(npc->GetFormRace(), -1);
        if (preset.female != npc->IsFemale() || !SamePlugin(race.plugin, preset.race.plugin) || race.id != preset.race.id) {
            spdlog::warn("looks preset: refused, it is for a different race or sex than the edited character");
            return false;
        }

        auto& menu = static_cast<RE::LooksMenu&>(looksMenu);

        // Head parts through the menu's own ChangeHeadPart, which keeps the NPC's part list and the chargen state in step.
        const REL::Relocation<bool (*)(RE::LooksMenu*, int, std::uint32_t)> changeHeadPart{ids::LooksMenu::ChangeHeadPart};
        for (int type = 0; type < kHeadPartTypes; ++type) {
            const auto& list = chargen->headParts[type];
            if (list.empty()) continue;
            const auto saved = std::ranges::find(preset.headParts, type, &Preset::HeadPartRef::type);
            int index = -1;
            if (saved != preset.headParts.end()) index = Resolve<RE::BGSHeadPart>(saved->form, list, "head part");
            else index = IndexOf(list, nullptr);  // the list's "$None" entry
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

        // Sliders absent from the preset go back to default: zeroed morphs, removed sculpt entries.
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
        for (const auto& region : preset.regions) {
            RE::BGSCharacterMorph::Transform xf;
            xf.position = {region.position[0], region.position[1], region.position[2]};
            xf.rotation = {region.rotation[0], region.rotation[1], region.rotation[2]};
            xf.scale = {region.scale[0], region.scale[1], region.scale[2]};
            npc->SetFacialBoneRegionTransform(region.region, xf);
        }

        if (npc->morphRegionSliderValues)
            for (std::uint32_t i = 0; i < preset.bodyMorphs.size() && i < npc->morphRegionSliderValues->size(); ++i)
                (*npc->morphRegionSliderValues)[i] = preset.bodyMorphs[i];
        npc->morphWeight = {preset.weight[0], preset.weight[1], preset.weight[2]};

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

        chargen->needsFullUpdate = true;
        npc->AddChange(kFaceChange | kBodyChange);
        menu.LoadCharacterParameters();
        return true;
    }

    std::vector<std::string> List() {
        std::vector<std::string> names;
        std::error_code error;
        for (fs::directory_iterator it(Folder(), error), end; !error && it != end; it.increment(error)) {
            const auto& path = it->path();
            if (!it->is_regular_file(error) || !SamePlugin(path.extension().string(), ".toml")) continue;
            const auto stem = path.stem().string();
            if (SanitizeName(stem) == stem) names.push_back(stem);
        }
        std::ranges::sort(names);
        return names;
    }

    bool Save(std::string_view name, const Preset& preset) {
        const auto path = FileFor(name);
        if (path.empty()) return false;
        if (!fusionframework::config::WriteFile(path, Serialize(preset))) {
            spdlog::error("looks preset: could not write {}", path.string());
            return false;
        }
        return true;
    }

    bool Delete(std::string_view name) {
        const auto path = FileFor(name);
        std::error_code error;
        return !path.empty() && fs::remove(path, error);
    }

    std::optional<Preset> Load(std::string_view name) {
        const auto path = FileFor(name);
        if (path.empty()) return std::nullopt;
        std::error_code error;
        if (fs::file_size(path, error) > kMaxTextBytes || error) return std::nullopt;
        const auto text = fusionframework::config::ReadFile(path);
        if (!text) return std::nullopt;
        auto preset = Parse(*text);
        if (!preset) spdlog::warn("looks preset: {} is not a valid preset", path.string());
        return preset;
    }
}
