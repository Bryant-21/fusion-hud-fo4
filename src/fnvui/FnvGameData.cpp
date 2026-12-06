#include "pch.h"
#include "fnvui/FnvGameData.h"
#include "fnvui/core/FnvGameRules.h"
#include "GameIDs.h"

namespace fusionhud::fnvui::data {
    namespace {
        struct Exports {
            const char* (*loadScreenTexture)(std::uint32_t){};
            const char* (*mapMarkerIcon)(std::uint32_t){};
            std::uint32_t (*mapMarkerReputation)(std::uint32_t){};
            std::int32_t (*disabledControlsHudFlags)(){};
            std::uint32_t (*refMapMarkers)(std::uint32_t*, std::uint32_t){};
        };

        // Bound once FusionPapyrus.dll is loaded (F4SE loads every plugin before the game asks for any of these).
        const Exports& Bound() {
            static const Exports exports = [] {
                Exports out;
                const auto module = ::GetModuleHandleW(L"FusionPapyrus.dll");
                if (!module) return out;
                const auto bind = [&](auto& function, const char* name) {
                    function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(::GetProcAddress(module, name));
                    if (!function) spdlog::info("FNV data: FusionPapyrus has no {} (older build)", name);
                };
                bind(out.loadScreenTexture, "FusionPapyrus_GetLoadScreenTexture");
                bind(out.mapMarkerIcon, "FusionPapyrus_GetMapMarkerIcon");
                bind(out.mapMarkerReputation, "FusionPapyrus_GetMapMarkerReputation");
                bind(out.disabledControlsHudFlags, "FusionPapyrus_GetDisabledControlsHUDFlags");
                bind(out.refMapMarkers, "FusionPapyrus_GetRefMapMarkers");
                return out;
            }();
            return exports;
        }

        std::string Text(const char* text) { return text ? text : ""; }
    }

    std::string LoadScreenTexture(std::uint32_t loadScreen) {
        const auto& e = Bound();
        return e.loadScreenTexture && loadScreen ? Text(e.loadScreenTexture(loadScreen)) : std::string{};
    }

    std::string MapMarkerIcon(std::uint32_t markerRef) {
        const auto& e = Bound();
        return e.mapMarkerIcon && markerRef ? Text(e.mapMarkerIcon(markerRef)) : std::string{};
    }

    std::uint32_t MapMarkerReputation(std::uint32_t markerRef) {
        const auto& e = Bound();
        return e.mapMarkerReputation && markerRef ? e.mapMarkerReputation(markerRef) : 0;
    }

    std::int32_t DisabledControlsHudFlags() {
        const auto& e = Bound();
        return e.disabledControlsHudFlags ? e.disabledControlsHudFlags() : -1;
    }

    std::vector<std::uint32_t> RefMapMarkers() {
        const auto& e = Bound();
        if (!e.refMapMarkers) return {};
        std::vector<std::uint32_t> refs(e.refMapMarkers(nullptr, 0));
        refs.resize(std::min<std::size_t>(refs.size(), e.refMapMarkers(refs.data(), static_cast<std::uint32_t>(refs.size()))));
        return refs;
    }

    RE::NiPointer<RE::NiTexture> DemandTexture(const std::string& path) {
        using Demand = std::uint32_t (*)(const char*, RE::NiPointer<RE::NiTexture>&, bool, bool, std::uint32_t, bool, bool, bool);
        static REL::Relocation<Demand> demand{ids::Workshop::DemandTexture};
        static REL::Relocation<bool (*)(const char*)> exists{ids::Workshop::TextureExists};
        const auto found = core::ExistingTexture(path, [](const std::string& candidate) { return exists(candidate.c_str()); });
        if (!found) {
            spdlog::warn("FNV data: texture {} is neither under textures\\fnv\\ nor as given", path);
            return {};
        }
        RE::NiPointer<RE::NiTexture> texture;
        // TerminalMenu::SetDisplayImage's arguments.
        if (demand(found->c_str(), texture, true, false, 0, false, false, true) != 0 || !texture || !texture->rendererTexture) {
            spdlog::warn("FNV data: texture {} did not load", *found);
            return {};
        }
        if (texture->name.empty()) texture->name = found->c_str();
        return texture;
    }
}
