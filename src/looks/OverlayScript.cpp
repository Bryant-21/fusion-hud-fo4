#include "pch.h"
#include "looks/OverlayScript.h"

#include "looks/Body.h"
#include "looks/core/BodyOverlays.h"

namespace fusionhud::looks::overlayscript {
    namespace {
        using Entry = RE::BSScript::structure_wrapper<"Overlays", "Entry">;

        Entry EntryOf(const body::PlacedOverlay& overlay) {
            Entry out;
            out.insert("uid", overlay.uid);
            out.insert("priority", overlay.priority);
            out.insert("template", overlay.id);
            const auto& [red, green, blue, alpha] = overlay.tint;
            out.insert("red", red);
            out.insert("green", green);
            out.insert("blue", blue);
            out.insert("alpha", alpha);
            out.insert("offset_u", overlay.offset[0]);
            out.insert("offset_v", overlay.offset[1]);
            out.insert("scale_u", overlay.scale[0]);
            out.insert("scale_v", overlay.scale[1]);
            return out;
        }

        // None: not a design of that sex.
        std::optional<body::PlacedOverlay> OverlayOf(const std::optional<Entry>& entry, bool female) {
            if (!entry) return std::nullopt;
            body::PlacedOverlay out{.id = body::Lower(entry->find<std::string>("template", true).value_or("")), .priority = entry->find<std::int32_t>("priority", true).value_or(0)};
            if (!body::IsOverlay(out.id, female)) return std::nullopt;
            const auto number = [&](const char* name) {
                const auto value = entry->find<float>(name, true).value_or(0.0F);
                return std::isfinite(value) ? value : 0.0F;
            };
            out.tint = {number("red"), number("green"), number("blue"), number("alpha")};
            out.offset = {number("offset_u"), number("offset_v")};
            out.scale = {number("scale_u"), number("scale_v")};
            // A new Entry's scale is 0.
            if (out.scale == std::array{0.0F, 0.0F}) out.scale = {1, 1};
            return out;
        }

        auto Find(std::vector<body::PlacedOverlay>& overlays, int uid) { return std::ranges::find(overlays, uid, &body::PlacedOverlay::uid); }

        std::int32_t Add(std::monostate, RE::Actor* actor, bool female, std::optional<Entry> entry) {
            auto overlay = OverlayOf(entry, female);
            if (!actor || !overlay) return -1;
            auto overlays = body::OverlaysOf(*actor, female);
            if (overlays.size() >= body::kMaxOverlays) return -1;
            overlays.push_back(std::move(*overlay));
            const auto uid = body::SetOverlays(*actor, female, std::move(overlays));
            entry->insert("uid", uid);
            return uid;
        }

        bool Remove(std::monostate, RE::Actor* actor, bool female, std::int32_t uid) {
            if (!actor) return false;
            auto overlays = body::OverlaysOf(*actor, female);
            const auto at = Find(overlays, uid);
            if (at == overlays.end()) return false;
            overlays.erase(at);
            body::SetOverlays(*actor, female, std::move(overlays));
            return true;
        }

        bool Set(std::monostate, RE::Actor* actor, bool female, std::int32_t uid, std::optional<Entry> entry) {
            auto overlay = OverlayOf(entry, female);
            if (!actor || !overlay) return false;
            auto overlays = body::OverlaysOf(*actor, female);
            const auto at = Find(overlays, uid);
            if (at == overlays.end()) return false;
            *at = std::move(*overlay);
            at->uid = uid;
            body::SetOverlays(*actor, female, std::move(overlays));
            return true;
        }

        std::optional<Entry> Get(std::monostate, RE::Actor* actor, bool female, std::int32_t uid) {
            if (!actor) return std::nullopt;
            auto overlays = body::OverlaysOf(*actor, female);
            const auto at = Find(overlays, uid);
            return at == overlays.end() ? std::nullopt : std::optional(EntryOf(*at));
        }

        bool RemoveAll(std::monostate, RE::Actor* actor, bool female) {
            if (!actor || !body::CanOverlay()) return false;
            body::SetOverlays(*actor, female, {});
            return true;
        }

        std::vector<Entry> GetAll(std::monostate, RE::Actor* actor, bool female) {
            std::vector<Entry> out;
            if (!actor) return out;
            for (const auto& overlay : body::ByPriority(body::OverlaysOf(*actor, female))) out.push_back(EntryOf(overlay));
            return out;
        }

        void Update(std::monostate, RE::Actor* actor) {
            if (!actor || !body::CanOverlay()) return;
            F4SE::GetTaskInterface()->AddTask([handle = actor->GetHandle()] {
                const auto held = handle.get();
                if (auto* loaded = held ? held->As<RE::Actor>() : nullptr) body::RebuildOverlays(*loaded);
            });
        }

        void ClearAll(std::monostate) {
            if (body::CanOverlay()) body::ClearOverlays();
        }

        bool Bind(RE::BSScript::IVirtualMachine* vm) {
            // LooksMenu binds its own to the same script.
            if (GetModuleHandleW(L"f4ee.dll")) return true;
            // Never load Overlays.pex first: the VM then checks each native against the script as linked this early and
            // refuses every one taking an Actor. Bound before it loads, they are kept for when it does.
            constexpr auto kScript = "Overlays";
            vm->BindNativeMethod(kScript, "Add", Add);
            vm->BindNativeMethod(kScript, "Remove", Remove);
            vm->BindNativeMethod(kScript, "Set", Set);
            vm->BindNativeMethod(kScript, "Get", Get);
            vm->BindNativeMethod(kScript, "RemoveAll", RemoveAll);
            vm->BindNativeMethod(kScript, "GetAll", GetAll);
            vm->BindNativeMethod(kScript, "Update", Update);
            vm->BindNativeMethod(kScript, "ClearAll", ClearAll);
            spdlog::info("looks menu: the Overlays script functions are ours");
            return true;
        }
    }

    void Register() {
        if (const auto* papyrus = F4SE::GetPapyrusInterface(); !papyrus || !papyrus->Register(Bind)) spdlog::error("looks menu: could not register the Overlays script functions");
    }
}
