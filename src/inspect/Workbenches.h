#pragma once
// Every workbench is an ExamineMenu playing ExamineMenu.swf: the weapon / armor bench itself, the power armor station,
// the robot workbench and the recipe benches (cooking, chemistry). Each subclass keeps its own AdvanceMovie slot, so a
// hook on ExamineMenu's alone reaches only the first.
#include <array>
#include <string_view>
#include <utility>

namespace fusionhud::inspect::workbenches {
    using namespace std::string_view_literals;
    // CommonLib has no class for the robot and recipe benches.
    inline constexpr std::array kMenuNames{RE::ExamineMenu::MENU_NAME, RE::PowerArmorModMenu::MENU_NAME, "RobotModMenu"sv, "CookingMenu"sv};

    inline bool IsWorkbench(const RE::BSFixedString& name) {
        const std::string_view text{name.c_str()};
        for (const auto menu : kMenuNames)
            if (text == menu) return true;
        return false;
    }

    inline bool IsExamineMenu(const RE::ExamineMenu& menu) { return std::string_view{menu.menuName.c_str()} == RE::ExamineMenu::MENU_NAME; }

    inline bool IsRecipeBench(const RE::ExamineMenu& menu) { return std::string_view{menu.menuName.c_str()} == "CookingMenu"; }

    template <void (*Refresh)(RE::ExamineMenu&), std::size_t Index>
    struct Hook {
        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        static inline REL::Relocation<Advance> original;
        static void Advance_(RE::IMenu* menu, float delta, std::uint64_t time) {
            original(menu, delta, time);
            Refresh(static_cast<RE::ExamineMenu&>(*menu));
        }
    };

    // Refresh runs after the stock frame.
    template <void (*Refresh)(RE::ExamineMenu&)>
    void HookAdvance() {
        const std::array tables{RE::VTABLE::ExamineMenu[0], RE::VTABLE::PowerArmorModMenu[0], RE::VTABLE::RobotModMenu[0],
                                RE::VTABLE::CookingMenu[0]};
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            (ArmAndWrite(REL::Relocation<std::uintptr_t>{tables[I]}, 0x04, Hook<Refresh, I>::original, Hook<Refresh, I>::Advance_), ...);
        }(std::make_index_sequence<tables.size()>{});
    }
}
