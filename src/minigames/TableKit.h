#pragma once
#include "styles/common/MenuParts.h"

#include <filesystem>
#include <string>
#include <string_view>

struct ID3D11Device;

namespace fusionhud::minigames::table {
using menuparts::Rect;

// The folder card paths are relative to (the game's Data; the preview's own folder) and the device art loads on.
void Begin(ID3D11Device* device, const std::filesystem::path& dataRoot);
void Release();

struct CardFace {
    int suit{}, rank{};           // CCRD values: suit 1 hearts .. 4 clubs, 5 joker; rank 1-10, 12 J, 13 Q, 14 K, 15 joker
    std::string face, back;       // paths under Data
};

enum class CardLook { Face, Back, Hidden };
void Card(float x, float y, float w, const CardFace& card, CardLook look = CardLook::Face, bool ring = false, float alpha = 1.0F);
inline float CardHeight(float w) { return w * 1.4F; }

void Chips(float x, float y, int amount, ImU32 ink);

struct InfoRow {
    std::string label, value;
};
void InfoBox(float x, float y, std::span<const InfoRow> rows, ImU32 ink);

// An image by its Data path (nullptr until it loads, or when it cannot).
ImTextureID Image(std::string_view path, float* aspect = nullptr);

bool Pressed(ImGuiKey key, ImGuiKey pad = ImGuiKey_None);

std::string RankName(int rank);
std::string SuitName(int suit);
}
