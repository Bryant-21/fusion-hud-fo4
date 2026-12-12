#include "core/FusionIconRules.h"
#include "core/JsonField.h"
#include "transfer/core/IconClass.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <ranges>

namespace fusionhud::fusionicons {
    namespace {
        using Json = nlohmann::json;

        std::optional<std::uint32_t> Hex(std::string_view text) {
            if (text.starts_with("0x") || text.starts_with("0X")) text.remove_prefix(2);
            std::uint32_t value = 0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
            if (text.empty() || text.size() > 8 || error != std::errc{} || end != text.data() + text.size()) return std::nullopt;
            return value;
        }

        struct Reader {
            Library& library;
            std::vector<std::string>& problems;
            std::map<std::string, std::uint32_t> colors;

            std::uint32_t Color(const Json& value, std::string_view icon) {
                if (!value.is_string()) return 0;
                const auto text = value.get<std::string>();
                if (text.empty() || Lower(text) == "tint") return 0;
                if (const auto named = colors.find(text); named != colors.end()) return named->second;
                if (text.starts_with('#') && text.size() == 7)
                    if (const auto rgb = Hex(std::string_view(text).substr(1))) return *rgb | 0xFF000000;
                problems.push_back(std::format("icon \"{}\": \"{}\" is no colour (#RRGGBB or a name from \"colors\")", icon, text));
                return 0;
            }

            std::optional<Layer> Cell(const Json& value, std::string_view icon) {
                Layer layer;
                if (value.is_number_integer() && value.get<int>() >= 0) {
                    layer.cell = value.get<int>();
                } else if (value.is_array() && value.size() == 2 && value[0].is_number_integer() && value[1].is_number_integer() && value[0].get<int>() >= 0 &&
                           value[1].get<int>() >= 0) {
                    layer.x = value[0].get<int>();
                    layer.y = value[1].get<int>();
                } else {
                    problems.push_back(std::format("icon \"{}\": a cell is an index or [column, row]", icon));
                    return std::nullopt;
                }
                if (!library.cellWidth) {
                    problems.push_back(std::format("icon \"{}\" names a cell, but the library sets no \"cell\" size", icon));
                    return std::nullopt;
                }
                return layer;
            }

            std::optional<Layer> Spec(const Json& value, std::string_view icon) {
                if (!value.is_object()) return Cell(value, icon);
                std::optional<Layer> layer;
                if (const auto rect = value.find("rect"); rect != value.end()) {
                    if (rect->is_array() && rect->size() == 4 && std::ranges::all_of(*rect, [](const Json& n) { return n.is_number_integer() && n.get<int>() >= 0; }) &&
                        (*rect)[2].get<int>() > 0 && (*rect)[3].get<int>() > 0)
                        layer = Layer{(*rect)[0].get<int>(), (*rect)[1].get<int>(), (*rect)[2].get<int>(), (*rect)[3].get<int>()};
                    else problems.push_back(std::format("icon \"{}\": a rect is [x, y, width, height]", icon));
                } else if (const auto cell = value.find("cell"); cell != value.end()) {
                    layer = Cell(*cell, icon);
                } else {
                    problems.push_back(std::format("icon \"{}\" has no \"cell\" or \"rect\"", icon));
                }
                if (layer)
                    if (const auto color = value.find("color"); color != value.end()) layer->color = Color(*color, icon);
                return layer;
            }

            void Icon(const std::string& name, const Json& value) {
                std::vector<Layer> layers;
                const auto list = value.is_object() ? value.find("layers") : value.end();
                if (value.is_object() && list != value.end()) {
                    if (!list->is_array() || list->empty()) problems.push_back(std::format("icon \"{}\": \"layers\" is a list of cells or rects", name));
                    else
                        for (const auto& item : *list)
                            if (auto layer = Spec(item, name)) layers.push_back(*layer);
                            else return;
                } else if (auto layer = Spec(value, name)) {
                    layers.push_back(*layer);
                }
                if (!layers.empty()) library.icons[name] = std::move(layers);
            }

