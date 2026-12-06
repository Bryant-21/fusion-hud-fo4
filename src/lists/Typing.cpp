#include "pch.h"
#include "lists/Typing.h"
#include "fusionui/FusionUI.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/InputHandlers.h"

#include <RE/C/CharacterEvent.h>

#include <mutex>
#include <vector>

namespace fusionhud::lists::typing {
    namespace {
        std::recursive_mutex g_mutex;
        padquery::State g_state;
        Changed g_changed;
        std::vector<std::pair<Target, std::function<bool()>>> g_shortcuts;

        void SetTextEntry(bool active) {
            static bool current{};
            if (current == active) return;
            if (auto* controls = RE::ControlMap::GetSingleton()) controls->SetTextEntryMode(active);
            current = active;
        }

        void Finish(bool clear);
        void Changes();

        // FusionUI's PadKeyboard types into the focused ImGui text field, so the pad entry is a modal holding an
        // invisible one; the modal also keeps the pad off the menu underneath. Render thread; the list hears on the UI
        // thread. A HUD client, so the keyboard draws in the HUD's style and colour scheme.
        class PadEntry final : public fusionhud::Client {
        public:
            void OnContextCreated(const fusionui::FrameContext&) override { fusionui::fo4::InitContext(); }

            // FusionUI closed the modal itself (a load, another modal): the entry ends with it, or its text entry mode
            // would keep the pad's user events disabled and the Pip-Boy could not be used or closed.
            void OnFocusChanged(bool focused) override {
                if (!focused)
                    F4SE::GetTaskInterface()->AddUITask([] {
                        {
                            std::lock_guard lock(g_mutex);
                            if (!g_state.Pad()) return;
                        }
                        Finish(false);
                    });
            }

            void Draw(const fusionui::FrameContext&) override {
                std::string text;
                {
                    std::lock_guard lock(g_mutex);
                    if (!g_state.Pad()) {
                        fusionui::Close(*this);
                        return;
                    }
                    text = g_state.Text();
                }
                const auto frame = padquery::DrawField(text);
                fusionui::PadKeyboardBackCancels();
                if (frame.edited) {
                    {
                        std::lock_guard lock(g_mutex);
                        g_state.Set(text);
                    }
                    F4SE::GetTaskInterface()->AddUITask([] { Changes(); });
                }
                if (frame.done || frame.cancel) {
                    F4SE::GetTaskInterface()->AddUITask([cancel = frame.cancel] { Finish(cancel); });
                    fusionui::Close(*this);
                }
            }
        } g_padEntry;

        // Any thread: the list hears the end on the thread that ends it (keyboard Enter on the input thread).
        void Finish(bool clear) {
            Changed changed;
            std::optional<std::string> text;
            bool pad;
            {
                std::lock_guard lock(g_mutex);
                pad = g_state.Pad();
                text = g_state.Finish(clear);
                if (!text) return;
                changed = std::move(g_changed);
                g_changed = {};
            }
            SetTextEntry(false);
            // Whatever ends the entry (B, Done, the Pip-Boy closing, a page change) closes the modal and its input hold.
            if (pad) fusionui::Close(g_padEntry);
            if (changed) changed(*text, true);
        }

        void Changes() {
            Changed changed;
            std::string text;
            {
                std::lock_guard lock(g_mutex);
                if (g_state.Typing() == Target::None) return;
                changed = g_changed;
                text = g_state.Text();
            }
            if (changed) changed(text, false);
        }

        class Input : public RE::BSInputEventUser {
            bool ShouldHandleEvent(const RE::InputEvent* event) override { return event != nullptr; }

