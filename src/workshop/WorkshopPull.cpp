#include "pch.h"
#include "workshop/WorkshopPull.h"
#include "fusionhud/Codec.h"
#include "hud/Providers.h"

#include <algorithm>
#include <cmath>
#include <typeinfo>

namespace fusionhud::pull::workshop {
    namespace {
        std::string Copy(const char* text) { return text ? std::string(text) : std::string{}; }

        // Each provider fills its own zeroed struct; a field goes to the first provider that claims it. Strings are
        // copied before the next provider runs.
        template <class T, class Call, class Take>
        void Each(Call&& call, Take&& take) {
            std::uint32_t claimed{};
            for (const auto& entry : providers::Snapshot()) {
                T one{};
                one.size = sizeof(T);
                bool called = false;
                if (!providers::Guarded(entry, typeid(T).name(), [&] { called = call(entry, one); }) || !called) continue;
                const auto fresh = one.set & ~claimed;
                take(entry, one, fresh);
                claimed |= fresh;
            }
        }
    }

    Category CategoryOf(const void* node, const void* keyword) {
        Category merged;
        Each<FUSIONHUD_WorkshopCategory>(
            [&](const providers::Entry& entry, FUSIONHUD_WorkshopCategory& out) {
                if (!entry.provider.workshopCategory) return false;
                entry.provider.workshopCategory(entry.provider.user, node, keyword, &out);
                return true;
            },
            [&](const providers::Entry&, const FUSIONHUD_WorkshopCategory& one, std::uint32_t fresh) {
                if ((fresh & FUSIONHUD_WORKSHOP_CATEGORY_LABEL) && one.label && *one.label) merged.label = one.label;
                if ((fresh & FUSIONHUD_WORKSHOP_CATEGORY_ICON) && one.icon && *one.icon) merged.icon = one.icon;
                if (fresh & FUSIONHUD_WORKSHOP_CATEGORY_HIDE) merged.hide = one.hide != 0;
            });
        return merged;
    }

    Recipe RecipeOf(const void* node, const void* recipe, const void* object) {
        Recipe merged;
        Each<FUSIONHUD_WorkshopRecipe>(
            [&](const providers::Entry& entry, FUSIONHUD_WorkshopRecipe& out) {
                if (!entry.provider.workshopRecipe) return false;
                entry.provider.workshopRecipe(entry.provider.user, node, recipe, object, &out);
                return true;
            },
            [&](const providers::Entry&, const FUSIONHUD_WorkshopRecipe& one, std::uint32_t fresh) {
                if ((fresh & FUSIONHUD_WORKSHOP_RECIPE_LABEL) && one.label && *one.label) merged.label = one.label;
                if (fresh & FUSIONHUD_WORKSHOP_RECIPE_THUMBNAIL) merged.thumbnail = Copy(one.thumbnail);
                if (fresh & FUSIONHUD_WORKSHOP_RECIPE_THUMBNAIL_FILE) merged.thumbnailFile = Copy(one.thumbnailFile);
                if (fresh & FUSIONHUD_WORKSHOP_RECIPE_LEARNED) merged.learned = one.learned != 0;
                if (fresh & FUSIONHUD_WORKSHOP_RECIPE_VARIANT_GROUP) {
                    merged.variantGroup = one.variantGroup;
                    merged.variantGroupName = Copy(one.variantGroupName);
                }
                if (fresh & FUSIONHUD_WORKSHOP_RECIPE_HIDE) merged.hide = one.hide != 0;
            });
        return merged;
    }

    std::vector<ProviderCategory> Categories(const FUSIONHUD_WorkshopState& state) {
        struct Host {
            std::vector<ProviderCategory> rows;
            const std::string* provider{};
        } host;
        FUSIONHUD_WorkshopCategorySink sink{&host, [](void* opaque, const FUSIONHUD_WorkshopProviderCategory* row) {
                                                auto& self = *static_cast<Host*>(opaque);
                                                if (!codec::Readable(row) || !row->id || !*row->id) return;
                                                if (std::ranges::any_of(self.rows, [&](const auto& old) { return old.provider == *self.provider && old.id == row->id; }))
                                                    return;
                                                self.rows.push_back({*self.provider, row->id, Copy(row->label), Copy(row->icon), row->modify != 0,
                                                                     row->first != 0, row->enabled != 0});
                                            }};
        for (const auto& entry : providers::Snapshot()) {
            if (!entry.provider.workshopCategories) continue;
            host.provider = &entry.name;
            providers::Call<&FUSIONHUD_Provider::workshopCategories>(entry, "workshopCategories", &state, &sink);
        }
        return host.rows;
    }

    std::vector<Tile> Tiles(const FUSIONHUD_WorkshopState& state, const std::string& provider, const std::string& category) {
        std::vector<Tile> rows;
        FUSIONHUD_WorkshopTileSink sink{&rows, [](void* opaque, const FUSIONHUD_WorkshopTile* tile) {
                                            auto& self = *static_cast<std::vector<Tile>*>(opaque);
                                            if (!codec::Readable(tile) || !tile->id || !*tile->id) return;
                                            self.push_back({tile->id, Copy(tile->label), Copy(tile->thumbnail), Copy(tile->thumbnailFile),
                                                            Copy(tile->action), std::clamp(tile->state, 0, 3), tile->recipe, tile->preview,
                                                            tile->selected != 0});
                                        }};
        for (const auto& entry : providers::Snapshot())
            if (entry.name == provider) providers::Call<&FUSIONHUD_Provider::workshopTiles>(entry, "workshopTiles", &state, category.c_str(), &sink);
        return rows;
    }

