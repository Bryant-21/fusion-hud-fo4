#pragma once
// The message box's text and list rules. The stock MessageBoxMenu has no cancel; this one's Esc / B presses the last
// button (Cancel, No or Exit by convention) so no box can trap the player. The first frames after a message appears
// ignore Accept, as the stock list's disableInput does, so the key that raised the box doesn't also answer it.
#include "core/HintBarMirror.h"
#include "fusionui/PadText.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionhud::messagebox {
    inline constexpr float kArmSeconds = 0.2F;
    inline constexpr int kVisibleButtons = 8;

    // Flash text fields end lines with \r; trailing blank lines only pad the box.
    inline std::string CleanBody(std::string_view text) {
        std::string body;
        body.reserve(text.size());
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\r') {
                body += '\n';
                if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
            } else body += text[i];
        }
        const auto last = body.find_last_not_of(" \t\n");
        body.erase(last == std::string::npos ? 0 : last + 1);
        const auto first = body.find_first_not_of(" \t\n");
        return first == std::string::npos ? std::string{} : body.substr(first);
    }

    // A $Controller_Buttons letter as the button it draws (UIUtils::GetButtonHTMLFromUserEvent's ButtonCodeToCharMap:
    // Xbox upper case, PlayStation lower case, the D-pad t-w); empty for a letter the font has no button for.
    inline std::string_view ControllerButtonName(char glyph) {
        static constexpr std::pair<char, std::string_view> kNames[]{
            {'A', "A"}, {'B', "B"}, {'C', "X"}, {'D', "Y"}, {'E', "Back"}, {'F', "LS"}, {'G', "LB"}, {'H', "LS"},
            {'I', "LT"}, {'K', "RS"}, {'L', "RB"}, {'M', "RS"}, {'N', "RT"}, {'O', "Start"},
            {'a', "Cross"}, {'b', "Triangle"}, {'c', "Square"}, {'d', "Circle"}, {'f', "L3"}, {'g', "L1"}, {'i', "L3"},
            {'j', "L2"}, {'l', "R3"}, {'m', "R1"}, {'n', "R3"}, {'o', "R2"}, {'p', "Options"}, {'z', "Touchpad"},
            {'t', "D-pad Left"}, {'u', "D-pad Right"}, {'v', "D-pad Down"}, {'w', "D-pad Up"}};
        for (const auto& [letter, name] : kNames)
            if (letter == glyph) return name;
        return {};
    }

    // A Flash htmlText as plain text: the engine writes a button as <font face='$Controller_Buttons_Inverted'>t</font>,
    // which the field's .text leaves as a bare "t"; here it is a pad token (fusionui/PadText.h) reading [D-pad Left] off
    // a pad. Paragraphs end lines.
    inline std::string TextFromHtml(std::string_view html) {
        const auto lower = [](std::string_view s) {
            std::string out(s);
            std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        };
        std::string text;
        std::vector<bool> buttonFont;
        for (std::size_t i = 0; i < html.size();) {
            if (html[i] == '<') {
                const auto end = html.find('>', i);
                if (end == std::string_view::npos) break;
                const auto tag = lower(html.substr(i + 1, end - i - 1));
                if (tag.starts_with("font")) buttonFont.push_back(tag.find("controller_buttons") != std::string::npos);
                else if (tag == "/font" && !buttonFont.empty()) buttonFont.pop_back();
                else if (tag == "/p" || tag.starts_with("br")) text += '\n';
                i = end + 1;
                continue;
            }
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
            if (!buttonFont.empty() && buttonFont.back()) {
                if (const auto name = ControllerButtonName(html[i]); !name.empty())
                    text += fusionui::padtext::Token(hintbar::GlyphPad(html.substr(i, 1)), "[" + std::string(name) + "]");
            } else text += html[i];
            ++i;
        }
        return text;
    }

    // Some mods hand the stock button list htmlText (NEC's repair rows: <P ALIGN="CENTER"><TEXTFORMAT TABSTOPS=...>).
    inline std::string ButtonLabel(std::string_view text) {
        return text.find("</") == std::string_view::npos ? std::string(text) : CleanBody(TextFromHtml(text));
    }

    // One answer per message. The stock menu stays open while the engine shows its next queued message, so each new
    // message (session) re-arms after kArmSeconds; only the message already answered stays disarmed.
    struct Answer {
        std::uint64_t session{};
        std::uint64_t answered{};
        float age{};
        bool Show(std::uint64_t next) {
            if (next == session) return false;
            session = next;
            age = 0;
            return true;
        }
        bool Armed() const { return age >= kArmSeconds && answered != session; }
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
    // question: "Source (2): Steel (3), Screw".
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
                if (!parts.empty()) parts += ", ";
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
