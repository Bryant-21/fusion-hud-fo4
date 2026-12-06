#pragma once
#include <memory>
#include <vector>
#include <RE/U/UI_DEPTH_PRIORITY.h>
namespace RE { class TESBoundObject; class ExtraDataList; class NiAVObject; }
namespace fusionhud::transfer {
    // Interface3D::Renderer::Offscreen_Set3D and Inventory3DManager::UnloadModel clear every VATS target but leave the
    // outline effect on, and the workshop highlights a Modify pick only when the pick changes: an offscreen model froze
    // the outline on screen. Puts back the targets cleared during its scope.
    class KeepVatsTargets {
    public:
        KeepVatsTargets();
        ~KeepVatsTargets();
        KeepVatsTargets(const KeepVatsTargets&) = delete;
        KeepVatsTargets& operator=(const KeepVatsTargets&) = delete;

    private:
        std::vector<void*> targets_;
        float burst_[2]{};
    };

    // Main thread.
    class Preview {
    public:
        Preview();
        ~Preview();
        bool Show(RE::TESBoundObject* item, const RE::ExtraDataList* extra, float x, float y, const char* rendererName,
                  RE::UI_DEPTH_PRIORITY depth, float screenSize, bool postAA = false);
        void Display();
        void Hide();
        void Close();
        bool Loading() const;
        // The item's loaded model for the icon renderer, never drawn; null until it has loaded.
        RE::NiAVObject* PollModel(RE::TESBoundObject* item, const RE::ExtraDataList* extra, const char* rendererName);
        // Drops the polled model but keeps the renderer: building one per icon stuttered large containers.
        void Unload();

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
