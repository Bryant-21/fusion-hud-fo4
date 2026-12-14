#include "pch.h"
#include "fusionui/screens/ConditionCards.h"
#include "repair/Repair.h"
#include "repair/core/RepairRules.h"
#include "fusionhud/Codec.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/Providers.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "legends/ChoiceView.h"
#include "messagebox/core/MessageBox.h"

#include <array>
#include <mutex>

namespace fusionhud::repair {
    namespace {
        // What the window shows; written on the main thread, copied by the render thread each frame.
        struct Shared {
            std::uint64_t session{};
            std::string owner;
            Frame frame;
            bool open{};
            bool panel{};  // [Workbench] bConfirmPanel: a confirm frame draws as the confirm panel
        };
        std::mutex g_mutex;
        Shared g_shared;

        // The provider hears the action on the main thread, outside the lock.
        void Send(std::string owner, std::uint64_t revision, std::string action, std::uint32_t row) {
            F4SE::GetTaskInterface()->AddTask([owner = std::move(owner), revision, action = std::move(action), row] {
                for (const auto& entry : providers::Snapshot())
                    if (entry.name == owner && FUSIONHUD_HAS(FUSIONHUD_Provider, &entry.provider, repairAction) && entry.provider.repairAction) {
                        providers::Call<&FUSIONHUD_Provider::repairAction>(entry, "repairAction", revision, action.c_str(), row);
                        return;
                    }
            });
        }

        class Window final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::icons::Load(frame.d3d);
                std::string owner;
                bool panel{};
                {
                    std::lock_guard lock(g_mutex);
                    if (!g_shared.open) return;
                    if (g_shared.session != session_) {
                        session_ = g_shared.session;
                        selected_ = 0;
                        age_ = 0;
                    }
                    owner = g_shared.owner;
                    frame_ = g_shared.frame;
                    panel = g_shared.panel;
                }
                age_ += frame.deltaSeconds;
                const bool armed = age_ >= messagebox::kArmSeconds;
                const auto kit = KitHint(frame_);
                if (frame_.confirm && panel) return DrawConfirm(owner, kit, armed);

                const int count = static_cast<int>(frame_.rows.size());
                selected_ = count ? std::clamp(selected_, 0, count - 1) : 0;
                legends::view::Screen screen{.title = frame_.title, .status = Status(frame_, count ? selected_ : -1), .description = frame_.help};
                for (const auto& row : frame_.rows)
                    screen.rows.push_back({.label = row.name, .value = Value(row), .dim = !row.repairable,
                                           .bar = BarFill(row.condition),
                                           .conditionThreshold = row.condition > 1 ? 0.0F : frame_.conditionThreshold});
                const auto repair = fusionhud::i18n::Text("$FusionHUD_Repair", "Repair"), done = fusionhud::i18n::Text("$FusionHUD_Done", "Done");
                const std::array<fusionui::fo4::Hint, 3> hints{{
                    {FUSIONUI_PAD_A, "Enter", repair.c_str(), CanRepair(frame_, selected_)},
                    {FUSIONUI_PAD_B, "Tab", done.c_str()},
                    {FUSIONUI_PAD_Y, "T", kit.c_str()},
                }};
                fusionui::fo4::BeginMenu("##fusionhud-repair", 0.0F, fusionui::fo4::kFo76Stage);
                const auto input = legends::view::DrawChoice(screen, selected_, std::span(hints.data(), kit.empty() ? 2 : 3), armed);
                fusionui::fo4::EndMenu();
                if (input.cancel || input.hint == 1) Send(owner, frame_.revision, "close", 0);
                else if ((input.accept || input.hint == 0) && CanRepair(frame_, selected_))
                    Send(owner, frame_.revision, "repair", static_cast<std::uint32_t>(selected_));
                else if (input.hint == 2 || (!kit.empty() && armed && (ImGui::IsKeyPressed(ImGuiKey_T, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false))))
                    Send(owner, frame_.revision, "kit", 0);
            }

