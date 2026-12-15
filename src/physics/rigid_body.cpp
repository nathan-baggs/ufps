#include "physics/rigid_body.h"

#include "maths/matrix4.h"
#include "maths/vector3.h"
#include "physics/jolt.h"
#include "utils/exception.h"
#include "utils/log.h"

namespace ufps
{
RigidBody::RigidBody(
    ::JPH::BodyID body_id,
    ::JPH::BodyInterface *body_interface,
    ObjectLayer object_layer,
    MotionType motion_type)
    : body_id_{body_id}
    , body_interface_{body_interface}
    , original_shape_{body_interface_->GetShape(body_id_)}
    , local_transform_{{}, {1.0f}, {}}
    , parent_transform_{{}, {1.0f}, {}}
    , applied_scale_{1.0f}
    , object_layer_{object_layer}
    , motion_type_{motion_type}
{
}

auto RigidBody::position() const -> Vector3
{
    return to_native(body_interface_->GetPosition(body_id_));
}

auto RigidBody::transform() const -> Transform
{
    return {to_native(body_interface_->GetWorldTransform(body_id_)) * Matrix4{applied_scale_, Matrix4::Scale{}}};
}

auto RigidBody::local_transform() const -> Transform
{
    return local_transform_;
}

auto RigidBody::parent_transform() const -> Transform
{
    return parent_transform_;
}

auto RigidBody::set_local_transform(const Transform &transform) -> void
{
    update_transforms(transform, parent_transform_);
}

auto RigidBody::set_parent_transform(const Transform &transform) -> void
{
    update_transforms(local_transform_, transform);
}

auto RigidBody::warp(const Vector3 &position) -> void
{
    body_interface_->SetPosition(body_id_, to_jolt(position), ::JPH::EActivation::Activate);
}

auto RigidBody::apply_impulse(const Vector3 &impulse, const Vector3 &point) -> void
{
    body_interface_->AddImpulse(body_id_, to_jolt(impulse), to_jolt(point));
}

auto RigidBody::description() const -> Description
{
    return {
        .local_transform = local_transform_,
        .applied_scale = applied_scale_,
        .object_layer = object_layer_,
        .motion_type = motion_type_,
    };
}

auto RigidBody::native_handle() const -> ::JPH::BodyID
{
    return body_id_;
}

auto RigidBody::user_data() const -> std::uint64_t
{
    return body_interface_->GetUserData(body_id_);
}

auto RigidBody::object_layer() const -> ObjectLayer
{
    return object_layer_;
}

auto RigidBody::motion_type() const -> MotionType
{
    return motion_type_;
}

auto RigidBody::set_state(ObjectLayer object_layer, MotionType motion_type) -> void
{
    object_layer_ = object_layer;
    motion_type_ = motion_type;

    body_interface_->SetObjectLayer(body_id_, static_cast<::JPH::ObjectLayer>(object_layer));
    body_interface_->SetMotionType(body_id_, to_jolt(motion_type), ::JPH::EActivation::Activate);
}

auto RigidBody::update_transforms(const Transform &local, const Transform &parent) -> void
{
    const auto world_transform = parent * local;

    if (world_transform.scale != applied_scale_)
    {
        const auto jolt_scale = to_jolt(world_transform.scale);

        const auto scaled_result = original_shape_->ScaleShape(jolt_scale);
        if (scaled_result.HasError())
        {
            throw Exception("scale error: {}", scaled_result.GetError());
        }

        applied_scale_ = world_transform.scale;

        body_interface_->SetShape(body_id_, scaled_result.Get(), false, ::JPH::EActivation::Activate);
    }

    body_interface_->SetPositionAndRotation(
        body_id_, to_jolt(world_transform.position), to_jolt(world_transform.rotation), ::JPH::EActivation::Activate);

    local_transform_ = local;
    parent_transform_ = parent;
}

}
