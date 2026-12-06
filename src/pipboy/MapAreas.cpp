#include "pch.h"
#include "hud/Pull.h"
#include "pipboy/Parts.h"
#include "pipboy/core/MapAreaRules.h"
#include "fnvui/FnvGameData.h"
#include "fnvui/core/FnvGameRules.h"
#include "reputation/Reputation.h"
#include "GameIDs.h"

#include <RE/B/BSScaleformExternalTexture.h>
#include <array>
#include <format>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

namespace fusionhud::pipboy::mapareas {
namespace {
using Value = Scaleform::GFx::Value;
using Movie = Scaleform::GFx::Movie;
using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
Advance originalPipboy{};

double Number(const Value& object, const char* name, double fallback = 0)
{
    Value value;
    if (!object.IsObject() || !object.GetMember(name, &value)) return fallback;
    if (value.IsNumber()) return value.GetNumber();
    if (value.IsInt()) return value.GetInt();
    if (value.IsUInt()) return value.GetUInt();
    return fallback;
}

bool Member(const Value& object, const char* name, Value& result)
{
    return object.IsObject() && object.GetMember(name, &result) && result.IsObject();
}

Value Layer(Movie& movie, Value& parent, const char* name, bool& created)
{
    Value child;
    const std::array<Value, 1> lookup{Value{name}};
    created = false;
    if (parent.Invoke("getChildByName", &child, lookup) && child.IsDisplayObject()) return child;
    created = true;
    movie.CreateObject(&child, "flash.display.Sprite");
    if (!child.IsDisplayObject()) return {};
    child.SetMember("name", Value{name});
    child.SetMember("mouseEnabled", Value{false});
    child.SetMember("mouseChildren", Value{false});
    const std::array<Value, 2> args{child, Value{0U}};
    if (!parent.Invoke("addChildAt", nullptr, args)) return {};
    return child;
}

void Ellipse(Value& graphics, const core::MapEllipse& shape, bool hostile)
{
    const auto color = hostile ? 0xff6b60U : 0xffffffU;
    const std::array<Value, 3> line{Value{1.0}, Value{color}, Value{0.85}};
    const std::array<Value, 2> fill{Value{color}, Value{0.2}};
    const std::array<Value, 4> bounds{Value{shape.x - shape.rx}, Value{shape.y - shape.ry}, Value{shape.rx * 2}, Value{shape.ry * 2}};
    graphics.Invoke("lineStyle", nullptr, line);
    graphics.Invoke("beginFill", nullptr, fill);
    graphics.Invoke("drawEllipse", nullptr, bounds);
    graphics.Invoke("endFill");
}

core::MapPoint Corner(Value& data, const char* name)
{
    Value point;
    if (!Member(data, name, point)) return {};
    return {Number(point, "x"), Number(point, "y")};
}

RE::TESWorldSpace* ProjectToRoot(RE::TESWorldSpace* world, core::MapPoint& point, double& radius)
{
    for (unsigned depth = 0; world && depth < 16; ++depth) {
        auto* parent = world->GetParentWorld(RE::TESWorldSpace::PARENT_USE_FLAG::kMap);
        if (!parent) return world;
        const auto& offset = world->worldMapOffsetData;
        point.x = point.x * offset.mapScale + offset.mapOffsetX;
        point.y = point.y * offset.mapScale + offset.mapOffsetY;
        radius *= std::abs(offset.mapScale);
        world = parent;
    }
    return nullptr;
}

struct Player {
    std::uint32_t world{}, cell{}, mapWorld{};
};

Player Where()
{
    Player out;
    const auto* player = RE::PlayerCharacter::GetSingleton();
    const auto* cell = player ? player->GetParentCell() : nullptr;
    if (!cell) return out;
    out.world = cell->worldSpace ? cell->worldSpace->GetFormID() : 0;
    out.mapWorld = player->cachedWorldspace ? player->cachedWorldspace->GetFormID() : out.world;
    out.cell = cell->GetFormID();
    return out;
}

enum class Problem { None, NoHolder, NoMarkers, NoLayer, NoCorners };
struct MapResult {
    Problem problem{};
    std::size_t drawn{}, total{};
    bool operator==(const MapResult&) const = default;
};

std::string Describe(const MapResult& result, bool local)
{
    switch (result.problem) {
    case Problem::NoHolder: return std::format("no {}", local ? "LocalMapHolder_mc" : "WorldMapHolder_mc");
    case Problem::NoMarkers: return "no MarkerHolder_mc / TextureHolder_mc";
    case Problem::NoLayer: return "area layer could not be created";
    case Problem::NoCorners: return "map corners unavailable";
    default: return std::format("drew {} of {} area(s)", result.drawn, result.total);
    }
}

struct Shape {
    core::MapEllipse ellipse;
    bool hostile{};
    bool operator==(const Shape&) const = default;
};

// Runs every Pip-Boy frame; the layer is redrawn only when its ellipses change or it was just created.
MapResult DrawMap(RE::PipboyMenu& menu, Value& page, const std::vector<pull::MapArea>& areas, const Player& player, bool local)
{
    static std::array<std::vector<Shape>, 2> drawnShapes;
    Value holder, markers, texture;
    if (!Member(page, local ? "LocalMapHolder_mc" : "WorldMapHolder_mc", holder)) return {Problem::NoHolder};
    if (!Member(holder, "MarkerHolder_mc", markers) || !Member(holder, "TextureHolder_mc", texture)) return {Problem::NoMarkers};
    bool created{};
    auto layer = Layer(*menu.uiMovie, markers, "FusionHUD_MapAreas", created);
    Value graphics;
    if (!Member(layer, "graphics", graphics)) return {Problem::NoLayer};
    auto& drawn = drawnShapes[local];
    std::vector<Shape> shapes;
    const auto apply = [&] {
        if (!created && shapes == drawn) return;
        graphics.Invoke("clear");
        for (const auto& shape : shapes) Ellipse(graphics, shape.ellipse, shape.hostile);
        drawn = std::move(shapes);
    };
    const core::MapCorners corners{Corner(menu.dataObj, local ? "LocalMapNWCorner" : "WorldMapNWCorner"),
                                   Corner(menu.dataObj, local ? "LocalMapNECorner" : "WorldMapNECorner"),
                                   Corner(menu.dataObj, local ? "LocalMapSWCorner" : "WorldMapSWCorner")};
    core::MapMargins margins;
    if (!local) {
        Value name;
        margins = core::WorldMapMargins(menu.dataObj.GetMember("WorldMapTextureName", &name) && name.IsString() ? name.GetString() : "");
    }
    const auto width = Number(texture, "width"), height = Number(texture, "height");
    core::MapPoint origin;
    double unit = 1;
    auto* playerRoot = ProjectToRoot(RE::TESForm::GetFormByID<RE::TESWorldSpace>(player.mapWorld), origin, unit);
    for (const auto& area : areas) {
        core::MapPoint center{area.x, area.y};
        auto radius = area.radius;
        if (local) {
            if (area.world ? area.world != player.world : area.cell != player.cell) continue;
        } else if (!area.world || ProjectToRoot(RE::TESForm::GetFormByID<RE::TESWorldSpace>(area.world), center, radius) != playerRoot) continue;
        const auto ellipse = core::PlaceOnMap(corners, margins, local, width, height, center, radius);
        if (!ellipse) {
            apply();
            return {Problem::NoCorners};
        }
        shapes.push_back({*ellipse, area.hostile});
    }
    const MapResult result{Problem::None, shapes.size(), areas.size()};
    apply();
    return result;
}

// The page getter lives on the AS3 PipboyMenu placed at root.Menu_mc; menuObj is tried first.
bool CurrentPage(RE::PipboyMenu& menu, Value& page)
{
    if (Member(menu.menuObj, "CurrentPage", page)) return true;
    Value root;
    return menu.uiMovie->GetVariable(&root, "root.Menu_mc") && Member(root, "CurrentPage", page);
}

constexpr auto kIconName = "FusionHUD_Icon";
constexpr double kIconSize = 28;      // map-page pixels, about a stock marker
constexpr double kMatchRange = 64;    // world units between a marker ref and its Pip-Boy entry
constexpr double kRefMarkerSize = 7;  // map-page pixels, half the diamond's width

// Icons registered with Scaleform's image loader, by path. shortcut: kept for the session (a few files per mod); release
// them on load if a mod ever swaps many.
const std::string* IconName(const std::string& path)
{
    struct Icon {
        RE::BSScaleformExternalTexture holder{};
        std::string name;
    };
    static std::map<std::string, std::unique_ptr<Icon>> icons;
    auto& icon = icons[path];
    if (!icon) {
        icon = std::make_unique<Icon>();
        if (const auto texture = fnvui::data::DemandTexture(path)) {
            static REL::Relocation<bool (*)(RE::BSScaleformExternalTexture*, RE::NiTexture*)> set{ids::PipboyMenu::SetExternalTexture};
            static REL::Relocation<void (*)(RE::BSScaleformExternalTexture*)> release{ids::PipboyMenu::ReleaseExternalTexture};
            if (set(&icon->holder, texture.get())) icon->name = texture->name.c_str();
            else release(&icon->holder);
        }
    }
    return icon->name.empty() ? nullptr : &icon->name;
}

struct FnvMarker {
    fnvui::core::MapPoint at;
    std::string icon;
    std::uint32_t reputation{};
};

RE::TESWorldSpace* WorldOf(const RE::TESObjectREFR& ref)
{
    const auto* cell = ref.GetParentCell();
    return cell ? cell->worldSpace : nullptr;
}

std::vector<FnvMarker> FnvMarkers(RE::TESWorldSpace* root)
{
    std::vector<FnvMarker> out;
    auto* pipboy = RE::PipboyDataManager::GetSingleton();
    if (!pipboy || !root) return out;
    for (const auto& [id, handle] : pipboy->mapData.travelLocationRefrHandles) {
        const auto ref = handle.get();
        if (!ref) continue;
        FnvMarker marker{{}, fnvui::data::MapMarkerIcon(ref->GetFormID()), fnvui::data::MapMarkerReputation(ref->GetFormID())};
        if (marker.icon.empty() && !marker.reputation) continue;
        core::MapPoint at{ref->GetPositionX(), ref->GetPositionY()};
        double radius = 0;
        if (ProjectToRoot(WorldOf(*ref), at, radius) != root) continue;
        marker.at = {at.x, at.y};
        out.push_back(std::move(marker));
    }
    return out;
}

void ShowReputation(Value& entry, std::uint32_t fame)
{
    Value base;
    if (!entry.GetMember("fusionBaseName", &base) || !base.IsString()) {
        if (!entry.GetMember("name", &base) || !base.IsString()) return;
        entry.SetMember("fusionBaseName", base);
    }
    const auto standing = reputation::StandingOf(fame);
    const auto name = fnvui::core::WithReputation(base.GetString(), standing.faction, standing.title);
    Value shown;
    if (!entry.GetMember("name", &shown) || !shown.IsString() || name != shown.GetString()) entry.SetMember("name", Value(name.c_str()));
}

void ShowIcon(Movie& movie, Value& entry, const std::string& path)
{
    Value clip, loader;
    if (!Member(entry, "clip", clip) || !clip.IsDisplayObject()) return;
    const auto* name = IconName(path);
    if (!name) return;
    const std::array<Value, 1> lookup{Value{kIconName}};
    if (!clip.Invoke("getChildByName", &loader, lookup) || !loader.IsDisplayObject()) {
        movie.CreateObject(&loader, "flash.display.Loader");
        if (!loader.IsDisplayObject()) return;
        loader.SetMember("name", Value{kIconName});
        const auto url = "img://" + *name;
        const std::array<Value, 1> address{Value(url.c_str())};
        Value request;
        movie.CreateObject(&request, "flash.net.URLRequest", address.data(), 1);
        const std::array<Value, 1> load{request};
        const std::array<Value, 1> child{loader};
        if (!loader.Invoke("load", nullptr, load) || !clip.Invoke("addChild", nullptr, child)) return;
    }
    const auto children = static_cast<std::uint32_t>(Number(clip, "numChildren"));
    for (std::uint32_t i = 0; i < children; ++i) {
        Value item, itemName;
        const std::array<Value, 1> at{Value{i}};
        if (clip.Invoke("getChildAt", &item, at) && item.IsDisplayObject() && item.GetMember("name", &itemName) && itemName.IsString() &&
            std::string_view(itemName.GetString()) != kIconName)
            item.SetMember("visible", Value{false});
    }
    // The loaded bitmap arrives a few frames later at its own size; scaled once, centred on the marker.
    Value content;
    if (!loader.GetMember("content", &content) || !content.IsDisplayObject() || Number(content, "scaleX", 1) != 1) return;
    const auto w = Number(content, "width"), h = Number(content, "height");
    if (w <= 0 || h <= 0) return;
    const auto scale = kIconSize / std::max(w, h);
    content.SetMember("scaleX", Value{scale});
    content.SetMember("scaleY", Value{scale});
    content.SetMember("x", Value{-w * scale / 2});
    content.SetMember("y", Value{-h * scale / 2});
}

void DrawRefMarkers(RE::PipboyMenu& menu, Value& holder, Value& markers, Value& texture, RE::TESWorldSpace* root)
{
    bool created{};
    auto layer = Layer(*menu.uiMovie, markers, "FusionHUD_RefMarkers", created);
    Value graphics;
    if (!Member(layer, "graphics", graphics)) return;
    graphics.Invoke("clear");
    const auto refs = fnvui::data::RefMapMarkers();
    if (refs.empty() || !root) return;
    Value name;
    const core::MapCorners corners{Corner(menu.dataObj, "WorldMapNWCorner"), Corner(menu.dataObj, "WorldMapNECorner"),
                                   Corner(menu.dataObj, "WorldMapSWCorner")};
    const auto margins = core::WorldMapMargins(menu.dataObj.GetMember("WorldMapTextureName", &name) && name.IsString() ? name.GetString() : "");
    const auto width = Number(texture, "width"), height = Number(texture, "height");
    const auto size = kRefMarkerSize / std::max(Number(holder, "scaleX", 1), 0.01);
    const std::array<Value, 3> line{Value{1.0}, Value{0x000000U}, Value{0.9}};
    const std::array<Value, 2> fill{Value{0xffffffU}, Value{1.0}};
    for (const auto id : refs) {
        auto* ref = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id);
        if (!ref || ref->IsDisabled() || ref->IsDeleted()) continue;
        core::MapPoint at{ref->GetPositionX(), ref->GetPositionY()};
        double radius = 0;
        if (ProjectToRoot(WorldOf(*ref), at, radius) != root) continue;
        const auto place = core::PlaceOnMap(corners, margins, false, width, height, at, 0);
        if (!place) return;
        graphics.Invoke("lineStyle", nullptr, line);
        graphics.Invoke("beginFill", nullptr, fill);
        const std::array<std::array<double, 2>, 5> points{{{0, -size}, {size, 0}, {0, size}, {-size, 0}, {0, -size}}};
        for (std::size_t i = 0; i < points.size(); ++i) {
            const std::array<Value, 2> to{Value{place->x + points[i][0]}, Value{place->y + points[i][1]}};
            graphics.Invoke(i == 0 ? "moveTo" : "lineTo", nullptr, to);
        }
        graphics.Invoke("endFill");
    }
}

void DrawFnvWorldMap(RE::PipboyMenu& menu, Value& page, const Player& player)
{
    Value holder, markers, texture, entries;
    if (!Member(page, "WorldMapHolder_mc", holder) || !Member(holder, "MarkerHolder_mc", markers) || !Member(holder, "TextureHolder_mc", texture))
        return;
    core::MapPoint origin;
    double unit = 1;
    auto* root = ProjectToRoot(RE::TESForm::GetFormByID<RE::TESWorldSpace>(player.mapWorld), origin, unit);
    DrawRefMarkers(menu, holder, markers, texture, root);
    // Marker data changes only by script; read it again every 90 map frames or on another map.
    static std::vector<FnvMarker> cached;
    static RE::TESWorldSpace* cachedRoot{};
    static std::uint32_t age{};
    if (root != cachedRoot || ++age > 90) {
        cached = FnvMarkers(root);
        cachedRoot = root;
        age = 0;
    }
    if (cached.empty() || !menu.dataObj.GetMember("WorldMapMarkers", &entries) || !entries.IsArray()) return;
    const auto count = entries.GetArraySize();
    std::vector<fnvui::core::MapPoint> points(count, {1e12, 1e12});
    for (std::uint32_t i = 0; i < count; ++i) {
        Value entry;
        if (entries.GetElement(i, &entry)) points[i] = {Number(entry, "x", 1e12), Number(entry, "y", 1e12)};
    }
    for (const auto& marker : cached) {
        const auto index = fnvui::core::NearestMarker(points, marker.at, kMatchRange);
        Value entry;
        if (index < 0 || !entries.GetElement(static_cast<std::uint32_t>(index), &entry)) continue;
        if (marker.reputation) ShowReputation(entry, marker.reputation);
        if (!marker.icon.empty()) ShowIcon(*menu.uiMovie, entry, marker.icon);
    }
}

void PipboyAdvance(RE::IMenu* base, float seconds, std::uint64_t time)
{
    originalPipboy(base, seconds, time);
    auto& menu = *static_cast<RE::PipboyMenu*>(base);
    Value page;
    if (!menu.uiMovie || !menu.dataObj.IsObject() || !CurrentPage(menu, page)) return;
    // Only the map page has the holders; other pages skip the providers.
    if (!page.HasMember("WorldMapHolder_mc") && !page.HasMember("LocalMapHolder_mc")) return;
    const auto areas = pull::MapAreas();
    const auto player = Where();
    static std::pair<MapResult, MapResult> reported{{Problem::NoHolder}, {Problem::NoHolder}};
    const std::pair current{DrawMap(menu, page, areas, player, false), DrawMap(menu, page, areas, player, true)};
    if (current != reported) {
        spdlog::info("Pip-Boy map areas: world map {}; local map {}", Describe(current.first, false), Describe(current.second, true));
        reported = current;
    }
    DrawFnvWorldMap(menu, page, player);
}
}

void Install()
{
    if (originalPipboy) return;
    REL::Relocation<std::uintptr_t> pipboy{RE::VTABLE::PipboyMenu[0]};
    ArmAndWrite(pipboy, 4, originalPipboy, &PipboyAdvance);
}
}
