#include "pch.h"
#include "lists/IconLibraries.h"
#include "core/JsonField.h"
#include "core/PathText.h"
#include "core/SwfIcons.h"
#include "core/TagConfigRules.h"
#include "hud/ItemTint.h"
#include "lists/ItemSorter.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

namespace fusionhud::iconlibraries {
    namespace {
        namespace icons = fusionframework::icons;
        using Layers = std::vector<swficons::Bitmap>;

        constexpr std::string_view kPrefix = "fhl:", kColored = "#c";
        constexpr int kSize = icons::kArmorIconSize;
        const std::filesystem::path kCacheDir = "Data/F4SE/Plugins/FusionHUD/icons/libraries";

        struct Job {
            std::string library;
            std::string bytes;
            std::set<std::string> classes;
        };

        std::mutex g_mutex;
        std::unordered_map<std::string, std::map<std::string, Layers>> g_ready;
        bool g_done{};
        std::unordered_map<std::string, itemicons::Runs> g_runs;
        std::atomic<std::uint64_t> g_revision{};

        // Bumped when core/SwfIcons.h draws differently, so caches converted by an older Fusion HUD are redone.
        constexpr int kRenderer = 2;

        std::string Source(const std::string& bytes) {
            std::uint64_t hash = 14695981039346656037ull;
            for (const auto c : bytes) hash = (hash ^ static_cast<std::uint8_t>(c)) * 1099511628211ull;
            return std::format("{}-{:016x}-r{}", bytes.size(), hash, kRenderer);
        }

        std::filesystem::path CacheFile(const std::string& library) {
            return kCacheDir / std::filesystem::path(library).stem().concat(".json");
        }

        std::map<std::string, Layers> ReadCache(const std::filesystem::path& file, const std::string& source) {
            std::map<std::string, Layers> out;
            std::ifstream in(file, std::ios::binary);
            if (!in) return out;
            const auto json = nlohmann::json::parse(in, nullptr, false);
            in.close();
            if (!json.is_object() || jsonfield::Get(json, "source", std::string{}) != source || jsonfield::Get(json, "size", 0) != kSize ||
                !json.contains("icons"))
                return out;
            for (const auto& [name, layers] : json["icons"].items()) {
                Layers decoded;
                for (const auto& layer : layers)
                    if (layer.is_string())
                        if (auto bitmap = swficons::Unpack(layer.get<std::string>(), kSize); bitmap.size) decoded.push_back(std::move(bitmap));
                out[name] = std::move(decoded);
            }
            return out;
        }

        void WriteCache(const std::filesystem::path& file, const std::string& source, const std::map<std::string, Layers>& icons) {
            nlohmann::json json{{"source", source}, {"size", kSize}, {"icons", nlohmann::json::object()}};
            for (const auto& [name, layers] : icons) {
                auto& packed = json["icons"][name] = nlohmann::json::array();
                for (const auto& layer : layers) packed.push_back(swficons::Pack(layer));
            }
            std::error_code error;
            std::filesystem::create_directories(file.parent_path(), error);
            const auto temporary = std::filesystem::path(file).concat(".tmp");
            {
                std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
                if (!out) return;
                // An addon XML in a legacy encoding can name a class in bytes that are not UTF-8.
                out << json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
            }
            std::filesystem::rename(temporary, file, error);
            if (error) spdlog::warn("icon libraries: could not write {}: {}", pathtext::Utf8(file), error.message());
        }

        void Convert(Job& job) {
            const auto source = Source(job.bytes);
            const auto file = CacheFile(job.library);
            auto icons = ReadCache(file, source);
            swficons::Library library;
            bool loaded = false, failed = false, changed = false;
            for (const auto& name : job.classes) {
                if (icons.contains(name)) continue;
                if (!loaded && !failed) {
                    loaded = library.Load(std::span(reinterpret_cast<const std::uint8_t*>(job.bytes.data()), job.bytes.size()));
                    failed = !loaded;
                    if (failed) spdlog::warn("icon libraries: Interface/{} is no icon library Fusion HUD can read", job.library);
                }
                if (failed) break;
                icons[name] = library.Render(name, kSize);
                changed = true;
            }
            if (changed) WriteCache(file, source, icons);
            spdlog::info("icon libraries: Interface/{}: {} icons ({})", job.library, icons.size(), changed ? "converted" : "cached");
            const std::scoped_lock lock(g_mutex);
            g_ready[job.library] = std::move(icons);
        }

