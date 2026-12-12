#include "pch.h"
#include "looks/BodyOverlays.h"

#include <RE/B/BSEffectShaderMaterial.h>
#include <RE/B/BSEffectShaderProperty.h>
#include <RE/B/BSGeometry.h>
#include <RE/B/BSLightingShaderProperty.h>
#include <RE/B/BSResourceNiBinaryStream.h>
#include <RE/B/BSShaderData.h>
#include <RE/B/BSShaderMaterial.h>
#include <RE/B/BSVisit.h>
#include <RE/N/NiNode.h>

#include <mutex>

namespace fusionhud::looks::body {
    namespace {
        using Flag = RE::BSShaderProperty::EShaderPropertyFlag;
        using Feature = RE::BSShaderMaterial::Feature;

        constexpr auto kNode = "FusionHUD overlays";
        constexpr std::uint64_t kNoDecals = 1ull << 10, kNoDismember = 1ull << 20;  // NiAVObject flags
        constexpr std::ptrdiff_t kTintColor = 0xC0;                                   // BSLightingShaderMaterialSkinTint

        RE::BSShaderProperty* ShaderOf(RE::BSGeometry& shape) { return static_cast<RE::BSShaderProperty*>(shape.properties[1].get()); }

        bool IsSkin(RE::BSGeometry& shape) {
            constexpr std::int32_t kLighting = 8;
            const auto* shader = ShaderOf(shape);
            return shader && shape.skinInstance && !shape.IsDynamicTriShape() && shader->QShader() == kLighting && shader->flags.any(Flag::kFaceGenRGBTint) &&
                   !shader->flags.any(Flag::kFace);
        }

        // An armour addon that fills several slots can have its model at any of them.
        std::vector<RE::BSGeometry*> SkinIn(RE::BipedAnim& biped, int slot) {
            std::vector<RE::BSGeometry*> out;
            const auto* addon = biped.object[slot].armorAddon;
            if (!addon) return out;
            for (auto& object : biped.object)
                if (object.armorAddon == addon && object.partClone)
                    RE::BSVisit::TraverseScenegraphGeometries(object.partClone.get(), [&](RE::BSGeometry* shape) {
                        if (IsSkin(*shape)) out.push_back(shape);
                        return RE::BSVisitControl::kContinue;
                    });
            return out;
        }

        RE::NiColorA* TintColor(RE::BSShaderProperty& shader) {
            auto* material = shader.material;
            return material && material->GetFeature() == Feature::kSkinTint ? reinterpret_cast<RE::NiColorA*>(reinterpret_cast<std::byte*>(material) + kTintColor) : nullptr;
        }

        // A material file's own values, which an overlay's go on top of.
        struct Base {
            std::array<RE::NiPoint2, 2> offset, scale;
            RE::NiColorA color;
        };
        std::map<std::string, Base> g_bases;  // by path
        std::mutex g_basesMutex;              // bodies are also built off the main thread

        Base ReadBase(const std::string& path, const RE::BSShaderMaterial& material) {
            Base base{.offset = {material.texCoordOffset[0], material.texCoordOffset[1]}, .scale = {material.texCoordScale[0], material.texCoordScale[1]}};
            if (EffectMaterial(path)) base.color = static_cast<const RE::BSEffectShaderMaterial&>(material).baseColor;
            std::lock_guard lock(g_basesMutex);
            g_bases.insert_or_assign(path, base);
            return base;
        }

        // `tone`: the skin's, for an overlay without a tint.
        void Place(RE::BSShaderProperty& shader, const std::string& path, const Base& base, const PlacedOverlay& overlay, const RE::NiColorA* tone) {
            auto* material = shader.material;
            for (std::size_t i = 0; i < 2; ++i) {
                material->texCoordOffset[i] = {base.offset[i].x + overlay.offset[0], base.offset[i].y + overlay.offset[1]};
                material->texCoordScale[i] = {base.scale[i].x * overlay.scale[0], base.scale[i].y * overlay.scale[1]};
            }
            const auto& [red, green, blue, alpha] = overlay.tint;
            const RE::NiColorA tint{red, green, blue, alpha};
            if (EffectMaterial(path)) static_cast<RE::BSEffectShaderMaterial*>(material)->baseColor = Tinted(overlay) ? tint : base.color;
            else if (auto* color = TintColor(shader)) {
                if (Tinted(overlay)) *color = tint;
                else if (tone) *color = *tone;
            }
        }

        // A design can be on twice.
        std::string ShapeName(const std::vector<ShownOverlay>& overlays, std::size_t index) {
            const auto id = Lower(overlays[index].placed.id);
            const auto before = std::count_if(overlays.begin(), overlays.begin() + static_cast<std::ptrdiff_t>(index), [&](const auto& shown) { return Lower(shown.placed.id) == id; });
            return std::format("FusionHUD overlay {} {}", before, id);
        }

