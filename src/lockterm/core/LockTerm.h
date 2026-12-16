#pragma once
#include "core/LineBreak.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::lockterm {
    // NumLockpicksText reads "<n> <$Lockpicks Left>", or "99+ ..." from 100 up (LockpickingMenu.SetLockInfo).
    struct Picks {
        int count = -1;  // -1: not shown yet
        bool capped = false;
    };
    inline Picks ParsePicks(std::string_view text) {
        Picks picks;
        std::size_t i = 0;
        while (i < text.size() && text[i] == ' ') ++i;
        int value = 0;
        bool digits = false;
        for (; i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])); ++i) {
            value = std::min(value * 10 + (text[i] - '0'), 9999);
            digits = true;
        }
        if (!digits) return picks;
        picks.count = value;
        picks.capped = i < text.size() && text[i] == '+';
        return picks;
    }

    inline bool SameLetters(std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::ranges::equal(a, b, [](unsigned char x, unsigned char y) { return std::toupper(x) == std::toupper(y); });
    }

    inline std::string_view Trim(std::string_view text) {
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
        return text;
    }

    // LockLevelText is "<level> <$Lock>" upper-cased ("NOVICE LOCK"); the level alone, without the translated word.
    inline std::string LockLevel(std::string_view text, std::string_view lockWord) {
        text = Trim(text);
        lockWord = Trim(lockWord);
        if (!lockWord.empty() && text.size() > lockWord.size() + 1) {
            if (SameLetters(text.substr(text.size() - lockWord.size()), lockWord) && text[text.size() - lockWord.size() - 1] == ' ')
                return std::string(Trim(text.substr(0, text.size() - lockWord.size())));
            if (SameLetters(text.substr(0, lockWord.size()), lockWord) && text[lockWord.size()] == ' ')
                return std::string(Trim(text.substr(lockWord.size())));
        }
        return std::string(text);
    }

    inline std::string TitleCase(std::string_view text) {
        std::string out(text);
        bool start = true;
        for (auto& c : out) {
            const auto byte = static_cast<unsigned char>(c);
            if (byte < 0x80 && std::isalpha(byte)) {
                c = static_cast<char>(start ? std::toupper(byte) : std::tolower(byte));
                start = false;
            } else {
                start = byte == ' ' || byte == '-';
            }
        }
        return out;
    }

    // TerminalMenu::Mode.
    enum class Mode { Init, Hack, Login, List, Text, Image, Holotape, WaitingForPapyrus };

    // Flash keeps a text field's lines apart with '\r' (one character each); a "\r\n" pair counts two.
    inline std::vector<std::string> SplitLines(std::string_view text) {
        std::vector<std::string> lines;
        std::size_t start = 0;
        for (std::size_t i = 0; i <= text.size(); ++i) {
            if (i < text.size() && text[i] != '\r' && text[i] != '\n') continue;
            lines.emplace_back(text.substr(start, i - start));
            if (i + 1 < text.size() && text[i] == '\r' && text[i + 1] == '\n') ++i;
            start = i + 1;
        }
        if (!lines.empty() && lines.back().empty()) lines.pop_back();
        return lines;
    }

    // The hacking board as DisplayText_tf holds it: 16 rows of two "0xF4F0 " + 12-character halves side by side.
    struct Board {
        std::vector<std::string> lines;  // one byte per character, 'Z' for any beyond ASCII, so columns are characters
        std::vector<std::string> text;   // the same lines as UTF-8, to draw
        std::vector<int> starts;  // the text index of each line's first character
    };

    inline bool Continuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

    // A terminal gives East Asian wide characters two cells.
    inline int Cells(std::string_view text) {
        namespace lb = fusionui::core::linebreak;
        int cells = 0;
        for (const char *p = text.data(), *end = p + text.size(); p < end; p = lb::Next(p, end)) cells += lb::Wide(lb::Decode(p, end)) ? 2 : 1;
        return cells;
    }

    // The DisplayText_tf character to measure the cell on, as an index in the field's UTF-16 units, and the cells it
    // spans: its first printable ASCII one, else its first wide one; index -1 when it has neither. A translated page
    // often opens on a full-width "＝", two cells wide.
    struct CellProbe {
        int index = -1, cells = 1;
    };

    inline CellProbe FindCellProbe(std::string_view text) {
        namespace lb = fusionui::core::linebreak;
        CellProbe wide;
        int index = 0;
        for (const char *p = text.data(), *end = p + text.size(); p < end; p = lb::Next(p, end)) {
            const auto c = lb::Decode(p, end);
            if (c > 0x20 && c < 0x7F) return {index, 1};
            if (wide.index < 0 && lb::Wide(c)) wide = {index, 2};
            index += c >= 0x10000 ? 2 : 1;
        }
        return wide;
    }

    // The bytes `from` and `count` characters cover, as a substring.
    inline std::string_view Characters(std::string_view text, std::size_t from, std::size_t count) {
        const auto skip = [](std::string_view rest, std::size_t characters) {
            std::size_t at = 0;
            for (; characters > 0 && at < rest.size(); --characters)
                for (++at; at < rest.size() && Continuation(rest[at]); ++at) {}
            return at;
        };
        text.remove_prefix(skip(text, from));
        return text.substr(0, skip(text, count));
    }

    inline Board ParseBoard(std::string_view utf8) {
        Board board{.text = SplitLines(utf8)};
        std::string text;
        for (const char c : utf8)
            if (!Continuation(c)) text += static_cast<unsigned char>(c) < 0x80 ? c : 'Z';
        std::size_t start = 0;
        for (std::size_t i = 0; i <= text.size(); ++i) {
            if (i < text.size() && text[i] != '\r' && text[i] != '\n') continue;
            board.lines.push_back(text.substr(start, i - start));
            board.starts.push_back(static_cast<int>(start));
            if (i + 1 < text.size() && text[i] == '\r' && text[i + 1] == '\n') ++i;
            start = i + 1;
        }
        if (!board.lines.empty() && board.lines.back().empty()) {
            board.lines.pop_back();
            board.starts.pop_back();
        }
        return board;
    }

    // The "0x" + four hex digits that label each half row.
    inline bool InAddress(std::string_view line, int col) {
        const auto hex = [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; };
        for (int from = std::max(0, col - 5); from <= col; ++from) {
            const auto at = static_cast<std::size_t>(from);
            if (at + 6 > line.size() || line[at] != '0' || (line[at + 1] != 'x' && line[at + 1] != 'X')) continue;
            if (from > 0 && line[at - 1] != ' ') continue;
            if (hex(line[at + 2]) && hex(line[at + 3]) && hex(line[at + 4]) && hex(line[at + 5])) return true;
        }
        return false;
    }

    inline bool Selectable(const Board& board, int line, int col) {
        if (line < 0 || line >= static_cast<int>(board.lines.size())) return false;
        const auto& text = board.lines[static_cast<std::size_t>(line)];
        if (col < 0 || col >= static_cast<int>(text.size()) || text[static_cast<std::size_t>(col)] == ' ') return false;
        return !InAddress(text, col);
    }

    inline bool Letter(const Board& board, int line, int col) {
        if (!Selectable(board, line, col)) return false;
        return std::isalpha(static_cast<unsigned char>(board.lines[static_cast<std::size_t>(line)][static_cast<std::size_t>(col)])) != 0;
    }

    struct Cell {
        int line = -1, col = -1;
        bool Valid() const { return line >= 0 && col >= 0; }
        bool operator==(const Cell&) const = default;
    };

    inline Cell FirstCell(const Board& board) {
        for (int line = 0; line < static_cast<int>(board.lines.size()); ++line)
            for (int col = 0; col < static_cast<int>(board.lines[static_cast<std::size_t>(line)].size()); ++col)
                if (Selectable(board, line, col)) return {line, col};
        return {};
    }

    inline int CharIndex(const Board& board, Cell cell) {
        if (!cell.Valid() || cell.line >= static_cast<int>(board.starts.size())) return -1;
        return board.starts[static_cast<std::size_t>(cell.line)] + cell.col;
    }

    inline Cell CellAt(const Board& board, int index) {
        for (std::size_t line = 0; line < board.lines.size(); ++line) {
            const int start = board.starts[line];
            if (index >= start && index < start + static_cast<int>(board.lines[line].size())) return {static_cast<int>(line), index - start};
        }
        return {};
    }

    inline int NearestCol(const Board& board, int line, int col) {
        const int width = line >= 0 && line < static_cast<int>(board.lines.size()) ? static_cast<int>(board.lines[static_cast<std::size_t>(line)].size()) : 0;
        for (int reach = 0; reach < width + col + 1; ++reach) {
            if (Selectable(board, line, col - reach)) return col - reach;
            if (Selectable(board, line, col + reach)) return col + reach;
        }
        return -1;
    }

    // Pad / arrow navigation over the board: left and right step a character but cross a word in one step (the engine
    // highlights the whole word anyway); up and down keep the column, landing on the nearest selectable character.
    inline Cell Step(const Board& board, Cell cell, int dx, int dy) {
        if (!cell.Valid() || !Selectable(board, cell.line, cell.col)) return FirstCell(board);
        if (dy != 0) {
            const int count = static_cast<int>(board.lines.size());
            for (int line = cell.line + (dy > 0 ? 1 : -1); line >= 0 && line < count; line += dy > 0 ? 1 : -1)
                if (const int col = NearestCol(board, line, cell.col); col >= 0) {
                    cell = {line, col};
                    break;
                }
        }
        if (dx != 0) {
            const int step = dx > 0 ? 1 : -1;
            int col = cell.col;
            while (Letter(board, cell.line, col) && Letter(board, cell.line, col + step)) col += step;
            for (col += step; col >= 0 && col < static_cast<int>(board.lines[static_cast<std::size_t>(cell.line)].size()); col += step)
                if (Selectable(board, cell.line, col)) return {cell.line, col};
        }
        return cell;
    }

    inline int ListFirst(int first, int selected, int count, int rows) {
        if (rows <= 0 || count <= rows) return 0;
        if (selected >= 0 && selected < first) first = selected;
        if (selected >= first + rows) first = selected - rows + 1;
        return std::clamp(first, 0, count - rows);
    }

    // Asked only once BGSTerminal::Activate has passed its in-use, lock and hacking checks: what is left is the walk-up and
    // seat, where power armor is refused. NPCs keep the seat: their terminal use is AI, not a menu.
    inline bool OpensInstantly(bool styled, bool instant, bool byPlayer) { return styled && instant && byPlayer; }

    // Opened where the player stands, the terminal's own screen is too far to read.
    inline bool DrawsOnMonitor(std::string_view display, bool openedInstantly) { return display != "fullscreen" && !openedInstantly; }
}