        itemicons::Lookup Fallback(std::string_view tag, int grid) {
            const auto glyph = itemsorter::IconOf(tag);
            return glyph.empty() ? itemicons::Lookup{true, false, {}} : itemicons::Find(itemicons::GlyphKey(glyph), grid);
        }
    }

    void Load() {
        std::map<std::string, std::set<std::string>> wanted;
        for (const auto& [keyword, tag] : itemsorter::Installed().tags) {
            auto& classes = wanted[tag.library];
            classes.insert("m_" + tag.icon);
            if (!tag.subicon.empty()) classes.insert("m_" + tag.subicon);
        }
        std::vector<Job> jobs;
        for (auto& [library, classes] : wanted) {
            auto bytes = itemsorter::ReadDataFile("Interface/" + library);
            if (!bytes) {
                spdlog::info("icon libraries: Interface/{} is not installed", library);
                continue;
            }
            jobs.push_back({library, std::move(*bytes), std::move(classes)});
        }
        if (jobs.empty()) {
            const std::scoped_lock lock(g_mutex);
            g_done = true;
            return;
        }
        std::thread([jobs = std::move(jobs)]() mutable {
            for (auto& job : jobs) {
                // An escape from a detached thread is std::terminate; a library that throws falls back to the tag icons.
                try {
                    Convert(job);
                } catch (const std::exception& e) {
                    spdlog::warn("icon libraries: Interface/{} is skipped: {}", job.library, e.what());
                }
            }
            {
                const std::scoped_lock lock(g_mutex);
                g_done = true;
            }
            ++g_revision;
        }).detach();
    }

    // The settings page can ask at the title screen while kGameDataReady still reads the tag configurations.
    std::vector<std::string> Names() { return itemsorter::TagsRead() ? tagconfig::Libraries(itemsorter::Installed()) : std::vector<std::string>{}; }

    std::string Key(std::string_view tag) {
        return std::string(kPrefix).append(tag).append(itemtint::Colored() ? kColored : std::string_view{});
    }

    itemicons::Lookup Find(std::string_view key, int grid) {
        if (!key.starts_with(kPrefix)) return {};
        auto tag = key.substr(kPrefix.size());
        const bool colored = tag.ends_with(kColored);
        if (colored) tag.remove_suffix(kColored.size());
        const auto& config = itemsorter::Installed();
        const auto found = config.tags.find(tag);
        if (found == config.tags.end()) return {};
        const auto& entry = found->second;
        {
            const std::scoped_lock lock(g_mutex);
            const auto memo = std::format("{}@{}", key, grid);
            if (const auto hit = g_runs.find(memo); hit != g_runs.end()) return {true, false, hit->second};
            const auto library = g_ready.find(entry.library);
            if (library == g_ready.end()) {
                if (!g_done) return {true, true, {}};
            } else if (const auto icon = library->second.find("m_" + entry.icon); icon != library->second.end() && !icon->second.empty()) {
                auto layers = icon->second;
                const auto mainLayers = layers.size();
                if (!entry.subicon.empty())
                    if (const auto sub = library->second.find("m_" + entry.subicon); sub != library->second.end())
                        layers = swficons::WithSubIcon(std::move(layers), sub->second);
                const auto colors = colored ? tagconfig::LayerColors(config, entry.colors, mainLayers) : tagconfig::Colors{};
                constexpr std::uint32_t kBlack = 0xFF000000;
                itemicons::Runs runs;
                for (std::size_t k = 0; k < layers.size(); ++k)
                    swficons::AppendRuns(runs, layers[k], grid, k < mainLayers ? (colored ? colors.layers[k] : 0) : k == mainLayers ? kBlack : colored ? colors.subicon : 0);
                g_runs[memo] = runs;
                return {true, false, std::move(runs)};
            }
        }
        return Fallback(tag, grid);
    }

    std::uint64_t Revision() { return g_revision; }
}
