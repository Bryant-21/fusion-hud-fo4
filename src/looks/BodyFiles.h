#pragma once
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace RE {
    class TESForm;
    class TESNPC;
    class TESObjectREFR;
}

namespace fusionhud::looks::body {
    std::string TextOf(const RE::TESForm* form);
    // Of a reference created in play, whose id another gets once it is gone: the NPC it was made from (`npc` its base).
    // Empty for any other reference.
    std::string BaseText(const RE::TESObjectREFR& actor, const RE::TESNPC& npc);
    // Form texts are UTF-8, as the JSON of records, presets and packs must be; the engine names plugins in the ANSI code
    // page. EnginePlugin is "" for a name the code page can't hold, which then matches no plugin.
    std::string PluginText(std::string_view engineName);
    std::string EnginePlugin(std::string_view text);
    // A pack's name for something, translated.
    std::string Name(const std::string& name);

    // Loose or in an archive, the path under Data. None: no such file, or it is too large.
    std::optional<std::string> ReadGameFile(const std::string& path, std::size_t limit);

    using MergeText = std::function<bool(std::string_view)>;
    // Every loaded plugin's F4EE\<folder>\<plugin>\<name>.
    void ReadPluginPacks(std::string_view folder, std::string_view name, const MergeText& merge);
    // Loose files in a folder of the game's, in order of name.
    void ReadFolder(std::string_view folder, std::wstring_view ending, const MergeText& merge);
    // A plugin's, then those in F4EE\<folder>\Loose.
    void ReadLooksMenuPacks(std::string_view folder, std::string_view name, const MergeText& merge);
}
