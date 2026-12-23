#pragma once
#include <RE/B/BSScaleformManager.h>
#include <RE/B/BSSystemFileStreamer.h>
#include <RE/I/IMenu.h>
#include <RE/S/Setting.h>
#include <Scaleform/G/GFx_Loader.h>
#include <Scaleform/G/GFx_MovieDef.h>
#include <Scaleform/P/Ptr.h>

#include <string_view>

namespace fusionhud::pipboy::scaleform {
    inline bool SuppressFocusRect(Scaleform::GFx::Movie& movie) {
        using Value = Scaleform::GFx::Value;
        for (const auto* path : {"root1", "root"}) {
            Value root, stage;
            if (!movie.GetVariable(&root, path) || !root.IsObject()) continue;
            const bool rootSet = root.SetMember("focusRect", Value(false));
            if (root.GetMember("stage", &stage) && stage.IsObject() && stage.SetMember("stageFocusRect", Value(false)) && rootSet)
                return true;
        }
        return false;
    }

    // BSScaleformManager::InitMovieViewport takes a fifth `bool` on AE that clamps the viewport to 16:9 on wider screens;
    // OG and NG take four. CommonLib's LoadMovieEx passes four, leaving AE's flag as stack garbage.
    inline void InitMovieViewport(RE::BSScaleformManager& manager, Scaleform::GFx::Movie& movie) {
        if (REX::FModule::IsRuntimeOG() || REX::FModule::IsRuntimeNG()) {
            static REL::Relocation<void (*)(RE::BSScaleformManager*, Scaleform::GFx::Movie&, float, float)> og{
                RE::ID::BSScaleformManager::InitMovieViewport};
            og(&manager, movie, 1.0F, 1.0F);
            return;
        }
        static REL::Relocation<void (*)(RE::BSScaleformManager*, Scaleform::GFx::Movie&, float, float, bool)> ae{
            RE::ID::BSScaleformManager::InitMovieViewport};
        ae(&manager, movie, 1.0F, 1.0F, false);
    }

    // CommonLib's LoadMovieEx with a runtime-correct InitMovieViewport.
    inline bool Load(RE::BSScaleformManager& manager, RE::IMenu& menu, std::string_view path) {
        static REL::Relocation<RE::SettingT<RE::INISettingCollection>*> fileUncacheOnMenuOpen{
            RE::ID::BSScaleformManager::FileUncacheOnMenuOpen};
        if (fileUncacheOnMenuOpen && fileUncacheOnMenuOpen->GetBinary()) RE::BSSystemFileStreamer::UncacheAll(true);
        REX::TEnumSet loadConstants{Scaleform::GFx::Loader::LoadConstants::kKeepBindData,
                                    Scaleform::GFx::Loader::LoadConstants::kWaitFrame1};
        const auto movieDef = Scaleform::Ptr{manager.loader->CreateMovie(path.data(), loadConstants.get())};
        if (!movieDef) return false;
        movieDef->Release();
        auto& movie = menu.uiMovie;
        movie.reset(movieDef->CreateInstance(true));
        if (!movie) return false;
        movie->Release();
        movie->SetViewScaleMode(RE::BSScaleformManager::ScaleModeType::kShowAll);
        movie->SetBackgroundAlpha(0.0F);
        menu.DoAdvanceMovie(0.0F);
        menu.RefreshPlatform();
        InitMovieViewport(manager, *movie);
        menu.OnSetSafeRect();
        if (!SuppressFocusRect(*movie)) spdlog::warn("Scaleform focus safeguard unavailable for {}", path);
        return true;
    }
}
