#pragma once
// docs/icon-libraries.md is the library author's guide.
#include "core/Images.h"
#include "core/SwfIcons.h"
#include "core/TagConfigRules.h"

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::fusionicons {
    struct Layer {
        int x = 0, y = 0, width = 0, height = 0;  // a rect in atlas pixels; width 0: the cell at `cell` (or column x, row y)
        int cell = -1;
        std::uint32_t color = 0;  // 0xFFRRGGBB; 0 follows the HUD colour
    };

    struct Library {
        std::string file, name, atlas;  // atlas: its path under Data
        std::vector<std::string> plugins;  // `requires`: skipped unless every one is active
        int cellWidth = 0, cellHeight = 0;
        std::map<std::string, std::vector<Layer>> icons;
        // Keys as Normal*() writes them; values name an icon.
        std::map<std::string, std::string> forms, keywords, tags, groups, types;
    };

    struct Parsed {
        Library library;
        bool ok = false;
        std::vector<std::string> problems;
    };
    Parsed Parse(std::string_view json, std::string_view file);

    std::string NormalForm(std::string_view key);
    std::string NormalForm(std::string_view plugin, std::uint32_t localID);
    std::string Lower(std::string_view text);

    struct Item {
        std::string form;
        std::span<const std::string> keywords;
        std::string_view tag;
        std::span<const std::string> groups;
        std::span<const std::string_view> types;
    };
    struct Pick {
        std::size_t library = 0;
        std::string icon;
    };
    // Forms, keywords, tags, groups, then types; within each the library loaded last wins.
    std::optional<Pick> Resolve(std::span<const Library> libraries, const Item& item);

    std::vector<std::string_view> TypeNames(int glyph);

    std::vector<std::string> GroupsOf(const tagconfig::Config& config, std::string_view tag);

    std::vector<swficons::Bitmap> Cut(const Library& library, const images::Rgba& atlas, std::string_view icon, int size);
}
