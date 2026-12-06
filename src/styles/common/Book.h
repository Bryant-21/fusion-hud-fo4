#pragma once
#include "book/core/BookRules.h"

#include <string>
#include <vector>

namespace fusionhud::book {
    struct View {
        std::string text;  // the whole book, as the stock movie's reference field holds it
        bool note{};       // a note turns one page at a time; a book shows two
        bool canTake{};
    };

    struct Reader {
        int page{};
        std::string source;
        int family = -1;
        std::vector<std::string> pages;
    };

    enum class Request { None, Previous, Next, Take, Exit };

    Request Menu(const View& view, Reader& reader);
}
