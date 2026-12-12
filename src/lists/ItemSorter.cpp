#include "pch.h"
#include "lists/ItemSorter.h"
#include "core/ArchiveNames.h"
#include "hud/ItemIcons.h"
#include "hud/ItemTint.h"
#include "hud/Settings.h"
#include "lists/FusionIcons.h"
#include "lists/IconLibraries.h"
#include "transfer/core/IconClass.h"

#include <RE/B/BSResourceNiBinaryStream.h>
#include <fusionframework/Paths.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <optional>

namespace fusionhud::itemsorter {
    namespace {
        AutoRules g_rules;  // written once by Load on the main thread, before any list reads it
        bool g_loaded{};
        std::atomic<bool> g_tagsRead{};

        std::string Mcm(const std::string& mod, std::string_view section, std::string_view key) {
            for (const auto& path : {std::format("MCM/Settings/{}.ini", mod), std::format("MCM/Config/{}/settings.ini", mod)})
                if (const auto ini = ReadDataFile(path))
                    if (auto value = tagconfig::IniValue(*ini, section, key); !value.empty()) return value;
            return {};
        }

        // Read once: the game registers its archives before data is ready. Base game, DLC and Creation Club archives
        // hold no FIS addons.
        const std::vector<std::string>& ArchivedXml() {
            static const auto names = [] {
                std::vector<std::string> out;
                std::error_code error;
                for (const auto& entry : std::filesystem::directory_iterator("Data", error)) {
                    const auto file = archivenames::Folded(fusionframework::paths::AnsiName(entry.path().filename()));
                    if (!file.ends_with(".ba2") || file.starts_with("fallout4 - ") || file.starts_with("dlc") || file.starts_with("cc")) continue;
                    std::ifstream in(entry.path(), std::ios::binary);
                    for (auto& name : archivenames::Ba2(in))
                        if (const auto folded = archivenames::Folded(name); folded.starts_with("interface/") && folded.ends_with(".xml"))
                            out.push_back(name.substr(10));
                }
                return out;
            }();
            return names;
        }

        // Loose files and archived ones alike; FallUI itself lists only loose ones.
        std::vector<std::string> XmlFiles(const std::string& directory) {
            std::vector<std::string> out;
            std::error_code error;
            for (const auto& entry : std::filesystem::directory_iterator("Data/Interface/" + directory, error)) {
                auto name = fusionframework::paths::AnsiName(entry.path().filename());
                if (entry.is_regular_file(error) && archivenames::Folded(name).ends_with(".xml")) out.push_back(directory + name);
            }
            for (auto& path : archivenames::In(ArchivedXml(), directory))
                if (std::ranges::none_of(out, [&](const std::string& loose) { return archivenames::Folded(loose) == archivenames::Folded(path); }))
                    out.push_back(std::move(path));
            std::ranges::sort(out, {}, [](const std::string& path) { return archivenames::Folded(path); });
            return out;
        }

        // In FallUI's order, so later files win. `when` conditions read the MCM settings as they stand at load.
        void LoadTagConfigs() {
            auto& config = Installed();
            const tagconfig::Setting setting = [](std::string_view mod, std::string_view section, std::string_view key) {
                return Mcm(std::string(mod), section, key);
            };
            auto colorSet = Mcm("FallUIIconLibrary", "MainSettings", "sIconsColorSet");
            if (const auto text = ReadDataFile("Interface/ItemSorter/ColorSets/" + (colorSet.empty() ? std::string("Default.xml") : colorSet)))
                tagconfig::Read(*text, config, setting);
            auto main = Mcm("FallUIIconLibrary", "ItemSorter", "sItemSorterTagConfig");
            const auto text = ReadDataFile("Interface/ItemSorter/" + (main.empty() ? std::string("FIS (FallUI Item Sorter).xml") : main));
            if (!text) return;
            tagconfig::Read(*text, config, setting);
            for (const auto& directory : std::vector(config.tagAddons))
                for (const auto& file : XmlFiles(directory))
                    if (const auto addon = ReadDataFile("Interface/" + file)) tagconfig::Read(*addon, config, setting);
            for (const auto& variation : std::vector(config.variations))
                if (const auto pick = Mcm(variation.modName, variation.iniSection, variation.iniKey); !pick.empty() && pick != "None")
                    if (const auto xml = ReadDataFile("Interface/" + variation.baseXmlPath + pick)) tagconfig::Read(*xml, config, setting);
            if (!config.categories.empty())
                if (const auto categories = ReadDataFile("Interface/" + config.categories)) tagconfig::ReadCategories(*categories, config, setting);
            for (const auto& directory : std::vector(config.categoryAddons))
                for (const auto& file : XmlFiles(directory))
                    if (const auto addon = ReadDataFile("Interface/" + file)) tagconfig::ReadCategories(*addon, config, setting);
            tagconfig::Finish(config);
            spdlog::info("item sorter: {} FIS tags with icons, {} icon libraries, {} sort groups{}", config.tags.size(), tagconfig::Libraries(config).size(),
                         config.sorted.size(), config.autoTagger ? "" : ", FIS auto-tagging off");
        }

