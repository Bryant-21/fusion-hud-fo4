#pragma once
#include <imgui.h>

#include <string>
#include <vector>

namespace RE {
    class TESBoundObject;
}

namespace fusionhud::itemtint {
    bool Colored();
    std::vector<std::string> ColorSetNames();
    int GlyphOf(const RE::TESBoundObject* object);
    bool ArmorPiece(const RE::TESBoundObject* object);  // the Armor tabs; other apparel goes to Apparel
    // 0 keeps the row's ink: monochrome, or no class.
    ImU32 OfGlyph(int glyph);
    ImU32 Of(const RE::TESBoundObject* object);
}