            void Map(const Json& json, const char* section, std::map<std::string, std::string>& out, std::string (*normal)(std::string_view)) {
                const auto found = json.find(section);
                if (found == json.end()) return;
                if (!found->is_object()) {
                    problems.push_back(std::format("\"{}\" maps names to icons", section));
                    return;
                }
                for (const auto& [key, value] : found->items()) {
                    if (!value.is_string() || !library.icons.contains(value.get<std::string>())) {
                        problems.push_back(std::format("\"{}\" \"{}\": no icon by that name", section, key));
                        continue;
                    }
                    auto normalKey = normal ? normal(key) : key;
                    if (normalKey.empty()) problems.push_back(std::format("\"{}\" \"{}\" is no form (Plugin.esp:ID)", section, key));
                    else out[std::move(normalKey)] = value.get<std::string>();
                }
            }
        };

        // The pixel under the point, zero outside: with 16 points a pixel this is a box filter, and the art keeps its edges
        // where it was trimmed.
        float Sample(const std::vector<float>& mask, int width, int height, float x, float y) {
            const int px = static_cast<int>(std::floor(x)), py = static_cast<int>(std::floor(y));
            return px < 0 || py < 0 || px >= width || py >= height ? 0.0F : mask[static_cast<std::size_t>(py) * width + px];
        }
    }

    std::string Lower(std::string_view text) {
        std::string out(text);
        for (auto& c : out)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return out;
    }

    std::string NormalForm(std::string_view plugin, std::uint32_t localID) { return std::format("{}:{:06x}", Lower(plugin), localID & 0xFFFFFF); }

    std::string NormalForm(std::string_view key) {
        const auto colon = key.rfind(':');
        if (colon == std::string_view::npos || colon == 0) return {};
        const auto id = Hex(key.substr(colon + 1));
        return id ? NormalForm(key.substr(0, colon), *id) : std::string{};
    }

    Parsed Parse(std::string_view text, std::string_view file) {
        Parsed out;
        auto& library = out.library;
        library.file = file;
        const auto json = Json::parse(text, nullptr, false);
        if (!json.is_object()) {
            out.problems.push_back("not a JSON object");
            return out;
        }
        const auto version = jsonfield::Get(json, "version", 1);
        const auto title = jsonfield::Get(json, "name", std::string(file.substr(0, file.rfind('.'))));
        const auto atlas = jsonfield::Get(json, "atlas", std::string{});
        if (!version || !title || !atlas) {
            out.problems.push_back("\"version\" is a number, \"name\" and \"atlas\" are text");
            return out;
        }
        if (*version != 1) {
            out.problems.push_back(std::format("version {} is newer than this Fusion HUD reads", *version));
            return out;
        }
        library.name = *title;
        library.atlas = *atlas;
        if (library.atlas.empty()) {
            out.problems.push_back("no \"atlas\" image");
            return out;
        }
        if (const auto plugins = json.find("requires"); plugins != json.end()) {
            if (plugins->is_string()) library.plugins.push_back(plugins->get<std::string>());
            else if (plugins->is_array())
                for (const auto& plugin : *plugins)
                    if (plugin.is_string()) library.plugins.push_back(plugin.get<std::string>());
        }
        if (const auto cell = json.find("cell"); cell != json.end()) {
            if (cell->is_number_integer() && cell->get<int>() > 0) library.cellWidth = library.cellHeight = cell->get<int>();
            else if (cell->is_array() && cell->size() == 2 && (*cell)[0].is_number_integer() && (*cell)[1].is_number_integer() && (*cell)[0].get<int>() > 0 &&
                     (*cell)[1].get<int>() > 0) {
                library.cellWidth = (*cell)[0].get<int>();
                library.cellHeight = (*cell)[1].get<int>();
            } else out.problems.push_back("\"cell\" is a size or [width, height]");
        }
        Reader reader{library, out.problems, {}};
        if (const auto colors = json.find("colors"); colors != json.end() && colors->is_object())
            for (const auto& [name, value] : colors->items()) {
                const auto hex = value.is_string() ? value.get<std::string>() : std::string{};
                if (const auto rgb = hex.starts_with('#') && hex.size() == 7 ? Hex(std::string_view(hex).substr(1)) : std::nullopt) reader.colors[name] = *rgb | 0xFF000000;
                else out.problems.push_back(std::format("colour \"{}\" is no #RRGGBB", name));
            }
        if (const auto icons = json.find("icons"); icons != json.end() && icons->is_object())
            for (const auto& [name, value] : icons->items()) reader.Icon(name, value);
        reader.Map(json, "forms", library.forms, [](std::string_view key) { return NormalForm(key); });
        reader.Map(json, "keywords", library.keywords, Lower);
        reader.Map(json, "tags", library.tags, nullptr);
        reader.Map(json, "groups", library.groups, nullptr);
        reader.Map(json, "types", library.types, Lower);
        out.ok = true;
        return out;
    }

