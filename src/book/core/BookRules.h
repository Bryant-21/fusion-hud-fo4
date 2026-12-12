#pragma once
// The stock BookMenu movie breaks pages at "[pagebreak]" lines and when a page fills;
// a note turns one page at a time and a book two (BookMenu::AnimatePageFlip passes 1 or 2 to TurnPage).
#include <algorithm>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "core/LineBreak.h"

namespace fusionhud::book {
    inline constexpr std::string_view kPageBreak = "[pagebreak]";

    inline std::string_view Trim(std::string_view text) {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string_view::npos) return {};
        return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    }

    // Flash's TextField.text ends lines in \r; each chunk keeps its own lines as \n.
    inline std::vector<std::string> SplitChunks(std::string_view text) {
        std::vector<std::string> chunks(1);
        while (!text.empty()) {
            const auto end = text.find_first_of("\r\n");
            const auto line = text.substr(0, end);
            if (Trim(line) == kPageBreak) chunks.emplace_back();
            else {
                if (!chunks.back().empty()) chunks.back() += '\n';
                chunks.back() += line;
            }
            if (end == std::string_view::npos) break;
            text.remove_prefix(end + (text.substr(end, 2) == "\r\n" ? 2 : 1));
        }
        while (chunks.size() > 1 && Trim(chunks.back()).empty()) chunks.pop_back();
        return chunks;
    }

    // A paragraph too long for one page is cut at its wrapped lines, so text with no spaces (Chinese, Japanese) splits
    // too. `measure(a, b)` is the drawn width of the bytes [a, b).
    template <class Measure>
    std::vector<std::string> Paginate(std::string_view text, float width, int linesPerPage, Measure&& measure) {
        const auto fits = [&](std::string_view page) {
            return static_cast<int>(fusionui::core::linebreak::Lines(page, width, measure).size()) <= linesPerPage;
        };
        std::vector<std::string> pages;
        for (const auto& chunk : SplitChunks(text)) {
            std::string page;
            std::istringstream paragraphs(chunk);
            for (std::string paragraph; std::getline(paragraphs, paragraph);) {
                if (const auto joined = page.empty() ? paragraph : page + "\n" + paragraph; fits(joined)) {
                    page = joined;
                    continue;
                }
                if (!page.empty()) {
                    pages.push_back(std::move(page));
                    page.clear();
                    if (fits(paragraph)) {
                        page = paragraph;
                        continue;
                    }
                }
                for (const auto line : fusionui::core::linebreak::Lines(paragraph, width, measure)) {
                    auto joined = page.empty() ? std::string(line) : page + "\n" + std::string(line);
                    if (page.empty() || fits(joined)) page = std::move(joined);
                    else {
                        pages.push_back(std::move(page));
                        page = line;
                    }
                }
            }
            if (!page.empty() || pages.empty()) pages.push_back(std::move(page));
        }
        return pages;
    }

    inline int PageStep(bool note) { return note ? 1 : 2; }

    inline int Turn(int page, int direction, int pages, bool note) {
        const int next = page + direction * PageStep(note);
        return next >= 0 && next < pages ? next : page;
    }
    inline bool CanTurn(int page, int direction, int pages, bool note) { return Turn(page, direction, pages, note) != page; }
}
