#pragma once

#include <algorithm>
#include <ranges>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "animation/animation.h"
#include "animation/animation_controller.h"
#include "core/camera_manager.h"
#include "core/clock.h"
#include "core/light_manager.h"
#include "core/render_entity.h"
#include "core/render_entity_manager.h"
#include "core/service_locator.h"
#include "core/utils.h"
#include "maths/aabb.h"
#include "maths/transform.h"
#include "physics/rigid_body.h"

namespace ufps
{

class Entity;
using EntityHandle = SparseSet<Entity>::handle_type;

enum class EntityType
{
    STATIC,
    DYNAMIC,
};

class Entity
{
  public:
    struct Description
    {
        std::string name;
        EntityType type;
        float emissive_strength;
        Transform transform;
        AABB aabb;
        std::vector<RigidBody::Description> rigid_bodies;
        std::vector<std::string> render_entities;
        std::vector<std::string> children;
        std::optional<Camera::Description> camera;
        std::optional<PointLight> light;
        bool can_intersect_ray;
    };

    Entity(std::string name, EntityType type, std::span<const RenderEntityHandle> render_entities, Transform transform);

    auto name() const -> std::string_view;

    auto type() const -> EntityType;

    auto set_name(std::string name) -> void;

    auto render_entities() const -> std::span<const RenderEntityHandle>;

    auto add_render_entities(std::span<const RenderEntityHandle> render_entities) -> void;

    auto remove(RenderEntityHandle handle) -> void //
        pre(std::ranges::contains(render_entities_, handle));

    auto transform() const -> const Transform &;

    auto local_transform() const -> const Transform &;

    auto parent_transform() const -> const Transform &;

    auto set_transform(const Transform &transform) -> void;

    auto aabb() const -> const AABB &;

    auto description() const -> Description;

    auto emissive_strength() const -> float;

    auto set_emissive_strength(float strength) -> void;

    auto add_rigid_body(RigidBodyHandle handle) -> void;

    auto set_ray_intersect_rigid_bodies(std::vector<RigidBodyHandle> handles) -> void;

    auto set_hit_boxes(RenderEntityHandle handle, std::vector<RigidBodyHandle> handles) -> void;

    auto add_hit_box(RenderEntityHandle render_entity_handle, std::string_view bone, RigidBodyHandle rigid_body_handle)
        -> void;

    auto rigid_bodies() -> std::span<RigidBodyHandle>;

    auto ray_intersect_rigid_bodies() -> std::span<RigidBodyHandle>;

    auto light() const -> LightHandle;

    auto set_light(LightHandle handle) -> void;

    auto add_child(EntityHandle child) -> void;

    auto children() -> std::span<const EntityHandle>;

    auto camera() const -> CameraHandle;

    auto set_camera(CameraHandle handle) -> void;

    auto play_animation(std::string_view animation_name, AnimationController::PlayMode play_mode) -> void;

    auto update(Duration delta) -> void;

    auto bone_data(RenderEntityHandle handle) const -> std::span<const Transform>;

    auto parent_bone_transforms(RenderEntityHandle handle) const -> std::span<const Transform>;

    auto enable_ragdoll() -> void;

    auto attach_to_bone(RenderEntityHandle render_entity_handle, std::string_view bone_name, EntityHandle entity_handle)
        -> void;

  private:
    struct AnimationData
    {
        std::optional<AnimationController> controller;
        std::vector<RigidBodyHandle> hit_boxes;
        std::vector<RigidBodyHandle> ragdoll_rigid_bodies;
    };

    struct BoneAttachmentData
    {
        std::size_t bone_index;
        EntityHandle entity_handle;
    };

    auto update_transforms(const Transform &local, const Transform &parent) -> void;

    auto set_parent_transform(const Transform &transform) -> void;

    std::string name_;
    EntityType type_;
    std::vector<RenderEntityHandle> render_entities_;
    std::vector<RigidBodyHandle> rigid_bodies_;
    std::vector<RigidBodyHandle> ray_intersect_rigid_bodies_;
    LightHandle light_;
    Transform local_transform_;
    Transform parent_transform_;
    Transform transform_;
    AABB aabb_;
    float emissive_strength_;
    std::vector<EntityHandle> children_;
    CameraHandle camera_;
    std::unordered_map<RenderEntityHandle, AnimationData, SparseSet<RenderEntity>::HandleHash> animation_data_;
    bool is_ragdoll_;
    std::unordered_map<RenderEntityHandle, std::vector<BoneAttachmentData>, SparseSet<RenderEntity>::HandleHash>
        bone_attachments_;
};

}
