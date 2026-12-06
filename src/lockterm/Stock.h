#pragma once
#include "core/HintBarMirror.h"
#include "fusionui/fo4/MenuRefs.h"

#include <string>
#include <vector>

namespace fusionhud::lockterm::stock {
    using Value = Scaleform::GFx::Value;

    // GetMember on a value that is not an object calls through a null interface (release builds drop the assert), so
    // every reader takes a missing clip and returns its fallback.
    inline bool Flag(const Value& object, const char* name, bool fallback = false) {
        Value value;
        return object.IsObject() && object.GetMember(name, &value) && value.IsBoolean() ? value.GetBoolean() : fallback;
    }

    inline double Number(const Value& object, const char* name, double fallback = 0.0) {
        Value value;
        if (!object.IsObject() || !object.GetMember(name, &value)) return fallback;
        return value.IsNumber() ? value.GetNumber() : value.IsInt() ? value.GetInt() : value.IsUInt() ? value.GetUInt() : fallback;
    }

    inline std::string String(const Value& object, const char* name) {
        Value value;
        return object.IsObject() && object.GetMember(name, &value) && value.IsString() ? value.GetString() : std::string{};
    }

    inline Value Member(const Value& object, const char* name) {
        Value value;
        if (!object.IsObject() || !object.GetMember(name, &value)) return {};
        return value;
    }

    inline std::string FieldText(const Value& owner, const char* field) {
        const auto clip = Member(owner, field);
        return clip.IsDisplayObject() && Flag(clip, "visible", true) ? String(clip, "text") : std::string{};
    }

    template <class F>
    void ForEachChild(Value clip, F&& visit) {
        if (!clip.IsDisplayObject()) return;
        const auto count = static_cast<std::uint32_t>(Number(clip, "numChildren"));
        for (std::uint32_t i = 0; i < count; ++i) {
            Value child;
            const Value index{i};
            if (clip.Invoke("getChildAt", &child, &index, 1) && child.IsDisplayObject()) visit(child);
        }
    }

    struct Hint {
        std::string key, label;
        bool visible{}, enabled{};
    };

    // The BSButtonHints a bar draws, in order (BSButtonHintBar > ButtonHintBarInternal_mc > hints).
    inline std::vector<Hint> Hints(const Value& bar) {
        std::vector<Hint> hints;
        ForEachChild(bar, [&](Value& inner) {
            ForEachChild(inner, [&](Value& hint) {
                Value text;
                if (!hint.GetMember("ButtonText", &text) || !text.IsString()) return;
                hints.push_back({hintbar::BareKey(String(hint, "PCKey")), text.GetString(), Flag(hint, "ButtonVisible", false), !Flag(hint, "ButtonDisabled", false)});
            });
        });
        return hints;
    }

    // Menus whose bar is redirected (bRedirectToButtonBarMenu, the default) draw their hints in ButtonBarMenu.
    inline std::vector<Hint> ButtonBarHints() {
        const auto bar = fusionui::fo4::menurefs::Get(RE::BSFixedString("ButtonBarMenu"));
        if (!bar || !bar->menuObj.IsObject()) return {};
        return Hints(Member(Member(bar->menuObj, "ButtonBarHolder_mc"), "ButtonHintBar_mc"));
    }

    // fusionframework's translation of a "$" key, or the key without its "$".
    std::string Translated(std::string_view key);

    // A hint's text as the game shows it; Hint::label stays the raw "$KEY" because Workshop's StockSlot matches on it.
    inline std::string Shown(const Hint& hint) { return hintbar::Label(hint.label, Translated); }
}
