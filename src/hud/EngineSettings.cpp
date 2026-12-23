#include "pch.h"
#include "hud/EngineSettings.h"
#include "hud/Settings.h"
#include "core/PathText.h"
#include "fusionui/fo4/MenuRefs.h"

#include <filesystem>
#include <mutex>
#include <unordered_map>

namespace fusionhud::enginesettings {
    namespace {
        struct Found {
            RE::Setting* setting{};
            RE::INISettingCollection* collection{};
        };

        Found Find(std::string_view name) {
            // The engine names a [MAIN] setting without its section.
            if (name.ends_with(":MAIN")) name.remove_suffix(5);
            // Each settings row reads several settings a frame; the engine never drops one, so a found one is kept.
            static std::mutex mutex;
            static std::unordered_map<std::string, Found> found;
            std::lock_guard lock(mutex);
            if (const auto at = found.find(std::string(name)); at != found.end()) return at->second;
            RE::INISettingCollection* collections[]{RE::INIPrefSettingCollection::GetSingleton(), RE::INISettingCollection::GetSingleton()};
            for (auto* collection : collections) {
                if (!collection) continue;
                for (auto* setting : collection->settings)
                    if (setting && detail::Same(setting->GetKey(), name)) return found[std::string(name)] = {setting, collection};
            }
            return {};
        }

        double GunFov() {
            const double degrees = settings::Effective()->GetFloat("Camera", "fGunFOV", 0.0);
            return degrees >= 1 && degrees <= 179 ? degrees : 0;
        }

        // A string setting written this session: the engine keeps its old value until restart, the row shows the saved one.
        std::mutex g_savedStringsMutex;
        std::unordered_map<std::string, std::string> g_savedStrings;

        std::mutex g_unsavedMutex;
        std::string g_unsavedFile;
        void SetUnsaved(std::string file) {
            std::lock_guard lock(g_unsavedMutex);
            g_unsavedFile = std::move(file);
        }
        void ClearUnsaved(const std::string& file) {
            std::lock_guard lock(g_unsavedMutex);
            if (g_unsavedFile == file) g_unsavedFile.clear();
        }

        std::optional<std::string> Read(std::string_view name) {
            {
                std::lock_guard lock(g_savedStringsMutex);
                if (const auto at = g_savedStrings.find(std::string(name)); at != g_savedStrings.end()) return at->second;
            }
            if (name == kNoPipboyEffects) return settings::Effective()->GetBool("QuickBoy", "bDisableScreenEffects", true) ? "1" : "0";
            if (name == kGunFov) return detail::Format("%.4f", GunFov());
            const auto* setting = Find(name).setting;
            if (!setting) return std::nullopt;
            using Type = RE::Setting::SETTING_TYPE;
            switch (setting->GetType()) {
            case Type::kBinary: return setting->GetBinary() ? "1" : "0";
            case Type::kInt: return std::to_string(setting->GetInt());
            case Type::kUInt: return std::to_string(setting->GetUInt());
            case Type::kFloat: return detail::Format("%.4f", setting->GetFloat());
            case Type::kString: return std::string(setting->GetString());
            default: return std::nullopt;
            }
        }

        // The ini a changed value is saved to: the prefs file for prefs, otherwise Fallout4Custom.ini beside
        // Fallout4.ini, which the engine reads after it, so a value the user's own Custom.ini sets cannot shadow ours.
        // The folder is always the prefs file's: at startup the engine points the other collection's settingFile at
        // "data\<plugin>.ini" for each active plugin, whether or not that file exists, and leaves it there.
        std::filesystem::path SaveFile(const RE::INISettingCollection& collection) {
            const auto* prefs = RE::INIPrefSettingCollection::GetSingleton();
            if (!prefs) return {};
            std::filesystem::path file{prefs->settingFile};
            return &collection == prefs ? file : file.replace_filename("Fallout4Custom.ini");
        }

