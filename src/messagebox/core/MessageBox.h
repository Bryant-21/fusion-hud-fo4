#pragma once
// The message box's text and list rules. The stock MessageBoxMenu has no cancel; this one's Esc / B presses the button
// that backs out (CancelButton). A key already down when a message appears answers nothing until it comes up, so the
// key that raised the box doesn't also answer it, while a fresh confirm goes straight through as in the stock box.
#include "core/HintBarMirror.h"
#include "fusionui/PadText.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionhud::messagebox {
    inline constexpr float kArmSeconds = 0.2F;
    inline constexpr int kVisibleButtons = 8;

    // Flash text fields end lines with \r; trailing blank lines only pad the box, and spaces that indent a line in the
    // stock field (Horizon's menus) only push it off our own layout.
    inline std::string CleanBody(std::string_view text) {
        std::string body;
        body.reserve(text.size());
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\r') {
                body += '\n';
                if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
            } else body += text[i];
        }
        std::string lines;
        for (std::size_t start = 0; start < body.size();) {
            const auto end = std::min(body.find('\n', start), body.size());
            const auto first = body.find_first_not_of(" \t", start);
            if (first < end) lines.append(body, first, body.find_last_not_of(" \t", end - 1) + 1 - first);
            lines += '\n';
            start = end + 1;
        }
        const auto last = lines.find_last_not_of('\n');
        lines.erase(last == std::string::npos ? 0 : last + 1);
        lines.erase(0, std::min(lines.find_first_not_of('\n'), lines.size()));
        return lines;
    }

    // A $Controller_Buttons letter as the button it draws (UIUtils::GetButtonHTMLFromUserEvent's ButtonCodeToCharMap:
    // Xbox upper case, PlayStation lower case, the D-pad t-w, arrow keys T-W); empty for a letter the font has no button for.
    inline std::string_view ControllerButtonName(char glyph) {
        static constexpr std::pair<char, std::string_view> kNames[]{
            {'A', "A"}, {'B', "B"}, {'C', "X"}, {'D', "Y"}, {'E', "Back"}, {'F', "LS"}, {'G', "LB"}, {'H', "LS"},
            {'I', "LT"}, {'K', "RS"}, {'L', "RB"}, {'M', "RS"}, {'N', "RT"}, {'O', "Start"},
            {'a', "Cross"}, {'b', "Triangle"}, {'c', "Square"}, {'d', "Circle"}, {'f', "L3"}, {'g', "L1"}, {'i', "L3"},
            {'j', "L2"}, {'l', "R3"}, {'m', "R1"}, {'n', "R3"}, {'o', "R2"}, {'p', "Options"}, {'z', "Touchpad"},
            {'T', "Left"}, {'U', "Right"}, {'V', "Down"}, {'W', "Up"},
            {'t', "D-pad Left"}, {'u', "D-pad Right"}, {'v', "D-pad Down"}, {'w', "D-pad Up"}};
        for (const auto& [letter, name] : kNames)
            if (letter == glyph) return name;
        return {};
    }

    // Begins a line the message greys out (TextFromHtml's markDim); the box draws it faded.
    inline constexpr char kDimLine = '\x1E';

    // A <font> tag's colour as dark as greyed-out text on the stock black box. Sim Settlements 2 writes a cost it can pay in
    // #999999 and one it can't in #222222.
    inline std::optional<bool> DimFont(std::string_view tag) {
        const auto at = tag.find("color=");
        const auto hash = at == std::string_view::npos ? at : tag.find('#', at);
        std::uint32_t rgb{};
        if (hash == std::string_view::npos || std::from_chars(tag.data() + hash + 1, tag.data() + tag.size(), rgb, 16).ec != std::errc{}) return {};
        return std::max({rgb >> 16 & 0xFF, rgb >> 8 & 0xFF, rgb & 0xFF}) < 0x60;
    }

    // A Flash htmlText as plain text: the engine writes a button as <font face='$Controller_Buttons_Inverted'>t</font>,
    // which the field's .text leaves as a bare "t"; here it is a pad token (fusionui/PadText.h) reading [D-pad Left] off
    // a pad. Paragraphs and list items end lines. With `markDim` a line that starts in a greyed-out font starts with kDimLine.
    inline std::string TextFromHtml(std::string_view html, bool padButtons = true, bool markDim = false) {
        const auto lower = [](std::string_view s) {
            std::string out(s);
            std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        };
        struct Font {
            bool button{}, dim{};
        };
        std::string text, ended;
        std::vector<Font> fonts;
        const auto mark = [&] {
            if (!markDim || fonts.empty() || !fonts.back().dim) return;
            const auto last = text.find_last_not_of(" \t");
            if (last == std::string::npos || text[last] == '\n') text += kDimLine;
        };
        for (std::size_t i = 0; i < html.size();) {
            if (html[i] == '<') {
                const auto end = html.find('>', i);
                if (end == std::string_view::npos) break;
                const auto tag = lower(html.substr(i + 1, end - i - 1));
                if (tag.starts_with("font"))
                    fonts.push_back({tag.find("controller_buttons") != std::string::npos, DimFont(tag).value_or(!fonts.empty() && fonts.back().dim)});
                else if (tag == "/font" && !fonts.empty()) fonts.pop_back();
                else if (tag.starts_with("br")) text += '\n';
                else if (tag == "/p" || tag == "/li") {
                    // A list item and its paragraph close together: one line.
                    if (ended.empty() || ended == tag) text += '\n';
                    ended = tag;
                }
                i = end + 1;
                continue;
            }
            ended.clear();
            if (html[i] != ' ' && html[i] != '\t' && html[i] != '\r' && html[i] != '\n') mark();
            if (html[i] == '&') {
                static constexpr std::pair<std::string_view, char> kEntities[]{
                    {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&nbsp;", ' '}};
                // Flash's htmlText getter writes entities in upper case (&NBSP;).
                const auto entity = std::ranges::find_if(kEntities, [&](const auto& e) { return lower(html.substr(i, e.first.size())) == e.first; });
                if (entity != std::end(kEntities)) {
                    text += entity->second;
                    i += entity->first.size();
                    continue;
                }
            }
            if (!fonts.empty() && fonts.back().button) {
                if (const auto name = ControllerButtonName(html[i]); padButtons && !name.empty())
                    text += fusionui::padtext::Token(hintbar::GlyphPad(html.substr(i, 1)), "[" + std::string(name) + "]");
            } else text += html[i];
            ++i;
        }
        return text;
    }

    // Some mods hand the stock button list htmlText (NEC's repair rows: <P ALIGN="CENTER"><TEXTFORMAT TABSTOPS=...>).
    // Horizon puts icons of its own font file in the button font's letters: ours would name a pad button for each.
    inline std::string ButtonLabel(std::string_view text) {
        return text.find("</") == std::string_view::npos ? std::string(text) : CleanBody(TextFromHtml(text, false));
    }

    // Whether a label names the way out: FO4's own Cancel / No / Exit / Leave / Do nothing answers in its languages.
    inline bool BacksOut(std::string_view label) {
        static constexpr std::string_view kWords[]{
            "cancel", "no", "exit", "back", "leave", "do nothing", "close", "return to", "done", "never mind", "nevermind", "not now", "later", "quit",
            "Abbrechen", "Nein", "Verlassen", "Gehen", "Nichts tun", "Zurück", "Beenden", "Schließen",
            "Annuler", "Non", "Partir", "Quitter", "Ne rien faire", "Retour", "Fermer",
            "Cancelar", "Márchate", "Vete", "Salir", "Volver", "Atrás", "Cerrar",
            "Annulla", "Vai via", "Esci", "Non fare niente", "Indietro", "Chiudi",
            "Anuluj", "Nie", "Odejdź", "Wyjdź", "Wyjście", "Nic nie rób", "Wstecz", "Wróć", "Zamknij",
            "Não", "Ir embora", "Sair", "Voltar", "Fechar",
            "Отмена", "Нет", "Уйти", "Выйти", "Выход", "Ничего не делать", "Назад", "Закрыть",
            "キャンセル", "いいえ", "出る", "何もしない", "戻る", "閉じる", "終了",
            "取消", "否", "離開", "离开", "不做任何", "返回", "退出",
            "취소", "아니요", "아니오", "나가기", "떠나기", "뒤로", "닫기"};
        const auto alnum = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; };
        const auto high = [](char c) { return static_cast<unsigned char>(c) >= 0x80; };
        while (!label.empty() && !high(label.front()) && !alnum(label.front())) label.remove_prefix(1);
        return std::ranges::any_of(kWords, [&](std::string_view word) {
            if (label.size() < word.size() ||
                !std::ranges::equal(label.substr(0, word.size()), word, {}, [](unsigned char c) { return std::tolower(c); }, [](unsigned char c) { return std::tolower(c); }))
                return false;
            if (label.size() == word.size()) return true;
            // "No" is not "Notes"; Chinese and Japanese (lead bytes from 0xE3) put no space between words.
            const char next = label[word.size()];
            return high(next) ? static_cast<unsigned char>(next) >= 0xE3 : !alnum(next);
        });
    }

    // The button Esc / B presses, -1 for none. FO4 and its mods put the way out last or first ("No / Yes", "Cancel /
    // Travel to Far Harbor"), so a fixed place would answer Yes. A box that names none waits for a pick, as FO4's does.
    inline int CancelButton(const std::vector<std::string>& labels) {
        if (labels.size() == 1 || (!labels.empty() && BacksOut(labels.back()))) return static_cast<int>(labels.size()) - 1;
        return !labels.empty() && BacksOut(labels.front()) ? 0 : -1;
    }

    // One answer per message. The stock menu stays open while the engine shows its next queued message, so each new
    // message (session) arms again; only the message already answered stays disarmed. `keyDown`: an answer key is down
    // (AnswerKeyDown). One down as the message appears is the key that raised it (Scrap's R, a held E): the message arms
    // once it comes up. A timed window instead dropped fast confirms, and scrapping a pile of junk waited on every box.
    struct Answer {
        std::uint64_t session{};
        std::uint64_t answered{};
        bool waiting{};
        bool Show(std::uint64_t next, bool keyDown) {
            if (next == session) return false;
            session = next;
            waiting = keyDown;
            return true;
        }
        bool Armed(bool keyDown) {
            waiting = waiting && keyDown;
            return !waiting && answered != session;
        }
        void Press() { answered = session; }
    };

    // A press waits here for the main thread, and only for the message it was made on: a new message or the menu closing
    // drops it, so it never answers the next box.
    struct PendingPress {
        std::uint64_t session{};
        std::optional<int> press;
        void Next() {
            ++session;
            press.reset();
        }
        bool Press(std::uint64_t on, int button) {
            if (on != session) return false;
            press = button;
            return true;
        }
        std::optional<int> Take() { return std::exchange(press, std::nullopt); }
    };

    inline int Move(int selected, int delta, int count) { return count <= 0 ? 0 : std::clamp(selected + delta, 0, count - 1); }

    // A workbench confirm's component list (what a scrap returns, what a repair lacks), one source per line under the
    // question: "Source (2): Steel (3), Screw". Without a source name each component has its own line.
    struct ConfirmSource {
        std::string name;
        std::vector<std::string> components;
    };
    inline std::string ConfirmBody(std::string_view question, const std::vector<ConfirmSource>& sources) {
        auto body = CleanBody(question);
        for (const auto& source : sources) {
            std::string line = CleanBody(source.name);
            std::string parts;
            for (const auto& component : source.components) {
                const auto part = CleanBody(component);
                if (part.empty()) continue;
                if (!parts.empty()) parts += line.empty() ? "\n" : ", ";
                parts += part;
            }
            if (!line.empty() && !parts.empty()) line += ": ";
            line += parts;
            if (line.empty()) continue;
            body += body.empty() ? "" : "\n";
            body += line;
        }
        return body;
    }

    // A choice keeps its style's text size and wraps, as FO3 / FO4's own boxes do; each line past the first adds a line to
    // its row.
    inline float ChoiceHeight(int lines, float row, float line) { return row + static_cast<float>(std::max(lines, 1) - 1) * line; }

    // The list shows any run of `rows` choices as it scrolls, so it takes the tallest run and the box keeps one size;
    // rows drop while that run is taller than `cap`, so many wrapped choices scroll rather than run off the screen.
    struct ListFit {
        int rows;
        float height;
    };
    inline ListFit FitList(const std::vector<float>& pitches, int rows, float cap) {
        const int count = static_cast<int>(pitches.size());
        for (rows = std::min(rows, count);; --rows) {
            float tallest = 0;
            for (int first = 0; first + rows <= count; ++first) {
                float run = 0;
                for (int i = first; i < first + rows; ++i) run += pitches[static_cast<std::size_t>(i)];
                tallest = std::max(tallest, run);
            }
            if (tallest <= cap || rows <= 1) return {rows, tallest};
        }
    }

    inline int FirstVisible(int selected, int count, int visible = kVisibleButtons) {
        return std::clamp(selected - visible + 1, 0, std::max(0, count - visible));
    }

    // A body taller than the box's cap scrolls inside it (messageboxmenu.swf BodyScrollUp / BodyScrollDown); the box keeps
    // its size. Each new body starts at the top.
    struct BodyScroll {
        std::size_t body{};
        float offset{};
        void Show(std::size_t next) {
            if (next == body) return;
            body = next;
            offset = 0;
        }
        float Step(float delta, float content, float view) {
            offset = std::clamp(offset + delta, 0.0F, std::max(0.0F, content - view));
            return offset;
        }
    };

    struct Thumb {
        float top, height;
    };
    inline Thumb ScrollThumb(float view, float content, float offset) {
        if (view <= 0 || content <= view) return {0, view};
        const float height = std::max(view * view / content, std::min(view, 12.0F));
        return {(view - height) * std::clamp(offset / (content - view), 0.0F, 1.0F), height};
    }
}