        Section SectionOf(const RE::TESBoundObject& object) {
            if (object.As<RE::TESObjectWEAP>()) return Section::Weapon;
            if (object.As<RE::TESObjectARMO>()) return Section::Armor;
            if (object.As<RE::AlchemyItem>()) return Section::Alchemy;
            if (object.As<RE::TESAmmo>()) return Section::Ammo;
            if (object.As<RE::TESObjectBOOK>()) return Section::Book;
            if (object.As<RE::BGSNote>()) return Section::Note;
            if (object.As<RE::TESKey>()) return Section::Misc;
            if (const auto* misc = object.As<RE::TESObjectMISC>()) {
                if (misc->IsLooseMod()) return Section::Mod;
                return misc->componentData && !misc->componentData->empty() ? Section::Junk : Section::Misc;
            }
            return Section::None;
        }
    }

    std::optional<std::string> ReadDataFile(const std::string& path) {
        RE::BSResourceNiBinaryStream stream(path.c_str());
        if (!stream) return std::nullopt;
        std::string text;
        char buffer[1 << 16];
        while (const auto read = stream.binary_read(buffer, sizeof(buffer))) text.append(buffer, read);
        return text;
    }

    Options Settings() {
        using Clock = std::chrono::steady_clock;
        static std::mutex mutex;
        static Options options;
        static Clock::time_point next{};
        const std::scoped_lock lock(mutex);
        if (const auto now = Clock::now(); now >= next) {
            options = Options::From(*settings::Effective());
            next = now + std::chrono::seconds(1);
        }
        return options;
    }

    void Load() {
        const auto* setting = RE::GetINISetting("sLanguage:General");
        const std::string language = setting && setting->GetType() == RE::Setting::SETTING_TYPE::kString && setting->GetString().data()
                                         ? std::string(setting->GetString()) : std::string("en");
        const auto code = LanguageCode(language);
        // First: a rule's tag counts only once the tag configurations that add it are read.
        LoadTagConfigs();
        g_tagsRead = true;
        const auto folder = std::string("Interface/ItemSorter/FIS/AutoTags/");
        const auto index = ReadDataFile(std::format("{}IndexedTags_{}.txt", folder, code));
        const auto rules = ReadDataFile(std::format("{}AutoTags_{}.ini", folder, code));
        if (index) ParseIndex(*index, g_rules);
        if (rules) ParseAutoTags(*rules, g_rules);
        g_loaded = index || rules;
        if (g_loaded) spdlog::info("item sorter: FIS rules for \"{}\" read ({}{})", code, index ? "index" : "", rules ? (index ? " + rules" : "rules") : "");
        else spdlog::info("item sorter: no FIS rule files (Interface/ItemSorter/FIS/AutoTags); only tagged names are sorted");
    }

    bool TagsRead() { return g_tagsRead; }

    Row Of(const RE::TESBoundObject* object, std::string_view shown) {
        const auto options = Settings();
        if (!object) return Read(options, shown, Section::None);
        return Read(options, shown, SectionOf(*object), g_loaded && Installed().autoTagger ? &g_rules : nullptr, RE::TESFullName::GetFullName(*object));
    }

    int GlyphOf(const RE::TESBoundObject* object, const Row& row) {
        if (transfer::iconclass::Glyph glyph; transfer::iconclass::TagGlyph(row.tag, glyph)) return static_cast<int>(glyph);
        return itemtint::GlyphOf(object);
    }

    std::string IconKey(const RE::TESBoundObject* object, const Row& row) {
        const auto options = Settings();
        if (options.icons == IconStyle::Dynamic || options.icons == IconStyle::None) return {};
        if (options.icons == IconStyle::FallUI && !row.tag.empty() && tagconfig::LibraryIcon(Installed(), row.tag, options.iconLibrary))
            return iconlibraries::Key(row.tag);
        const auto flat = !row.icon.empty() ? row.icon : ClassArt(GlyphOf(object, row));
        if (auto key = fusionicons::Key(object, row, flat); !key.empty()) return key;
        return itemicons::GlyphKey(flat);
    }
}