        void Store(const Write& write, bool save) {
            if (write.setting == kNoPipboyEffects) {
                if (!settings::Update([&](fusionframework::config::Document& doc) { doc.Set("QuickBoy", "bDisableScreenEffects", write.value == "1"); }))
                    spdlog::warn("engine settings: could not write {} to {}", write.setting, pathtext::Utf8(settings::Path()));
                return ApplyPipboyEffects();
            }
            if (write.setting == kGunFov) {
                if (!settings::Update([&](fusionframework::config::Document& doc) { doc.Set("Camera", "fGunFOV", detail::Number(write.value).value_or(0)); }))
                    spdlog::warn("engine settings: could not write {} to {}", write.setting, pathtext::Utf8(settings::Path()));
                return;
            }
            const auto [setting, collection] = Find(write.setting);
            const auto name = SplitName(write.setting);
            if (!setting || !name) return;
            const auto number = detail::Number(write.value);
            using Type = RE::Setting::SETTING_TYPE;
            switch (setting->GetType()) {
            case Type::kBinary: setting->SetBinary(number.value_or(0) != 0); break;
            case Type::kInt: setting->SetInt(static_cast<std::int32_t>(number.value_or(0))); break;
            case Type::kUInt: setting->SetUInt(static_cast<std::uint32_t>(number.value_or(0))); break;
            case Type::kFloat: setting->SetFloat(static_cast<float>(number.value_or(0))); break;
            // The engine owns a string setting's buffer; only the ini changes, read at the next start.
            case Type::kString: break;
            default: return;
            }
            if (!save) return;
            const auto file = SaveFile(*collection);
            // A relative path would make Windows write into its own directory.
            if (!file.is_absolute()) {
                spdlog::warn("engine settings: {} changed for this session only; ini path '{}' is not absolute", write.setting, file.string());
                return;
            }
            const std::string section{name->section}, key{name->key};
            if (!WritePrivateProfileStringA(section.c_str(), key.c_str(), write.value.c_str(), file.string().c_str())) {
                spdlog::warn("engine settings: could not write {} to {} (error {})", write.setting, file.string(), GetLastError());
                SetUnsaved(pathtext::Utf8(file.filename()));
            } else {
                ClearUnsaved(pathtext::Utf8(file.filename()));
                spdlog::info("engine settings: wrote {} = {} to {}", write.setting, write.value, file.string());
                if (setting->GetType() == Type::kString) {
                    std::lock_guard lock(g_savedStringsMutex);
                    g_savedStrings[std::string(write.setting)] = write.value;
                }
            }
        }

        void ApplyLive(const Write& write) {
            const bool first = write.setting == "fDefault1stPersonFOV:Display";
            if (!first && write.setting != "fDefaultWorldFOV:Display" && write.setting != kGunFov) return;
            auto* camera = RE::PlayerCamera::GetSingleton();
            const auto degrees = detail::Number(write.value);
            if (!camera || !degrees) return;
            if (first || write.setting == kGunFov) {
                const auto gun = GunFov() > 0 ? std::optional(GunFov()) : detail::Number(Read("fDefault1stPersonFOV:Display").value_or(""));
                if (gun) camera->firstPersonFOV = static_cast<float>(*gun);
            }
            if (write.setting == kGunFov) return;
            const bool inFirst = camera->currentState == camera->cameraStates[RE::CameraState::kFirstPerson];
            if (first != inFirst) return;
            camera->worldFOV = static_cast<float>(*degrees);
            if (auto* main = RE::Main::GetSingleton()) main->SetCameraFOV(static_cast<float>(*degrees));
        }
    }

    namespace {
        std::optional<Row> Current(const Definition& definition) {
            if (!std::ranges::all_of(definition.choices.front().writes, [](const Write& write) { return Read(write.setting).has_value(); }))
                return std::nullopt;
            auto shown = WithCurrent(definition, Read);
            const auto selected = Selected(shown, Read);
            return Row{std::move(shown), selected};
        }
    }

    std::vector<Row> Rows(Category category) {
        std::vector<Row> rows;
        for (const auto* definition : RowsFor(category))
            if (auto row = Current(*definition)) rows.push_back(std::move(*row));
        return rows;
    }

    std::optional<Row> RowFor(std::string_view label) {
        const auto& catalog = Catalog();
        const auto found = std::ranges::find(catalog, label, &Definition::label);
        return found == catalog.end() ? std::nullopt : Current(*found);
    }

    std::optional<std::array<float, 3>> Color(const ColorTarget& target) { return ColorOf(target, Read); }

    std::string UnsavedFile() {
        std::lock_guard lock(g_unsavedMutex);
        return g_unsavedFile;
    }

    void ApplyPipboyEffects() {
        if (settings::MenuStandby()) return;
        if (auto* setting = Find("bPipboyDisableFX:Pipboy").setting) setting->SetBinary(Read(kNoPipboyEffects) == "1");
    }

    void AfterLoad() {
        auto* camera = RE::PlayerCamera::GetSingleton();
        if (settings::Standby() || !camera || GunFov() <= 0) return;
        camera->firstPersonFOV = static_cast<float>(GunFov());
    }

    void Apply(const Choice& choice, bool save) {
        bool hudColor = false;
        for (const auto& write : choice.writes) {
            Store(write, save);
            ApplyLive(write);
            hudColor |= write.setting.starts_with("iHUDColor") || write.setting.starts_with("fPAEffectColor");
        }
        // The HUD re-reads its colour settings only through SetHUDColor.
        if (hudColor)
            if (const auto hud = fusionui::fo4::menurefs::Get<RE::HUDMenu>()) hud->SetHUDColor();
        if (save) spdlog::info("engine settings: {}", choice.label);
    }
}
