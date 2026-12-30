#include "hud/MwbCheck.h"
#include <cassert>
#include <iostream>

int main() {
    using namespace fusionhud::mwb::magazine;
    constexpr int expected[]{0, 2, 3, 4, 6, 6};
    for (int level = 0; level <= 5; ++level) {
        assert(Rounds(Rifle, level) == expected[level]);
        for (int kind : {Pistol, Cell, Heavy}) assert(Rounds(kind, level) == std::min(level, 4));
    }
    for (auto size : {ImVec2{1280,720}, ImVec2{1920,1080}, ImVec2{3440,1440}, ImVec2{1024,768}}) {
        const float scale = std::min(size.x/1280, size.y/720);
        for (bool counter : {false, true}) {
            for (float x : {.02F, .5F, .98F}) {
                for (float y : {.02F, .5F, .98F}) {
                    const auto pos = Place(size, scale, x, y, 168*scale, counter);
                    assert(pos.dot.x == x*size.x && pos.dot.y == y*size.y);
                    assert(pos.end.y == pos.bend.y);
                    assert((pos.end.x < pos.dot.x) == (x > .9F || (counter && x > .1F)));
                    assert(pos.icon.x > 0 && pos.icon.x + 168*scale < size.x);
                    assert(pos.icon.y > 0 && pos.icon.y + 26*scale < size.y);
                }
            }
        }
    }
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1920,1080};
    io.Fonts->AddFontDefault();
    io.Fonts->Build();
    ImGui::NewFrame();
    auto& list = *ImGui::GetForegroundDrawList();
    for (int kind = 0; kind < 4; ++kind) {
        for (int level = 0; level <= 5; ++level) {
            const int first = list.VtxBuffer.Size;
            Draw(list, *ImGui::GetFont(), io.DisplaySize, .5F, .5F, false, kind, level,
                 level == 5 ? "Full +1" : "Less than half", IM_COL32_WHITE, 1);
            assert(list.VtxBuffer.Size > first);
            for (int i = first; i < list.VtxBuffer.Size; ++i) {
                const auto pos = list.VtxBuffer[i].pos;
                assert(std::isfinite(pos.x) && std::isfinite(pos.y));
            }
        }
    }
    ImGui::Render();
    assert(ImGui::GetDrawData()->TotalIdxCount > 0);
    ImGui::DestroyContext();
    std::cout << "PASS: 24 magazine states, 72 anchor layouts, ImGui draw data\n";
}