    Card CardOf(const FUSIONHUD_WorkshopState& state) {
        Card merged;
        FUSIONHUD_WorkshopRowSink sink{&merged.rows, [](void* opaque, const FUSIONHUD_WorkshopRow* row) {
                                           if (!codec::Readable(row) || row->section < 0 || row->section > 2) return;
                                           static_cast<std::vector<Row>*>(opaque)->push_back(
                                               {row->section, Copy(row->icon), Copy(row->label), Copy(row->value), row->missing != 0});
                                       }};
        Each<FUSIONHUD_WorkshopCard>(
            [&](const providers::Entry& entry, FUSIONHUD_WorkshopCard& out) {
                if (!entry.provider.workshopCard) return false;
                entry.provider.workshopCard(entry.provider.user, &state, &out, &sink);
                return true;
            },
            [&](const providers::Entry&, const FUSIONHUD_WorkshopCard& one, std::uint32_t fresh) {
                if (fresh & FUSIONHUD_WORKSHOP_CARD_NAME) merged.name = Copy(one.name);
                if (fresh & FUSIONHUD_WORKSHOP_CARD_BANNER) merged.banner = Copy(one.banner);
                if (fresh & FUSIONHUD_WORKSHOP_CARD_DESCRIPTION) merged.description = Copy(one.description);
                if (fresh & FUSIONHUD_WORKSHOP_CARD_BUILT) merged.built = Copy(one.built);
                if (fresh & FUSIONHUD_WORKSHOP_CARD_STORED) merged.stored = std::max(one.stored, 0);
                if (fresh & FUSIONHUD_WORKSHOP_CARD_REQUIREMENTS) merged.requirements = one.requirements != 0;
            });
        return merged;
    }

    Frame FrameOf(const FUSIONHUD_WorkshopState& state) {
        Frame merged;
        struct Host {
            std::vector<Hint>* rows;
            const std::string* provider{};
        } host{&merged.hints};
        FUSIONHUD_WorkshopHintSink sink{&host, [](void* opaque, const FUSIONHUD_WorkshopHint* hint) {
                                            auto& self = *static_cast<Host*>(opaque);
                                            if (!codec::Readable(hint) || !hint->id || !*hint->id) return;
                                            self.rows->push_back({*self.provider, hint->id, Copy(hint->event), Copy(hint->key), Copy(hint->gamepad),
                                                                  Copy(hint->label), hint->keyboard, hint->enabled != 0});
                                        }};
        Each<FUSIONHUD_WorkshopFrame>(
            [&](const providers::Entry& entry, FUSIONHUD_WorkshopFrame& out) {
                if (!entry.provider.workshopFrame) return false;
                host.provider = &entry.name;
                entry.provider.workshopFrame(entry.provider.user, &state, &out, &sink);
                return true;
            },
            [&](const providers::Entry& entry, const FUSIONHUD_WorkshopFrame& one, std::uint32_t fresh) {
                const auto fraction = [](float value) { return std::isfinite(value) ? std::clamp(value, 0.0F, 1.0F) : 0.0F; };
                if (fresh & FUSIONHUD_WORKSHOP_BUDGET) merged.budget = std::pair{fraction(one.budget), fraction(one.budgetStored)};
                if (fresh & FUSIONHUD_WORKSHOP_BLUEPRINT_BUDGET) merged.blueprintBudget = one.blueprintBudget < 0 ? -1.0F : fraction(one.blueprintBudget);
                if (fresh & FUSIONHUD_WORKSHOP_MESSAGE) merged.message = Copy(one.message);
                if ((fresh & FUSIONHUD_WORKSHOP_BLOCKER) && one.blocker && *one.blocker) merged.blocker = one.blocker;
                if (fresh & FUSIONHUD_WORKSHOP_HIDE) merged.hide = one.hide != 0;
                if (fresh & FUSIONHUD_WORKSHOP_PASS_INPUT) {
                    merged.passInput = one.passInput != 0;
                    merged.helpTop = Copy(one.helpTop);
                    merged.helpBottom = Copy(one.helpBottom);
                    merged.cameraDot = one.cameraDot != 0;
                }
                if (fresh & FUSIONHUD_WORKSHOP_HOST_HINTS) merged.hostHints = one.hostHints != 0;
                if ((fresh & FUSIONHUD_WORKSHOP_LIST) && one.listRows && one.listCount) {
                    merged.listProvider = entry.name;
                    merged.listTitle = Copy(one.listTitle);
                    for (std::uint32_t i = 0; i < std::min(one.listCount, 256u); ++i) merged.list.push_back(Copy(one.listRows[i]));
                }
                if (fresh & FUSIONHUD_WORKSHOP_UNBUILDABLE_GHOST) merged.unbuildableGhost = one.unbuildableGhost != 0;
            });
        return merged;
    }

    const void* LockRecipe(std::int32_t level) {
        for (const auto& entry : providers::Snapshot())
            if (const auto* recipe = providers::Call<&FUSIONHUD_Provider::workshopLockRecipe>(entry, "workshopLockRecipe", level).value_or(nullptr)) return recipe;
        return nullptr;
    }

    bool Action(const FUSIONHUD_WorkshopState& state, std::int32_t action, const std::string& provider, const std::string& id, std::uint32_t value) {
        const bool broadcast = action == FUSIONHUD_WORKSHOP_OPEN || action == FUSIONHUD_WORKSHOP_CLOSE || action == FUSIONHUD_WORKSHOP_PLACED;
        bool handled{};
        for (const auto& entry : providers::Snapshot()) {
            if (!provider.empty() && entry.name != provider) continue;
            handled = providers::Call<&FUSIONHUD_Provider::workshopAction>(entry, "workshopAction", &state, action, id.empty() ? nullptr : id.c_str(), value)
                          .value_or(0) != 0 || handled;
            if (handled && !broadcast) break;
        }
        return handled;
    }
}
