#include "game/enemy_manager.h"

#include <chrono>
#include <ranges>

#include "animation/skeleton_manager.h"
#include "core/camera_manager.h"
#include "core/clock.h"
#include "core/entity_manager.h"
#include "core/render_entity_manager.h"
#include "core/scene.h"
#include "core/service_locator.h"
#include "game/enemy.h"
#include "graphics/debug_layer.h"
#include "graphics/window.h"
#include "maths/transform.h"
#include "maths/utils.h"
#include "maths/vector3.h"
#include "physics/physics_layers.h"
#include "physics/physics_system.h"
#include "physics/rigid_body.h"

using namespace std::literals;

namespace ufps
{

auto EnemyManager::spawn(
    const Transform &transform,
    float health,
    PlayerActor *player,
    Scene &scene,
    const Window &window) -> EnemyHandle
{
    const auto &[ps, cm, em, rem, sm] =
        services<PhysicsSystem, CameraManager, EntityManager, RenderEntityManager, SkeletonManager>();

    const auto enemy_camera_handle = cm.insert(
        {{},
         std::numbers::pi_v<float> / 4.0f,
         static_cast<float>(window.window_width()),
         static_cast<float>(window.window_height()),
         0.1f,
         100.0f});
    const auto enemy_entity = em.insert({"enemy", EntityType::DYNAMIC, rem["Mesh.001"], transform});
    auto enemy = em[enemy_entity];
    contract_assert(enemy);

    enemy->set_camera(enemy_camera_handle);
    enemy->play_animation("Armature|Running", AnimationController::PlayMode::LOOP);
    enemy->update(0ms);

    for (const auto render_entity_handle : enemy->render_entities())
    {
        const auto render_entity = rem[render_entity_handle];
        contract_assert(render_entity);

        const auto skeleton_handle = render_entity->skeleton_handle();
        const auto skeleton = sm[skeleton_handle];
        contract_assert(skeleton);

        const auto nodes = skeleton->nodes();
        const auto parent_transforms = enemy->parent_bone_transforms(render_entity_handle);
        const auto &model = enemy->transform();

        auto hit_boxes = std::vector<RigidBodyHandle>{};
        auto bind_poses = std::vector<Transform>(std::ranges::size(nodes));
        bind_poses.front() = nodes.front().bind_local;

        for (const auto &[index, node] : std::views::enumerate(nodes) | std::views::drop(1zu))
        {
            const auto parent_index = *node.parent;
            const auto &parent = parent_transforms[parent_index];
            bind_poses[index] = parent * node.bind_local;

            const auto length =
                Vector3::distance(parent_transforms[parent_index].position, parent_transforms[index].position);
            const auto half = Vector3{0.5f * std::max(length, 0.01f), 0.05f, 0.05f};
            const auto local = bone_hitbox(parent_transforms[parent_index].position, parent_transforms[index].position);

            const auto rb_handle = ps.create_box(
                {.min = -half, .max = half},
                (model * local).position,
                BroadPhaseLayer::STATIC,
                ObjectLayer::ENEMIES,
                MotionType::STATIC,
                enemy_entity);

            auto rb = ps[rb_handle];
            contract_assert(rb);

            rb->set_parent_transform(model);
            rb->set_local_transform(local);
            hit_boxes.push_back(rb_handle);
        }

        enemy->set_hit_boxes(render_entity_handle, std::move(hit_boxes));
    }

    scene.add(enemy_entity);

    log::debug("emplacing new enemy");
    return enemies_.emplace(enemy_entity, health, ps.create_virtual_character_controller(), player);
}

auto EnemyManager::despawn(EnemyHandle handle, Scene &scene) -> void
{
    log::debug("DESPAWN!!!");

    const auto enemy = enemies_[handle];
    contract_assert(enemy);

    const auto entity_handle = enemy->entity();
    scene.remove(entity_handle);

    auto &ps = service<PhysicsSystem>();
    ps.remove(enemy->character_controller());

    enemies_.remove(handle);
}

auto EnemyManager::yield_dead_enemies() -> std::vector<EnemyHandle>
{
    auto tmp = std::vector<EnemyHandle>{};
    std::ranges::swap(tmp, dead_enemies_);

    return tmp;
}

auto EnemyManager::update(Duration delta) -> void
{
    const auto &[em, sm, rem, dl] = services<EntityManager, SkeletonManager, RenderEntityManager, DebugLayer>();

    for (const auto enemy_handle : enemies_.handles())
    {
        if (const auto enemy = enemies_[enemy_handle]; enemy)
        {
            if (enemy->health() <= 0.0f && !enemy->is_dead())
            {
                dead_enemies_.push_back(enemy_handle);
            }

            enemy->update(delta);

            if (const auto entity = em[enemy->entity()]; entity)
            {
                const auto &model = entity->transform();

                for (const auto &render_entity_handle : entity->render_entities())
                {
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

                    const auto nodes = skeleton->nodes();
                    auto parent_transforms = entity->parent_bone_transforms(render_entity_handle);

                    for (const auto &[index, node] : std::views::enumerate(nodes) | std::views::drop(1zu))
                    {
                        const auto &parent = parent_transforms[*node.parent];

                        const auto end = Transform{model * parent}.position;
                        const auto start = Transform{model * parent_transforms[index]}.position;
                        const auto bone_cone = Cone{.origin = end, .extent = start - end, .theta = 0.2f};

                        dl.push_cone(bone_cone, colours::grey, false, DebugLayerType::DEFAULT);
                    }
                }
            }
        }
    }
}

auto EnemyManager::operator[](EnemyHandle handle) -> std::optional<Enemy &>
{
    return enemies_[handle];
}

auto EnemyManager::operator[](EntityHandle handle) -> std::optional<Enemy &>
{
    auto enemy = std::ranges::find_if(enemies_.data(), [handle](auto &e) { return e.entity() == handle; });
    return enemy == std::ranges::cend(enemies_.data()) ? std::nullopt : std::optional<Enemy &>(*enemy);
}
}
