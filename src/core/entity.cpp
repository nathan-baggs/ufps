#include "core/entity.h"

#include <ranges>

#include "animation/animation_controller.h"
#include "animation/skeleton_manager.h"
#include "core/camera_manager.h"
#include "core/entity_manager.h"
#include "core/light_manager.h"
#include "core/render_entity_manager.h"
#include "core/service_locator.h"
#include "maths/matrix4.h"
#include "maths/transform.h"
#include "maths/utils.h"
#include "physics/physics_layers.h"
#include "physics/physics_system.h"

namespace ufps
{

Entity::Entity(
    std::string name,
    EntityType type,
    std::span<const RenderEntityHandle> render_entities,
    Transform transform)
    : name_{std::move(name)}
    , type_{type}
    , render_entities_{std::ranges::cbegin(render_entities), std::ranges::cend(render_entities)}
    , rigid_bodies_{}
    , ray_intersect_rigid_bodies_{}
    , light_{}
    , local_transform_{std::move(transform)}
    , parent_transform_{{}, {1.0f}, {}}
    , transform_{parent_transform_ * local_transform_}
    , aabb_{create_aabb(render_entities_)}
    , emissive_strength_{1.0f}
    , children_{}
    , camera_{}
    , animation_data_{}
    , is_ragdoll_{false}
{
    animation_data_.insert_range(
        render_entities_ | std::views::transform([](const auto e) { return std::make_pair(e, AnimationData{}); }));
}

auto Entity::name() const -> std::string_view
{
    return name_;
}

auto Entity::type() const -> EntityType
{
    return type_;
}

auto Entity::set_name(std::string name) -> void
{
    name_ = std::move(name);
}

auto Entity::render_entities() const -> std::span<const RenderEntityHandle>
{
    return render_entities_;
}

auto Entity::add_render_entities(std::span<const RenderEntityHandle> render_entities) -> void
{
    animation_data_.insert_range(
        render_entities | std::views::transform([](const auto e) { return std::make_pair(e, AnimationData{}); }));

    render_entities_.append_range(render_entities);
    aabb_ = create_aabb(render_entities_);
}

auto Entity::remove(RenderEntityHandle handle) -> void
{
    std::erase(render_entities_, handle);
}

auto Entity::transform() const -> const Transform &
{
    return transform_;
}

auto Entity::local_transform() const -> const Transform &
{
    return local_transform_;
}

auto Entity::parent_transform() const -> const Transform &
{
    return parent_transform_;
}

auto Entity::aabb() const -> const AABB &
{
    return aabb_;
}

auto Entity::emissive_strength() const -> float
{
    return emissive_strength_;
}

auto Entity::set_emissive_strength(float strength) -> void
{
    emissive_strength_ = strength;
}

auto Entity::add_rigid_body(RigidBodyHandle handle) -> void
{
    rigid_bodies_.push_back(handle);
    service<PhysicsSystem>()[handle]->set_parent_transform(transform_);
}

auto Entity::set_ray_intersect_rigid_bodies(std::vector<RigidBodyHandle> handles) -> void
{
    ray_intersect_rigid_bodies_ = std::move(handles);
}

auto Entity::add_hit_box(
    RenderEntityHandle render_entity_handle,
    std::string_view bone,
    RigidBodyHandle rigid_body_handle) -> void
{
    auto animation_data = animation_data_.find(render_entity_handle);
    contract_assert(animation_data != std::ranges::cend(animation_data_));

    const auto &[rem, sm] = services<RenderEntityManager, SkeletonManager>();

    const auto render_entity = rem[render_entity_handle];
    contract_assert(render_entity);

    const auto skeleton = sm[render_entity->skeleton_handle()];
    contract_assert(skeleton);

    auto &hit_boxes = animation_data->second.hit_boxes;

    const auto node_index = skeleton->node_index(bone);
    contract_assert(node_index);

    if (std::ranges::size(hit_boxes) <= *node_index)
    {
        hit_boxes.resize(*node_index + 1zu);
    }

    hit_boxes[*node_index] = rigid_body_handle;
}

auto Entity::rigid_bodies() -> std::span<RigidBodyHandle>
{
    return rigid_bodies_;
}

auto Entity::ray_intersect_rigid_bodies() -> std::span<RigidBodyHandle>
{
    return ray_intersect_rigid_bodies_;
}

auto Entity::light() const -> LightHandle
{
    return light_;
}

auto Entity::set_light(LightHandle handle) -> void
{
    light_ = handle;
}

auto Entity::set_parent_transform(const Transform &transform) -> void
{
    update_transforms(local_transform_, transform);
}

auto Entity::children() -> std::span<const EntityHandle>
{
    return children_;
}

auto Entity::description() const -> Entity::Description
{
    const auto &[em, rem, ps, cm, lm] =
        services<EntityManager, RenderEntityManager, PhysicsSystem, CameraManager, LightManager>();

    auto render_entities = render_entities_ | std::views::filter([&](auto e) { return !!rem[e]; }) |
                           std::views::transform([&](auto e) { return std::string{rem[e]->group_name()}; }) |
                           std::ranges::to<std::vector>();
    std::ranges::sort(render_entities);
    const auto [first, last] = std::ranges::unique(render_entities);
    render_entities.erase(first, last);

    const auto camera = cm[camera_];
    const auto light = lm[light_];

    return {
        .name = name_,
        .type = type_,
        .emissive_strength = emissive_strength_,
        .transform = local_transform_,
        .aabb = aabb_,
        .rigid_bodies = rigid_bodies_ | std::views::transform([&](auto e) { return ps[e]; }) |
                        std::views::filter([](const auto &e) { return !!e; }) |
                        std::views::transform([](const auto &e) { return e->description(); }) |
                        std::ranges::to<std::vector>(),
        .render_entities = std::move(render_entities),
        .children = children_ | std::views::transform([&](auto e) { return em[e]; }) |
                    std::views::filter([](const auto &e) { return !!e; }) |
                    std::views::transform([](const auto &e) { return std::string{e->name()}; }) |
                    std::ranges::to<std::vector>(),
        .camera = camera.transform([](const auto &e) { return e.description(); }),
        .light = light.transform([](const auto &e) { return e; }),
        .can_intersect_ray = !std::ranges::empty(ray_intersect_rigid_bodies_),
    };
}

auto Entity::set_transform(const Transform &transform) -> void
{
    if (is_ragdoll_)
    {
        return;
    }

    auto &&[em, ps] = services<EntityManager, PhysicsSystem>();

    update_transforms(transform, parent_transform_);

    for (auto &handle : children_)
    {
        const auto child = em[handle];
        child->set_parent_transform(transform_);
    }

    rigid_bodies_ =
        rigid_bodies_ | std::views::filter([&](auto e) { return !!ps[e]; }) | std::ranges::to<std::vector>();

    for (const auto handle : rigid_bodies_)
    {
        ps[handle]->set_parent_transform(transform_);
    }
}

auto Entity::update_transforms(const Transform &local, const Transform &parent) -> void
{
    transform_ = parent * local;
    local_transform_ = local;
    parent_transform_ = parent;

    auto &&[em, ps, cm, lm] = services<EntityManager, PhysicsSystem, CameraManager, LightManager>();

    for (auto handle : children_)
    {
        const auto child = em[handle];
        child->set_parent_transform(transform_);
    }

    auto hit_boxes = std::views::values(animation_data_) | std::views::transform([](auto &e) { return e.hit_boxes; });

    for (auto rb_handle : std::views::concat(rigid_bodies_, ray_intersect_rigid_bodies_, std::views::join(hit_boxes)))
    {
        if (const auto &rb = ps[rb_handle]; rb)
        {
            rb->set_parent_transform(transform_);
        }
    }

    if (camera_)
    {
        const auto camera = cm[camera_];
        contract_assert(camera);

        camera->set_parent_transform(transform_);
    }

    if (light_)
    {
        const auto light = lm[light_];
        contract_assert(light);

        light->position = transform_.position;
    }
}

auto Entity::add_child(EntityHandle child) -> void
{
    auto &em = service<EntityManager>();

    const auto entity = em[child];
    contract_assert(entity);

    entity->set_parent_transform(transform_);

    children_.push_back(child);
}

auto Entity::camera() const -> CameraHandle
{
    return camera_;
}

auto Entity::set_camera(CameraHandle handle) -> void
{
    camera_ = handle;
}

auto Entity::play_animation(std::string_view animation_name, AnimationController::PlayMode play_mode) -> void
{
    contract_assert(!is_ragdoll_);

    log::debug("play_animation: {}", animation_name);
    const auto &[rem, sm] = services<RenderEntityManager, SkeletonManager>();

    for (auto handle : render_entities_)
    {
        log::debug("setting animation for child");
        const auto render_entity = rem[handle];
        contract_assert(render_entity);

        const auto skeleton = sm[render_entity->skeleton_handle()];
        contract_assert(skeleton);

        auto animation_data = animation_data_.find(handle);
        contract_assert(animation_data != std::ranges::cend(animation_data_));

        auto &[controller, hit_boxes, ragdoll_rigid_bodies] = animation_data->second;
        controller = {std::addressof(*skeleton), std::addressof(skeleton->animation(animation_name)), play_mode};
        hit_boxes.resize(std::ranges::size(controller->bone_data()));
        ragdoll_rigid_bodies.clear();
    }
}

auto Entity::update(Duration delta) -> void
{
    const auto &[ps, rem, sm, em] = services<PhysicsSystem, RenderEntityManager, SkeletonManager, EntityManager>();

    for (auto &[render_entity_handle, animation_data] : animation_data_)
    {
        auto &[controller, hit_boxes, ragdoll_rigid_bodies] = animation_data;

        if (!controller)
        {
            continue;
        }

        const auto render_entity = rem[render_entity_handle];
        if (!render_entity)
        {
            continue;
        }

        const auto skeleton = sm[render_entity->skeleton_handle()];
        if (!skeleton)
        {
            continue;
        }

        if (!std::ranges::empty(hit_boxes))
        {
            const auto nodes = skeleton->nodes();
            const auto parent_transforms = controller->parent_transforms();

            for (const auto &[index, rb_handle] : std::views::enumerate(hit_boxes))
            {
                if (static_cast<std::size_t>(index) >= std::ranges::size(parent_transforms) &&
                    static_cast<std::size_t>(index) >= std::ranges::size(nodes))
                {
                    break;
                }

                if (const auto rb = ps[rb_handle]; rb)
                {
                    const auto parent = *nodes[index].parent;

                    rb->set_local_transform(bone_hitbox(
                        parent_transforms[parent].position,
                        parent_transforms[index].position,
                        rb->local_transform().rotation));
                }
            }
        }
        else if (!std::ranges::empty(ragdoll_rigid_bodies))
        {
            for (const auto &[index, handle] : std::views::enumerate(ragdoll_rigid_bodies))
            {
                if (const auto rb = ps[handle]; rb)
                {
                    controller->set_transform(index, rb->transform());
                }
            }
        }

        controller->update(delta);

        for (const auto &[render_entity_handle, attachment_data] : bone_attachments_)
        {
            for (const auto &[bone_index, entity_handle] : attachment_data)
            {
                const auto entity = em[entity_handle];
                contract_assert(entity);

                const auto animation_data = animation_data_.find(render_entity_handle);
                contract_assert(animation_data != std::ranges::cend(animation_data_));

                entity->set_parent_transform(
                    transform_ * animation_data->second.controller->parent_transforms()[bone_index]);
            }
        }
    }
}

auto Entity::bone_data(RenderEntityHandle handle) const -> std::span<const Transform>
{
    auto animation_data = animation_data_.find(handle);
    contract_assert(animation_data != std::ranges::cend(animation_data_));

    return animation_data != std::ranges::cend(animation_data_) && animation_data->second.controller
               ? animation_data->second.controller->bone_data()
               : std::span<const Transform>{};
}

auto Entity::parent_bone_transforms(RenderEntityHandle handle) const -> std::span<const Transform>
{
    auto animation_data = animation_data_.find(handle);
    contract_assert(animation_data != std::ranges::cend(animation_data_));

    return animation_data != std::ranges::cend(animation_data_) && animation_data->second.controller
               ? animation_data->second.controller->parent_transforms()
               : std::span<const Transform>{};
}

auto Entity::enable_ragdoll() -> void
{
    if (is_ragdoll_)
    {
        return;
    }

    is_ragdoll_ = true;

    auto &&[ps, sm, rem] = services<PhysicsSystem, SkeletonManager, RenderEntityManager>();

    for (auto &[render_entity_handle, animation_data] : animation_data_)
    {
        auto &[controller, hit_boxes, ragdoll_rigid_bodies] = animation_data;
        contract_assert(controller);
        controller->enable_manual(transform_);

        for (const auto rb_handle : hit_boxes)
        {
            if (const auto rb = ps[rb_handle]; rb)
            {
                rb->set_state(ObjectLayer::PROP, MotionType::DYNAMIC);
            }
        }

        ragdoll_rigid_bodies = std::exchange(hit_boxes, std::vector<RigidBodyHandle>{});

        const auto render_entity = rem[render_entity_handle];
        contract_assert(render_entity);

        const auto skeleton = sm[render_entity->skeleton_handle()];
        contract_assert(skeleton);

        for (const auto &[index, rb_handle] : std::views::enumerate(ragdoll_rigid_bodies))
        {
            if (rb_handle)
            {
                auto i = index;
                auto parent_rb = RigidBodyHandle{};

                while (i != 0zu)
                {
                    const auto &node = skeleton->node(i);
                    if (const auto parent_index = node.parent; parent_index)
                    {
                        if (ragdoll_rigid_bodies[*parent_index])
                        {
                            parent_rb = ragdoll_rigid_bodies[*parent_index];
                            break;
                        }

                        i = *parent_index;
                    }
                    else
                    {
                        break;
                    }
                }

                if (parent_rb)
                {
                    ps.create_constraint(parent_rb, rb_handle);
                }
            }
        }
    }
}

auto Entity::attach_to_bone(
    RenderEntityHandle render_entity_handle,
    std::string_view bone_name,
    EntityHandle entity_handle) -> void
{
    const auto &[rem, sm, em] = services<RenderEntityManager, SkeletonManager, EntityManager>();

    const auto render_entity = rem[render_entity_handle];
    contract_assert(render_entity);

    const auto skeleton = sm[render_entity->skeleton_handle()];
    contract_assert(skeleton);

    const auto node_index = skeleton->node_index(bone_name);
    contract_assert(node_index);

    const auto entity = em[entity_handle];
    contract_assert(entity);

    const auto animation_data = animation_data_.find(render_entity_handle);
    contract_assert(animation_data != std::ranges::cend(animation_data_));

    entity->set_parent_transform(transform_ * animation_data->second.controller->parent_transforms()[*node_index]);

    bone_attachments_[render_entity_handle].emplace_back(*node_index, entity_handle);
}
}
