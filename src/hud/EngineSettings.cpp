#include "pch.h"
#include "hud/EngineSettings.h"

#include <filesystem>

namespace fusionhud::enginesettings {
    namespace {
        struct Found {
            RE::Setting* setting{};
            RE::INISettingCollection* collection{};
        };

        Found Find(std::string_view name) {
            RE::INISettingCollection* collections[]{RE::INIPrefSettingCollection::GetSingleton(), RE::INISettingCollection::GetSingleton()};
            for (auto* collection : collections) {
                if (!collection) continue;
                for (auto* setting : collection->settings)
                    if (setting && detail::Same(setting->GetKey(), name)) return {setting, collection};
            }
            return {};
        }

        std::optional<std::string> Read(std::string_view name) {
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
        // Fallout4.ini, which the engine reads last, so a value the user's own Custom.ini sets cannot shadow ours.
        std::filesystem::path SaveFile(const RE::INISettingCollection& collection) {
            std::filesystem::path file{collection.settingFile};
            if (&collection == RE::INIPrefSettingCollection::GetSingleton()) return file;
            return file.replace_filename("Fallout4Custom.ini");
        }

        void Store(const Write& write) {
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
            const auto file = SaveFile(*collection);
            // A relative path would make Windows write into its own directory.
            if (!file.is_absolute()) {
                spdlog::warn("engine settings: {} changed for this session only; ini path '{}' is not absolute", write.setting, collection->settingFile);
                return;
            }
            const std::string section{name->section}, key{name->key};
            if (!WritePrivateProfileStringA(section.c_str(), key.c_str(), write.value.c_str(), file.string().c_str()))
                spdlog::warn("engine settings: could not write {} to {} (error {})", write.setting, file.string(), GetLastError());
            else
                spdlog::info("engine settings: wrote {} = {} to {}", write.setting, write.value, file.string());
        }

        void ApplyLive(const Write& write) {
            const bool world = write.setting == "fDefaultWorldFOV:Display";
            if (!world && write.setting != "fDefault1stPersonFOV:Display") return;
            auto* camera = RE::PlayerCamera::GetSingleton();
            const auto degrees = detail::Number(write.value);
            if (!camera || !degrees) return;
            if (world) {
                camera->worldFOV = static_cast<float>(*degrees);
                if (auto* main = RE::Main::GetSingleton()) main->SetCameraFOV(static_cast<float>(*degrees));
            } else {
                camera->firstPersonFOV = static_cast<float>(*degrees);
            }
        }
    }

    namespace {
        std::optional<Row> Current(const Definition& definition) {
            if (!std::ranges::all_of(definition.choices.front().writes, [](const Write& write) { return Find(write.setting).setting != nullptr; }))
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

    void Apply(const Choice& choice) {
        bool hudColor = false;
        for (const auto& write : choice.writes) {
            Store(write);
            ApplyLive(write);
            hudColor |= write.setting.starts_with("iHUDColor") || write.setting.starts_with("fPAEffectColor");
        }
        // The HUD re-reads its colour settings only through SetHUDColor.
        if (auto* ui = RE::UI::GetSingleton(); hudColor && ui)
            if (const auto hud = ui->GetMenu<RE::HUDMenu>()) hud->SetHUDColor();
        spdlog::info("engine settings: {}", choice.label);
    }
}
