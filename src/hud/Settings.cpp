#include "pch.h"
#include "hud/Settings.h"
#include "hud/ConditionNumbers.h"
#include "styles/ConditionNumbers.h"
#include "hud/ConfigRules.h"
#include "hud/ConfigMigration.h"
#include "core/HudLayoutEditorRules.h"
#include "fusionframework/Paths.h"
#include "fusionframework/PluginToml.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/GameStyle.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>

namespace fusionhud::settings {
    namespace {
        constexpr unsigned char kShipped[] = {
#include "FusionHUD.toml.h"
        };

        fusionframework::config::Store& Store() {
            static fusionframework::config::Store store(fusionframework::paths::GameRoot() / "Data" / "F4SE" / "Plugins" / "FusionHUD.toml",
                                                        {reinterpret_cast<const char*>(kShipped), sizeof(kShipped)});
            return store;
        }

        void MigrateOnce() {
            static std::once_flag migrated;
            std::call_once(migrated, [] {
                auto doc = Store().Load();
                const auto respawn = [] { return fusionframework::config::LoadPluginToml("B21_Respawn"); };
                const bool crosshair = MigrateCrosshairStates(doc), icons = MigrateItemIcons(doc), pipboyList = MigratePipboyList(doc),
                           favoritesPause = MigrateFavoritesPause(doc), locationIcons = MigrateLocationIcons(doc),
                           deathTracker = MigrateRespawnDeathTracker(doc, respawn);
                if (crosshair || icons || pipboyList || favoritesPause || locationIcons || deathTracker) Store().Update([&](auto& file) {
                    MigrateCrosshairStates(file);
                    MigrateItemIcons(file);
                    MigratePipboyList(file);
                    MigrateFavoritesPause(file);
                    MigrateLocationIcons(file);
                    MigrateRespawnDeathTracker(file, respawn);
                });
            });
        }
    }

    namespace {
        namespace gamestyle = fusionui::gamestyle;

        // The style rows of [General] live in the framework's FusionUI.toml [Style], so the map and Fusion Settings share
        // them: the HUD's own copy is only read once, to carry an older choice over.
        gamestyle::Choice StyleRows(const fusionframework::config::Document& doc) {
            const gamestyle::Choice defaults;
            return {doc.GetString("General", "sStyle", defaults.style), doc.GetBool("General", "bStyleFollowsPipboy", defaults.followsPipboy),
                    doc.GetString("General", "sColorScheme", defaults.colorScheme), doc.GetString("General", "sHighlightColor", defaults.highlight)};
        }

        fusionframework::config::Document WithSharedStyle(fusionframework::config::Document doc) {
            if (!gamestyle::Stored()) {
                static std::once_flag migrated;
                std::call_once(migrated, [&] { gamestyle::Save(StyleRows(doc)); });
            }
            const auto style = gamestyle::Saved();
            doc.Set("General", "sStyle", style.style);
            doc.Set("General", "bStyleFollowsPipboy", style.followsPipboy);
            doc.Set("General", "sColorScheme", style.colorScheme);
            doc.Set("General", "sHighlightColor", style.highlight);
            doc.Set("General", "sColorblind", fusionui::colorblind::Saved());
            return doc;
        }
    }

    std::filesystem::path Path() { return Store().Path(); }
    fusionframework::config::Document Load() {
        MigrateOnce();
        return WithSharedStyle(Store().Load());
    }
    namespace {
        std::mutex effectiveMutex;
        std::shared_ptr<const fusionframework::config::Document> effectiveCache, loadedCache;
        std::chrono::steady_clock::time_point effectiveUntil, loadedUntil;
    }

    std::shared_ptr<const fusionframework::config::Document> Loaded() {
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard lock(effectiveMutex);
        if (loadedCache && now < loadedUntil) return loadedCache;
        loadedCache = std::make_shared<const fusionframework::config::Document>(Load());
        loadedUntil = now + std::chrono::seconds(1);
        return loadedCache;
    }

    std::shared_ptr<const fusionframework::config::Document> Effective() {
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard lock(effectiveMutex);
        if (effectiveCache && now < effectiveUntil) return effectiveCache;
        auto document = Load();
        config::ApplyPresets(document);
        if (document.GetBool("Workbench", "bUseOriginalMenus", false))
            for (const auto& row : config::OriginalWorkbenchOverrides()) document.Set(std::string(row.section), std::string(row.key), row.value);
        // Older Framework builds still draw the original meters.
        using SetNumbers = void (*)(bool, const char*);
        static const auto setNumbers = reinterpret_cast<SetNumbers>(
            GetProcAddress(GetModuleHandleW(L"FusionFramework.dll"), "FUSIONUI_SetConditionNumbers"));
        const bool numbers = document.GetBool("PipboyList", "bConditionNumbers", false);
        const auto alignment = ConditionAlignment(document);
        fusionui::styles::SetConditionNumbers(numbers, alignment);
        if (setNumbers) setNumbers(numbers, alignment);
        effectiveCache = std::make_shared<const fusionframework::config::Document>(std::move(document));
        effectiveUntil = now + std::chrono::seconds(1);
        return effectiveCache;
    }
    config::Elements Elements() {
        // Marker and HUD hooks ask every frame; copying the document each time would cost more than the hooks.
        static std::atomic<std::int64_t> next{};
        static std::atomic<config::Elements> value{config::Elements::On};
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        if (now >= next.load(std::memory_order_relaxed)) {
            value = config::ParseElements(Store().LoadShared()->GetString("General", "sElements", "on"));
            next = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::seconds(1)).count();
        }
        return value;
    }
    bool HintsOnly() { return Elements() == config::Elements::Hints; }
    bool Standby() { return Elements() == config::Elements::Hints || Elements() == config::Elements::Off; }
    bool MenuStandby() { return Elements() != config::Elements::On; }
    bool Update(const std::function<void(fusionframework::config::Document&)>& edit) {
        MigrateOnce();
        std::optional<gamestyle::Choice> style;
        std::optional<std::string> colorblind;
        const bool written = Store().Update([&](fusionframework::config::Document& doc) {
            auto shared = WithSharedStyle(doc);
            const auto before = StyleRows(shared);
            const auto colorblindBefore = shared.GetString("General", "sColorblind", "");
            edit(shared);
            if (const auto after = StyleRows(shared); after != before) style = after;
            if (auto after = shared.GetString("General", "sColorblind", ""); after != colorblindBefore) colorblind = std::move(after);
            for (const auto key : {"sStyle", "bStyleFollowsPipboy", "sColorScheme", "sHighlightColor", "sColorblind"}) shared.Remove("General", key);
            doc = std::move(shared);
        });
        if (style) gamestyle::Save(*style);
        if (colorblind) fusionui::colorblind::Save(*colorblind);
        std::lock_guard lock(effectiveMutex);
        effectiveCache.reset();
        loadedCache.reset();
        return written;
    }
    bool Reset() {
        const bool written = Store().Reset();
        gamestyle::Save(gamestyle::Choice{});
        fusionui::colorblind::Save("off");
        fusionui::uicolors::Save({});
        namespace hl = fusionui::core::hudlayout;
        hl::Update(fusionui::fo4::hud::layout::File(), layouteditor::ResetLayouts);
        for (std::size_t family = 0; family < hl::kFamilyCount; ++family) {
            fusionui::fo4::hud::layout::SetSaved(static_cast<hl::Family>(family), {});
            fusionui::fo4::hud::layout::SetSavedElements(static_cast<hl::Family>(family), {});
        }
        std::lock_guard lock(effectiveMutex);
        effectiveCache.reset();
        loadedCache.reset();
        return written;
    }
}