    std::optional<Pick> Resolve(std::span<const Library> libraries, const Item& item) {
        auto first = [&](auto&& members, auto&& keys) -> std::optional<Pick> {
            for (std::size_t i = libraries.size(); i-- > 0;) {
                const auto& map = members(libraries[i]);
                for (const auto& key : keys)
                    if (const auto found = map.find(std::string(key)); found != map.end()) return Pick{i, found->second};
            }
            return std::nullopt;
        };
        const std::array<std::string_view, 1> form{item.form}, tag{item.tag};
        if (!item.form.empty())
            if (auto pick = first([](const Library& l) -> const auto& { return l.forms; }, form)) return pick;
        if (auto pick = first([](const Library& l) -> const auto& { return l.keywords; }, item.keywords)) return pick;
        if (!item.tag.empty())
            if (auto pick = first([](const Library& l) -> const auto& { return l.tags; }, tag)) return pick;
        if (auto pick = first([](const Library& l) -> const auto& { return l.groups; }, item.groups)) return pick;
        return first([](const Library& l) -> const auto& { return l.types; }, item.types);
    }

    std::vector<std::string_view> TypeNames(int glyph) {
        // In transfer::iconclass::Glyph order, which only ever appends.
        constexpr std::string_view kNames[]{"misc", "weapon", "apparel", "medicine", "food", "drink", "armor", "powerarmor", "ammo", "junk", "mod",
                                            "book", "holotape", "pistol", "rifle", "shotgun", "heavy", "launcher", "energy", "blade", "blunt", "fist",
                                            "bow", "grenade", "mine", "shells", "cell", "missile", "arrow", "fusioncore", "hat", "helmet", "eyewear",
                                            "mask", "gloves", "ring", "backpack", "armorarm", "armorleg", "jumpsuit", "syringe", "pills", "inhaler",
                                            "radaway", "meat", "produce", "packaged", "cooked", "water", "soda", "alcohol", "magazine", "note", "key",
                                            "keycard", "bobbypin", "bobblehead", "currency", "plan", "star", "device", "material"};
        static_assert(std::size(kNames) == static_cast<std::size_t>(transfer::iconclass::Glyph::Material) + 1);
        if (glyph < 0 || glyph >= static_cast<int>(std::size(kNames))) return {};
        using G = transfer::iconclass::Glyph;
        const auto g = static_cast<G>(glyph);
        std::string_view broad;
        if (g >= G::Pistol && g <= G::Mine) broad = "weapon";
        else if (g >= G::Shells && g <= G::FusionCore) broad = "ammo";
        else if (g == G::ArmorArm || g == G::ArmorLeg) broad = "armor";
        else if (g >= G::Hat && g <= G::Jumpsuit) broad = "apparel";
        else if (g >= G::Syringe && g <= G::RadAway) broad = "medicine";
        else if (g >= G::Meat && g <= G::Cooked) broad = "food";
        else if (g >= G::Water && g <= G::Alcohol) broad = "drink";
        else if (g == G::Magazine) broad = "book";
        else if (g == G::Plan) broad = "note";
        else if (g == G::Keycard) broad = "key";
        else if (g == G::Material) broad = "junk";
        else if (g >= G::BobbyPin) broad = "misc";
        std::vector<std::string_view> out{kNames[glyph]};
        if (!broad.empty()) out.push_back(broad);
        return out;
    }

    std::vector<std::string> GroupsOf(const tagconfig::Config& config, std::string_view tag) {
        std::vector<std::string> ids;
        for (const auto& group : config.tagGroups) ids.push_back(group.id);
        for (const auto& [name, groups] : config.groups) ids.insert(ids.end(), groups.begin(), groups.end());
        std::ranges::sort(ids);
        ids.erase(std::ranges::unique(ids).begin(), ids.end());
        std::vector<std::pair<std::size_t, std::string>> holding;
        for (auto& id : ids) {
            std::vector<std::string> tags;
            tagconfig::ExpandGroup(config, id, tags);
            std::ranges::sort(tags);
            tags.erase(std::ranges::unique(tags).begin(), tags.end());
            if (std::ranges::binary_search(tags, tag)) holding.emplace_back(tags.size(), std::move(id));
        }
        std::ranges::stable_sort(holding, {}, &std::pair<std::size_t, std::string>::first);
        std::vector<std::string> out;
        for (auto& [size, id] : holding) out.push_back(std::move(id));
        return out;
    }

