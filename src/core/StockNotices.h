#pragma once
#include "fusionhud/HudExtras.h"
#include "fusionui/fo76/Theme.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::notices {
    // The GMST prefixes FO4 writes into UpdateType_tf (sHUDStarted, sHUDCompleted, sHUDFailed, sDiscoveredText).
    struct Prefixes {
        std::string started, completed, failed, discovered;
    };

    inline std::string_view Trimmed(std::string_view text) {
        while (!text.empty() && (text.back() == ':' || std::isspace(static_cast<unsigned char>(text.back())))) text.remove_suffix(1);
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
        return text;
    }

    inline bool Same(std::string_view a, std::string_view b) {
        a = Trimmed(a);
        b = Trimmed(b);
        if (a.empty() || a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i)
            if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
        return true;
    }

    inline fusionui::screens::hud::RewardKind KindOf(std::string_view type, const Prefixes& prefixes) {
        using fusionui::screens::hud::RewardKind;
        if (Same(type, prefixes.discovered)) return RewardKind::Discovered;
        if (Same(type, prefixes.completed) || Same(type, prefixes.failed)) return RewardKind::QuestCompleted;
        return RewardKind::QuestStarted;
    }

    inline bool NativeObjectives(bool notifications, bool objectivePopups, bool frameDrawn) {
        return notifications && (objectivePopups || !frameDrawn);
    }

    // The engine fills the clip only for the kinds turned on ([Interface] bGeneralSubtitles / bDialogueSubtitles); with both
    // off it is never drawn, even over text the clip still holds.
    inline std::optional<fusionui::screens::hud::Subtitle> NativeSubtitle(std::string_view speaker, std::string_view text,
                                                                           float alpha, bool general, bool dialogue) {
        speaker = Trimmed(speaker);
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
        if (!(general || dialogue) || alpha <= 0 || text.empty()) return std::nullopt;
        return fusionui::screens::hud::Subtitle{std::string(speaker), std::string(text), alpha};
    }

    // The line in ButtonBarMenu's PromptMenuPanel_mc: sQuickSaving, sAutoSaving, sCantFindQuickLoad, sCantSaveNow.
    inline std::string SavePrompt(bool shown, std::string_view text) {
        return shown && !Trimmed(text).empty() ? std::string(text) : std::string();
    }

    // FO4 rewrites the clip's text for each notice and hides it between them.
    class StockNotice {
    public:
        void Advance(std::string_view type, std::string_view title, bool shown, float delta, float life) {
            shown = shown && !title.empty();
            if (shown && (!wasShown_ || type != type_ || title != title_)) {
                type_ = type;
                title_ = title;
                age_ = 0;
            } else if (age_ >= 0) {
                age_ += delta;
                if (age_ > life) age_ = -1;
            }
            wasShown_ = shown;
        }
        void Drop() { age_ = -1; }
        std::optional<fusionui::screens::hud::Reward> Current(const Prefixes& prefixes) const {
            if (age_ < 0) return std::nullopt;
            fusionui::screens::hud::Reward reward{.kind = KindOf(type_, prefixes), .header = std::string(Trimmed(type_)), .title = title_};
            reward.age = age_;
            return reward;
        }

    private:
        std::string type_, title_;
        float age_ = -1;
        bool wasShown_ = false;
    };

    inline bool QuestKind(fusionui::screens::hud::RewardKind kind) {
        using fusionui::screens::hud::RewardKind;
        return kind == RewardKind::QuestStarted || kind == RewardKind::QuestCompleted || kind == RewardKind::EventCompleted;
    }

    // How long a provider holds its notice in its own queue: no time for a quest notice FO4's quest clip carries, since
    // that one only lends its wording; its own banner's life otherwise (FO4's clip missing, or the native HUD down).
    inline float ProviderNoticeLife(fusionui::screens::hud::RewardKind kind, bool stockQuestNotices, float life) {
        return QuestKind(kind) && stockQuestNotices ? 0.0F : life;
    }

    // A provider's quest notices (Tales) replay FO4's on their own clock; FO4's own notice keeps the timeline the engine
    // plays the quest's Vault Boy on, so the provider only lends its wording to the notice with the same title.
    class ProviderWording {
    public:
        void Remember(const fusionui::screens::hud::Reward& reward) {
            std::erase_if(seen_, [&](const auto& row) { return Same(row.title, reward.title); });
            seen_.push_back(reward);
            if (seen_.size() > 16) seen_.erase(seen_.begin());
        }
        void Dress(fusionui::screens::hud::Reward& reward) const {
            const auto row = std::ranges::find_if(seen_, [&](const auto& seen) { return Same(seen.title, reward.title); });
            if (row == seen_.end()) return;
            reward.kind = row->kind;
            reward.header = row->header;
            reward.description = row->description;
            reward.prompt = row->prompt;
        }

    private:
        std::vector<fusionui::screens::hud::Reward> seen_;
    };

    // FO4 plays a quest notice's text and its Vault Boy movie on one HUDNotifications timeline. A quest title waits
    // briefly for its movie; once the movie is up the title takes the clip's alpha, holds before its roll-off (outliving
    // its own banner's life, which a provider may end first) and ends with the movie. A title whose movie never comes
    // keeps its own timeline.
    class MoviePairing {
    public:
        static constexpr float kWait = 0.3F;
        std::optional<fusionui::screens::hud::Reward> Apply(std::optional<fusionui::screens::hud::Reward> reward, float movieAlpha,
                                                            float life) {
            if (!reward) {
                if (!paired_ || done_ || movieAlpha <= 0) {
                    Reset();
                    return std::nullopt;
                }
                held_.movieAlpha = movieAlpha;
                return held_;
            }
            if (!QuestKind(reward->kind)) {
                Reset();
                return reward;
            }
            // By title: a provider's wording may arrive after FO4's notice started.
            if (reward->title != key_ || reward->age < age_) {
                auto key = reward->title;
                Reset();
                key_ = std::move(key);
            }
            age_ = reward->age;
            if (done_) return std::nullopt;
            if (paired_ || movieAlpha > 0) {
                paired_ = true;
                done_ = movieAlpha <= 0;
                if (done_) return std::nullopt;
                held_ = std::move(*reward);
                held_.age = std::min(held_.age, life / 2);
                held_.movieAlpha = movieAlpha;
                return held_;
            }
            if (reward->age < kWait) reward->movieAlpha = 0;
            return reward;
        }
        void Reset() {
            key_.clear();
            age_ = 0;
            paired_ = done_ = false;
        }

    private:
        std::string key_;
        fusionui::screens::hud::Reward held_;
        float age_ = 0;
        bool paired_ = false, done_ = false;
    };

    // How a style shows FO4's Vault Boy movies (HUDMenu QuestVaultBoy_mc, PerkVaultBoy_mc): FO4 keeps its tint and
    // bracketed box, FO3 and FNV tint them in the HUD colour, the rest play them in full colour. `fo4Movie` (one
    // of Fallout 4's own, white line art drawn for the tint) keeps the tint; a mod's movie (in colour whatever its name)
    // never gets it. Under the Fallout 76 colour scheme the tint is the scheme's cream (`ink`), else the game's HUD
    // colour (ink 0).
    struct VaultBoyLook {
        bool tinted{}, boxed{};
        ImU32 ink{};
    };
    inline VaultBoyLook VaultBoyLookFor(fusionui::modern::theme::Family family, bool fo4Movie = false, bool fo76Scheme = false) {
        using F = fusionui::modern::theme::Family;
        if (family == F::Fallout4) return {true, true};
        const bool tinted = family == F::Fallout3 || family == F::NewVegas || fo4Movie;
        return {tinted, false, tinted && family == F::Fallout76 && fo76Scheme ? fusionui::fo76::theme::Ink : 0};
    }

    // `visible` is the HUD movie's visible stage rect over a `screen`-sized display; the parent's concatenated matrix is
    // (a, d, tx, ty) without rotation.
    // without rotation. The loader scales the movie to `height` x `height * aspect`, from the clip's origin
    // (ClipAlignment TopLeft) or about it (Center).
    struct ClipPlace {
        double x{}, y{}, scaleX{}, scaleY{};
    };
    inline std::optional<ClipPlace> PlaceVaultBoy(const std::array<float, 4>& box, const std::array<float, 4>& visible, float screenW,
                                                  float screenH, const std::array<double, 4>& parent, double height, double aspect,
                                                  bool centered) {
        if (box[2] <= box[0] || box[3] <= box[1] || screenW <= 0 || screenH <= 0 || height <= 0 || aspect <= 0 ||
            parent[0] == 0 || parent[1] == 0)
            return std::nullopt;
        const double toX = (visible[2] - visible[0]) / screenW, toY = (visible[3] - visible[1]) / screenH;
        const double width = (box[2] - box[0]) * toX, tall = (box[3] - box[1]) * toY;
        const double scale = std::min(width / (height * aspect), tall / height);
        double x = visible[0] + (box[0] + box[2]) / 2 * toX, y = visible[1] + (box[1] + box[3]) / 2 * toY;
        if (!centered) {
            x -= height * aspect * scale / 2;
            y -= height * scale / 2;
        }
        return ClipPlace{(x - parent[2]) / parent[0], (y - parent[3]) / parent[1], scale / parent[0], scale / parent[1]};
    }
}
