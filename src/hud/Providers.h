#pragma once
// Merge rule: priority descending, then name; the first provider that claims a field wins, lists concatenate.
#include "fusionhud/Abi.h"

#include <spdlog/spdlog.h>

#include <cstddef>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

namespace fusionhud::providers {
    struct Entry {
        FUSIONHUD_Provider provider{};
        std::string name;
    };

    // Never changed once published, so holding it keeps every entry and name valid; call the callbacks outside any
    // lock.
    class Entries {
    public:
        explicit Entries(std::shared_ptr<const std::vector<Entry>> list) : list_(std::move(list)) {}
        operator const std::vector<Entry>&() const { return *list_; }
        auto begin() const { return list_->begin(); }
        auto end() const { return list_->end(); }
        bool empty() const { return list_->empty(); }
        std::size_t size() const { return list_->size(); }
        const Entry& operator[](std::size_t index) const { return (*list_)[index]; }

    private:
        std::shared_ptr<const std::vector<Entry>> list_;
    };

    bool Register(const FUSIONHUD_Provider* provider);
    void Unregister(const char* name);
    Entries Snapshot();
    void Clear();

    struct Field {
        uint32_t bit;
        std::size_t offset, bytes;
    };
#define FUSIONHUD_FIELD(type, bit, member) ::fusionhud::providers::Field{bit, offsetof(type, member), sizeof(((type*)0)->member)}

    // Whether this provider has not thrown from this callback before.
    bool FirstThrow(const std::string& provider, const char* callback);

    // A provider is another mod's code: one that throws is skipped (warned once per provider and callback), never left to end the game.
    template <class Call>
    bool Guarded(const Entry& entry, const char* callback, Call&& call) noexcept {
        try {
            call();
            return true;
        } catch (...) {
            if (FirstThrow(entry.name, callback)) spdlog::warn("provider {} threw from {}; its answer is ignored", entry.name, callback);
            return false;
        }
    }

    // One provider callback through Guarded. A void callback answers whether it ran; any other gives its result, or
    // nullopt when the provider lacks the callback or threw.
    template <auto Member, class... Args>
    auto Call(const Entry& entry, const char* callback, Args&&... args) noexcept {
        const auto function = entry.provider.*Member;
        using Result = decltype(function(entry.provider.user, std::forward<Args>(args)...));
        if constexpr (std::is_void_v<Result>) {
            return function && Guarded(entry, callback, [&] { function(entry.provider.user, std::forward<Args>(args)...); });
        } else {
            std::optional<Result> result;
            if (function) Guarded(entry, callback, [&] { result = function(entry.provider.user, std::forward<Args>(args)...); });
            return result;
        }
    }

    template <class T, class Call>
    T Merge(const std::vector<Entry>& entries, const std::vector<Field>& fields, Call&& call) {
        T merged{};
        merged.size = sizeof(T);
        for (const auto& entry : entries) {
            T one{};
            one.size = sizeof(T);
            bool claimed = false;
            if (!Guarded(entry, typeid(T).name(), [&] { claimed = call(entry.provider, one); }) || !claimed) continue;
            // One bit may cover several fields (a reward and its notice flag); they move together.
            const uint32_t fresh = one.set & ~merged.set;
            for (const auto& field : fields)
                if (fresh & field.bit)
                    std::memcpy(reinterpret_cast<std::byte*>(&merged) + field.offset,
                                reinterpret_cast<const std::byte*>(&one) + field.offset, field.bytes);
            merged.set |= fresh;
        }
        return merged;
    }
}
