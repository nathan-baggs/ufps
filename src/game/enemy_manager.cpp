#include "game/enemy_manager.h"

#include <ranges>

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
#include "physics/physics_system.h"

namespace ufps
{

auto EnemyManager::spawn(
    const Transform &transform,
    float health,
    PlayerActor *player,
    Scene &scene,
    const Window &window) -> EnemyHandle
{
    const auto &[ps, cm, em, rem] = services<PhysicsSystem, CameraManager, EntityManager, RenderEntityManager>();

    const auto enemy_camera_handle = cm.insert(
        {{},
         std::numbers::pi_v<float> / 4.0f,
         static_cast<float>(window.window_width()),
         static_cast<float>(window.window_height()),
         0.1f,
         100.0f});
    const auto enemy_entity = em.insert({"enemy", EntityType::DYNAMIC, rem["Mesh.001"], transform});
    em[enemy_entity]->set_camera(enemy_camera_handle);
    em[enemy_entity]->play_animation("Armature|Running");
    em[enemy_entity]->set_ray_intersect_rigid_bodies(
        ps.create_meshes(BroadPhaseLayer::STATIC, ObjectLayer::ENEMIES, enemy_entity));
    scene.add(enemy_entity);

    return enemies_.emplace(enemy_entity, health, ps.create_virtual_character_controller(), player);
}

auto EnemyManager::despawn(EnemyHandle handle, Scene &scene) -> void
{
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
            enemy->update(delta);

            if (const auto entity = em[enemy->entity()]; entity)
            {
                const auto model = Matrix4{entity->transform()};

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
                    auto parent_transforms = std::vector<Matrix4>(std::ranges::size(nodes));
                    parent_transforms.front() = nodes[0zu].bind_local;

                    const auto *current_animation = render_entity->current_animation();

                    for (const auto &[index, node] : std::views::enumerate(nodes) | std::views::drop(1zu))
                    {
                        auto animation_transform = node.bind_local;

                        if (current_animation)
                        {
                            const auto keyframes = current_animation->keyframes(node.name);
                            if (!std::ranges::empty(keyframes))
                            {
                                animation_transform = keyframes[render_entity->current_keyframe()].transform;
                            }
                        }

                        const auto &parent = parent_transforms[*node.parent];
                        parent_transforms[index] = parent * animation_transform;

                        const auto end = Transform{model * parent}.position;
                        const auto start = Transform{model * parent_transforms[index]}.position;
                        const auto bone_cone = Cone{.origin = end, .extent = start - end, .theta = 0.2f};

                        dl.push_cone(bone_cone, colours::grey, false, DebugLayerType::DEFAULT);
                    }
                }
            }

            if (enemy->health() <= 0.0f)
            {
                dead_enemies_.push_back(enemy_handle);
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
