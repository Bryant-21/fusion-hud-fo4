#include "pch.h"
#include "hud/ItemTint.h"
#include "core/IconTint.h"
#include "core/PathText.h"
#include "fusionframework/Paths.h"
#include "hud/ColorSets.h"
#include "hud/Pull.h"
#include "hud/Settings.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::itemtint {
    namespace {
        struct State {
            bool colored = true;
            std::string setName;
            icontint::Palette palette = icontint::kDefault;
        };

        icontint::Palette LoadSet(const std::string& name) {
            const auto file = std::filesystem::path(colorsets::kFolder) / (name + ".toml");
            std::ifstream in(file, std::ios::binary);
            if (!in) {
                spdlog::warn("icon colours: {} not found; the built-in Default set is used", file.string());
                return icontint::kDefault;
            }
            const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
            const auto set = colorsets::Parse(text);
            for (const auto& problem : set.problems) spdlog::warn("icon colours: {}: {}", name, problem);
            spdlog::info("icon colours: set {} loaded", name);
            return set.palette;
        }

        State Current() {
            using Clock = std::chrono::steady_clock;
            static std::mutex mutex;
            static State state;
            static Clock::time_point next{};
            std::scoped_lock lock(mutex);
            if (const auto now = Clock::now(); now >= next) {
                next = now + std::chrono::seconds(1);
                const auto document = settings::Effective();
                state.colored = icontint::Colored(document->GetString("General", "sIconColors", "colored"));
                if (auto name = document->GetString("General", "sIconColorSet", std::string(colorsets::kDefaultName)); name != state.setName) {
                    state.palette = LoadSet(name);
                    state.setName = std::move(name);
                }
            }
            return state;
        }
    }

    bool Colored() { return Current().colored; }

    int GlyphOf(const RE::TESBoundObject* object) {
        namespace ic = transfer::iconclass;
        if (!object) return -1;
        std::vector<std::string_view> keywords;
        if (const auto* form = object->As<RE::BGSKeywordForm>())
            for (std::uint32_t i = 0; i < form->numKeywords; ++i)
                if (const auto* keyword = form->keywords[i]; keyword && keyword->formEditorID.c_str())
                    keywords.emplace_back(keyword->formEditorID.c_str());
        // No name: an item sorter's "[Tag]" never decides the colour, the record does.
        ic::ItemFacts item{.keywords = keywords, .formID = object->formID};
        if (const auto* weapon = object->As<RE::TESObjectWEAP>()) {
            item.form = ic::Form::Weapon;
            const auto type = static_cast<unsigned>(weapon->weaponData.type.get());
            item.weaponAnim = type <= static_cast<unsigned>(ic::WeaponAnim::Mine) ? static_cast<ic::WeaponAnim>(type) : ic::WeaponAnim::Gun;
        } else if (const auto* armor = object->As<RE::TESObjectARMO>()) {
            item.form = ic::Form::Armor;
            item.bipedSlots = armor->bipedModelData.bipedObjectSlots;
            item.powerArmor = item.Has("ArmorTypePower") || pull::PipboyItemPowerArmor(object);
            item.armored = armor->armorData.rating > 0;
        } else if (object->As<RE::AlchemyItem>()) item.form = ic::Form::Alchemy;
        else if (object->As<RE::TESAmmo>()) item.form = ic::Form::Ammo;
        else if (object->As<RE::TESObjectBOOK>()) item.form = ic::Form::Book;
        else if (object->As<RE::BGSNote>()) item.form = ic::Form::Note;
        else if (object->As<RE::TESKey>()) item.form = ic::Form::Key;
        else if (const auto* misc = object->As<RE::TESObjectMISC>()) {
            item.form = ic::Form::Misc;
            item.looseMod = misc->IsLooseMod();
            item.components = misc->componentData && !misc->componentData->empty();
        }
        return static_cast<int>(ic::Classify(item));
    }

    bool ArmorPiece(const RE::TESBoundObject* object) {
        namespace ic = transfer::iconclass;
        return object && object->Is(RE::ENUM_FORM_ID::kARMO) && ic::ArmorPiece(static_cast<ic::Glyph>(GlyphOf(object)));
    }

    std::vector<std::string> ColorSetNames() {
        std::vector<std::string> names{std::string(colorsets::kDefaultName)};
        std::error_code error;
        for (const auto& entry : pathtext::Entries(colorsets::kFolder)) {
            // Read back through a narrow path: a name the ANSI code page cannot hold is skipped.
            auto file = fusionframework::paths::AnsiName(entry.path().filename());
            std::ranges::transform(file, file.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (file.empty() || !entry.is_regular_file(error) || !file.ends_with(".toml")) continue;
            if (auto name = fusionframework::paths::AnsiName(entry.path().stem()); name != colorsets::kDefaultName) names.push_back(std::move(name));
        }
        std::sort(names.begin() + 1, names.end());
        return names;
    }

    ImU32 OfGlyph(int glyph) {
        const auto state = Current();
        const auto color = state.colored ? icontint::Color(glyph, state.palette) : std::nullopt;
        return color ? IM_COL32((*color >> 16) & 0xFF, (*color >> 8) & 0xFF, *color & 0xFF, 0xFF) : 0;
    }

    ImU32 Of(const RE::TESBoundObject* object) { return Colored() ? OfGlyph(GlyphOf(object)) : 0; }
}
