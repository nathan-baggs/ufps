#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <span>
#include <string>

#include "animation/animation_controller.h"
#include "animation/skeleton_manager.h"
#include "core/clock.h"
#include "core/service_locator.h"
#include "graphics/mesh_manager.h"
#include "graphics/mesh_view.h"
#include "maths/aabb.h"
#include "maths/quaternion.h"
#include "maths/transform.h"

namespace ufps
{

namespace impl
{
constexpr auto calculate_aabb(ufps::MeshView mesh_view) -> ufps::AABB
{
    const auto vertices = ufps::service<ufps::MeshManager>().vertex_data(mesh_view);

    auto initial_aabb = ufps::AABB{
        .min = {std::numeric_limits<float>::max()},
        .max = {std::numeric_limits<float>::lowest()},
    };

    return std::ranges::fold_left(
        vertices,
        initial_aabb,
        [](const auto &a, const auto &b)
        {
            return ufps::AABB{
                .min =
                    {
                        std::min(a.min.x, b.position.x),
                        std::min(a.min.y, b.position.y),
                        std::min(a.min.z, b.position.z),
                    },
                .max =
                    {
                        std::max(a.max.x, b.position.x),
                        std::max(a.max.y, b.position.y),
                        std::max(a.max.z, b.position.z),
                    },
            };
        });
}
}

class RenderEntity
{
  public:
    constexpr RenderEntity(
        std::string group_name,
        MeshView mesh_view,
        std::uint64_t albedo_texture_bindless_handle,
        std::uint64_t normal_texture_bindless_handle,
        std::uint64_t specular_texture_bindless_handle,
        std::uint64_t ao_texture_bindless_handle,
        std::uint64_t glossiness_texture_bindless_handle,
        std::uint64_t emissive_texture_bindless_handle,
        SkeletonHandle skeleton_handle = {});

    constexpr auto group_name() const -> std::string_view;
    constexpr auto mesh_view() const -> MeshView;
    constexpr auto albedo_texture_bindless_handle() const -> std::uint64_t;
    constexpr auto normal_texture_bindless_handle() const -> std::uint64_t;
    constexpr auto specular_texture_bindless_handle() const -> std::uint64_t;
    constexpr auto ao_texture_bindless_handle() const -> std::uint64_t;
    constexpr auto glossiness_texture_bindless_handle() const -> std::uint64_t;
    constexpr auto emissive_texture_bindless_handle() const -> std::uint64_t;
    constexpr auto aabb() const -> const AABB &;
    constexpr auto skeleton_handle() const -> SkeletonHandle;
    constexpr auto play_animation(std::string_view animation_name) -> void //
        post(animation_controller_);

    constexpr auto update(Duration delta) -> void;
    constexpr auto bone_data() const -> std::span<const Transform>;
    constexpr auto parent_bone_transforms() const -> std::span<const Transform>;

  private:
    std::string group_name_;
    MeshView mesh_view_;
    std::uint64_t albedo_texture_bindless_handle_;
    std::uint64_t normal_texture_bindless_handle_;
    std::uint64_t specular_texture_bindless_handle_;
    std::uint64_t ao_texture_bindless_handle_;
    std::uint64_t glossiness_texture_bindless_handle_;
    std::uint64_t emissive_texture_bindless_handle_;
    AABB aabb_;
    SkeletonHandle skeleton_handle_;
    std::optional<AnimationController> animation_controller_;
};

constexpr RenderEntity::RenderEntity(
    std::string group_name,
    MeshView mesh_view,
    std::uint64_t albedo_texture_bindless_handle,
    std::uint64_t normal_texture_bindless_handle,
    std::uint64_t specular_texture_bindless_handle,
    std::uint64_t ao_texture_bindless_handle,
    std::uint64_t glossiness_texture_bindless_handle,
    std::uint64_t emissive_texture_bindless_handle,
    SkeletonHandle skeleton_handle)
    : group_name_{std::move(group_name)}
    , mesh_view_{mesh_view}
    , albedo_texture_bindless_handle_{albedo_texture_bindless_handle}
    , normal_texture_bindless_handle_{normal_texture_bindless_handle}
    , specular_texture_bindless_handle_{specular_texture_bindless_handle}
    , ao_texture_bindless_handle_{ao_texture_bindless_handle}
    , glossiness_texture_bindless_handle_{glossiness_texture_bindless_handle}
    , emissive_texture_bindless_handle_{emissive_texture_bindless_handle}
    , aabb_{impl::calculate_aabb(mesh_view_)}
    , skeleton_handle_{skeleton_handle}
    , animation_controller_{}
{
}

constexpr auto RenderEntity::group_name() const -> std::string_view
{
    return group_name_;
}

constexpr auto RenderEntity::mesh_view() const -> MeshView
{
    return mesh_view_;
}

constexpr auto RenderEntity::albedo_texture_bindless_handle() const -> std::uint64_t
{
    return albedo_texture_bindless_handle_;
}

constexpr auto RenderEntity::normal_texture_bindless_handle() const -> std::uint64_t
{
    return normal_texture_bindless_handle_;
}

constexpr auto RenderEntity::specular_texture_bindless_handle() const -> std::uint64_t
{
    return specular_texture_bindless_handle_;
}

constexpr auto RenderEntity::ao_texture_bindless_handle() const -> std::uint64_t
{
    return ao_texture_bindless_handle_;
}

constexpr auto RenderEntity::glossiness_texture_bindless_handle() const -> std::uint64_t
{
    return glossiness_texture_bindless_handle_;
}

constexpr auto RenderEntity::emissive_texture_bindless_handle() const -> std::uint64_t
{
    return emissive_texture_bindless_handle_;
}

constexpr auto RenderEntity::aabb() const -> const AABB &
{
    return aabb_;
}

constexpr auto RenderEntity::skeleton_handle() const -> SkeletonHandle
{
    return skeleton_handle_;
}

constexpr auto RenderEntity::play_animation(std::string_view animation_name) -> void
{
    const auto &[sm] = services<SkeletonManager>();

    const auto skeleton = sm[skeleton_handle_];
    contract_assert(skeleton);

    animation_controller_ = std::make_optional<AnimationController>(
        std::addressof(*skeleton), std::addressof(skeleton->animation(animation_name)));
}

constexpr auto RenderEntity::update(Duration delta) -> void
{
    if (animation_controller_)
    {
        animation_controller_->update(delta);
    }
}

constexpr auto RenderEntity::bone_data() const -> std::span<const Transform>
{
    return animation_controller_ ? animation_controller_->bone_data() : std::span<const Transform>{};
}

constexpr auto RenderEntity::parent_bone_transforms() const -> std::span<const Transform>
{
    return animation_controller_ ? animation_controller_->parent_transforms() : std::span<const Transform>{};
}

}
