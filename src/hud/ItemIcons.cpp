#include "hud/ItemIcons.h"
#include "core/InventoryArt.h"
#include "core/HoverCardRules.h"
#include "hud/ItemTint.h"
#include "fusionui/Paths.h"
#include "fusionui/modern/GameArt.h"
#include "lists/ItemSorter.h"
#include "lists/Lists.h"
#include <atomic>
#include <chrono>
#include "core/ItemGlyphs.h"
#include "core/ItemIconCatalogs.h"
#include "core/PathText.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Paths.h"
#include "fusionframework/icons/Cache.h"
#include "fusionframework/icons/Catalog.h"
#include "fusionframework/ItemRender.h"
#include "hud/Pull.h"
#include "lists/FusionIcons.h"
#include "lists/IconLibraries.h"

#include <RE/B/BSResourceNiBinaryStream.h>
#include <spdlog/spdlog.h>

#include <charconv>
#include <filesystem>
#include <format>
#include <map>
#include <mutex>
#include <unordered_map>

namespace fusionhud::itemicons {
    namespace {
        namespace icons = fusionframework::icons;
        constexpr std::string_view kFolder = "F4SE/Plugins/FusionHUD/icons";
        constexpr std::string_view kCatalogKey = "fhc:", kRenderKey = "fhr:", kGlyphKey = "fhg:";

        // Guards the catalogs and their scaled copies: providers ask for icons from any thread.
        std::mutex mutex;
        InventoryArt fullArt, listArt;
        constexpr std::string_view kUiKey = "fhu:";
        std::atomic_bool startWarmup{};
        std::vector<std::vector<std::string>> encoded;
        std::unordered_map<std::uint32_t, Hit> byForm;
        std::unordered_map<std::uint32_t, icons::Icon> decoded;

        // Through the engine's file system, so a catalog inside a BA2 reads like a loose one.
        std::optional<std::string> Read(const std::string& name) {
            RE::BSResourceNiBinaryStream stream((std::string(kFolder) + "/" + name).c_str());
            if (!stream) return std::nullopt;
            std::string text;
            char buffer[1 << 16];
            while (const auto read = stream.binary_read(buffer, sizeof(buffer))) {
                text.append(buffer, read);
                if (text.size() > icons::kCatalogMaxBytes) {
                    spdlog::warn("item icons: {} is over {} MB; skipped", name, icons::kCatalogMaxBytes >> 20);
                    return std::nullopt;
                }
            }
            return text;
        }

        std::uint64_t revision{};
        icons::IconCache listScaled{1024}, largeScaled{64};

        bool PowerArmor(RE::TESBoundObject& item) {
            const auto* armor = item.As<RE::TESObjectARMO>();
            return armor && (armor->HasKeywordString("ArmorTypePower") || pull::PipboyItemPowerArmor(&item));
        }

        // Locked.
        const icons::Icon* Catalog(std::uint32_t formID, bool weapons) {
            // Caps001: the catalog's render is a blank disc; lists draw the Currency glyph's cap (currency.caps) instead.
            if (formID == 0x0000000F) return nullptr;
            const auto hit = byForm.find(formID);
            if (hit == byForm.end() || (hit->second.fallback && !weapons)) return nullptr;
            auto cached = decoded.find(formID);
            if (cached == decoded.end()) cached = decoded.emplace(formID, icons::DecodeIcon(encoded[hit->second.source][hit->second.icon])).first;
            return cached->second.empty() ? nullptr : &cached->second;
        }

        Runs Copy(const icons::Icon& icon) {
            Runs runs;
            runs.reserve(icon.size());
            for (const auto& run : icon) runs.push_back({run.x, run.y, run.length, run.alpha});
            return runs;
        }

        // Locked.
        const icons::Icon& Scaled(const std::string& key, const icons::Icon& source, int size, int grid) {
            auto& cache = grid == icons::kListIconSize ? listScaled : largeScaled;
            if (const auto* found = cache.Find(key)) return *found;
            cache.Insert(key, icons::Downsample(source, size, grid));
            return *cache.Find(key);
        }

