#include "physics/physics_system.h"

#include <contracts>
#include <cstdarg>
#include <cstdio>
#include <optional>
#include <ranges>
#include <string_view>

#include "Jolt/Physics/Body/BodyLockMulti.h"
#include "core/entity.h"
#include "core/entity_manager.h"
#include "core/service_locator.h"
#include "graphics/mesh_manager.h"
#include "maths/transform.h"
#include "maths/vector3.h"
#include "physics/jolt.h"
#include "physics/physics_layers.h"
#include "physics/utils.h"
#include "physics/virtual_character_controller.h"
#include "utils/error.h"
#include "utils/exception.h"
#include "utils/formatter.h"
#include "utils/log.h"

using namespace std::literals;

namespace
{

struct HandlePair
{
    ufps::EntityHandle entity;
    ufps::RigidBodyHandle body;
};

auto to_activation(ufps::MotionType layer) -> ::JPH::EActivation
{
    switch (layer)
    {
        using enum ufps::MotionType;
        case STATIC: return ::JPH::EActivation::DontActivate;
        case DYNAMIC: return ::JPH::EActivation::Activate;
    }

    throw ufps::Exception("unknown layer type: {}", layer);
}

auto jolt_trace(const char *fmt, ...) -> void
{
    auto list = ::va_list{};
    va_start(list, fmt);

    auto buffer = std::array<char, 1024zu>{};
    const auto write_count = ::vsnprintf(buffer.data(), sizeof(buffer), fmt, list);
    va_end(list);

    ufps::ensure(write_count > 0, "failed to jolt trace");

    const auto error_str = std::string_view(buffer.data(), write_count);
    if (error_str.starts_with("Error"))
    {
        throw ufps::Exception{"{}", error_str};
    }

    ufps::log::info("jolt_trace: {}", error_str);
}

auto jolt_init = []
{
    ::JPH::RegisterDefaultAllocator();
    ::JPH::Trace = jolt_trace;
    ::JPH::Factory::sInstance = new ::JPH::Factory{};
    ::JPH::RegisterTypes();
    return true;
}();

}

