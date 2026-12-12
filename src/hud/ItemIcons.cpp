#include "hud/ItemIcons.h"
#include "core/ApparelView.h"
#include "core/ItemGlyphs.h"
#include "core/ItemIconCatalogs.h"
#include "core/ItemIconRules.h"
#include "core/PathText.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Paths.h"
#include "fusionframework/icons/Cache.h"
#include "fusionframework/icons/Catalog.h"
#include "fusionframework/icons/Collect.h"
#include "hud/Pull.h"
#include "lists/FusionIcons.h"
#include "lists/IconLibraries.h"
#include "transfer/Preview.h"

#include <RE/B/BSResourceNiBinaryStream.h>
#include <spdlog/spdlog.h>

#include <atomic>
#include <charconv>
#include <chrono>
#include <deque>
#include <filesystem>
#include <format>
#include <future>
#include <map>
#include <mutex>
#include <unordered_map>

namespace fusionhud::itemicons {
    namespace {
        namespace icons = fusionframework::icons;
        constexpr std::string_view kFolder = "F4SE/Plugins/FusionHUD/icons";
        constexpr std::string_view kCatalogKey = "fhc:", kRenderKey = "fhr:", kGlyphKey = "fhg:";

        // Guards the caches and the queue below: providers ask for icons from any thread.
        std::mutex mutex;
        // Held by Tick and BeforeLoad, which alone use `models` and `rasterJob` and remove from the queue; taken before
        // `mutex`, so a render's engine work never keeps a list row waiting.
        std::mutex tickMutex;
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

        constexpr const char* kRenderer = "FusionHUDIconModel";
        struct Request {
            RE::TESBoundObject* item;
            RE::BSTSmartPointer<RE::ExtraDataList> extra;
            std::string key;
            std::uint32_t formID;
            bool side{};
        };
        struct RasterJob {
            std::string key;
            std::uint32_t formID;
            bool side;
            std::size_t triangles;
            std::chrono::steady_clock::time_point started;
            std::future<icons::Icon> result;
        };
        transfer::Preview models;
        std::deque<Request> pending;
        std::optional<RasterJob> rasterJob;
        std::chrono::steady_clock::time_point started;
        std::atomic<std::uint64_t> loadEpoch{};
        std::uint64_t revision{};
        RenderedIcons rendered;
        icons::IconCache listScaled{1024}, largeScaled{64};
        icons::IconCache sideRendered{8};

        bool PowerArmor(RE::TESBoundObject& item) {
            const auto* armor = item.As<RE::TESObjectARMO>();
            return armor && (armor->HasKeywordString("ArmorTypePower") || pull::PipboyItemPowerArmor(&item));
        }

        // Created form IDs can name different forms after loading another save.
        std::string RenderKey(RE::TESBoundObject& item, const RE::ExtraDataList* extra) {
            const auto* armor = item.As<RE::TESObjectARMO>();
            const auto render = RenderOf(item.As<RE::TESObjectWEAP>() != nullptr, armor != nullptr, armor && PowerArmor(item),
                                         armor && (armor->formFlags & 0x4) != 0);  // ARMO's Non-Playable flag
            std::optional<std::uint16_t> index;
            std::vector<ModIndex> mods;
            if (const auto* instance = extra ? extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr) {
                index = instance->itemIndex;
                // An instance can carry no mod data (a converted Handmade Rifle in Transfer); GetIndexData doesn't check.
                if (instance->values)
                    for (const auto& mod : instance->GetIndexData()) mods.push_back({mod.objectID, mod.index, mod.rank, mod.disabled});
            }
            return RenderKeyOf(render, item.formID, index, mods, item.IsCreated(), loadEpoch.load());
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

        // Locked. Bounded so a huge container doesn't queue a minute of renders.
        void Queue(RE::TESBoundObject& item, const RE::ExtraDataList* extra, const std::string& key, bool side = false) {
            if ((side ? sideRendered.Find(key) != nullptr : !rendered.Wanted(key)) || pending.size() >= 48 ||
                std::ranges::any_of(pending, [&](const Request& request) { return request.key == key && request.side == side; }))
                return;
            if (pending.empty()) started = std::chrono::steady_clock::now();
            pending.push_back({&item, RE::BSTSmartPointer<RE::ExtraDataList>{const_cast<RE::ExtraDataList*>(extra)}, key, item.formID, side});
        }

        // Under `tickMutex` only. `started` is steady meanwhile: it moves only on a push to an empty queue or a pop.
        bool Generate(const Request& request) {
            if (RE::TESForm::GetFormByID<RE::TESBoundObject>(request.formID) != request.item ||
                RenderKey(*request.item, request.extra.get()) != request.key) { models.Unload(); return true; }
            const auto keep = [](bool side, const std::string& key, icons::Icon icon) {
                const std::lock_guard lock(mutex);
                if (side) sideRendered.Insert(key, std::move(icon));
                else rendered.Done(key, std::move(icon));
                ++revision;
            };
            {
                const std::lock_guard lock(mutex);
                if (request.side ? sideRendered.Find(request.key) != nullptr : !rendered.Wanted(request.key)) return true;
            }
            if (rasterJob) {
                if (rasterJob->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
                auto job = std::move(*rasterJob);
                rasterJob.reset();
                auto icon = job.result.get();
                spdlog::info("item icons: {:08X} triangles={} runs={} {}us{}", job.formID, job.triangles, icon.size(),
                    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - job.started).count(),
                    icon.empty() ? " (glyph)" : "");
                keep(job.side, job.key, std::move(icon));
                return job.key == request.key && job.side == request.side;
            }
            auto* model = models.PollModel(request.item, request.extra.get(), kRenderer);
            const bool waiting = std::chrono::steady_clock::now() - started < std::chrono::seconds(3);
            if (!model && waiting) return false;
            std::vector<icons::Triangle> triangles, effects;
            bool loading{};
            const bool readable = model && icons::Collect(*model, icons::ModelSpace(), triangles, loading, &effects);
            if (triangles.empty()) triangles = std::move(effects);
            // Caching that first poll as unreadable left the Pipe Pistol and baton on their glyphs for the session.
            if (!readable && loading && waiting) return false;
            models.Unload();
            if (readable) {
                const auto view = request.side ? icons::View::Side
                                  : request.item->As<RE::TESObjectWEAP>() ? icons::View::Diagonal : icons::View::Front;
                if (view == icons::View::Front && LiesFlat(triangles)) TopForFront(triangles);
                rasterJob.emplace(RasterJob{request.key, request.formID, request.side, triangles.size(), std::chrono::steady_clock::now(),
                    std::async(std::launch::async, [triangles = std::move(triangles), view] { return icons::Rasterize(triangles, view); })});
                return false;
            }
            spdlog::info("item icons: {:08X} has no readable static model ({})", request.formID, model ? "no shapes" : "model did not load");
            keep(request.side, request.key, {});
            return true;
        }

        std::optional<int> LoadIndex(std::string_view plugin) {
            const auto* file = fusionframework::forms::LoadedFile(plugin);
            if (!file || file->compileIndex == 0xFF) return std::nullopt;
            return file->compileIndex == 0xFE ? 0xFE * 4096 + file->smallFileCompileIndex : file->compileIndex * 4096;
        }
    }