        struct Warmup {
            std::uint32_t item{}, stack{};
            unsigned weapons{}, apparel{};
            std::chrono::steady_clock::time_point next{};
            std::chrono::steady_clock::time_point deadline{};
        };
        std::optional<Warmup> warmup;
        void WarmNext() {
            const auto now = std::chrono::steady_clock::now();
            if (!warmup || now < warmup->next) return;
            if (now > warmup->deadline) {
                warmup.reset();
                return;
            }
            if (Rendering()) return;
            warmup->next = now + std::chrono::milliseconds(20);
            const auto options = lists::Settings();
            if (!options.enabled || !options.icons || itemsorter::Settings().icons != itemsorter::IconStyle::Dynamic ||
                (warmup->weapons >= 12 && warmup->apparel >= 12) || warmup->item >= 512) {
                warmup.reset();
                return;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->inventoryList) return;
            RE::TESBoundObject* object{};
            RE::BSTSmartPointer<RE::ExtraDataList> extra;
            {
                RE::BSAutoReadLock guard{player->inventoryList->rwLock};
                const auto& entries = player->inventoryList->data;
                for (int scanned = 0; scanned < 16 && warmup->item < entries.size(); ++scanned) {
                    const auto& entry = entries[warmup->item];
                    if (entry.object && ((warmup->weapons < 12 && entry.object->As<RE::TESObjectWEAP>()) ||
                                         (warmup->apparel < 12 && entry.object->As<RE::TESObjectARMO>()))) {
                        auto stack = entry.stackData;
                        for (std::size_t i = 0; stack && i < warmup->stack; ++i) stack = stack->nextStack;
                        if (stack && warmup->stack < 12) {
                            ++warmup->stack;
                            object = entry.object;
                            extra = stack->extra;
                            break;
                        }
                    }
                    ++warmup->item;
                    warmup->stack = 0;
                }
                if (warmup->item >= entries.size() && !entries.empty()) warmup.reset();
            }
            if (!object || !warmup) return;
            const auto key = Key(*object, extra.get());
            if (!key.starts_with(kRenderKey)) return;
            if (object->As<RE::TESObjectWEAP>()) ++warmup->weapons;
            else ++warmup->apparel;
        }

        std::optional<int> LoadIndex(std::string_view plugin) {
            const auto* file = fusionframework::forms::LoadedFile(plugin);
            if (!file || file->compileIndex == 0xFF) return std::nullopt;
            return file->compileIndex == 0xFE ? 0xFE * 4096 + file->smallFileCompileIndex : file->compileIndex * 4096;
        }
    }

