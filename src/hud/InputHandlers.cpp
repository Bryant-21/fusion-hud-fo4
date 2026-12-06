#include "hud/InputHandlers.h"

#include "core/DeferredEdits.h"

#include <algorithm>
#include <functional>
#include <mutex>

namespace fusionhud::inputhandlers {
    namespace {
        using InputFn = void (*)(RE::MenuControls*, const RE::InputEvent*);
        InputFn original{};
        core::DeferredEdits<RE::MenuControls> edits;

        // The game walks the handlers holding a pointer into the array, so growing it under the walk reads a freed
        // block; installs run on a loader thread while the title menu walks it. Only this dispatch (vfunc 0) walks it,
        // one call at a time (main thread, UI job or, during a load, the job serving thread), so nothing walks it
        // before the call goes on.
        void BeforeWalk(RE::MenuControls* self, const RE::InputEvent* head) {
            edits.Apply(*self);
            original(self, head);
        }

        void Edit(std::function<void(RE::MenuControls&)> edit) {
            auto* controls = RE::MenuControls::GetSingleton();
            if (!controls) return;
            static std::once_flag hooked;
            std::call_once(hooked, [controls] {
                REL::Relocation<std::uintptr_t> table{*reinterpret_cast<std::uintptr_t*>(controls)};
                ArmAndWrite(table, 0, original, &BeforeWalk);
            });
            edits.Post(std::move(edit));
        }
    }

    void Register(RE::BSInputEventUser* user) {
        Edit([user](RE::MenuControls& controls) { controls.RegisterHandler(user); });
    }

    void RegisterFront(RE::BSInputEventUser* user) {
        Edit([user](RE::MenuControls& controls) { controls.handlers.insert(controls.handlers.begin(), user); });
    }

    void RegisterBefore(RE::BSInputEventUser* user, RE::BSInputEventUser* before, const char* missing) {
        Edit([=](RE::MenuControls& controls) {
            auto& handlers = controls.handlers;
            const auto at = std::find(handlers.begin(), handlers.end(), before);
            if (at == handlers.end()) {
                spdlog::error("{}", missing);
                return;
            }
            handlers.insert(at, user);
        });
    }
}
