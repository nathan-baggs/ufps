#pragma once

#include <cmath>
#include <contracts>
#include <format>
#include <string>

#include "maths/vector3.h"

namespace ufps
{

class Quaternion
{
  public:
    constexpr Quaternion();

    constexpr Quaternion(float x, float y, float z, float w);

    constexpr Quaternion(const Vector3 &axis, float angle);

    constexpr Quaternion(const Vector3 &a, const Vector3 &b);

    constexpr Quaternion(float yaw, float pitch, float roll);

    static constexpr auto normalise(const Quaternion &q) -> Quaternion;

    constexpr auto is_normalised() const -> bool;

    static constexpr auto slerp(float t, const Quaternion &q1, const Quaternion &q2) -> Quaternion //
        pre(t >= 0.0f)                                                                             //
        pre(q1.is_normalised())                                                                    //
        pre(q2.is_normalised());

    static constexpr auto rotate(const Quaternion &q, const Vector3 &v) -> Vector3 //
        pre(q.is_normalised());

    static constexpr auto dot(const Quaternion &q1, const Quaternion &q2) -> float;

    constexpr auto operator==(const Quaternion &) const -> bool = default;

    auto to_string() const -> std::string;

    float x;
    float y;
    float z;
    float w;
};

constexpr Quaternion::Quaternion()
    : Quaternion(0.0f, 0.0f, 0.0f, 1.0f)
{
}

constexpr Quaternion::Quaternion(float x, float y, float z, float w)
    : x(x)
    , y(y)
    , z(z)
    , w(w)
{
}

constexpr Quaternion::Quaternion(const Vector3 &axis, float angle)
{
    const auto sin_half = std::sin(angle / 2.0f);
    const auto cos_half = std::cos(angle / 2.0f);

    x = axis.x * sin_half;
    y = axis.y * sin_half;
    z = axis.z * sin_half;
    w = cos_half;

    *this = normalise(*this);
}

constexpr Quaternion::Quaternion(const Vector3 &a, const Vector3 &b)
{
    const auto d = Vector3::dot(a, b);

    if (d < -0.999999f)
    {
        auto axis = Vector3::cross({1.0f, 0.0f, 0.0f}, a);

        if (axis.length() < 0.001f)
        {
            axis = Vector3::cross({0.0f, 1.0f, 0.0f}, a);
        }

        axis = Vector3::normalise(axis);

        *this = {axis.x, axis.y, axis.z, 0.0f};
        return;
    }

    const auto v = Vector3::cross(a, b);

    *this = normalise({v.x, v.y, v.z, 1.0f + d});
}

constexpr auto Quaternion::normalise(const Quaternion &q) -> Quaternion
{
    const auto det = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    contract_assert(det != 0.0f);

    return {q.x / det, q.y / det, q.z / det, q.w / det};
}

constexpr auto Quaternion::is_normalised() const -> bool
{
    static constexpr auto epsilon = 1e-4f;
    const auto squared_magnitude = std::pow(x, 2.0f) + std::pow(y, 2.0f) + std::pow(z, 2.0f) + std::pow(w, 2.0f);

    return std::abs(squared_magnitude - 1.0f) < epsilon;
}

constexpr auto Quaternion::dot(const Quaternion &q1, const Quaternion &q2) -> float
{
    return q1.x * q2.x + q1.y * q2.y + q1.z * q2.z + q1.w * q2.w;
}

constexpr auto operator*(const Quaternion &a, const Quaternion &b) -> Quaternion
{
    // thanks Harrand!
    return {
        (b.w * a.x) + (b.z * a.y) + (b.y * -a.z) + (b.x * a.w),
        (b.z * -a.x) + (b.w * a.y) + (b.x * a.z) + (b.y * a.w),
        (b.y * a.x) + (b.x * -a.y) + (b.w * a.z) + (b.z * a.w),
        (b.x * -a.x) + (b.y * -a.y) + (b.z * -a.z) + (b.w * a.w)};
}

constexpr auto operator*=(Quaternion &a, const Quaternion &b) -> Quaternion &
{
    a = a * b;
    return a;
}

constexpr auto operator*(const Quaternion &q, float s) -> Quaternion
{
    return {q.x * s, q.y * s, q.z * s, q.w * s};
}

constexpr auto operator*=(Quaternion &q, float s) -> Quaternion &
{
    q = q * s;
    return q;
}

constexpr auto operator*(float s, const Quaternion &q) -> Quaternion
{
    return {q.x * s, q.y * s, q.z * s, q.w * s};
}

constexpr auto operator*=(float s, Quaternion &q) -> Quaternion &
{
    q = q * s;
    return q;
}

constexpr auto operator+(const Quaternion &a, const Quaternion &b) -> Quaternion
{
    return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
}

constexpr auto operator+=(Quaternion &a, const Quaternion &b) -> Quaternion &
{
    a = a + b;
    return a;
}

constexpr auto operator-(const Quaternion &q) -> Quaternion
{
    return {-q.x, -q.y, -q.z, -q.w};
}

constexpr auto Quaternion::slerp(float t, const Quaternion &q1, const Quaternion &q2) -> Quaternion
{
    t = std::clamp(t, 0.0f, 1.0f);

    auto q = q2;
    auto d = std::clamp(dot(q1, q), -1.0f, 1.0f);

    if (d < 0.0f)
    {
        q = -q;
        d = -d;
    }

    const auto theta = std::acos(d);

    static constexpr auto epsilon = 0.001f;

    if (std::abs(theta) < epsilon)
    {
        return {std::lerp(q1.x, q.x, t), std::lerp(q1.y, q.y, t), std::lerp(q1.z, q.z, t), std::lerp(q1.w, q.w, t)};
    }

    return ((std::sin((1.0f - t) * theta) / std::sin(theta)) * q1) + ((std::sin(t * theta) / std::sin(theta)) * q);
}

constexpr auto Quaternion::rotate(const Quaternion &q, const Vector3 &v) -> Vector3
{
    const auto u = Vector3{q.x, q.y, q.z};

    return v + (2.0f * q.w * Vector3::cross(u, v)) + 2.0f * (Vector3::cross(u, Vector3::cross(u, v)));
}

constexpr Quaternion::Quaternion(float yaw, float pitch, float roll)
{
    const auto qx = Quaternion{{1.0f, 0.0f, 0.0f}, pitch};
    const auto qy = Quaternion{{0.0f, 1.0f, 0.0f}, yaw};
    const auto qz = Quaternion{{0.0f, 0.0f, 1.0f}, roll};

    *this = normalise(qz * qy * qx);
}

inline auto Quaternion::to_string() const -> std::string
{
    return std::format("x={} y={} z={} w={}", x, y, z, w);
}

}