    void Load() {
        const auto& appearance = fusionui::modern::theme::CurrentAppearance();
        const auto pack = appearance.family == fusionui::modern::theme::Family::Fallout76 ? std::string_view("fo76")
                          : fusionui::modern::art::Pack(appearance.iconSet, appearance.family);
        auto art = LoadInventoryArt(fusionui::AssetDir() / "icons", pack);
        InventoryArt scaled;
        for (const auto& [name, icon] : art)
            scaled.emplace(name, icons::Downsample(icon, icons::kArmorIconSize, icons::kListIconSize));
        std::map<std::string, std::string> names;
        const auto add = [&](std::string name) { names.emplace(Lower(name), std::move(name)); };
        std::error_code error;
        // The engine opens a catalog by its ANSI name: one the code page cannot hold is skipped.
        for (const auto& entry : pathtext::Entries(std::filesystem::path("Data") / kFolder))
            if (auto name = fusionframework::paths::AnsiName(entry.path().filename());
                !name.empty() && entry.is_regular_file(error) && Lower(name).ends_with(".json"))
                add(std::move(name));
        add("fo4.json");
        add("fo76.json");
        add("fo76_power_armor.json");
        if (const auto* data = RE::TESDataHandler::GetSingleton())
            for (const auto* list : {&data->compiledFileCollection.files, &data->compiledFileCollection.smallFiles})
                for (const auto* file : *list)
                    if (file) add(std::string(file->filename) + ".json");

        std::vector<Source> sources;
        std::vector<std::vector<std::string>> pool;
        for (const auto& [lower, name] : names) {
            const auto text = Read(name);
            if (!text) continue;
            try {
                auto catalog = icons::ParseCatalog(nlohmann::json::parse(*text));
                Source source{name, Rank(name, LoadIndex), {}};
                for (auto& form : catalog.forms) source.forms.push_back({std::move(form.plugin), form.objectID, form.icon, form.fallback});
                spdlog::info("item icons: {}: {} icons, {} forms", name, catalog.icons.size(), source.forms.size());
                sources.push_back(std::move(source));
                pool.push_back(std::move(catalog.icons));
            } catch (const std::exception& e) {
                spdlog::warn("item icons: {} skipped: {}", name, e.what());
            }
        }

        std::unordered_map<std::uint32_t, Hit> resolved;
        std::map<std::string, std::size_t> unloaded;
        for (const auto& [key, hit] : Merge(sources)) {
            if (const auto id = fusionframework::forms::LookupFormID(key.second, key.first)) resolved[id] = hit;
            else ++unloaded[key.first];
        }
        for (const auto& [plugin, count] : unloaded) spdlog::info("item icons: {} entries for {}, which isn't loaded", count, plugin);
        // A MISC no catalog names borrows the icon of a catalogued MISC with the same model: catalogs draw a MISC from its
        // model alone (B21_CND's repair kits wear a vanilla tool's mesh, or a converted kit mesh through Tales' override).
        std::size_t borrowed{};
        if (auto* data = RE::TESDataHandler::GetSingleton()) {
            const auto modelOf = [](const RE::TESObjectMISC& misc) {
                const auto* path = static_cast<const RE::TESModel&>(misc).GetModel();
                return ModelKey(path ? path : "");
            };
            std::unordered_map<std::string, std::pair<std::uint32_t, Hit>> byModel;  // lowest FormID wins, for a stable pick
            for (const auto& [id, hit] : resolved)
                if (const auto* misc = RE::TESForm::GetFormByID<RE::TESObjectMISC>(id); misc && !hit.fallback)
                    if (auto key = modelOf(*misc); !key.empty())
                        if (auto [at, fresh] = byModel.try_emplace(std::move(key), id, hit); !fresh && id < at->second.first) at->second = {id, hit};
            for (const auto* misc : data->GetFormArray<RE::TESObjectMISC>())
                if (misc && !resolved.contains(misc->formID))
                    if (const auto at = byModel.find(modelOf(*misc)); at != byModel.end()) {
                        resolved[misc->formID] = at->second.second;
                        ++borrowed;
                    }
        }
        spdlog::info("item icons: {} forms from {} catalogs ({} MISC by model)", resolved.size(), sources.size(), borrowed);
        const std::lock_guard lock(mutex);
        fullArt = std::move(art);
        listArt = std::move(scaled);
        encoded = std::move(pool);
        byForm = std::move(resolved);
        decoded.clear();
        listScaled = icons::IconCache{1024};
        largeScaled = icons::IconCache{64};
    }

    const icons::Icon* ForForm(std::uint32_t formID, bool weapons) {
        const std::lock_guard lock(mutex);
        return Catalog(formID, weapons);
    }

    Runs ListRuns(std::uint32_t formID, bool weapons) {
        const std::lock_guard lock(mutex);
        const auto* icon = Catalog(formID, weapons);
        return icon ? Copy(Scaled(std::format("{}{}", kCatalogKey, formID), *icon, icons::kArmorIconSize, icons::kListIconSize)) : Runs{};
    }

    std::string_view FixedListArt(const RE::TESBoundObject& item) {
        if (item.Is(RE::ENUM_FORM_ID::kAMMO)) return "item.type.ammo";
        if (item.Is(RE::ENUM_FORM_ID::kNOTE)) return "item.type.holotape";
        return {};
    }

    std::string ListArtKey(std::string_view art) {
        const std::lock_guard lock(mutex);
        return listArt.contains(art) ? std::string(kUiKey).append(art) : std::string{};
    }