        private:
            void DrawConfirm(const std::string& owner, const std::string& kit, bool armed) {
                const auto options = Options(frame_);
                const auto confirm = fusionhud::i18n::Text("$FusionHUD_Repair", "Repair"), cancel = fusionhud::i18n::Text("$FusionHUD_Cancel", "CANCEL");
                fusionui::fo4::BeginMenu("##fusionhud-repair", 0.0F, fusionui::fo4::kFo76Stage);
                const auto press = fusionui::screens::ConfirmPanel({.header = frame_.title, .before = frame_.before, .options = options,
                                                                    .notice = frame_.notice, .confirm = confirm.c_str(),
                                                                    .alt2 = kit.empty() ? nullptr : kit.c_str(), .cancel = cancel.c_str()},
                                                                   selected_, fusionui::fo4::ReadNav(), frame_.conditionThreshold);
                fusionui::fo4::EndMenu();
                if (!armed) return;
                using Press = fusionui::screens::RepairPress;
                if (press == Press::Cancel) Send(owner, frame_.revision, "close", 0);
                else if (press == Press::Confirm && CanRepair(frame_, selected_)) Send(owner, frame_.revision, "repair", static_cast<std::uint32_t>(selected_));
                else if (press == Press::Alt2) Send(owner, frame_.revision, "kit", 0);
            }

            std::uint64_t session_{};
            Frame frame_;
            int selected_{};
            float age_{};
        };
        Window g_window;

        // Main thread: closes the window; `notify` tells the owner it went away without its repairHide.
        void CloseWindow(bool notify) {
            std::string owner;
            std::uint64_t revision{};
            {
                std::lock_guard lock(g_mutex);
                if (!g_shared.open) return;
                g_shared.open = false;
                owner = std::move(g_shared.owner);
                revision = g_shared.frame.revision;
                g_shared.owner.clear();
            }
            fusionui::Close(g_window);
            if (notify) Send(std::move(owner), revision, "closed", 0);
        }

        Frame Copy(const FUSIONHUD_RepairFrame& c) {
            Frame frame{.revision = c.revision, .title = codec::Text(c.title), .help = codec::Text(c.help), .notice = codec::Text(c.notice)};
            const bool confirm = FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, ways);
            if (confirm) {
                frame.confirm = c.confirm != 0;
                frame.before = c.before;
                if (FUSIONHUD_HAS(FUSIONHUD_RepairFrame, &c, conditionThreshold)) frame.conditionThreshold = c.conditionThreshold;
                frame.kitCount = c.kitCount;
            }
            for (std::uint32_t i = 0; codec::Readable(c.rows) && i < c.rowCount; ++i) {
                const auto& row = codec::At(c.rows, i);
                if (!codec::Readable(&row)) continue;
                Row copy{.name = codec::Text(row.name), .condition = row.condition, .repairable = row.repairable != 0,
                         .value = FUSIONHUD_HAS(FUSIONHUD_RepairRow, &row, value) ? codec::Text(row.value) : std::string{}};
                if (const auto* way = confirm && codec::Readable(c.ways) ? &codec::At(c.ways, i) : nullptr; codec::Readable(way)) {
                    copy.after = way->after;
                    for (std::uint32_t k = 0; codec::Readable(way->costs) && k < way->costCount; ++k)
                        if (const auto& cost = codec::At(way->costs, k); codec::Readable(&cost))
                            copy.costs.push_back({.name = codec::Text(cost.name), .need = cost.need, .have = cost.have});
                }
                frame.rows.push_back(std::move(copy));
            }
            return frame;
        }
    }

    void Show(const char* provider, const FUSIONHUD_RepairFrame* frame) {
        if (!provider || !*provider || !frame || !FUSIONHUD_HAS(FUSIONHUD_RepairFrame, frame, rows)) return;
        auto copy = Copy(*frame);
        bool opening{};
        std::string replaced;
        {
            std::lock_guard lock(g_mutex);
            if (g_shared.open && g_shared.owner != provider) replaced = g_shared.owner;
            opening = !g_shared.open || !replaced.empty();
            if (opening) ++g_shared.session;
            g_shared.owner = provider;
            g_shared.frame = std::move(copy);
            g_shared.open = true;
            g_shared.panel = settings::Effective()->GetBool("Workbench", "bConfirmPanel", true);
        }
        if (!replaced.empty()) Send(std::move(replaced), 0, "closed", 0);
        if (!opening || fusionui::IsOpen(g_window)) return;
        if (!fusionui::Open(g_window)) {
            spdlog::warn("repair: FusionUI refused the window for {}", provider);
            CloseWindow(true);
            return;
        }
        spdlog::info("repair: window opened for {} ({} rows)", provider, frame->rowCount);
    }

    void Hide(const char* provider) {
        {
            std::lock_guard lock(g_mutex);
            if (!g_shared.open || !provider || g_shared.owner != provider) return;
        }
        CloseWindow(false);
    }

    bool Showing() {
        std::lock_guard lock(g_mutex);
        return g_shared.open;
    }

    void BeforeLoad() { CloseWindow(true); }

    void Install() { fusionui::Register(g_window, {.name = "FusionHUDRepair", .modal = true, .pausesGame = true}); }
}
