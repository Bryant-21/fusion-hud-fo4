#include "pch.h"
#include "lists/FusionIcons.h"
#include "core/PathText.h"
#include "hud/ItemTint.h"
#include "lists/IconLibraries.h"
#include "lists/ItemSorter.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

namespace fusionhud::fusionicons {
    namespace {
        namespace icons = fusionframework::icons;
        using Layers = std::vector<swficons::Bitmap>;

        constexpr std::string_view kPrefix = "fil:", kColored = "#c";
        constexpr int kSize = icons::kArmorIconSize;
        const std::filesystem::path kDirectory = "Data/F4SE/Plugins/FusionHUD/IconLibraries";

        std::vector<Library> g_libraries;  // written once by Load on the main thread, before any list reads it

        std::mutex g_mutex;
        std::vector<std::map<std::string, Layers>> g_ready;
        bool g_done{};
        std::unordered_map<std::string, std::optional<Pick>> g_picks;
        std::unordered_map<std::string, std::vector<std::string>> g_groups;
        std::unordered_map<std::string, itemicons::Runs> g_runs;
        std::atomic<std::uint64_t> g_revision{};

        bool Active(std::string_view plugin) {
            auto* data = RE::TESDataHandler::GetSingleton();
            return data && (data->LookupLoadedModByName(plugin) || data->LookupLoadedLightModByName(plugin));
        }

        std::set<std::string> Wanted(const Library& library) {
            std::set<std::string> out;
            for (const auto* map : {&library.forms, &library.keywords, &library.tags, &library.groups, &library.types})
                for (const auto& [key, icon] : *map) out.insert(icon);
            return out;
        }

        std::optional<Pick> Lookup(const RE::TESBoundObject& object, const itemsorter::Row& row) {
            std::string form;
            if (const auto* file = object.GetFile(0)) form = NormalForm(file->GetFilename(), object.formID & (file->IsLight() ? 0xFFF : 0xFFFFFF));
            std::vector<std::string> keywords;
            if (const auto* list = object.As<RE::BGSKeywordForm>())
                for (std::uint32_t i = 0; i < list->numKeywords; ++i)
                    if (const auto* keyword = list->keywords[i]; keyword && keyword->formEditorID.c_str()) keywords.push_back(Lower(keyword->formEditorID.c_str()));
            const auto types = TypeNames(itemsorter::GlyphOf(&object, row));
            std::vector<std::string> groups;
            if (!row.tag.empty()) {
                const std::scoped_lock lock(g_mutex);
                auto found = g_groups.find(row.tag);
                if (found == g_groups.end()) found = g_groups.emplace(row.tag, GroupsOf(itemsorter::Installed(), row.tag)).first;
                groups = found->second;
            }
            return Resolve(g_libraries, {.form = form, .keywords = keywords, .tag = row.tag, .groups = groups, .types = types});
        }
    }

