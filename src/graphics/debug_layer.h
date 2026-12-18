#pragma once

#include <shared_mutex>

#include "concurrency/concurrent_queue.h"
#include "core/camera.h"
#include "game/nav_mesh.h"
#include "graphics/colour.h"
#include "graphics/line_data.h"
#include "maths/aabb.h"
#include "maths/cone.h"
#include "maths/matrix4.h"
#include "maths/transform.h"
#include "maths/vector3.h"

namespace ufps
{

enum class DebugLayerType
{
    NONE,
    DEFAULT,
    DEBUG,
    ALL,
};

enum class DebugType
{
    GUN_CONE,
    PHYSICS,
    HIT_BOX,
    NAV_MESH,
    LIGHT,
    ENTITY,
    CAMERA,
    CHARACTER_CONTROLLER,
    SKELETON,
    PROP,
    CONSTRAINTS,
};

struct CubeData
{
    Transform transform;
    Colour colour;
};

class DebugLayer
{
  public:
    DebugLayer();

    auto push_line(const Vector3 &start, const Vector3 &end, const Colour &colour, DebugType type) -> void;

    auto push_cube(const Transform &transform, const Colour &colour, DebugType type) -> void;

    auto push_aabb(const AABB &aabb, const Transform &transform, const Colour &colour, DebugType type) -> void;

    auto push_frustrum(const Camera &camera, const Colour &colour, DebugType type) -> void;

    auto push_cone(const Cone &cone, const Colour &colour, DebugType type, bool cap_only = false) -> void;

    auto push_nav_mesh(const NavMesh &nav_mesh, DebugType type) -> void;

    auto push_route(std::span<const NavMesh::Node> nodes, float y_offset, DebugType type) -> void;

    auto layer_type(DebugType type) -> DebugLayerType;

    auto set_layer_type(DebugType type, DebugLayerType layer_type) -> void;

    auto yield_lines(DebugLayerType type) -> std::queue<LineData>;

    auto yield_cubes(DebugLayerType type) -> std::queue<CubeData>;

    auto clear() -> void;

  private:
    ConcurrentQueue<LineData> default_lines_queue_;
    ConcurrentQueue<LineData> debug_lines_queue_;
    ConcurrentQueue<CubeData> default_cubes_queue_;
    ConcurrentQueue<CubeData> debug_cubes_queue_;
    std::unordered_map<DebugType, DebugLayerType> type_map_;
};

}
