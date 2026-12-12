#include "core/FnvTiles.h"
#include "hud/UiText.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <format>
#include <set>

namespace fusionhud::fnvui {
    namespace {
        std::string Lower(std::string_view text) {
            std::string out(text);
            std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        bool Same(std::string_view a, std::string_view b) {
            return a.size() == b.size() && std::ranges::equal(a, b, [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
        }

        std::string_view Trim(std::string_view text) {
            const auto first = text.find_first_not_of(" \t\r\n");
            if (first == std::string_view::npos) return {};
            return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
        }

        std::optional<float> ParseNumber(std::string_view text) {
            const std::string s(Trim(text));
            if (s.empty()) return std::nullopt;
            char* end{};
            const float v = std::strtof(s.c_str(), &end);
            return end == s.c_str() + s.size() ? std::optional(v) : std::nullopt;
        }

        std::string Entities(std::string_view text) {
            std::string out;
            for (std::size_t i = 0; i < text.size(); ++i) {
                const auto end = text[i] == '&' ? text.find(';', i) : std::string_view::npos;
                if (end == std::string_view::npos || end - i > 40) {
                    out += text[i];
                    continue;
                }
                out += Entity(text.substr(i + 1, end - i - 1));
                i = end;
            }
            return out;
        }

        Value Constant(std::string_view raw) {
            const auto text = Entities(raw);
            if (const auto number = ParseNumber(text)) return Value::Num(*number);
            return Value::Str(std::string(Trim(text)));
        }

        std::vector<Op> ParseOps(const std::vector<XmlNode>& nodes) {
            std::vector<Op> ops;
            for (const auto& node : nodes) {
                Op op{Lower(node.name), {}};
                if (const auto src = node.attrs.find("src"); src != node.attrs.end()) {
                    op.operand.kind = Operand::Kind::Ref;
                    op.operand.src = Lower(Trim(src->second));
                    const auto trait = node.attrs.find("trait");
                    op.operand.trait = trait != node.attrs.end() ? Lower(Trim(trait->second)) : std::string{};
                } else if (!node.children.empty()) {
                    op.operand.kind = Operand::Kind::Nested;
                    op.operand.ops = ParseOps(node.children);
                } else op.operand.constant = Constant(node.text);
                ops.push_back(std::move(op));
            }
            return ops;
        }

        bool IsTile(std::string_view type) {
            static const std::set<std::string, std::less<>> types{"menu", "rect", "image", "text", "hotrect", "nif", "radial", "window"};
            return types.contains(type);
        }

        std::vector<std::string> Segments(std::string_view path) {
            std::vector<std::string> out;
            std::size_t start = 0;
            for (std::size_t i = 0; i <= path.size(); ++i) {
                if (i < path.size() && path[i] != '/' && path[i] != '\\') continue;
                if (const auto part = Trim(path.substr(start, i - start)); !part.empty()) out.emplace_back(part);
                start = i + 1;
            }
            return out;
        }

        std::string LooseKey(std::string_view path) {
            std::string key;
            for (const auto& part : Segments(path)) key += (key.empty() ? "" : "\\") + Lower(part);
            return key;
        }

        Tile* Child(Tile& tile, std::string_view name) {
            for (auto& child : tile.children)
                if (Same(child->name, name)) return child.get();
            return nullptr;
        }

        std::optional<Rect> Intersect(const std::optional<Rect>& a, const Rect& b) {
            if (!a) return b;
            const float x0 = std::max(a->x, b.x), y0 = std::max(a->y, b.y);
            const float x1 = std::min(a->x + a->w, b.x + b.w), y1 = std::min(a->y + a->h, b.y + b.h);
            return Rect{x0, y0, std::max(0.0F, x1 - x0), std::max(0.0F, y1 - y0)};
        }

        void Hide(Tile& tile) {
            tile.shown = false;
            for (auto& child : tile.children) Hide(*child);
        }

        std::array<float, 32> g_fontSizes{};

        // FNV's scrollbar_vert.xml is not shipped, and its value accumulates arrow clicks through the engine's
        // change-driven update. Its inputs and outputs stand in for it; Bridge::Click steps `_current_value`.
        // shortcut: the bar itself (marker, arrows) does not draw; draw one if a mod's scroll bar must be seen.
        constexpr std::string_view kScrollbar = R"xml(<_width>32</_width><_height>450</_height><_x>0</_x><_y>0</_y>
<_number_of_items>9</_number_of_items><_number_of_visible_items>5</_number_of_visible_items>
<_step_size>1</_step_size><_jump_size><copy src="me()" trait="_number_of_visible_items"/><sub>1</sub></_jump_size>
<_current_value>0</_current_value><_scroll_to_end>0</_scroll_to_end>
<x><copy src="me()" trait="_x"/></x><y><copy src="me()" trait="_y"/></y>
<width><copy src="me()" trait="_width"/></width><height><copy src="me()" trait="_height"/></height>)xml";
    }

    float Value::Number() const { return isString ? ParseNumber(str).value_or(0.0F) : num; }

    std::string Value::Text() const {
        if (isString) return str;
        if (std::abs(num) < 1e9F && num == std::floor(num)) return std::format("{}", static_cast<long long>(num));
        return std::format("{:g}", num);
    }

    std::string Entity(std::string_view name) {
        static const std::map<std::string, std::string, std::less<>> known{
            {"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"}, {"nbsp", " "},
            {"true", "1"}, {"false", "0"}, {"scale", "-1"}, {"left", "1"}, {"center", "2"}, {"right", "4"},
            {"nosystemcolor", "0"}, {"uselocalcolor", "0"}, {"hudmain", "1"}, {"xbox", "0"}, {"generic", "0"}};
        const auto lower = Lower(name);
        if (lower == "-sok") return fusionhud::i18n::Text("$OK", "OK");
        if (lower == "-skbprevtrack") return fusionhud::i18n::Text("$FusionHUD_Previous", "Previous");
        if (lower == "-stargettypetake") return fusionhud::i18n::Text("$FusionHUD_Take", "Take");
        if (const auto found = known.find(lower); found != known.end()) return found->second;
        // Game settings: &-sExit; reads sExit, whose English text is the name.
        if (lower.starts_with("-s") && name.size() > 2) return std::string(name.substr(2));
        return "0";
    }

    // Approximate line heights of FNV's fonts 1-8 (fonts_en.txt: Monofonto and Futura at their menu sizes).
    float FontSize(int font) {
        static constexpr std::array<float, 9> kStock{24.0F, 28.0F, 26.0F, 22.0F, 32.0F, 18.0F, 32.0F, 26.0F, 36.0F};
        if (font >= 0 && font < static_cast<int>(g_fontSizes.size()) && g_fontSizes[static_cast<std::size_t>(font)] > 0.0F)
            return g_fontSizes[static_cast<std::size_t>(font)];
        return font >= 1 && font <= 8 ? kStock[static_cast<std::size_t>(font)] : kStock[0];
    }

    void SetFontSize(int font, float size) {
        if (font >= 0 && font < static_cast<int>(g_fontSizes.size())) g_fontSizes[static_cast<std::size_t>(font)] = size;
    }

    float FontSizeFromFile(std::string_view file) {
        auto stem = file.substr(file.find_last_of("/\\") + 1);
        stem = stem.substr(0, stem.find('.'));
        std::size_t start = stem.size();
        while (start > 0 && std::isdigit(static_cast<unsigned char>(stem[start - 1]))) --start;
        return start < stem.size() ? ParseNumber(stem.substr(start)).value_or(0.0F) : 0.0F;
    }

    XmlNode ParseXml(std::string_view text) {
        // Reading, building and freeing a node recurse into its children: past this depth, nodes join the deepest one.
        constexpr std::size_t kMaxDepth = 64;
        XmlNode root;
        std::vector<XmlNode*> stack{&root};
        std::size_t unnested = 0;  // open elements past kMaxDepth, whose end tags close nothing
        std::size_t i = 0;
        while (i < text.size()) {
            if (text[i] != '<') {
                const auto end = text.find('<', i);
                stack.back()->text += text.substr(i, end - i);
                if (end == std::string_view::npos) break;
                i = end;
                continue;
            }
            if (text.substr(i, 4) == "<!--") {
                const auto end = text.find("-->", i + 4);
                i = end == std::string_view::npos ? text.size() : end + 3;
                continue;
            }
            const auto close = text.find('>', i);
            if (close == std::string_view::npos) break;
            auto tag = text.substr(i + 1, close - i - 1);
            i = close + 1;
            if (tag.empty() || tag[0] == '!' || tag[0] == '?') continue;
            if (tag[0] == '/') {
                if (unnested) --unnested;
                else if (stack.size() > 1) stack.pop_back();
                continue;
            }
            const bool selfClosing = tag.back() == '/';
            if (selfClosing) tag.remove_suffix(1);
            const auto nameEnd = std::min(tag.find_first_of(" \t\r\n"), tag.size());
            XmlNode node{.name = std::string(tag.substr(0, nameEnd))};
            auto rest = tag.substr(nameEnd);
            while (!(rest = Trim(rest)).empty()) {
                const auto eq = rest.find('=');
                if (eq == std::string_view::npos) break;
                const auto key = Lower(Trim(rest.substr(0, eq)));
                rest = Trim(rest.substr(eq + 1));
                std::string value;
                if (!rest.empty() && (rest[0] == '"' || rest[0] == '\'')) {
                    const auto end = rest.find(rest[0], 1);
                    value = std::string(rest.substr(1, end == std::string_view::npos ? std::string_view::npos : end - 1));
                    rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
                } else {
                    const auto end = std::min(rest.find_first_of(" \t\r\n"), rest.size());
                    value = std::string(rest.substr(0, end));
                    rest = rest.substr(end);
                }
                node.attrs[key] = value;
            }
            stack.back()->children.push_back(std::move(node));
            if (selfClosing) continue;
            if (stack.size() > kMaxDepth) ++unnested;
            else stack.push_back(&stack.back()->children.back());
        }
        return root;
    }

    Bridge::Bridge(ReadFile reader) : read(std::move(reader)) {
        Menu("HUDMainMenu", true);
        screen_.name = "screen()";
        globals_.name = "globals()";
        // FNV's reticle colour (TFDCDrive copies it onto its vehicle reticle) is the HUD colour.
        loose_[LooseKey("HUDMainMenu\\ReticleCenter\\reticle_center\\systemcolor")] = Value::Num(1.0F);
    }

    Tile* Bridge::Menu(std::string_view name, bool create) {
        for (auto& menu : menus_)
            if (Same(menu->name, name)) return menu.get();
        if (!create) return nullptr;
        auto& menu = menus_.emplace_back(std::make_unique<Tile>());
        menu->type = "menu";
        menu->name = std::string(name);
        return menu.get();
    }

    void Bridge::Build(const XmlNode& node, Tile& tile, int depth) {
        for (const auto& child : node.children) {
            const auto type = Lower(child.name);
            if (IsTile(type)) {
                auto& made = tile.children.emplace_back(std::make_unique<Tile>());
                made->type = type;
                const auto name = child.attrs.find("name");
                made->name = name != child.attrs.end() ? name->second : std::string{};
                made->parent = &tile;
                Build(child, *made, depth);
            } else if (type == "template") {
                if (const auto name = child.attrs.find("name"); name != child.attrs.end()) templates_[Lower(Trim(name->second))] = child;
            } else if (type == "include") {
                const auto src = child.attrs.find("src");
                if (depth >= 8 || src == child.attrs.end() || !read) continue;
                if (Same(Trim(src->second), "scrollbar_vert.xml")) Build(ParseXml(kScrollbar), tile, depth + 1);
                else if (const auto bytes = read("menus\\prefabs\\" + src->second)) Build(ParseXml(*bytes), tile, depth + 1);
            } else {
                auto& trait = tile.traits[type];
                trait = {};
                if (child.children.empty()) trait.value = Constant(child.text);
                else trait.ops = ParseOps(child.children);
            }
        }
    }

    bool Bridge::Inject(std::string_view menu, std::string_view file) {
        std::string path;
        for (const char c : Trim(file)) path += c == '/' ? '\\' : c;
        if (Lower(path).starts_with("data\\")) path.erase(0, 5);
        const auto bytes = read ? read(path) : std::nullopt;
        if (!bytes) return false;
        Build(ParseXml(*bytes), *Menu(menu, true), 0);
        return true;
    }

    Tile* Bridge::LoadMenu(std::string_view file) {
        const auto bytes = read ? read(std::string(file)) : std::nullopt;
        if (!bytes) return nullptr;
        const auto xml = ParseXml(*bytes);
        const auto found = std::ranges::find_if(xml.children, [](const XmlNode& n) { return Same(n.name, "menu"); });
        if (found == xml.children.end()) return nullptr;
        const auto name = found->attrs.contains("name") ? found->attrs.at("name") : std::string(file);
        std::erase_if(menus_, [&](const auto& menu) { return Same(menu->name, name); });
        auto* menu = Menu(name, true);
        Build(*found, *menu, 0);
        return menu;
    }

    std::pair<Tile*, std::string> Bridge::Locate(std::string_view path) const {
        const auto parts = Segments(path);
        if (parts.size() < 2) return {nullptr, {}};
        Tile* tile{};
        for (const auto& menu : menus_)
            if (Same(menu->name, parts.front())) tile = menu.get();
        for (std::size_t i = 1; tile && i + 1 < parts.size(); ++i) tile = Child(*tile, parts[i]);
        return {tile, Lower(parts.back())};
    }

    void Bridge::SetTrait(Tile& tile, std::string_view trait, Value value) {
        auto& slot = tile.traits[Lower(trait)];
        slot.ops.clear();
        slot.value = std::move(value);
        slot.generation = 0;
    }

    void Bridge::Set(std::string_view path, Value value) {
        if (const auto [tile, trait] = Locate(path); tile) SetTrait(*tile, trait, std::move(value));
        else if (const auto key = LooseKey(path); !key.empty()) loose_[key] = std::move(value);
    }

    Value Bridge::Get(std::string_view path) {
        if (const auto [tile, trait] = Locate(path); tile) return Eval(*tile, trait);
        const auto found = loose_.find(LooseKey(path));
        return found != loose_.end() ? found->second : Value::Num(0.0F);
    }

    bool Bridge::Loaded(std::string_view path) const {
        return Locate(std::string(path) + "\\_").first != nullptr;
    }

    bool Bridge::AddFromTemplate(std::string_view parent, std::string_view templ, std::string_view name) {
        auto* tile = Locate(std::string(parent) + "\\_").first;
        const auto found = templates_.find(Lower(Trim(templ)));
        if (!tile || found == templates_.end()) return false;
        const auto before = tile->children.size();
        // A copy: a template naming itself inside would be replaced while Build walks it.
        const XmlNode copy = found->second;
        Build(copy, *tile, 0);
        if (tile->children.size() == before) return false;
        if (!Trim(name).empty()) tile->children[before]->name = std::string(Trim(name));
        return true;
    }

    bool Bridge::Unload(std::string_view path) {
        auto* tile = Locate(std::string(path) + "\\_").first;
        if (!tile || !tile->parent) return false;
        std::erase_if(tile->parent->children, [&](const auto& child) { return child.get() == tile; });
        return true;
    }

    bool Bridge::Click(std::string_view path) {
        const auto [bar, part] = Locate(path);
        if (!bar || !bar->traits.contains("_current_value")) return false;
        const float step = Eval(*bar, "_step_size").Number(), jump = std::max(1.0F, Eval(*bar, "_jump_size").Number());
        const float last = std::max(0.0F, Eval(*bar, "_number_of_items").Number() - Eval(*bar, "_number_of_visible_items").Number());
        const bool toEnd = Eval(*bar, "_scroll_to_end").Number() != 0.0F;
        float value = Eval(*bar, "_current_value").Number();
        if (part == "scrollbar_vert_up") value -= step;
        else if (part == "scrollbar_vert_down") value += step;
        else if (part == "scrollbar_vert_page_up") value = toEnd ? 0.0F : value - jump;
        else if (part == "scrollbar_vert_page_down") value = toEnd ? last : value + jump;
        else return false;
        SetTrait(*bar, "_current_value", Value::Num(std::clamp(value, 0.0F, last)));
        return true;
    }

    void Bridge::ForgetLoose(std::string_view menu) {
        const auto prefix = Lower(menu) + "\\";
        std::erase_if(loose_, [&](const auto& entry) { return entry.first.starts_with(prefix); });
    }

    Tile* Bridge::Find(Tile& root, std::string_view name) {
        if (Same(root.name, name)) return &root;
        for (auto& child : root.children)
            if (auto* found = Find(*child, name)) return found;
        return nullptr;
    }

    Tile* Bridge::Resolve(Tile& tile, std::string_view src) {
        Tile* root = &tile;
        while (root->parent) root = root->parent;
        const auto arg = [&](std::string_view prefix) -> std::optional<std::string_view> {
            if (!src.starts_with(prefix) || !src.ends_with(")")) return std::nullopt;
            return Trim(src.substr(prefix.size(), src.size() - prefix.size() - 1));
        };
        if (src == "me()") return &tile;
        if (src == "parent()") return tile.parent;
        if (src == "grandparent()") return tile.parent ? tile.parent->parent : nullptr;
        if (src == "screen()") return &screen_;
        if (src == "io()") return root;
        if (src == "globals()") return &globals_;
        if (const auto name = arg("sibling(")) {
            if (!tile.parent) return nullptr;
            if (!name->empty()) return Child(*tile.parent, *name);
            auto& siblings = tile.parent->children;
            const auto self = std::ranges::find_if(siblings, [&](const auto& child) { return child.get() == &tile; });
            return self != siblings.begin() && self != siblings.end() ? std::prev(self)->get() : nullptr;
        }
        if (const auto path = arg("custom(")) return Locate(std::string(*path) + "\\_").first;
        if (const auto name = arg("child(")) {
            for (auto& child : tile.children)
                if (auto* found = Find(*child, *name)) return found;
            return nullptr;
        }
        return Find(*root, src);
    }

    Value Bridge::Default(Tile& tile, std::string_view trait) const {
        if (trait == "visible" || trait == "target") return Value::Num(trait == "visible" ? 1.0F : 0.0F);
        if (trait == "alpha" || trait == "red" || trait == "green" || trait == "blue") return Value::Num(255.0F);
        if (tile.type == "text" && trait == "width") return Value::Num(tile.measuredW);
        if (tile.type == "text" && trait == "height") return Value::Num(tile.measuredH);
        if (trait == "string" || trait == "filename") return Value::Str({});
        return Value::Num(0.0F);
    }

    Value Bridge::Eval(Tile& tile, std::string_view name) {
        if (&tile == &screen_) return Value::Num(name == "width" ? screenW : name == "height" ? screenH : 0.0F);
        const auto found = tile.traits.find(name);
        if (found == tile.traits.end()) return Default(tile, name);
        auto& trait = found->second;
        if (trait.ops.empty()) return trait.value;
        // A trait that reads itself through its sources keeps its last value, as the game's change-driven update does.
        if (trait.generation == generation_ || trait.busy) return trait.cached;
        trait.busy = true;
        auto value = Run(tile, trait.ops);
        trait.busy = false;
        trait.cached = std::move(value);
        trait.generation = generation_;
        return trait.cached;
    }

    Value Bridge::OperandValue(Tile& tile, const Operand& operand) {
        switch (operand.kind) {
        case Operand::Kind::Ref: {
            auto* source = Resolve(tile, operand.src);
            return source ? Eval(*source, operand.trait) : Value::Num(0.0F);
        }
        case Operand::Kind::Nested: return Run(tile, operand.ops);
        case Operand::Kind::Constant: break;
        }
        return operand.constant;
    }

    Value Bridge::Run(Tile& tile, const std::vector<Op>& ops) {
        Value acc = Value::Num(0.0F);
        for (const auto& op : ops) {
            const auto operand = OperandValue(tile, op.operand);
            const auto& name = op.name;
            if (name == "copy") {
                acc = operand;
                continue;
            }
            if (name == "add" && (acc.isString || operand.isString)) {
                acc = Value::Str(acc.Text() + operand.Text());
                continue;
            }
            if (name == "eq" || name == "neq") {
                const bool equal = acc.isString || operand.isString ? acc.Text() == operand.Text() : acc.num == operand.num;
                acc = Value::Num(equal == (name == "eq") ? 1.0F : 0.0F);
                continue;
            }
            const float a = acc.Number(), b = operand.Number();
            float r = a;
            if (name == "add") r = a + b;
            else if (name == "sub") r = a - b;
            else if (name == "mul" || name == "mult") r = a * b;
            else if (name == "div") r = b != 0.0F ? a / b : 0.0F;
            else if (name == "mod") r = b != 0.0F ? std::fmod(a, b) : 0.0F;
            else if (name == "min") r = std::min(a, b);
            else if (name == "max") r = std::max(a, b);
            else if (name == "floor") r = std::floor(a);
            else if (name == "ceil") r = std::ceil(a);
            else if (name == "round") r = std::round(a);
            else if (name == "abs") r = std::abs(a);
            else if (name == "gt") r = a > b;
            else if (name == "gte") r = a >= b;
            else if (name == "lt") r = a < b;
            else if (name == "lte") r = a <= b;
            else if (name == "and") r = a != 0.0F && b != 0.0F;
            else if (name == "or") r = a != 0.0F || b != 0.0F;
            else if (name == "not") r = b == 0.0F;
            else if (name == "onlyif") r = b != 0.0F ? a : 0.0F;
            else if (name == "onlyifnot") r = b == 0.0F ? a : 0.0F;
            else continue;  // ref, rand and the menu code's own operators: the value goes on unchanged
            acc = Value::Num(r);
        }
        return acc;
    }

    void Bridge::Walk(Tile& tile, float originX, float originY, float depth, std::optional<Rect> clip, std::vector<DrawItem>& out) {
        if (Eval(tile, "visible").Number() == 0.0F) {
            Hide(tile);
            return;
        }
        const float ax = originX + Eval(tile, "x").Number(), ay = originY + Eval(tile, "y").Number();
        const float w = Eval(tile, "width").Number(), h = Eval(tile, "height").Number();
        const float d = depth + Eval(tile, "depth").Number();
        tile.rect = {ax, ay, w, h};
        tile.shown = true;

        DrawItem item{.tile = &tile, .rect = tile.rect, .clip = clip, .depth = d};
        item.systemColor = static_cast<int>(Eval(tile, "systemcolor").Number());
        const auto channel = [&](std::string_view trait) {
            return static_cast<std::uint8_t>(std::clamp(Eval(tile, trait).Number(), 0.0F, 255.0F));
        };
        item.r = channel("red"), item.g = channel("green"), item.b = channel("blue"), item.a = channel("alpha");
        if (tile.type == "image") {
            item.kind = DrawItem::Kind::Image;
            item.file = Eval(tile, "filename").Text();
            const Rect texture{ax - Eval(tile, "cropx").Number(), ay - Eval(tile, "cropy").Number(), w, h};
            const auto visible = Intersect(tile.rect, texture);
            if (!item.file.empty() && item.file != "0" && w > 0.0F && h > 0.0F && visible->w > 0.0F && visible->h > 0.0F) {
                item.rect = *visible;
                item.u0 = (visible->x - texture.x) / w, item.v0 = (visible->y - texture.y) / h;
                item.u1 = (visible->x + visible->w - texture.x) / w, item.v1 = (visible->y + visible->h - texture.y) / h;
                item.angle = Eval(tile, "rotateangle").Number();
                item.pivotX = ax + Eval(tile, "rotateaxisx").Number(), item.pivotY = ay + Eval(tile, "rotateaxisy").Number();
                out.push_back(std::move(item));
            }
        } else if (tile.type == "text") {
            item.kind = DrawItem::Kind::Text;
            item.text = Eval(tile, "string").Text();
            item.font = static_cast<int>(Eval(tile, "font").Number());
            item.wrap = Eval(tile, "wrapwidth").Number();
            if (const float zoom = Eval(tile, "zoom").Number(); zoom > 0.0F) item.zoom = zoom / 100.0F;
            item.html = Eval(tile, "ishtml").Number() != 0.0F;
            const int justify = static_cast<int>(Eval(tile, "justify").Number());
            item.rect = {justify == 2 ? ax - w / 2 : justify == 4 ? ax - w : ax, ay, w, h};
            tile.rect = item.rect;
            if (!item.text.empty()) out.push_back(std::move(item));
        }

        if (Eval(tile, "clipwindow").Number() != 0.0F) clip = Intersect(clip, tile.rect);
        const bool locus = Eval(tile, "locus").Number() != 0.0F;
        for (auto& child : tile.children) Walk(*child, locus ? ax : originX, locus ? ay : originY, d, clip, out);
    }

    std::vector<DrawItem> Bridge::Layout(Tile& root) {
        std::vector<DrawItem> out;
        Walk(root, 0.0F, 0.0F, 0.0F, std::nullopt, out);
        std::ranges::stable_sort(out, {}, &DrawItem::depth);
        return out;
    }

    void Bridge::Hover(Tile& root, float x, float y) {
        if (root.shown && Eval(root, "target").Number() != 0.0F) SetTrait(root, "mouseover", Value::Num(root.rect.Contains(x, y) ? 1.0F : 0.0F));
        for (auto& child : root.children) Hover(*child, x, y);
    }

    Tile* Bridge::Hit(Tile& root, float x, float y, int id) {
        Tile* hit = root.shown && root.rect.Contains(x, y) && static_cast<int>(Eval(root, "id").Number()) == id ? &root : nullptr;
        for (auto& child : root.children)
            if (auto* found = Hit(*child, x, y, id)) hit = found;
        return hit;
    }

    BookText SplitBookText(std::string_view description) {
        auto text = Trim(description);
        if (!text.starts_with("[Path=")) return {{}, std::string(description)};
        const auto close = text.find(']');
        if (close == std::string_view::npos) return {{}, std::string(description)};
        return {std::string(Trim(text.substr(6, close - 6))), std::string(text.substr(close + 1))};
    }

    std::vector<HtmlBlock> ParseHtml(std::string_view html) {
        std::vector<HtmlBlock> out;
        int align = 1, font = 0;
        const auto addText = [&](std::string_view text) {
            std::size_t start = 0;
            for (std::size_t i = 0; i <= text.size(); ++i) {
                if (i < text.size() && text[i] != '\n' && text[i] != '\r') continue;
                if (const auto line = Entities(text.substr(start, i - start)); !Trim(line).empty())
                    out.push_back({.kind = HtmlBlock::Kind::Text, .text = line, .align = align, .font = font});
                if (i < text.size()) {
                    if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
                    out.push_back({.kind = HtmlBlock::Kind::Break});
                }
                start = i + 1;
            }
        };
        std::size_t i = 0;
        while (i < html.size()) {
            const auto open = html.find('<', i);
            addText(html.substr(i, open - i));
            if (open == std::string_view::npos) break;
            const auto close = html.find('>', open);
            if (close == std::string_view::npos) break;
            auto inner = Trim(html.substr(open + 1, close - open - 1));
            i = close + 1;
            while (inner.ends_with("/")) inner.remove_suffix(1);
            if (inner.empty()) continue;
            const bool closing = inner.front() == '/';
            const auto node = ParseXml(closing ? std::string{} : "<" + std::string(inner) + "/>");
            const XmlNode none;
            const auto& tag = node.children.empty() ? none : node.children.front();
            const auto name = closing ? "/" + Lower(Trim(inner.substr(1))) : Lower(tag.name);
            const auto attr = [&](const char* key) { return tag.attrs.contains(key) ? tag.attrs.at(key) : std::string{}; };
            if (name == "img") {
                std::string file = attr("src");
                std::ranges::replace(file, '/', '\\');
                out.push_back({.kind = HtmlBlock::Kind::Image, .file = file, .w = ParseNumber(attr("width")).value_or(0.0F),
                               .h = ParseNumber(attr("height")).value_or(0.0F), .align = align});
            } else if (name == "br" || name == "p" || name == "/p") out.push_back({.kind = HtmlBlock::Kind::Break});
            else if (name == "div") {
                const auto a = Lower(attr("align"));
                align = a == "center" ? 2 : a == "right" ? 4 : 1;
            } else if (name == "/div") align = 1;
            else if (name == "font") font = static_cast<int>(ParseNumber(attr("face")).value_or(0.0F));
            else if (name == "/font") font = 0;
        }
        return out;
    }

    std::string StripHtml(std::string_view html) {
        std::string out;
        for (const auto& block : ParseHtml(html)) {
            if (block.kind == HtmlBlock::Kind::Text) out += block.text;
            else if (block.kind == HtmlBlock::Kind::Break) out += '\n';
        }
        return out;
    }
}