    std::string Key(RE::TESBoundObject& item, const RE::ExtraDataList* extra, bool request) {
        if (const auto fixed = FixedListArt(item); !fixed.empty()) {
            if (auto key = ListArtKey(fixed); !key.empty()) return key;
        }
        {
            const std::lock_guard lock(mutex);
            if (Catalog(item.formID, false)) return std::format("{}{}", kCatalogKey, item.formID);
        }
        // Outside the lock: the power armor test asks the providers.
        const auto key = fusionframework::itemrender::Key(item, extra, PowerArmor(item), request);
        if (key.empty()) return ListArtKey(hovercard::GlyphIcon(itemtint::GlyphOf(&item)));
        return std::string(kRenderKey) + key;
    }

    std::string GlyphKey(std::string_view name) { return std::string(kGlyphKey).append(name); }

    Lookup Find(std::string_view key, int grid) {
        if (grid != icons::kListIconSize && grid != icons::kArmorIconSize) grid = icons::kListIconSize;
        if (key.starts_with(kUiKey)) {
            const std::lock_guard lock(mutex);
            const auto& art = grid == icons::kListIconSize ? listArt : fullArt;
            const auto it = art.find(key.substr(kUiKey.size()));
            return it == art.end() ? Lookup{} : Lookup{true, false, Copy(it->second)};
        }
        if (key.starts_with(kGlyphKey)) {
            const auto glyph = glyphs::Find(key.substr(kGlyphKey.size()), grid);
            return glyph.empty() ? Lookup{} : Lookup{true, false, Copy(glyph)};
        }
        if (key.starts_with("fhl:")) return iconlibraries::Find(key, grid);
        if (key.starts_with("fil:")) return fusionicons::Find(key, grid);
        const std::string full(key);
        if (key.starts_with(kCatalogKey)) {
            std::uint32_t formID{};
            const auto* first = key.data() + kCatalogKey.size();
            if (std::from_chars(first, key.data() + key.size(), formID).ec != std::errc{}) return {};
            const std::lock_guard lock(mutex);
            const auto* icon = Catalog(formID, false);
            return {true, false, icon ? Copy(Scaled(full, *icon, icons::kArmorIconSize, grid)) : Runs{}};
        }
        if (key.starts_with(kRenderKey)) {
            auto found = fusionframework::itemrender::Find(key.substr(kRenderKey.size()), grid);
            return {found.known, found.pending, Copy(found.icon)};
        }
        return {};
    }

    Lookup Side(RE::TESBoundObject& item, const RE::ExtraDataList* extra) {
        if (!item.As<RE::TESObjectWEAP>()) return {};
        {
            const std::lock_guard lock(mutex);
            if (Catalog(item.formID, false)) return {};
        }
        auto found = fusionframework::itemrender::Side(item, extra);
        return {found.known, found.pending, Copy(found.icon)};
    }

    Lookup Thrown(RE::TESBoundObject& item) {
        if (!item.As<RE::TESObjectWEAP>()) return {};
        const auto key = fusionframework::itemrender::Key(item, nullptr, false);
        return key.empty() ? Lookup{} : Find(std::string(kRenderKey) + key);
    }

    Runs StackRuns(RE::TESBoundObject& item, const RE::ExtraDataList* extra) {
        auto found = Find(Key(item, extra));
        return found.pending && (item.As<RE::TESObjectWEAP>() || item.As<RE::TESObjectARMO>()) ? ListRuns(item.formID, true)
                                                                                         : std::move(found.runs);
    }

    std::uint64_t Revision() {
        const std::lock_guard lock(mutex);
        return revision + fusionframework::itemrender::Revision() + iconlibraries::Revision() + fusionicons::Revision();
    }

    void AfterLoad() { startWarmup = true; }

    void Tick(bool gameplay) {
        fusionframework::itemrender::Tick();
        if (!gameplay) return;
        if (startWarmup.exchange(false)) {
            const auto now = std::chrono::steady_clock::now();
            warmup = Warmup{.next = now + std::chrono::milliseconds(250), .deadline = now + std::chrono::seconds(60)};
        }
        WarmNext();
    }

    void Rebuild() {
        fusionframework::itemrender::Rebuild();
        const std::lock_guard lock(mutex);
        listScaled = icons::IconCache{1024};
        largeScaled = icons::IconCache{64};
        ++revision;
    }

    bool Rendering() { return fusionframework::itemrender::Rendering(); }
}