    void Load() {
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

    std::string Key(RE::TESBoundObject& item, const RE::ExtraDataList* extra, bool request) {
        {
            const std::lock_guard lock(mutex);
            if (Catalog(item.formID, false)) return std::format("{}{}", kCatalogKey, item.formID);
        }
        // Outside the lock: the power armor test asks the providers.
        const auto key = RenderKey(item, extra);
        if (key.empty()) return {};
        if (request) {
            const std::lock_guard lock(mutex);
            Queue(item, extra, key);
        }
        return std::string(kRenderKey) + key;
    }

    std::string GlyphKey(std::string_view name) { return std::string(kGlyphKey).append(name); }

    Lookup Find(std::string_view key, int grid) {
        if (grid != icons::kListIconSize && grid != icons::kArmorIconSize) grid = icons::kListIconSize;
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
            const std::lock_guard lock(mutex);
            const auto* icon = rendered.OnGrid(std::string(key.substr(kRenderKey.size())), grid);
            return icon ? Lookup{true, false, Copy(*icon)} : Lookup{true, true, {}};
        }
        return {};
    }

    Lookup Side(RE::TESBoundObject& item, const RE::ExtraDataList* extra) {
        if (!item.As<RE::TESObjectWEAP>()) return {};
        {
            const std::lock_guard lock(mutex);
            if (Catalog(item.formID, false)) return {};
        }
        const auto key = RenderKey(item, extra);
        if (key.empty()) return {};
        const std::lock_guard lock(mutex);
        if (const auto* icon = sideRendered.Find(key)) return {true, false, Copy(*icon)};
        Queue(item, extra, key, true);
        return {true, true, {}};
    }

    Lookup Thrown(RE::TESBoundObject& item) {
        if (!item.As<RE::TESObjectWEAP>()) return {};
        const auto key = RenderKey(item, nullptr);
        if (key.empty()) return {};
        {
            const std::lock_guard lock(mutex);
            Queue(item, nullptr, key);
        }
        return Find(std::string(kRenderKey) + key);
    }

    Runs StackRuns(RE::TESBoundObject& item, const RE::ExtraDataList* extra) {
        auto found = Find(Key(item, extra));
        return found.pending && (item.As<RE::TESObjectWEAP>() || item.As<RE::TESObjectARMO>()) ? ListRuns(item.formID, true)
                                                                                         : std::move(found.runs);
    }

    std::uint64_t Revision() {
        const std::lock_guard lock(mutex);
        return revision + iconlibraries::Revision() + fusionicons::Revision();
    }

    void Tick() {
        const std::lock_guard working(tickMutex);
        if (StepFront(mutex, pending, Generate, [] { started = std::chrono::steady_clock::now(); })) models.Close();
    }

    void Rebuild() {
        const std::lock_guard lock(mutex);
        rendered = {};
        sideRendered = icons::IconCache{8};
        listScaled = icons::IconCache{1024};
        largeScaled = icons::IconCache{64};
        ++revision;
    }

    bool Rendering() {
        const std::lock_guard lock(mutex);
        return !pending.empty();
    }

    void BeforeLoad() {
        const std::lock_guard working(tickMutex);
        models.Close();
        const std::lock_guard lock(mutex);
        pending.clear();
        ++loadEpoch;
    }
}