        RE::NiPointer<RE::BSGeometry> Copy(RE::BSGeometry& skin, const PlacedOverlay& overlay, const std::string& path, const std::string& name) {
            auto* object = skin.Clone();
            RE::NiPointer<RE::BSGeometry> copy(object ? object->IsGeometry() : nullptr);
            if (!copy) return copy;
            copy->flags.flags |= kNoDecals | kNoDismember;
            // The copy shares the skin's alpha property, which loading a material writes to.
            copy->properties[0].reset();
            const bool effect = EffectMaterial(path);
            RE::BSShaderProperty* shader;
            if (effect) shader = RE::BSEffectShaderProperty::Create();
            else shader = RE::BSLightingShaderProperty::Create();
            if (!shader) return {};
            copy->properties[1].reset(shader);
            shader->name = path.c_str();
            RE::BSShaderData::LoadAndApplyMaterialData(copy.get());  // gives it a material of its own
            shader->SetFlag(Flag::kDecal, true);
            shader->SetFlag(Flag::kDynamicDecal, true);

            // A material file the engine could not read leaves the shared default one, which must not be written to.
            auto* material = shader->material;
            if (!material || !material->uniqueCode) return {};
            copy->name = name.c_str();
            Place(*shader, path, ReadBase(path, *material), overlay, TintColor(*ShaderOf(skin)));
            return copy;
        }

        bool Exists(const std::string& path) { return static_cast<bool>(RE::BSResourceNiBinaryStream(("Materials\\" + path).c_str())); }
    }

    void DrawOverlays(RE::BipedAnim& biped, const std::vector<ShownOverlay>& overlays) {
        auto* root = biped.root;
        if (!root) return;
        // The engine mends its flattened list of a character's shapes in the update that follows; a detach marks it stale.
        const RE::BSFixedString name(kNode);
        for (auto i = static_cast<std::int32_t>(root->children.size()); i-- > 0;)
            if (const auto child = root->children[static_cast<std::uint16_t>(i)]; child && child->name == name) root->DetachChild(child.get());
        if (overlays.empty()) return;

        const auto* player = RE::PlayerCharacter::GetSingleton();
        const bool firstPerson = player && player->firstPersonBipedAnim.get() == &biped;
        std::vector<bool> effects;
        for (const auto& overlay : overlays) effects.push_back(!overlay.design->slots.empty() && EffectMaterial(overlay.design->slots.begin()->second));

        RE::NiPointer<RE::NiNode> node(new RE::NiNode(0));
        node->name = name;
        node->flags.flags |= kNoDecals;
        std::size_t shapes{};
        std::string failed;
        for (const auto i : AttachOrder(effects, firstPerson)) {
            std::vector<RE::BSGeometry*> covered;
            for (const auto& [slot, path] : overlays[i].design->slots) {
                const auto skin = SkinIn(biped, slot);
                if (skin.empty()) continue;
                if (!Exists(path)) {
                    failed += (failed.empty() ? "" : ", ") + path;
                    continue;
                }
                for (auto* shape : skin) {
                    if (std::ranges::contains(covered, shape)) continue;
                    covered.push_back(shape);
                    if (const auto copy = Copy(*shape, overlays[i].placed, path, ShapeName(overlays, i))) node->AttachChild(copy.get(), true), ++shapes;
                }
            }
        }
        if (shapes) root->AttachChild(node.get(), true);
        spdlog::info("looks menu: {} overlays on {:08X}{}: {} shapes; materials not found: {}", overlays.size(), biped.actorRef.get() ? biped.actorRef.get()->GetFormID() : 0,
                     firstPerson ? " (first person)" : "", shapes, failed.empty() ? "none" : failed);
    }

    void TuneOverlays(RE::BipedAnim& biped, const std::vector<ShownOverlay>& overlays) {
        constexpr std::int32_t kStale = 0x7FFFFFFF;  // BSShaderProperty::SetFlag's: the passes, which hold the old values, are made anew
        auto* object = biped.root ? biped.root->GetObjectByName(kNode) : nullptr;
        auto* node = object ? object->IsNode() : nullptr;
        if (!node) return;
        for (const auto& child : node->children) {
            auto* shape = child ? child->IsGeometry() : nullptr;
            auto* shader = shape ? ShaderOf(*shape) : nullptr;
            if (!shader || !shader->material) continue;
            const auto name = Lower(shape->name.c_str());
            std::size_t i = 0;
            while (i < overlays.size() && name != Lower(ShapeName(overlays, i))) ++i;
            if (i == overlays.size()) continue;
            const auto path = Lower(shader->name.c_str());
            std::optional<Base> base;
            {
                std::lock_guard lock(g_basesMutex);
                if (const auto at = g_bases.find(path); at != g_bases.end()) base = at->second;
            }
            if (!base) continue;
            Place(*shader, path, *base, overlays[i].placed, nullptr);
            shader->lastRenderPassState = kStale;
        }
    }

    void HideOverlays(RE::NiAVObject& root) {
        if (auto* node = root.GetObjectByName(kNode)) node->SetAppCulled(true);
    }
}
