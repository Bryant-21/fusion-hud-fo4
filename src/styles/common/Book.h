#pragma once
#include "book/core/BookRules.h"
#include "imgui.h"

#include <string>
#include <vector>

namespace fusionhud::book {
    // The sheet a note's model shows, for the styles that draw paper.
    struct Sheet {
        ImTextureID image{};
        bool cutout{};                        // its edges are cut out by alpha; any other sheet ignores the alpha it has
        ImVec2 topLeft{}, bottomRight{1, 1};  // texture coordinates of its corners
        float aspect{};                       // width over height
        float textTop{};                      // where its text starts, as a share of its height: a newspaper prints its header above
    };

    struct View {
        std::string text;  // the whole book, as the stock movie's reference field holds it
        bool note{};       // a note turns one page at a time; a book shows two
        bool canTake{};
        Sheet sheet;
    };

    struct Reader {
        int page{};
        std::string source;
        int family = -1;
        float height{}, top{};
        std::vector<std::string> pages;
    };

    enum class Request { None, Previous, Next, Take, Exit };

    Request Menu(const View& view, Reader& reader);
}
