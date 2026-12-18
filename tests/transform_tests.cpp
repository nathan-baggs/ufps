#include <array>
#include <numbers>

#include <gtest/gtest.h>

#include "maths/transform.h"
#include "maths/vector4.h"

namespace
{

constexpr auto pi = std::numbers::pi_v<float>;

void expect_vector_near(const ufps::Vector3 &actual, const ufps::Vector3 &expected, float tolerance = 1.0e-5f)
{
    EXPECT_NEAR(actual.x, expected.x, tolerance);
    EXPECT_NEAR(actual.y, expected.y, tolerance);
    EXPECT_NEAR(actual.z, expected.z, tolerance);
}

void expect_matrix_near(const ufps::Matrix4 &actual, const ufps::Matrix4 &expected, float tolerance = 1.0e-5f)
{
    const auto actual_data = actual.data();
    const auto expected_data = expected.data();

    for (auto i = 0u; i < actual_data.size(); ++i)
    {
        EXPECT_NEAR(actual_data[i], expected_data[i], tolerance);
    }
}

void expect_transform_near(const ufps::Transform &actual, const ufps::Transform &expected, float tolerance = 1.0e-5f)
{
    expect_vector_near(actual.position, expected.position, tolerance);
    expect_vector_near(actual.scale, expected.scale, tolerance);
    expect_matrix_near(ufps::Matrix4{actual}, ufps::Matrix4{expected}, tolerance);
}

}

TEST(transform, default_ctor)
{
    const auto transform = ufps::Transform{};

    EXPECT_EQ(transform.position, ufps::Vector3{});
    EXPECT_EQ(transform.scale, ufps::Vector3{1.0f});
    EXPECT_EQ(transform.rotation, ufps::Quaternion{});
}

TEST(transform, value_ctor)
{
    const auto position = ufps::Vector3{1.0f, 2.0f, 3.0f};
    const auto scale = ufps::Vector3{2.0f, 3.0f, 4.0f};
    const auto rotation = ufps::Quaternion{{0.0f, 0.0f, 1.0f}, pi / 2.0f};
    const auto transform = ufps::Transform{position, scale, rotation};

    EXPECT_EQ(transform.position, position);
    EXPECT_EQ(transform.scale, scale);
    EXPECT_EQ(transform.rotation, rotation);
}

TEST(transform, converts_to_matrix_and_transforms_points)
{
    const auto transform = ufps::Transform{
        {1.0f, 2.0f, 3.0f}, {2.0f, 3.0f, 4.0f}, ufps::Quaternion{{0.0f, 0.0f, 1.0f}, pi / 2.0f}};

    const auto result = ufps::Matrix4{transform} * ufps::Vector4{1.0f, 0.0f, 0.0f, 1.0f};

    EXPECT_NEAR(result.x, 1.0f, 1.0e-5f);
    EXPECT_NEAR(result.y, 4.0f, 1.0e-5f);
    EXPECT_NEAR(result.z, 3.0f, 1.0e-5f);
    EXPECT_NEAR(result.w, 1.0f, 1.0e-5f);
}

TEST(transform, matrix_ctor_round_trips_translation_scale_and_rotation)
{
    const auto original = ufps::Transform{
        {1.0f, -2.0f, 3.0f}, {2.0f, 3.0f, 4.0f}, ufps::Quaternion{{1.0f, 2.0f, 3.0f}, 1.1f}};
    const auto matrix = ufps::Matrix4{original};
    const auto result = ufps::Transform{matrix};

    expect_vector_near(result.position, original.position);
    expect_vector_near(result.scale, original.scale);
    expect_matrix_near(ufps::Matrix4{result}, matrix);
}

TEST(transform, matrix_ctor_handles_half_turns_about_each_axis)
{
    const auto axes = std::array<ufps::Vector3, 3>{
        ufps::Vector3{1.0f, 0.0f, 0.0f}, ufps::Vector3{0.0f, 1.0f, 0.0f}, ufps::Vector3{0.0f, 0.0f, 1.0f}};

    for (const auto &axis : axes)
    {
        const auto original = ufps::Transform{{1.0f, 2.0f, 3.0f}, {2.0f, 3.0f, 4.0f}, ufps::Quaternion{axis, pi}};
        const auto matrix = ufps::Matrix4{original};
        const auto result = ufps::Transform{matrix};

        expect_vector_near(result.position, original.position);
        expect_vector_near(result.scale, original.scale);
        expect_matrix_near(ufps::Matrix4{result}, matrix);
    }
}

TEST(transform, interpolate_endpoints_and_clamps_t)
{
    const auto start = ufps::Transform{
        {1.0f, -2.0f, 3.0f}, {2.0f, 4.0f, 6.0f}, ufps::Quaternion{{1.0f, 0.0f, 0.0f}, pi / 3.0f}};
    const auto end = ufps::Transform{
        {5.0f, 6.0f, -1.0f}, {4.0f, 2.0f, 10.0f}, ufps::Quaternion{{0.0f, 0.0f, 1.0f}, pi / 2.0f}};

    expect_transform_near(ufps::Transform::interpolate(0.0f, start, end), start);
    expect_transform_near(ufps::Transform::interpolate(1.0f, start, end), end);
    expect_transform_near(ufps::Transform::interpolate(2.0f, start, end), end);
}

TEST(transform, interpolate_midpoint)
{
    const auto start = ufps::Transform{{1.0f, -2.0f, 3.0f}, {2.0f, 4.0f, 6.0f}, {}};
    const auto end = ufps::Transform{
        {5.0f, 6.0f, -1.0f}, {4.0f, 2.0f, 10.0f}, ufps::Quaternion{{0.0f, 0.0f, 1.0f}, pi / 2.0f}};
    const auto expected = ufps::Transform{
        {3.0f, 2.0f, 1.0f}, {3.0f, 3.0f, 8.0f}, ufps::Quaternion{{0.0f, 0.0f, 1.0f}, pi / 4.0f}};

    expect_transform_near(ufps::Transform::interpolate(0.5f, start, end), expected);
}

TEST(transform, multiply_composes_parent_and_local_transforms)
{
    const auto parent =
        ufps::Transform{{}, {2.0f, 3.0f, 4.0f}, ufps::Quaternion{{0.0f, 0.0f, 1.0f}, pi / 2.0f}};
    const auto local = ufps::Transform{{1.0f, 0.0f, 0.0f}, {5.0f, 2.0f, 1.0f}, {}};
    const auto world = parent * local;

    expect_vector_near(world.position, {0.0f, 2.0f, 0.0f});
    expect_vector_near(world.scale, {10.0f, 6.0f, 4.0f});
    expect_matrix_near(ufps::Matrix4{world}, ufps::Matrix4{parent} * ufps::Matrix4{local});
}

TEST(transform, multiply_assign_updates_and_returns_left_operand)
{
    const auto parent =
        ufps::Transform{{}, {2.0f, 3.0f, 4.0f}, ufps::Quaternion{{0.0f, 0.0f, 1.0f}, pi / 2.0f}};
    const auto local = ufps::Transform{{1.0f, 0.0f, 0.0f}, {5.0f, 2.0f, 1.0f}, {}};
    auto result = parent;

    auto &returned = result *= local;

    EXPECT_EQ(&returned, &result);
    expect_vector_near(result.position, {0.0f, 2.0f, 0.0f});
    expect_vector_near(result.scale, {10.0f, 6.0f, 4.0f});
    expect_matrix_near(ufps::Matrix4{result}, ufps::Matrix4{parent} * ufps::Matrix4{local});
}
