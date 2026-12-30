#include "pch.h"
#include "hud/HudWidgets.h"
#include "hud/Settings.h"

#include <chrono>
#include <format>
#include <mutex>

namespace fusionhud::hudwidgets {
namespace {
using Value = Scaleform::GFx::Value;

double Number(const Value& object, const char* name)
{
    Value value;
    if (!object.GetMember(name, &value)) return 0;
    return value.IsNumber() ? value.GetNumber() : value.IsInt() ? value.GetInt() : value.IsUInt() ? value.GetUInt() : 0;
}
bool Clip(const Value& parent, const char* name, Value& clip) { return parent.GetMember(name, &clip) && clip.IsDisplayObject(); }
bool Child(Value& parent, std::uint32_t index, Value& child)
{
    const Value at{index};
    return parent.Invoke("getChildAt", &child, &at, 1) && child.IsDisplayObject();
}
std::uint32_t Children(const Value& parent) { return static_cast<std::uint32_t>(Number(parent, "numChildren")); }
std::string Shown(const Value& clip)
{
    Value visible;
    return std::format("{}@{:.2f}", clip.GetMember("visible", &visible) && visible.IsBoolean() && visible.GetBoolean() ? "shown" : "hidden", Number(clip, "alpha"));
}
std::string Url(const Value& clip)
{
    Value info, url;
    return clip.GetMember("loaderInfo", &info) && info.IsObject() && info.GetMember("url", &url) && url.IsString() ? url.GetString() : "";
}
// Only code makes a Sprite; what the HUD movie places itself is a MovieClip, with totalFrames.
bool HoldsContainer(Value& surface, Value& container)
{
    for (std::uint32_t i = 0, count = Children(surface); i < count; ++i)
        if (Child(surface, i, container) && container.HasMember("numChildren") && !container.HasMember("totalFrames")) return true;
    return false;
}

Place Read(const Value& clip)
{
    Value visible;
    return {Number(clip, "x"), Number(clip, "y"), Number(clip, "scaleX"), Number(clip, "scaleY"),
            !clip.GetMember("visible", &visible) || !visible.IsBoolean() || visible.GetBoolean()};
}
void Write(Value& clip, const Place& now, const Place& place)
{
    if (place.x != now.x) clip.SetMember("x", Value{place.x});
    if (place.y != now.y) clip.SetMember("y", Value{place.y});
    if (place.scaleX != now.scaleX) clip.SetMember("scaleX", Value{place.scaleX});
    if (place.scaleY != now.scaleY) clip.SetMember("scaleY", Value{place.scaleY});
    if (place.visible != now.visible) clip.SetMember("visible", Value{place.visible});
}

struct Change {
    std::string file;
    Place home, written;
};
std::vector<Change> changes;  // the UI thread's

std::mutex mutex;
std::vector<Widget> loaded;

// HUDFramework keeps its container private, so it is found by where it hangs: the compass bar, or the crosshair in power
// armor and once a workshop menu has opened. False without HUDFramework.
bool Container(const Value& root, Value& container)
{
    Value framework, group, part, surface;
    if (!root.IsObject() || !Clip(root, "HUDFramework", framework)) return false;
    if (Clip(root, "BottomCenterGroup_mc", group) && Clip(group, "CompassWidget_mc", part) && Clip(part, "CompassBar_mc", surface) &&
        HoldsContainer(surface, container)) return true;
    return Clip(root, "CenterGroup_mc", group) && Clip(group, "HUDCrosshair_mc", part) && Clip(part, "CrosshairBase_mc", surface) &&
           HoldsContainer(surface, container);
}
}

std::string Describe(const Value& root)
{
    Value framework, container, parent, name;
    if (!root.IsObject() || !Clip(root, "HUDFramework", framework)) return "absent";
    if (!Container(root, container)) return "no widget container";
    std::string line = std::format("widgets {}", Shown(container));
    for (Value node = container; Clip(node, "parent", parent); node = parent)
        line += std::format(" in {} {}", parent.GetMember("name", &name) && name.IsString() ? name.GetString() : "?", Shown(parent));
    line += ":";
    for (std::uint32_t i = 0, count = Children(container); i < count; ++i)
        if (Value widget; Child(container, i, widget))
            line += std::format(" [{} {}]", Url(widget), Shown(widget));
    return line;
}

void Restore(const Value& root)
{
    Value container;
    if (changes.empty() || !Container(root, container)) return;
    for (std::uint32_t i = 0, count = Children(container); i < count; ++i) {
        Value widget;
        if (!Child(container, i, widget)) continue;
        const auto found = std::ranges::find(changes, FileOf(Url(widget)), &Change::file);
        if (found == changes.end()) continue;
        if (const auto now = Read(widget); now == found->written) Write(widget, now, found->home);
    }
    changes.clear();
}

bool Arrange(const Value& root)
{
    static std::chrono::steady_clock::time_point due{};
    const auto now = std::chrono::steady_clock::now();
    const bool list = now >= due;
    const auto document = settings::Loaded();
    const bool any = Any(*document);
    if (!any && !list && changes.empty()) return false;
    std::vector<Change> previous;
    previous.swap(changes);
    std::vector<Widget> widgets;
    if (Value container; Container(root, container)) {
        // HUDFramework leaves an unloaded widget's clip behind, under the HUD movie's own name.
        const auto hud = FileOf(Url(container));
        for (std::uint32_t i = 0, count = Children(container); i < count; ++i) {
            Value widget, box;
            if (!Child(container, i, widget)) continue;
            const auto file = FileOf(Url(widget));
            if (file.empty() || file == hud) continue;
            const auto current = Read(widget);
            const auto last = std::ranges::find(previous, file, &Change::file);
            const auto home = last == previous.end() ? current : Home(current, last->home, last->written);
            const auto look = any ? LookOf(*document, file) : Look{};
            if (look != Look{} || home != current) {
                Write(widget, current, Moved(home, look));
                // Read back: the movie keeps places in twentieths of a pixel.
                changes.push_back({file, home, Read(widget)});
            }
            if (list && widget.Invoke("getBounds", &box, &root, 1) && box.IsObject())
                widgets.push_back({file, static_cast<float>(Number(box, "x")), static_cast<float>(Number(box, "y")),
                                   static_cast<float>(Number(box, "width")), static_cast<float>(Number(box, "height"))});
        }
    }
    if (list) {
        due = now + std::chrono::milliseconds(250);
        const std::scoped_lock lock(mutex);
        loaded = std::move(widgets);
    }
    return !changes.empty();
}

std::vector<Widget> Loaded()
{
    const std::scoped_lock lock(mutex);
    return loaded;
}
}
