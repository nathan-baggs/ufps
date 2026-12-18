#include "graphics/debug_layer.h"

#include <cmath>
#include <inplace_vector>
#include <memory>
#include <meta>
#include <ranges>
#include <shared_mutex>

#include "concurrency/concurrent_queue.h"
#include "graphics/colour.h"
#include "graphics/line_data.h"
#include "maths/aabb.h"
#include "maths/matrix3.h"
#include "maths/vector3.h"
#include "utils/exception.h"
#include "utils/formatter.h"

namespace ufps
{

DebugLayer::DebugLayer()
{
    template for (constexpr auto type : std::define_static_array(std::meta::enumerators_of(^^DebugType)))
    {
        type_map_[[:type:]] = DebugLayerType::DEBUG;
    }

    type_map_[DebugType::GUN_CONE] = DebugLayerType::ALL;
    type_map_[DebugType::NAV_MESH] = DebugLayerType::ALL;
    type_map_[DebugType::PROP] = DebugLayerType::ALL;
    type_map_[DebugType::HIT_BOX] = DebugLayerType::ALL;
    type_map_[DebugType::CONSTRAINTS] = DebugLayerType::ALL;
}

auto DebugLayer::push_line(
    const ufps::Vector3 &start,
    const ufps::Vector3 &end,
    const ufps::Colour &colour,
    DebugType type) -> void
{
    const auto layer_type = type_map_[type];

    switch (layer_type)
    {
        using enum DebugLayerType;

        case NONE: break;
        case ALL:
        case DEFAULT: default_lines_queue_.push(LineData{start, colour}, LineData{end, colour}); break;
        case DEBUG: debug_lines_queue_.push(LineData{start, colour}, LineData{end, colour}); break;
    }
}

auto DebugLayer::push_cube(const Transform &transform, const Colour &colour, DebugType type) -> void
{
    const auto layer_type = type_map_[type];

    switch (layer_type)
    {
        using enum DebugLayerType;
        case NONE: break;
        case ALL:
        case DEFAULT: default_cubes_queue_.push({transform, colour}); break;
        case DEBUG: debug_cubes_queue_.push({transform, colour}); break;
    }
}

auto DebugLayer::push_aabb(const AABB &aabb, const Transform &transform, const Colour &colour, DebugType type) -> void
{
    const auto layer_type = type_map_[type];

    if (layer_type == DebugLayerType::NONE)
    {
        return;
    }

    auto *q = (layer_type == DebugLayerType::DEFAULT || layer_type == DebugLayerType::ALL)
                  ? std::addressof(default_lines_queue_)
                  : std::addressof(debug_lines_queue_);

    q->push(
        LineData{transform * ufps::Vector4{aabb.max.x, aabb.max.y, aabb.max.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.min.x, aabb.max.y, aabb.max.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.min.x, aabb.max.y, aabb.max.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.min.x, aabb.max.y, aabb.min.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.min.x, aabb.max.y, aabb.min.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.max.x, aabb.max.y, aabb.min.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.max.x, aabb.max.y, aabb.min.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.max.x, aabb.max.y, aabb.max.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.max.x, aabb.max.y, aabb.max.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.max.x, aabb.min.y, aabb.max.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.min.x, aabb.max.y, aabb.max.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.min.x, aabb.min.y, aabb.max.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.min.x, aabb.max.y, aabb.min.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.min.x, aabb.min.y, aabb.min.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.max.x, aabb.max.y, aabb.min.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.max.x, aabb.min.y, aabb.min.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.max.x, aabb.min.y, aabb.max.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.min.x, aabb.min.y, aabb.max.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.min.x, aabb.min.y, aabb.max.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.min.x, aabb.min.y, aabb.min.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.min.x, aabb.min.y, aabb.min.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.max.x, aabb.min.y, aabb.min.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.max.x, aabb.min.y, aabb.min.z, 1.0f}, colour},
        LineData{transform * ufps::Vector4{aabb.max.x, aabb.min.y, aabb.max.z, 1.0f}, colour});
}

auto DebugLayer::push_frustrum(const Camera &camera, const Colour &colour, DebugType type) -> void
{
    const auto layer_type = type_map_[type];

    if (layer_type == DebugLayerType::NONE)
    {
        return;
    }

    const auto &proj = camera.data().projection;
    const auto &view = camera.data().view;
    const auto &cam_pos = camera.data().position;

    const auto inv_vp = ufps::Matrix4::invert(proj * view);

    constexpr auto ndc_far_corners = std::array<ufps::Vector4, 4>{{
        {-1.0f, 1.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 1.0f},
        {1.0f, -1.0f, 1.0f, 1.0f},
        {-1.0f, -1.0f, 1.0f, 1.0f},
    }};

    static constexpr auto debug_distance = 3.0f;

    auto far_corners = std::array<ufps::Vector3, 4>{};
    for (auto i = 0zu; i < 4zu; ++i)
    {
        const auto world_h = inv_vp * ndc_far_corners[i];
        const auto world_pos = ufps::Vector3(world_h) / world_h.w;
        const auto ray_dir = ufps::Vector3::normalise(world_pos - cam_pos);

        far_corners[i] = cam_pos + ray_dir * debug_distance;
    }

    for (auto i = 0zu; i < 4zu; ++i)
    {
        push_line(cam_pos, far_corners[i], colour, type);
    }

    for (auto i = 0zu; i < 4zu; ++i)
    {
        push_line(far_corners[i], far_corners[(i + 1) % 4], colour, type);
    }
}

auto DebugLayer::push_cone(const Cone &cone, const Colour &colour, DebugType type, bool cap_only) -> void
{
    const auto layer_type = type_map_[type];

    if (layer_type == DebugLayerType::NONE)
    {
        return;
    }

    static constexpr auto segments = 20zu;

    const auto distance = cone.extent.length();
    const auto radius = distance * std::tan(cone.theta);
    const auto step = 2.0f * std::numbers::pi_v<float> / segments;
    const auto normal = Vector3::normalise(cone.extent);

    const auto reference = std::abs(normal.y) < 0.999f ? Vector3{0.0f, 1.0f, 0.0f} : Vector3{1.0f, 0.0f, 0.0f};

    const auto tangent = Vector3::normalise(Vector3::cross(normal, reference));
    const auto bitangent = Vector3::cross(normal, tangent);

    const auto rotate_mat = Matrix3{tangent, normal, bitangent};

    const auto circle_point = [&](std::size_t index)
    {
        const auto angle = index * step;
        return cone.origin + rotate_mat * Vector3{radius * std::cos(angle), distance, radius * std::sin(angle)};
    };

    const auto points = std::views::iota(0zu, segments) | std::views::transform(circle_point) |
                        std::ranges::to<std::inplace_vector<Vector3, segments>>();

    for (auto i = 0zu; i < segments; ++i)
    {
        const auto start = points[i];
        const auto end = points[(i + 1zu) % segments];

        push_line(start, end, colour, type);

        if (!cap_only)
        {
            push_line(start, cone.origin, colour, type);
        }
    }
}

auto DebugLayer::push_nav_mesh(const NavMesh &nav_mesh, DebugType type) -> void
{
    const auto layer_type = type_map_[type];

    if (layer_type == DebugLayerType::NONE)
    {
        return;
    }

    constexpr static auto line_offset = Vector3{0.0f, 0.5f, 0.0f};

    const auto nodes = nav_mesh.nodes();

    auto edge_lines = std::vector<LineData>{};
    edge_lines.reserve(std::ranges::size(nodes) * 16u);

    for (const auto &[index, node] : std::views::enumerate(nodes))
    {
        push_aabb(node.box, {node.position, {1.0f}, {}}, colours::blue, type);

        for (const auto edge : nav_mesh.edges(index))
        {
            edge_lines.emplace_back(node.position + line_offset, colours::dark_pink);
            edge_lines.emplace_back(nodes[edge].position + line_offset, colours::dark_pink);
        }
    }

    if (layer_type == DebugLayerType::DEFAULT || layer_type == DebugLayerType::ALL)
    {
        default_lines_queue_.push_range(edge_lines);
    }
    else
    {
        debug_lines_queue_.push_range(edge_lines);
    }
}

auto DebugLayer::push_route(std::span<const NavMesh::Node> nodes, float y_offset, DebugType type) -> void
{
    const auto layer_type = type_map_[type];

    if (layer_type == DebugLayerType::NONE)
    {
        return;
    }

    auto edge_lines = std::vector<LineData>{};
    edge_lines.reserve(std::ranges::size(nodes) * 2zu);

    static const auto offset = Vector3{0.0f, y_offset, 0.0f};

    for (auto i = 0zu; i < std::ranges::size(nodes) - 1zu; ++i)
    {
        edge_lines.emplace_back(nodes[i].position + offset, colours::red);
        edge_lines.emplace_back(nodes[i + 1zu].position + offset, colours::red);
    }

    if (layer_type == DebugLayerType::DEFAULT || layer_type == DebugLayerType::ALL)
    {
        default_lines_queue_.push_range(edge_lines);
    }
    else
    {
        debug_lines_queue_.push_range(edge_lines);
    }
}

auto DebugLayer::layer_type(DebugType type) -> DebugLayerType
{
    return type_map_[type];
}

auto DebugLayer::set_layer_type(DebugType type, DebugLayerType layer_type) -> void
{
    type_map_[type] = layer_type;
}

auto DebugLayer::yield_lines(DebugLayerType type) -> std::queue<LineData>
{
    switch (type)
    {
        using enum DebugLayerType;

        case NONE: return {};
        case ALL:
        case DEFAULT: return default_lines_queue_.yield();
        case DEBUG: return debug_lines_queue_.yield();
    }

    throw Exception("unknown type: {}", type);
}

auto DebugLayer::yield_cubes(DebugLayerType type) -> std::queue<CubeData>
{
    switch (type)
    {
        using enum DebugLayerType;

        case NONE: return {};
        case ALL:
        case DEFAULT: return default_cubes_queue_.yield();
        case DEBUG: return debug_cubes_queue_.yield();
    }

    throw Exception("unknown type: {}", type);
}

auto DebugLayer::clear() -> void
{
    debug_lines_queue_.yield();
    default_lines_queue_.yield();
    default_cubes_queue_.yield();
    debug_cubes_queue_.yield();
}
}
