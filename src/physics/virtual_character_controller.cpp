#include "physics/virtual_character_controller.h"

#include <chrono>
#include <ranges>

#include "maths/spring.h"
#include "maths/vector3.h"
#include "physics/jolt.h"
#include "physics/physics_layers.h"

namespace
{
constexpr auto default_jump_strength = 2.5f;
}

namespace ufps
{

VirtualCharacterController::VirtualCharacterController(::JPH::PhysicsSystem *ps)
    : ps_{ps}
    , shape_{}
    , inner_shape_{}
    , character_{}
    , object_layer_{}
    , walk_direction_{}
    , do_jump_{false}
    , jump_strength_{default_jump_strength}
{
    shape_ = ::JPH::RotatedTranslatedShapeSettings(
                 ::JPH::Vec3(0, 0.5f * 1.35f + 0.3f, 0),
                 ::JPH::Quat::sIdentity(),
                 new ::JPH::CapsuleShape(0.5f * 1.35f, 0.3f))
                 .Create()
                 .Get();

    inner_shape_ = ::JPH::RotatedTranslatedShapeSettings(
                       ::JPH::Vec3(0, 0.5f * 1.35f + 0.3f, 0),
                       ::JPH::Quat::sIdentity(),
                       new ::JPH::CapsuleShape(0.5f * 1.35f, 0.3f * 0.9))
                       .Create()
                       .Get();

    auto settings = ::JPH::Ref{new ::JPH::CharacterVirtualSettings{}};
    settings->mShape = shape_;
    settings->mInnerBodyShape = inner_shape_;
    settings->mInnerBodyLayer = static_cast<::JPH::ObjectLayer>(ObjectLayer::CHARACTER_CONTROLLER);
    character_ = new ::JPH::CharacterVirtual(settings, ::JPH::Vec3::sZero(), ::JPH::Quat::sIdentity(), 0, ps_);

    character_->SetListener(this);
}

VirtualCharacterController::VirtualCharacterController(VirtualCharacterController &&other) noexcept
    : ps_{other.ps_}
    , shape_{std::move(other.shape_)}
    , inner_shape_{std::move(other.inner_shape_)}
    , character_{std::move(other.character_)}
    , object_layer_{}
    , walk_direction_{other.walk_direction_}
    , do_jump_{other.do_jump_}
    , jump_strength_{other.jump_strength()}
{
    character_->SetListener(this);
}

auto VirtualCharacterController::update(Duration delta, const Vector3 &gravity) -> void
{
    thread_local auto temp_allocator = ::JPH::TempAllocatorImpl{10zu * 1024zu * 1024zu};

    const auto jolt_delta = std::chrono::duration_cast<std::chrono::duration<float>>(delta).count();

    constexpr auto speed = 4.5f;
    auto new_velocity = walk_direction_ * speed;

    const auto jump = std::exchange(do_jump_, false);
    new_velocity.y = jump ? jump_strength_ : character_->GetLinearVelocity().GetY();

    if (!jump && on_ground() && new_velocity.y < 0.0f)
    {
        new_velocity.y = 0.0f;
    }

    if (in_air())
    {
        const auto gravity_scale = new_velocity.y >= 0.0f ? 2.5f : 1.5f;
        new_velocity.y += gravity.y * gravity_scale * jolt_delta;
    }

    character_->SetLinearVelocity(to_jolt(new_velocity));

    character_->Update(
        jolt_delta,
        -character_->GetUp() * ps_->GetGravity().Length(),
        ps_->GetDefaultBroadPhaseLayerFilter(static_cast<::JPH::ObjectLayer>(ObjectLayer::CHARACTER_CONTROLLER)),
        object_layer_,
        {},
        {},
        temp_allocator);
}

auto VirtualCharacterController::walk_direction() const -> Vector3
{
    return walk_direction_;
}

auto VirtualCharacterController::set_walk_direction(const Vector3 &walk_direction) -> void
{
    walk_direction_ = walk_direction;
}

auto VirtualCharacterController::jump() -> void
{
    do_jump_ = on_ground();
}

auto VirtualCharacterController::on_ground() const -> bool
{
    return character_->GetGroundState() == ::JPH::CharacterVirtual::EGroundState::OnGround;
}

auto VirtualCharacterController::in_air() const -> bool
{
    return character_->GetGroundState() == ::JPH::CharacterVirtual::EGroundState::InAir;
}

auto VirtualCharacterController::jump_strength() const -> float
{
    return jump_strength_;
}

auto VirtualCharacterController::set_jump_strength(float jump_strength) -> void
{
    jump_strength_ = jump_strength;
}

auto VirtualCharacterController::debug_draw(PhysicsDebugRenderer &renderer) -> void
{
    renderer.debug_type = DebugType::CHARACTER_CONTROLLER;
    character_->GetShape()->Draw(
        std::addressof(renderer),
        character_->GetCenterOfMassTransform(),
        ::JPH::Vec3::sOne(),
        ::JPH::Color::sOrange,
        false,
        true);
}

auto VirtualCharacterController::position() const -> Vector3
{
    return to_native(character_->GetPosition());
}

auto VirtualCharacterController::set_position(const Vector3 &position) -> void
{
    character_->SetPosition(to_jolt(position));
}

auto VirtualCharacterController::rotation() const -> Quaternion
{
    return to_native(character_->GetRotation());
}

auto VirtualCharacterController::swap(VirtualCharacterController &other) noexcept -> void
{
    std::ranges::swap(ps_, other.ps_);
    std::ranges::swap(shape_, other.shape_);
    std::ranges::swap(inner_shape_, other.inner_shape_);
    std::ranges::swap(character_, other.character_);
    std::ranges::swap(walk_direction_, other.walk_direction_);
    std::ranges::swap(jump_strength_, other.jump_strength_);
}

auto VirtualCharacterController::OnContactAdded(
    [[maybe_unused]] const ::JPH::CharacterVirtual *inCharacter,
    [[maybe_unused]] const ::JPH::BodyID &inBodyID2,
    [[maybe_unused]] const ::JPH::SubShapeID &inSubShapeID2,
    [[maybe_unused]] ::JPH::RVec3Arg inContactPosition,
    [[maybe_unused]] ::JPH::Vec3Arg inContactNormal,
    [[maybe_unused]] ::JPH::CharacterContactSettings &ioSettings) -> void
{
    log::debug("here");
}

}