    void Load() {
        std::vector<std::filesystem::path> files;
        std::error_code error;
        for (const auto& entry : pathtext::Entries(kDirectory))
            if (entry.is_regular_file(error) && Lower(pathtext::Utf8(entry.path().extension())) == ".json") files.push_back(entry.path());
        std::ranges::sort(files, {}, [](const std::filesystem::path& path) { return Lower(pathtext::Utf8(path.filename())); });
        std::vector<std::string> atlases;
        for (const auto& path : files) {
            const auto file = pathtext::Utf8(path.filename());
            std::ifstream in(path, std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(in), {}};
            auto parsed = Parse(text, file);
            for (const auto& problem : parsed.problems) spdlog::warn("icon libraries: {}: {}", file, problem);
            if (!parsed.ok) {
                spdlog::warn("icon libraries: {} is skipped", file);
                continue;
            }
            auto& library = parsed.library;
            if (const auto missing = std::ranges::find_if(library.plugins, [](const std::string& plugin) { return !Active(plugin); }); missing != library.plugins.end()) {
                spdlog::info("icon libraries: {} is skipped: {} is not active", file, *missing);
                continue;
            }
            auto atlas = itemsorter::ReadDataFile(library.atlas);
            if (!atlas) {
                spdlog::warn("icon libraries: {}: its atlas {} is not installed", file, library.atlas);
                continue;
            }
            atlases.push_back(std::move(*atlas));
            g_libraries.push_back(std::move(library));
        }
        if (g_libraries.empty()) {
            const std::scoped_lock lock(g_mutex);
            g_done = true;
            return;
        }
        std::thread([atlases = std::move(atlases)]() mutable {
            std::vector<std::map<std::string, Layers>> ready(g_libraries.size());
            for (std::size_t i = 0; i < g_libraries.size(); ++i) {
                const auto& library = g_libraries[i];
                // An escape from a detached thread is std::terminate; a library that throws keeps no icons instead.
                try {
                    const auto image = images::Decode(std::span(reinterpret_cast<const std::uint8_t*>(atlases[i].data()), atlases[i].size()));
                    std::string().swap(atlases[i]);
                    if (!image) {
                        spdlog::warn("icon libraries: {}: its atlas {} is no image Fusion HUD reads (DDS, PNG, JPEG)", library.file, library.atlas);
                        continue;
                    }
                    int cut = 0;
                    for (const auto& icon : Wanted(library)) {
                        auto layers = Cut(library, *image, icon, kSize);
                        if (layers.empty()) spdlog::warn("icon libraries: {}: icon \"{}\" is empty or outside the {}x{} atlas", library.file, icon, image->width, image->height);
                        else ++cut;
                        ready[i][icon] = std::move(layers);
                    }
                    spdlog::info("icon libraries: {} (\"{}\"): {} icons", library.file, library.name, cut);
                } catch (const std::exception& e) {
                    ready[i].clear();
                    spdlog::warn("icon libraries: {} is skipped: {}", library.file, e.what());
                }
            }
            {
                const std::scoped_lock lock(g_mutex);
                g_ready = std::move(ready);
                g_done = true;
                g_runs.clear();
            }
            ++g_revision;
        }).detach();
    }

    std::string Key(const RE::TESBoundObject* object, const itemsorter::Row& row, std::string_view flat) {
        if (!object || g_libraries.empty()) return {};
        const auto memo = std::format("{:08x}|{}", object->formID, row.tag);
        std::optional<std::optional<Pick>> cached;
        {
            const std::scoped_lock lock(g_mutex);
            if (const auto found = g_picks.find(memo); found != g_picks.end()) cached = found->second;
        }
        const auto pick = cached ? *cached : Lookup(*object, row);
        if (!cached) {
            const std::scoped_lock lock(g_mutex);
            g_picks[memo] = pick;
        }
        if (!pick) return {};
        return std::format("{}{}:{}:{}{}", kPrefix, pick->library, flat, pick->icon, itemtint::Colored() ? kColored : std::string_view{});
    }

    itemicons::Lookup Find(std::string_view key, int grid) {
        if (!key.starts_with(kPrefix)) return {};
        auto rest = key.substr(kPrefix.size());
        const bool colored = rest.ends_with(kColored);
        if (colored) rest.remove_suffix(kColored.size());
        std::size_t library = 0;
        const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), library);
        const auto flatStart = static_cast<std::size_t>(end - rest.data()) + 1;
        const auto flatEnd = rest.find(':', flatStart);
        if (error != std::errc{} || flatStart > rest.size() || rest[flatStart - 1] != ':' || flatEnd == std::string_view::npos || library >= g_libraries.size()) return {};
        const auto flat = rest.substr(flatStart, flatEnd - flatStart);
        const std::string icon(rest.substr(flatEnd + 1));
        {
            const std::scoped_lock lock(g_mutex);
            if (!g_done) return {true, true, {}};
            const auto memo = std::format("{}@{}", key, grid);
            if (const auto hit = g_runs.find(memo); hit != g_runs.end()) return {true, false, hit->second};
            if (const auto found = g_ready[library].find(icon); found != g_ready[library].end() && !found->second.empty()) {
                itemicons::Runs runs;
                for (std::size_t k = 0; k < found->second.size(); ++k)
                    swficons::AppendRuns(runs, found->second[k], grid, colored ? g_libraries[library].icons.at(icon)[k].color : 0);
                g_runs[memo] = runs;
                return {true, false, std::move(runs)};
            }
        }
        return itemicons::Find(itemicons::GlyphKey(flat), grid);
    }

    std::uint64_t Revision() { return g_revision; }
}