            // The pad entry's field takes the keyboard through FusionUI; these handlers type for keyboard entries only.
            void OnCharacterEvent(const RE::CharacterEvent* event) override {
                {
                    std::lock_guard lock(g_mutex);
                    if (!event || g_state.Typing() == Target::None || g_state.Pad() || event->charCode < 32) return;
                    wchar_t wide[]{static_cast<wchar_t>(event->charCode), 0};
                    char text[8]{};
                    const int length = WideCharToMultiByte(CP_UTF8, 0, wide, 1, text, sizeof(text) - 1, nullptr, nullptr);
                    if (length <= 0 || g_state.Text().size() + static_cast<std::size_t>(length) > 64) return;
                    g_state.Set(g_state.Text() + std::string(text, static_cast<std::size_t>(length)));
                }
                const_cast<RE::CharacterEvent*>(event)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                Changes();
            }

            void OnButtonEvent(const RE::ButtonEvent* event) override {
                if (!event) return;
                using Key = RE::BS_BUTTON_CODE;
                const auto key = event->GetBSButtonCode();
                bool typing, pad, cancels;
                {
                    std::lock_guard lock(g_mutex);
                    typing = g_state.Typing() != Target::None;
                    pad = g_state.Pad();
                    cancels = event->device == RE::INPUT_DEVICE::kGamepad && event->QJustPressed() &&
                              g_state.CancelsOn(static_cast<std::uint32_t>(event->idCode));
                }
                // FusionUI's keyboard sends B to the field as Escape; this ends the entry even when that keyboard is not up.
                if (cancels) {
                    Finish(true);
                    return;
                }
                if (typing && !pad && event->device == RE::INPUT_DEVICE::kKeyboard) {
                    // Text entry leaves keyboard events flagged disabled and an earlier handler can stop a press, so the
                    // keys that end the entry act on either edge.
                    const bool edge = event->QJustPressed() || event->QReleased();
                    if (key == Key::kBackspace && event->QJustPressed()) {
                        {
                            std::lock_guard lock(g_mutex);
                            auto text = g_state.Text();
                            // Drops the last UTF-8 character.
                            while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) text.pop_back();
                            if (!text.empty()) text.pop_back();
                            g_state.Set(std::move(text));
                        }
                        Changes();
                    } else if (edge && (key == Key::kEnter || key == Key::kTab)) Finish(false);
                    else if (edge && key == Key::kEscape) Finish(true);
                    const_cast<RE::ButtonEvent*>(event)->disabled = true;
                    return;
                }
                if (event->disabled || !event->QJustPressed() || key != Key::kF || !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) return;
                std::vector<std::function<bool()>> shortcuts;
                {
                    std::lock_guard lock(g_mutex);
                    for (const auto& [target, open] : g_shortcuts) shortcuts.push_back(open);
                }
                for (const auto& open : shortcuts)
                    if (open()) {
                        const_cast<RE::ButtonEvent*>(event)->disabled = true;
                        return;
                    }
            }
        } g_input;
    }

    void Start(Target target, std::string text, Changed changed) {
        bool pad;
        {
            std::lock_guard lock(g_mutex);
            g_state.Start(target, std::move(text));
            g_changed = std::move(changed);
            pad = g_state.Pad();
        }
        SetTextEntry(true);
        // No keyboard (another modal holds focus): end at once rather than leave the pad in text entry with nothing to type on.
        if (pad && !fusionui::Open(g_padEntry)) Finish(true);
    }

    void ExpectPad(Target target) {
        std::lock_guard lock(g_mutex);
        g_state.ExpectPad(target);
    }

    void Stop(Target target) {
        {
            std::lock_guard lock(g_mutex);
            // Idle: Finish still drops a pad announcement whose Start never came.
            if (g_state.Typing() != target && g_state.Typing() != Target::None) return;
        }
        Finish(false);
    }

    bool Active(Target target) {
        std::lock_guard lock(g_mutex);
        return g_state.Typing() == target;
    }

    void OnShortcut(Target target, std::function<bool()> open) {
        std::lock_guard lock(g_mutex);
        g_shortcuts.emplace_back(target, std::move(open));
    }

    void Install() {
        static bool installed{};
        if (std::exchange(installed, true)) return;
        inputhandlers::Register(&g_input);
        fusionui::Register(g_padEntry, {.name = "FusionHUDPadSearch", .modal = true, .pausesGame = false, .padPointer = false});
    }
}
