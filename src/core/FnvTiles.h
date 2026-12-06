#pragma once
// Coordinates are FNV's: the screen is 960 units high and 960 x aspect wide.
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::fnvui {
    struct Value {
        float num{};
        std::string str;
        bool isString{};

        static Value Num(float v) { return {v, {}, false}; }
        static Value Str(std::string s) { return {0.0F, std::move(s), true}; }
        float Number() const;
        std::string Text() const;
    };

    struct Op;
    struct Operand {
        enum class Kind { Constant, Ref, Nested } kind = Kind::Constant;
        std::string src, trait;  // Ref (lower case)
        std::vector<Op> ops;
        Value constant;
    };
    struct Op {
        std::string name;  // lower case: copy, add, sub, mul, div, min, max, mod, floor, ceil, abs, round, eq, neq, gt,
                           // gte, lt, lte, and, or, not, onlyif, onlyifnot
        Operand operand;
    };

    struct Trait {
        std::vector<Op> ops;  // empty: `value` is a constant
        Value value;
        Value cached;
        std::uint64_t generation{};
        bool busy{};
    };

    struct Rect {
        float x{}, y{}, w{}, h{};
        bool Contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    };

    struct Tile {
        std::string type, name;  // type lower case (menu, rect, image, text, hotrect, ...); name as written
        std::map<std::string, Trait, std::less<>> traits;  // lower-case keys
        std::vector<std::unique_ptr<Tile>> children;
        Tile* parent{};
        float measuredW{}, measuredH{};
        Rect rect;
        bool shown{};
    };

    struct XmlNode {
        std::string name;
        std::map<std::string, std::string> attrs;  // lower-case keys
        std::vector<XmlNode> children;
        std::string text;
    };
    // Lenient, as the game's own reader: comments skipped, a closing tag closes the open element whatever its name
    // (The Frontier writes <_xHudVisible></_HudVisible>). The result is a nameless root holding the top-level nodes.
    XmlNode ParseXml(std::string_view text);

    // An entity's value (&true; = 1, &center; = 2, &-sExit; = Exit); unknown ones are 0.
    std::string Entity(std::string_view name);
    float FontSize(int font);
    void SetFontSize(int font, float size);
    // A .fnt path's size: the trailing number of its name ("RobotoCondensed_18.fnt" -> 18), else 0.
    float FontSizeFromFile(std::string_view file);

    struct DrawItem {
        enum class Kind { Image, Text } kind{};
        Tile* tile{};
        Rect rect;
        std::optional<Rect> clip;
        float u0{}, v0{}, u1 = 1.0F, v1 = 1.0F;  // image: the part of the texture inside `rect` (crop)
        float angle{}, pivotX{}, pivotY{};       // image: rotation (radians) about an absolute pivot
        int systemColor{};          // > 0: the HUD colour
        std::uint8_t r = 255, g = 255, b = 255, a = 255;
        std::string file;           // image: Data\Textures-relative path
        std::string text;
        int font = 1;
        float zoom = 1.0F;          // text: the `zoom` trait (percent) as a factor on the font size
        float wrap{};               // text: wrap width, 0 none
        bool html{};
        float depth{};
    };

    using ReadFile = std::function<std::optional<std::string>(const std::string& path)>;

    class Bridge {
    public:
        explicit Bridge(ReadFile read = {});

        ReadFile read;
        float screenW = 960.0F * 16.0F / 9.0F, screenH = 960.0F;

        // The named menu's root tile (HUDMainMenu always exists); with create, a missing one is made empty.
        Tile* Menu(std::string_view name, bool create = false);
        // `file` is Data-relative; a leading "Data\" is dropped.
        bool Inject(std::string_view menu, std::string_view file);
        Tile* LoadMenu(std::string_view file);
        // "Menu\tile\...\trait" ('/' or '\', any case). Paths to tiles that do not exist keep their value on the side,
        // so a script reads back what it wrote (FNV's vanilla tiles and other menus have no counterpart here).
        void Set(std::string_view path, Value value);
        Value Get(std::string_view path);
        bool Loaded(std::string_view path) const;
        // JIP AddTileFromTemplate: copies a <template> the menu's XML declared.
        bool AddFromTemplate(std::string_view parent, std::string_view templ, std::string_view name);
        bool Unload(std::string_view path);
        // JIP ClickMenuTile. FNV's vertical scroll bar (a tile including scrollbar_vert.xml, emulated: its arrows and
        // page areas are not tiles here) steps `_current_value` for "...\bar\scrollbar_vert_up" / _down / _page_up /
        // _page_down; `_scroll_to_end` makes a page click jump to the end. False for anything else.
        bool Click(std::string_view path);
        // Drops the values scripts kept for a menu's tiles that are not loaded (FNV rebuilds a menu's tiles each open).
        void ForgetLoose(std::string_view menu);

        static void SetTrait(Tile& tile, std::string_view trait, Value value);
        Value Eval(Tile& tile, std::string_view trait);
        void NextFrame() { ++generation_; }
        std::vector<DrawItem> Layout(Tile& root);
        void Hover(Tile& root, float x, float y);
        Tile* Hit(Tile& root, float x, float y, int id);
        static Tile* Find(Tile& root, std::string_view name);

    private:
        Value Default(Tile& tile, std::string_view trait) const;
        Value Run(Tile& tile, const std::vector<Op>& ops);
        Value OperandValue(Tile& tile, const Operand& operand);
        Tile* Resolve(Tile& tile, std::string_view src);
        void Build(const XmlNode& node, Tile& tile, int depth);
        void Walk(Tile& tile, float originX, float originY, float depth, std::optional<Rect> clip, std::vector<DrawItem>& out);
        std::pair<Tile*, std::string> Locate(std::string_view path) const;

        std::vector<std::unique_ptr<Tile>> menus_;
        Tile screen_, globals_;
        std::map<std::string, Value, std::less<>> loose_;
        std::map<std::string, XmlNode, std::less<>> templates_;
        std::uint64_t generation_ = 1;
    };

    struct BookText {
        std::string menu;
        std::string html;
    };
    BookText SplitBookText(std::string_view description);

    // FNV book HTML: <img src= width= height=>, <br>, <p>, <div align=>, <font face=>; other tags are dropped.
    struct HtmlBlock {
        enum class Kind { Text, Image, Break } kind{};
        std::string text;
        std::string file;
        float w{}, h{};
        int align = 1;      // 1 left, 2 center, 4 right
        int font{};         // 0: the tile's
    };
    std::vector<HtmlBlock> ParseHtml(std::string_view html);
    std::string StripHtml(std::string_view html);
}
