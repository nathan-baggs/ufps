#include "core/gun.h"

#include <chrono>

#include "core/camera.h"
#include "core/camera_manager.h"
#include "core/clock.h"
#include "core/entity.h"
#include "core/scene.h"
#include "core/service_locator.h"
#include "events/input_map.h"
#include "maths/random.h"
#include "maths/spring.h"
#include "maths/vector3.h"

using namespace std::literals;

namespace
{

constexpr auto duration_to_angular_frequency(ufps::Duration duration) -> float
{
    constexpr static auto settling_constant = 5.8339f;
    return settling_constant / std::chrono::duration_cast<std::chrono::duration<float>>(duration).count();
}

}

namespace ufps
{

Gun::Gun(Description description)
    : rest_transform_{}
    , rest_transform_set_{false}
    , description_{description}
    , recoil_target_{}
    , shoot_timer_{}
    , fire_rate_{description.fire_rate}
    , recoil_spring_{0.0f, 0.0f, 0.0f, 2.0f * std::numbers::pi_v<float>}
    , yaw_spring_{0.0f, 0.0f, 0.0f, duration_to_angular_frequency(description.yaw_settle_time)}
    , pitch_spring_{0.0f, 0.0f, 0.0f, duration_to_angular_frequency(description.pitch_settle_time)}
    , kick_spring_{0.0f, 0.0f, 0.0f, duration_to_angular_frequency(description.kick_settle_time), 0.5f}
    , bob_reset_{0.0f, 0.0f, 0.0f, duration_to_angular_frequency(description.bob_settle_time), 0.1f}
    , bob_elapsed_time_{}
    , min_cone_theta_{0.001f}
    , max_bullet_distance_{30.0f}
    , fire_cone_{.origin = {}, .extent = {}, .theta = min_cone_theta_}
    , max_fire_cone_{.origin = {}, .extent = {}, .theta = min_cone_theta_ * 15.0f}
{
}

auto Gun::update_movement(Duration delta, Entity &entity, const InputMap &input_map) -> UpdateResult
{
    if (!rest_transform_set_)
    {
        rest_transform_ = entity.local_transform();
        rest_transform_set_ = true;
    }

    auto result = UpdateResult{};

    auto bob = float{};
    bob_elapsed_time_ += std::chrono::duration_cast<std::chrono::duration<float>>(delta).count();

    if (input_map.is_any_set<Key::W, Key::A, Key::S, Key::D>())
    {
        bob = std::sin(bob_elapsed_time_ * description_.bob_frequency) * description_.bob_amplitude;
        bob_reset_.set_position(bob);
    }
    else
    {
        bob_elapsed_time_ = {};
        bob = bob_reset_.update(delta);
    }

    recoil_spring_.set_equilibrium_position(recoil_target_);

    result.final_recoil = recoil_spring_.update(delta);
    result.final_mouse_y_delta = input_map.delta_y;

    if (result.final_mouse_y_delta > 0.0f && result.final_recoil > 0.0f)
    {
        const auto compensation = std::min(result.final_mouse_y_delta, result.final_recoil);
        recoil_spring_.add_impulse(-compensation);
        recoil_target_ = std::max(0.0f, recoil_target_ - compensation);
        recoil_spring_.set_equilibrium_position(recoil_target_);

        result.final_mouse_y_delta -= compensation;
    }

    yaw_spring_.add_impulse(input_map.delta_x * description_.yaw_gain);
    const auto yaw_offset = yaw_spring_.update(delta);

    pitch_spring_.add_impulse(input_map.delta_y * description_.pitch_gain);
    const auto pitch_offset = pitch_spring_.update(delta);

    const auto kick_recoil = -kick_spring_.update(delta);

    auto gun_transform =
        Transform{
            {0.0f, bob, description_.kick_distance * kick_recoil},
            {1.0f},
            Quaternion(yaw_offset, -pitch_offset, 0.0f)} *
        rest_transform_;
    entity.set_transform(gun_transform);

    return result;
}

auto Gun::update_bullets(Duration delta, const InputMap &input_map, const Camera &camera) -> std::vector<Ray>
{
    auto bullets_fired = std::vector<Ray>{};

    shoot_timer_ += delta;

    if (input_map.left_mouse_down)
    {
        if (shoot_timer_ >= fire_rate_)
        {
            kick_spring_.add_impulse(1.0f);

            shoot_timer_ = {};
            recoil_target_ += description_.shot_recoil;

            const auto bullet_direction =
                random::rand_vector3(Vector3::normalise(camera.direction()), fire_cone_.theta);

            bullets_fired.push_back({camera.transform().position, bullet_direction * 100.0f});
            fire_cone_.theta = std::min(max_fire_cone_.theta, fire_cone_.theta + 0.001f);
        }
    }
    else
    {
        recoil_target_ = {};
        fire_cone_.theta = std::max(min_cone_theta_, fire_cone_.theta - 0.001f);
    }

    fire_cone_.origin = camera.position();
    fire_cone_.extent = Vector3::normalise(camera.direction()) * Vector3{max_bullet_distance_};

    max_fire_cone_.origin = fire_cone_.origin;
    max_fire_cone_.extent = fire_cone_.extent;

    return bullets_fired;
}

auto Gun::description() const -> Description
{
    return description_;
}

auto Gun::fire_sound_name() const -> std::string_view
{
    return "Specter Bullet.wav"sv;
}

auto Gun::fire_cone() const -> Cone
{
    return fire_cone_;
}

auto Gun::max_fire_cone() const -> Cone
{
    return max_fire_cone_;
}

}
