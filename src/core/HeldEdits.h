#pragma once

#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionhud::core {
    // Slider values held while the slider is active and saved once it lets go: a drag changes its value every frame, and
    // saving each one rewrote the settings file every frame. A closing menu releases from another thread.
    class HeldEdits {
    public:
        using Save = std::function<void(const std::string&)>;

        std::optional<std::string> Held(std::string_view id) const {
            std::scoped_lock guard(lock_);
            const auto found = held_.find(id);
            return found == held_.end() ? std::nullopt : std::optional{found->second.first};
        }

        void Hold(std::string id, std::string value, Save save) {
            std::scoped_lock guard(lock_);
            held_.insert_or_assign(std::move(id), std::pair{std::move(value), std::move(save)});
        }

        // Saves every held value but `active`'s, the slider still being dragged.
        void Release(std::string_view active = {}) {
            std::vector<std::pair<std::string, Save>> done;
            {
                std::scoped_lock guard(lock_);
                for (auto it = held_.begin(); it != held_.end();) {
                    if (it->first == active) {
                        ++it;
                        continue;
                    }
                    done.push_back(std::move(it->second));
                    it = held_.erase(it);
                }
            }
            for (const auto& [value, save] : done) save(value);
        }

    private:
        mutable std::mutex lock_;
        std::map<std::string, std::pair<std::string, Save>, std::less<>> held_;
    };
}