    std::vector<swficons::Bitmap> Cut(const Library& library, const images::Rgba& atlas, std::string_view icon, int size) {
        const auto found = library.icons.find(std::string(icon));
        if (found == library.icons.end() || size <= 0) return {};
        struct Mask {
            int width, height;
            std::vector<float> alpha;
        };
        std::vector<Mask> masks;
        int frameWidth = 0, frameHeight = 0;
        for (const auto& layer : found->second) {
            // 64-bit: a library's rect or cell can be any int, and the sums below must not wrap past the bounds check.
            std::int64_t x = layer.x, y = layer.y;
            int width = layer.width, height = layer.height;
            if (!width) {
                width = library.cellWidth;
                height = library.cellHeight;
                if (layer.cell >= 0) {
                    const int columns = width ? atlas.width / width : 0;
                    if (!columns) return {};
                    x = layer.cell % columns * width;
                    y = static_cast<std::int64_t>(layer.cell / columns) * height;
                } else {
                    x *= width;
                    y *= height;
                }
            }
            if (width <= 0 || height <= 0 || x < 0 || y < 0 || x + width > atlas.width || y + height > atlas.height) return {};
            Mask mask{width, height, std::vector<float>(static_cast<std::size_t>(width) * height)};
            for (int row = 0; row < height; ++row)
                for (int col = 0; col < width; ++col) {
                    const auto* pixel = atlas.pixels.data() + (static_cast<std::size_t>(y + row) * atlas.width + x + col) * 4;
                    const float brightness = (0.299F * pixel[0] + 0.587F * pixel[1] + 0.114F * pixel[2]) / 255.0F;
                    mask.alpha[static_cast<std::size_t>(row) * width + col] = brightness * pixel[3] / 255.0F;
                }
            frameWidth = std::max(frameWidth, width);
            frameHeight = std::max(frameHeight, height);
            masks.push_back(std::move(mask));
        }
        int left = frameWidth, top = frameHeight, right = 0, bottom = 0;
        for (const auto& mask : masks) {
            const int ox = (frameWidth - mask.width) / 2, oy = (frameHeight - mask.height) / 2;
            for (int row = 0; row < mask.height; ++row)
                for (int col = 0; col < mask.width; ++col)
                    if (mask.alpha[static_cast<std::size_t>(row) * mask.width + col] > 1.0F / 255.0F) {
                        left = std::min(left, ox + col);
                        right = std::max(right, ox + col + 1);
                        top = std::min(top, oy + row);
                        bottom = std::max(bottom, oy + row + 1);
                    }
        }
        if (right <= left || bottom <= top) return {};
        const float margin = static_cast<float>(size) / 32.0F, room = static_cast<float>(size) - 2 * margin;
        const float scale = std::min(room / static_cast<float>(right - left), room / static_cast<float>(bottom - top));
        const float offsetX = (static_cast<float>(size) - scale * static_cast<float>(right - left)) / 2;
        const float offsetY = (static_cast<float>(size) - scale * static_cast<float>(bottom - top)) / 2;
        constexpr int kSamples = 4;
        std::vector<swficons::Bitmap> out;
        for (const auto& mask : masks) {
            const float ox = static_cast<float>((frameWidth - mask.width) / 2 - left), oy = static_cast<float>((frameHeight - mask.height) / 2 - top);
            swficons::Bitmap bitmap{size, std::vector<std::uint8_t>(static_cast<std::size_t>(size) * size)};
            for (int py = 0; py < size; ++py)
                for (int px = 0; px < size; ++px) {
                    float sum = 0;
                    for (int sy = 0; sy < kSamples; ++sy)
                        for (int sx = 0; sx < kSamples; ++sx) {
                            const float x = (static_cast<float>(px) + (static_cast<float>(sx) + 0.5F) / kSamples - offsetX) / scale - ox;
                            const float y = (static_cast<float>(py) + (static_cast<float>(sy) + 0.5F) / kSamples - offsetY) / scale - oy;
                            sum += Sample(mask.alpha, mask.width, mask.height, x, y);
                        }
                    bitmap.alpha[static_cast<std::size_t>(py) * size + px] = static_cast<std::uint8_t>(std::lround(std::clamp(sum / (kSamples * kSamples), 0.0F, 1.0F) * 255.0F));
                }
            out.push_back(std::move(bitmap));
        }
        return out;
    }
}
