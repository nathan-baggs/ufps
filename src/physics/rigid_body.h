#pragma once

#include "core/sparse_set.h"
#include "maths/matrix4.h"
#include "maths/transform.h"
#include "maths/vector3.h"
#include "physics/jolt.h"
#include "physics/physics_layers.h"

namespace ufps
{

class RigidBody
{
  public:
    struct Description
    {
        Matrix4 local_transform;
        Vector3 applied_scale;
        BroadPhaseLayer broad_phase_layer;
        ObjectLayer object_layer;
        MotionType motion_type;
    };

    RigidBody(
        ::JPH::BodyID body_id,
        ::JPH::BodyInterface *body_interface,
        BroadPhaseLayer broad_phase_layer,
        ObjectLayer object_layer,
        MotionType motion_type);

    RigidBody(const RigidBody &) = delete;
    auto operator=(const RigidBody &) -> RigidBody & = delete;
    RigidBody(RigidBody &&) = default;
    auto operator=(RigidBody &&) -> RigidBody & = default;

    auto position() const -> Vector3;
    auto transform() const -> Transform;
    auto local_transform() const -> Transform;
    auto parent_transform() const -> Transform;
    auto set_local_transform(const Transform &transform) -> void;
    auto set_parent_transform(const Transform &transform) -> void;
    auto apply_impulse(const Vector3 &impulse, const Vector3 &point) -> void;
    auto description() const -> Description;
    auto native_handle() const -> ::JPH::BodyID;
    auto user_data() const -> std::uint64_t;
    auto object_layer() const -> ObjectLayer;
    auto motion_type() const -> MotionType;
    auto set_state(ObjectLayer object_layer, MotionType motion_type) -> void;

  private:
    auto update_transforms(const Transform &local, const Transform &parent) -> void;

    ::JPH::BodyID body_id_;
    ::JPH::BodyInterface *body_interface_;
    ::JPH::RefConst<::JPH::Shape> original_shape_;
    Transform local_transform_;
    Transform parent_transform_;
    Vector3 applied_scale_;
    BroadPhaseLayer broad_phase_layer_;
    ObjectLayer object_layer_;
    MotionType motion_type_;
};

using RigidBodyHandle = SparseSet<RigidBody>::handle_type;

}
