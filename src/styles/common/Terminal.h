#pragma once
#include "lockterm/core/LockTerm.h"
#include "hud/UiText.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fusionhud::terminal {
    using lockterm::Mode;

    struct Entry {
        std::string text;
        bool done = true;
    };

    // A word that wraps onto the next row takes both hacking highlights.
    struct Highlight {
        int index = -1;  // DisplayText_tf character the highlight starts on
        std::string text;
    };

    // In the stock movie's 826 x 700 stage units: the on-monitor screen draws over them, so the movie's own hit tests
    // land on what the player sees.
    struct Spot {
        float x{}, y{};
    };
    struct Row {
        float y{}, textY{};  // its selection border's top, its text field's
        int entry{};
    };
    struct Geometry {
        Spot header, welcome, display, prompt, response, log, attempts, cursor;
        float charWidth{}, lineHeight{};  // DisplayText_tf's character cell
        std::vector<Row> rows;
        float rowX{}, rowWidth{}, rowHeight{}, rowTextX{};
        float rowSpacing{};  // added after each character of a row, unlike the other fields
        std::array<Spot, 2> scroll;           // the list's ScrollUp / ScrollDown arrows: centre x, top y
        std::array<bool, 2> scrollShown{};
        std::array<Spot, 5> guesses;
        float guessWidth{}, guessHeight{}, cursorWidth{}, cursorHeight{};
        bool cursorShown = false;
    };

    struct View {
        std::uint64_t session{};
        Mode mode = Mode::List;
        std::string header, welcome;
        std::string display;
        bool prompt = false;
        std::string response;
        std::vector<std::string> log;
        bool attempts = false;
        std::string attemptsText;
        int guesses = 0;
        std::vector<Entry> entries;
        int selected = -1;
        bool listReady = false;
        std::array<Highlight, 2> highlights;
        bool animating = false;
        std::string backKey = "Tab", backLabel = fusionhud::i18n::Text("$FusionHUD_Exit", "Exit");
        std::string holotapeLabel;
        bool holotape = false, holotapeEnabled = false;
        Geometry geometry;
        bool screenEffect = true;
        std::optional<std::uint32_t> color;  // the player's own, 0xRRGGBB
    };

    // Run by the game thread against the stock menu.
    struct Outcome {
        int select = -1;
        int hoverIndex = -1, hoverLine = -1;  // hacking: SelectHackingWord(index, line)
        bool accept = false, back = false, holotape = false;
    };

    // Render thread.
    struct State {
        std::uint64_t session = ~0ULL;
        lockterm::Cell cell;
        int first = 0;
        bool armed = false;  // every accept / cancel key seen up since the screen opened
    };

    Outcome Draw(const View& view, State& state);

    // Drawn into a texture of the movie's stage that the movie shows over itself; the movie keeps every input.
    // [Terminals] bScreenEffect = false: no Pip-Boy tint on the white ink, HUD ink instead.
    void DrawMonitor(const View& view);
}
