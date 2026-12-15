#pragma once

#include "core/actor.h"
#include "core/camera.h"
#include "core/camera_manager.h"
#include "core/clock.h"
#include "core/entity_manager.h"
#include "core/gun.h"
#include "core/scene.h"
#include "events/input_map.h"
#include "events/key.h"
#include "maths/spring.h"
#include "physics/rigid_body.h"
#include "physics/virtual_character_controller.h"

namespace ufps
{
class PlayerActor : public Actor
{
  public:
    PlayerActor(
        EntityHandle entity,
        EntityHandle gun_entity,
        Gun gun,
        const InputMap &input_map,
        VirtualCharacterControllerHandle character_controller_handle,
        Scene &scene);
    ~PlayerActor() override = default;

    auto gun() const -> const Gun &;

    auto set_gun(Gun gun) -> void;

    auto update(Duration delta) -> void override;

    auto yield_bullets_fired() -> std::vector<Ray>;

    auto jump_strength() const -> float;

    auto set_jump_strength(float jump_strength) -> void;

  private:
    EntityHandle gun_handle_;
    Gun gun_;
    const InputMap &input_map_;
    VirtualCharacterControllerHandle character_controller_handle_;
    Scene &scene_;
    Duration walk_sound_timer_;
    float yaw_;
    float pitch_;
    std::vector<Ray> bullets_fired_;
    RigidBodyHandle held_item_;
    bool prev_right_click_;
};
}
