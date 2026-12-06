#include "pch.h"
#include "lists/ItemSorter.h"
#include "hud/ItemIcons.h"
#include "hud/ItemTint.h"
#include "hud/Settings.h"
#include "transfer/core/IconClass.h"

#include <RE/B/BSResourceNiBinaryStream.h>

#include <chrono>
#include <format>
#include <mutex>
#include <optional>

namespace fusionhud::itemsorter {
    namespace {
        AutoRules g_rules;  // written once by Load on the main thread, before any list reads it
        bool g_loaded{};

        // Through the engine's file system, so the files read loose or from a BA2.
        std::optional<std::string> ReadFile(const std::string& path) {
            RE::BSResourceNiBinaryStream stream(path.c_str());
            if (!stream) return std::nullopt;
            std::string text;
            char buffer[1 << 16];
            while (const auto read = stream.binary_read(buffer, sizeof(buffer))) text.append(buffer, read);
            return text;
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
        const auto folder = std::string("Interface/ItemSorter/FIS/AutoTags/");
        const auto index = ReadFile(std::format("{}IndexedTags_{}.txt", folder, code));
        const auto rules = ReadFile(std::format("{}AutoTags_{}.ini", folder, code));
        if (index) ParseIndex(*index, g_rules);
        if (rules) ParseAutoTags(*rules, g_rules);
        g_loaded = index || rules;
        if (g_loaded) spdlog::info("item sorter: FIS rules for \"{}\" read ({}{})", code, index ? "index" : "", rules ? (index ? " + rules" : "rules") : "");
        else spdlog::info("item sorter: no FIS rule files (Interface/ItemSorter/FIS/AutoTags); only tagged names are sorted");
    }

    Row Of(const RE::TESBoundObject* object, std::string_view shown) {
        const auto options = Settings();
        if (!object) return Read(options, shown, Section::None);
        return Read(options, shown, SectionOf(*object), g_loaded ? &g_rules : nullptr, RE::TESFullName::GetFullName(*object));
    }

    int GlyphOf(const RE::TESBoundObject* object, const Row& row) {
        if (transfer::iconclass::Glyph glyph; transfer::iconclass::TagGlyph(row.tag, glyph)) return static_cast<int>(glyph);
        return itemtint::GlyphOf(object);
    }

    std::string IconKey(const Row& row) { return row.icon.empty() ? std::string{} : itemicons::GlyphKey(row.icon); }
}
