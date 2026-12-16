#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace fusionhud::padquery {
    enum class Target { None, QuickLoot, Pipboy, Workbench, Workshop };

    // Typing.cpp holds it under its lock.
    class State {
    public:
        void ExpectPad(Target target) { padNext_ = target; }
        void Start(Target target, std::string text);
        bool Set(std::string text);
        std::optional<std::string> Finish(bool clear);
        // B (a press; `pad` is the FO4 gamepad idCode) cancels a pad entry wherever the keyboard stands, shown or not.
        [[nodiscard]] bool CancelsOn(std::uint32_t pad) const;

        [[nodiscard]] Target Typing() const { return target_; }
        [[nodiscard]] bool Pad() const { return target_ != Target::None && pad_; }
        [[nodiscard]] const std::string& Text() const { return text_; }

    private:
        Target target_{Target::None};
        Target padNext_{Target::None};
        bool pad_{};
        std::string text_;
    };

    struct Frame {
        bool edited{};
        bool done{};
        bool cancel{};
    };

    // Call inside the pad entry's ImGui frame.
    Frame DrawField(std::string& text);
}
