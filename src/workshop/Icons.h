#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace RE { class TESForm; class BGSConstructibleObject; }

// UI thread.
namespace fusionhud::workshop::icons {
    struct Bake {
        std::uint32_t form{};
        std::string texture;
    };
    std::optional<Bake> Describe(const RE::TESForm* form);
    bool Baked(const std::string& texture);
    std::filesystem::path File(const std::string& texture);
    // The baked thumbnail's file, or empty when it isn't baked yet; asks for it then, in the order asked.
    std::string Thumbnail(const RE::TESForm* form);
    std::string Thumbnail(const RE::BGSConstructibleObject* recipe, const RE::TESForm* object);
    // The form whose model stands for a recipe: its menu art when it has any, else what it makes.
    const RE::TESForm* Pictured(const RE::BGSConstructibleObject* recipe, const RE::TESForm* object);
    // Called from the workshop menu's PreDisplay: loads, renders or saves at most one thumbnail per frame.
    void Tick();
    void Stop();
}