namespace ufps
{

PhysicsSystem::PhysicsSystem(DebugRenderMode debug_render_mode)
    : broad_phase_layer_{}
    , object_vs_broad_phase_layer_filter_{}
    , object_layer_pair_filter_{}
    , cast_ray_layer_filter_{}
    , ignore_layer_draw_filter_{ObjectLayer::LEVEL_GEOMETRY}
    , static_broad_phase_layer_filter_{}
    , temp_allocator_{10u * 1024u * 1024u}
    , job_system_{::JPH::cMaxPhysicsJobs, ::JPH::cMaxPhysicsBarriers, static_cast<int>(std::thread::hardware_concurrency() - 1zu)}
    , physics_system_{}
    , debug_renderer_{debug_render_mode == DebugRenderMode::ON ? std::make_optional<PhysicsDebugRenderer>() : std::nullopt}
    , mesh_shape_cache_{}
{
    constexpr auto max_bodies = 4096u;
    constexpr auto num_body_mutexes = 0u;
    constexpr auto max_body_pairs = 10240u;
    constexpr auto max_contact_constraints = 10240u;

    physics_system_.Init(
        max_bodies,
        num_body_mutexes,
        max_body_pairs,
        max_contact_constraints,
        broad_phase_layer_,
        object_vs_broad_phase_layer_filter_,
        object_layer_pair_filter_);

    physics_system_.SetGravity({0.0f, -2.5f, 0.0f});
    physics_system_.SetContactListener(this);
}

auto PhysicsSystem::create_box(
    const AABB &aabb,
    const Vector3 &position,
    ObjectLayer object_layer,
    MotionType motion_type,
    EntityHandle entity) -> RigidBodyHandle
{
    const auto half_extents =
        Vector3{(aabb.max.x - aabb.min.x) / 2.0f, (aabb.max.y - aabb.min.y) / 2.0f, (aabb.max.z - aabb.min.z) / 2.0f};

    auto box_shape_settings = ::JPH::BoxShapeSettings{to_jolt(half_extents)};
    box_shape_settings.SetEmbedded();

    auto box_result = box_shape_settings.Create();
    if (box_result.HasError())
    {
        throw Exception("box error: {}", box_result.GetError());
    }

    const auto &box = box_result.Get();

    auto body_settings = ::JPH::BodyCreationSettings{
        box,
        to_jolt(position),
        ::JPH::Quat::sIdentity(),
        to_jolt(motion_type),
        static_cast<::JPH::ObjectLayer>(object_layer)};
    body_settings.mAllowDynamicOrKinematic = true;
    auto &interface = physics_system_.GetBodyInterface();

    const auto body_id = interface.CreateAndAddBody(body_settings, to_activation(motion_type));
    contract_assert(!body_id.IsInvalid());

    auto rb = rigid_bodies_.emplace(body_id, std::addressof(interface), object_layer, motion_type);

    static_assert(sizeof(HandlePair) == sizeof(std::uint64_t));

    const auto handle_pair = HandlePair{.entity = entity, .body = rb};
    const auto user_data = std::bit_cast<std::uint64_t>(handle_pair);

    interface.SetUserData(body_id, user_data);

    physics_system_.OptimizeBroadPhase();

    return rb;
}

auto PhysicsSystem::create_meshes(ObjectLayer object_layer, MotionType motion_type, EntityHandle entity_handle)
    -> std::vector<RigidBodyHandle>
{
    auto handles = std::vector<RigidBodyHandle>();

    const auto &[em, rem, mm] = services<EntityManager, RenderEntityManager, MeshManager>();

    const auto &entity = em[entity_handle];
    contract_assert(entity);

    for (const auto render_entity_handle : entity->render_entities())
    {
        const auto &render_entity = rem[render_entity_handle];
        contract_assert(render_entity);

        const auto mesh_view = render_entity->mesh_view();

        auto shape = ::JPH::Ref<::JPH::Shape>{};

        const auto find_shape = mesh_shape_cache_.find(mesh_view);
        if (find_shape == std::ranges::cend(mesh_shape_cache_))
        {
            const auto jolt_vertex_list =
                mm.vertex_data(mesh_view) |
                std::views::transform([](const auto &e) { return std::bit_cast<::JPH::Float3>(e.position); }) |
                std::ranges::to<::JPH::Array<::JPH::Float3>>();

            const auto jolt_index_list =
                mm.index_data(mesh_view) | std::views::chunk(3u) |
                std::views::transform([](const auto &e) { return ::JPH::IndexedTriangle{e[0], e[1], e[2]}; }) |
                std::ranges::to<::JPH::Array<::JPH::IndexedTriangle>>();

            auto mesh_shape_settings = ::JPH::MeshShapeSettings{jolt_vertex_list, jolt_index_list};
            mesh_shape_settings.SetEmbedded();

            auto mesh_result = mesh_shape_settings.Create();
            if (mesh_result.HasError())
            {
                throw Exception("mesh error: {}", mesh_result.GetError());
            }

            const auto &mesh_shape = mesh_result.Get();
            mesh_shape_cache_.insert({mesh_view, mesh_shape});
            shape = mesh_shape;
        }
        else
        {
            shape = find_shape->second;
        }

        const auto body_settings = ::JPH::BodyCreationSettings{
            shape,
            to_jolt(entity->transform().position),
            ::JPH::Quat::sIdentity(),
            to_jolt(motion_type),
            static_cast<::JPH::ObjectLayer>(object_layer)};
        auto &interface = physics_system_.GetBodyInterface();

        const auto body_id = interface.CreateAndAddBody(body_settings, to_activation(motion_type));
        contract_assert(!body_id.IsInvalid());

        auto rb = rigid_bodies_.emplace(body_id, std::addressof(interface), object_layer, motion_type);

        static_assert(sizeof(HandlePair) == sizeof(std::uint64_t));

        const auto handle_pair = HandlePair{.entity = entity_handle, .body = rb};
        const auto user_data = std::bit_cast<std::uint64_t>(handle_pair);

        interface.SetUserData(body_id, user_data);

        handles.push_back(rb);
    }

    return handles;
}

auto PhysicsSystem::create_rigid_body(const RigidBody::Description &description, EntityHandle entity) -> RigidBodyHandle
{
    const auto transform = Transform{description.local_transform};
    const auto handle =
        create_box({{-1.0f}, {1.0f}}, transform.position, description.object_layer, description.motion_type, entity);

    rigid_bodies_[handle]->set_local_transform(transform);

    return handle;
}

auto PhysicsSystem::create_constraint(RigidBodyHandle rb1_handle, RigidBodyHandle rb2_handle, const Vector3 &anchor)
    -> ConstraintHandle
{
    const auto rb1 = (*this)[rb1_handle];
    contract_assert(rb1);

    const auto rb2 = (*this)[rb2_handle];
    contract_assert(rb2);

    auto jolt_ids = std::array<::JPH::BodyID, 2zu>{rb1->native_handle(), rb2->native_handle()};

    const auto &lock_interface = physics_system_.GetBodyLockInterface();
    auto lock = ::JPH::BodyLockMultiWrite{lock_interface, std::ranges::data(jolt_ids), std::ranges::size(jolt_ids)};

    if (auto *b1 = lock.GetBody(0); b1)
    {
        if (auto *b2 = lock.GetBody(1); b2)
        {
            auto settings = ::JPH::ConeConstraintSettings{};
            settings.mHalfConeAngle = 0.75f;
            settings.mSpace = ::JPH::EConstraintSpace::WorldSpace;
            settings.mPoint1 = to_jolt(anchor);
            settings.mPoint2 = to_jolt(anchor);

            auto *constraint = settings.Create(*b1, *b2);
            contract_assert(constraint);

            physics_system_.AddConstraint(static_cast<::JPH::TwoBodyConstraint *>(constraint));

            return constraints_.emplace(constraint);
        }
    }

    return {};
}

auto PhysicsSystem::remove(RigidBodyHandle handle) -> void
{
    const auto &rb = (*this)[handle];
    contract_assert(rb);

    physics_system_.GetBodyInterface().RemoveBody(rb->native_handle());

    rigid_bodies_.remove(handle);
}

auto PhysicsSystem::remove(std::span<RigidBodyHandle> handles) -> void
{
    for (const auto handle : handles)
    {
        remove(handle);
    }
}

auto PhysicsSystem::create_virtual_character_controller() -> VirtualCharacterControllerHandle
{
    auto controller = character_controllers_.emplace(std::addressof(physics_system_));
    physics_system_.OptimizeBroadPhase();

    return controller;
}

auto PhysicsSystem::remove(VirtualCharacterControllerHandle handle) -> void
{
    character_controllers_.remove(handle);
}

auto PhysicsSystem::duplicate(RigidBodyHandle handle) -> RigidBodyHandle
{
    const auto &rb = (*this)[handle];
    contract_assert(rb);

    const auto handle_pair = std::bit_cast<HandlePair>(rb->user_data());
    contract_assert(handle_pair.body == handle);

    return create_rigid_body(rb->description(), handle_pair.entity);
}

auto PhysicsSystem::update() -> void
{
    for (auto &controller : character_controllers_.data())
    {
        controller.update(16ms, to_native(physics_system_.GetGravity()));
    }

    physics_system_.Update(1.0f / 60.f, 1, &temp_allocator_, &job_system_);
}

auto PhysicsSystem::draw_debug(const Vector3 &position, bool debug_mode) -> void
{
    auto &dl = service<DebugLayer>();

    const auto should_draw = [&](DebugType type)
    {
        const auto layer_type = dl.layer_type(type);

        switch (layer_type)
        {
            using enum DebugLayerType;

            case NONE: return false;
            case ALL: return true;
            case DEFAULT: return debug_mode == false;
            case DEBUG: return debug_mode == true;
        }

        return false;
    };

    if (debug_renderer_)
    {
        debug_renderer_->SetCameraPos(to_jolt(position));

        static const auto settings = ::JPH::BodyManager::DrawSettings{};

        if (should_draw(DebugType::PHYSICS))
        {
            auto filter = SelectLayerDrawFilter{ObjectLayer::WORLD_COLLIDERS};
            debug_renderer_->debug_type = DebugType::PHYSICS;
            physics_system_.DrawBodies(settings, std::addressof(*debug_renderer_), std::addressof(filter));
        }

        if (should_draw(DebugType::CHARACTER_CONTROLLER))
        {
            auto filter = SelectLayerDrawFilter{ObjectLayer::CHARACTER_CONTROLLER};
            debug_renderer_->debug_type = DebugType::CHARACTER_CONTROLLER;
            physics_system_.DrawBodies(settings, std::addressof(*debug_renderer_), std::addressof(filter));
        }

        if (should_draw(DebugType::HIT_BOX))
        {
            auto filter = SelectLayerDrawFilter{ObjectLayer::HIT_BOX};
            debug_renderer_->debug_type = DebugType::HIT_BOX;
            physics_system_.DrawBodies(settings, std::addressof(*debug_renderer_), std::addressof(filter));
        }

        if (should_draw(DebugType::PROP))
        {
            auto filter = SelectLayerDrawFilter{ObjectLayer::PROP};
            debug_renderer_->debug_type = DebugType::PROP;
            physics_system_.DrawBodies(settings, std::addressof(*debug_renderer_), std::addressof(filter));
        }

        if (should_draw(DebugType::CONSTRAINTS))
        {
            debug_renderer_->debug_type = DebugType::CONSTRAINTS;
            physics_system_.DrawConstraints(std::addressof(*debug_renderer_));
        }

        for (auto &controller : character_controllers_.data())
        {
            controller.debug_draw(*debug_renderer_);
        }
    }
}

auto PhysicsSystem::cast_ray(const Ray &ray) const -> std::optional<IntersectionResult>
{
    const auto jolt_ray = to_jolt(ray);
    auto hit_result = ::JPH::RayCastResult{};

    const auto hit = physics_system_.GetNarrowPhaseQuery().CastRay(jolt_ray, hit_result, {}, cast_ray_layer_filter_);

    if (hit)
    {
        auto &interface = physics_system_.GetBodyInterface();
        const auto body_id = hit_result.mBodyID;
        const auto handle_pair = std::bit_cast<HandlePair>(interface.GetUserData(body_id));

        if (const auto lock = ::JPH::BodyLockRead{physics_system_.GetBodyLockInterface(), body_id}; lock.Succeeded())
        {
            const auto hit_pos = jolt_ray.GetPointOnRay(hit_result.mFraction);

            const auto &body = lock.GetBody();
            const auto normal = body.GetWorldSpaceSurfaceNormal(hit_result.mSubShapeID2, hit_pos);

            return IntersectionResult{
                .entity = handle_pair.entity,
                .body = handle_pair.body,
                .position = to_native(hit_pos),
                .normal = to_native(normal),
                .distance = (hit_pos - jolt_ray.mOrigin).Length(),
            };
        }
    }

    return {};
}

auto PhysicsSystem::debug_renderer() -> std::optional<PhysicsDebugRenderer &>
{
    return debug_renderer_.transform([](auto &e) -> decltype(auto) { return e; });
}

auto PhysicsSystem::gravity() const -> Vector3
{
    return to_native(physics_system_.GetGravity());
}

auto PhysicsSystem::set_gravity(const Vector3 &gravity) -> void
{
    physics_system_.SetGravity(to_jolt(gravity));
}

auto PhysicsSystem::sweep(const Vector3 &start, const Vector3 &end, float sphere_radius) const -> bool
{
    const auto sphere = ::JPH::SphereShape{sphere_radius};
    const auto displacement = end - start;

    const auto cast = ::JPH::RShapeCast::sFromWorldTransform(
        &sphere, ::JPH::Vec3::sReplicate(1.0f), ::JPH::RMat44::sTranslation(to_jolt(start)), to_jolt(displacement));

    const auto settings = ::JPH::ShapeCastSettings{};
    auto collector = ::JPH::ClosestHitCollisionCollector<::JPH::CastShapeCollector>{};

    physics_system_.GetNarrowPhaseQuery().CastShape(
        cast, settings, ::JPH::RVec3::sZero(), collector, static_broad_phase_layer_filter_);

    return collector.HadHit();
}
}
