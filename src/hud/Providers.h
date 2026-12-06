#pragma once
// Merge rule: priority descending, then name; the first provider that claims a field wins, lists concatenate.
#include "fusionhud/Abi.h"

#include <cstddef>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace fusionhud::providers {
    struct Entry {
        FUSIONHUD_Provider provider{};
        std::string name;
    };

    bool Register(const FUSIONHUD_Provider* provider);
    void Unregister(const char* name);
    // A snapshot in merge order; call the callbacks on it outside any lock.
    std::vector<Entry> Snapshot();
    void Clear();

    struct Field {
        uint32_t bit;
        std::size_t offset, bytes;
    };
#define FUSIONHUD_FIELD(type, bit, member) ::fusionhud::providers::Field{bit, offsetof(type, member), sizeof(((type*)0)->member)}

    template <class T, class Call>
    T Merge(const std::vector<Entry>& entries, const std::vector<Field>& fields, Call&& call) {
        T merged{};
        merged.size = sizeof(T);
        for (const auto& entry : entries) {
            T one{};
            one.size = sizeof(T);
            if (!call(entry.provider, one)) continue;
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
