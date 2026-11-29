#pragma once

#include <array>
#include <contracts>
#include <format>
#include <initializer_list>
#include <ranges>
#include <span>

#include "maths/quaternion.h"
#include "maths/vector3.h"
#include "maths/vector4.h"
#include "utils/error.h"

namespace ufps
{

class Matrix4
{
  public:
    struct Scale
    {
    };

    constexpr Matrix4();

    explicit constexpr Matrix4(std::initializer_list<float> il);

    explicit constexpr Matrix4(const std::array<float, 16u> &elements);

    explicit constexpr Matrix4(std::span<const float> elements);

    explicit constexpr Matrix4(const Vector3 &translation);

    constexpr Matrix4(const Vector3 &scale, Scale);

    constexpr Matrix4(const Quaternion &rotation);

    constexpr Matrix4(const Vector3 &translation, const Vector3 &scale);

    static constexpr auto look_at(const Vector3 &eye, const Vector3 &look_at, const Vector3 &up) -> Matrix4;

    static constexpr auto perspective(float fov, float width, float height, float near_plane, float far_plane)
        -> Matrix4;
    static constexpr auto orthographic(float width, float height, float depth) -> Matrix4;

    static constexpr auto invert(const Matrix4 &matrix) -> Matrix4;

    static constexpr auto transpose(Matrix4 matrix) -> Matrix4;

    template <class Self>
    constexpr auto data(this Self &&self)
    {
        using SpanType = std::conditional_t< //
            std::is_const_v<std::remove_reference_t<Self>>,//
            std::span<const float>,//
            std::span<float>>;

        return SpanType(self.elements_.data(), std::ranges::size(self.elements_));
    }

    constexpr auto operator[](this auto &&self, std::size_t index) -> auto &
    {
        return self.elements_[index];
    }

    friend constexpr auto operator*=(Matrix4 &m1, const Matrix4 &m2) -> Matrix4 &;
    friend constexpr auto operator*(const Matrix4 &m1, const Vector4 &v) -> Vector4;

    constexpr auto operator==(const Matrix4 &) const -> bool = default;

    auto to_string() const -> std::string;

  private:
    std::array<float, 16u> elements_;
};

constexpr Matrix4::Matrix4()
    : elements_({
          1.0f,
          0.0f,
          0.0f,
          0.0f,
          0.0f,
          1.0f,
          0.0f,
          0.0f,
          0.0f,
          0.0f,
          1.0f,
          0.0f,
          0.0f,
          0.0f,
          0.0f,
          1.0f,
      })
{
}

constexpr Matrix4::Matrix4(std::initializer_list<float> il)
    : Matrix4{std::span<const float>{std::move(il)}}
{
}

constexpr Matrix4::Matrix4(const std::array<float, 16u> &elements)
    : Matrix4{std::span<const float>{elements}}
{
}

constexpr Matrix4::Matrix4(std::span<const float> elements)
    : Matrix4{}
{
    ensure(elements.size() == 16u, "not enough elements");
    std::ranges::copy(elements, std::ranges::begin(elements_));
}

constexpr Matrix4::Matrix4(const Vector3 &translation)
    : elements_({
          1.0f,
          0.0f,
          0.0f,
          0.0f,
          0.0f,
          1.0f,
          0.0f,
          0.0f,
          0.0f,
          0.0f,
          1.0f,
          0.0f,
          translation.x,
          translation.y,
          translation.z,
          1.0f,
      })
{
}

constexpr Matrix4::Matrix4(const Vector3 &scale, Scale)
    : elements_({
          scale.x,
          0.0f,
          0.0f,
          0.0f,
          0.0f,
          scale.y,
          0.0f,
          0.0f,
          0.0f,
          0.0f,
          scale.z,
          0.0f,
          0.0f,
          0.0f,
          0.0f,
          1.0f,
      })
{
}

constexpr Matrix4::Matrix4(const Quaternion &rotation)
    : Matrix4{}
{
    elements_[0] = 1.0f - 2.0f * rotation.y * rotation.y - 2.0f * rotation.z * rotation.z;
    elements_[1] = 2.0f * rotation.x * rotation.y + 2.0f * rotation.z * rotation.w;
    elements_[2] = 2.0f * rotation.x * rotation.z - 2.0f * rotation.y * rotation.w;

    elements_[4] = 2.0f * rotation.x * rotation.y - 2.0f * rotation.z * rotation.w;
    elements_[5] = 1.0f - 2.0f * rotation.x * rotation.x - 2.0f * rotation.z * rotation.z;
    elements_[6] = 2.0f * rotation.y * rotation.z + 2.0f * rotation.x * rotation.w;

    elements_[8] = 2.0f * rotation.x * rotation.z + 2.0f * rotation.y * rotation.w;
    elements_[9] = 2.0f * rotation.y * rotation.z - 2.0f * rotation.x * rotation.w;
    elements_[10] = 1.0f - 2.0f * rotation.x * rotation.x - 2.0f * rotation.y * rotation.y;
}

constexpr Matrix4::Matrix4(const Vector3 &translation, const Vector3 &scale)
    : elements_({
          scale.x,
          0.0f,
          0.0f,
          0.0f,
          0.0f,
          scale.y,
          0.0f,
          0.0f,
          0.0f,
          0.0f,
          scale.z,
          0.0f,
          translation.x,
          translation.y,
          translation.z,
          1.0f,
      })
{
}

constexpr auto operator*=(Matrix4 &m1, const Matrix4 &m2) -> Matrix4 &
{
    auto result = Matrix4{};
    for (auto i = 0u; i < 4u; ++i)
    {
        for (auto j = 0u; j < 4u; ++j)
        {
            auto sum = 0.0f;
            for (auto k = 0u; k < 4u; ++k)
            {
                sum += m1.elements_[i + k * 4] * m2.elements_[k + j * 4];
            }
            result.elements_[i + j * 4] = sum;
        }
    }

    m1 = result;
    return m1;
}

constexpr auto operator*(const Matrix4 &m1, const Matrix4 &m2) -> Matrix4
{
    auto tmp{m1};
    return tmp *= m2;
}

constexpr auto Matrix4::look_at(const Vector3 &eye, const Vector3 &look_at, const Vector3 &up) -> Matrix4
{
    const auto f = Vector3::normalise(look_at - eye);
    const auto up_normalised = Vector3::normalise(up);

    const auto s = Vector3::normalise(Vector3::cross(f, up_normalised));
    const auto u = Vector3::normalise(Vector3::cross(s, f));

    auto m = Matrix4{};
    m.elements_ = {{s.x, u.x, -f.x, 0.0f, s.y, u.y, -f.y, 0.0f, s.z, u.z, -f.z, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}};

    return m * Matrix4{-eye};
}

constexpr auto Matrix4::perspective(float fov, float width, float height, float near_plane, float far_plane) -> Matrix4
{
    Matrix4 m;

    const auto aspect_ratio = width / height;
    const auto tmp = std::tan(fov / 2.0f);
    const auto t = tmp * near_plane;
    const auto b = -t;
    const auto r = t * aspect_ratio;
    const auto l = b * aspect_ratio;

    m.elements_ = {
        {(2.0f * near_plane) / (r - l),
         0.0f,
         0.0f,
         0.0f,
         0.0f,
         (2.0f * near_plane) / (t - b),
         0.0f,
         0.0f,
         (r + l) / (r - l),
         (t + b) / (t - b),
         -(far_plane + near_plane) / (far_plane - near_plane),
         -1.0f,
         0.0f,
         0.0f,
         -(2.0f * far_plane * near_plane) / (far_plane - near_plane),
         0.0f}};
    return m;
}

constexpr auto Matrix4::orthographic(float width, float height, float depth) -> Matrix4
{
    const auto right = width / 2.0f;
    const auto left = -right;
    const auto top = height / 2.0f;
    const auto bottom = -top;
    const auto far_p = depth;
    const auto near_p = 0.0f;

    auto m = Matrix4{};
    m.elements_ = {
        {2.0f / (right - left),
         0.0f,
         0.0f,
         0.0f,
         0.0f,
         2.0f / (top - bottom),
         0.0f,
         0.0f,
         0.0f,
         0.0f,
         -2.0f / (far_p - near_p),
         0.0f,
         -(right + left) / (right - left),
         -(top + bottom) / (top - bottom),
         -(far_p + near_p) / (far_p - near_p),
         1.0f}};

    return m;
}

constexpr auto Matrix4::invert(const Matrix4 &matrix) -> Matrix4
{
    const auto &m = matrix.elements_;
    auto result = Matrix4{};
    auto &inv = result.elements_;

    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] +
             m[13] * m[6] * m[11] - m[13] * m[7] * m[10];

    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] -
             m[13] * m[2] * m[11] + m[13] * m[3] * m[10];

    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] +
             m[13] * m[2] * m[7] - m[13] * m[3] * m[6];

    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] -
             m[9] * m[2] * m[7] + m[9] * m[3] * m[6];

    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] -
             m[12] * m[6] * m[11] + m[12] * m[7] * m[10];

    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] +
             m[12] * m[2] * m[11] - m[12] * m[3] * m[10];

    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] -
             m[12] * m[2] * m[7] + m[12] * m[3] * m[6];

    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] +
             m[8] * m[2] * m[7] - m[8] * m[3] * m[6];

    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] +
             m[12] * m[5] * m[11] - m[12] * m[7] * m[9];

    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] -
             m[12] * m[1] * m[11] + m[12] * m[3] * m[9];

    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] +
              m[12] * m[1] * m[7] - m[12] * m[3] * m[5];

    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] -
              m[8] * m[1] * m[7] + m[8] * m[3] * m[5];

    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] -
              m[12] * m[5] * m[10] + m[12] * m[6] * m[9];

    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] +
              m[12] * m[1] * m[10] - m[12] * m[2] * m[9];

    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] -
              m[12] * m[1] * m[6] + m[12] * m[2] * m[5];

    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] -
              m[8] * m[2] * m[5];

    auto det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    contract_assert(det != 0.0f);

    det = 1.0f / det;

    for (auto &x : inv)
    {
        x *= det;
    }

    return result;
}

constexpr auto Matrix4::transpose(Matrix4 matrix) -> Matrix4
{
    std::ranges::swap(matrix[1zu], matrix[4zu]);
    std::ranges::swap(matrix[2zu], matrix[8zu]);
    std::ranges::swap(matrix[3zu], matrix[12zu]);
    std::ranges::swap(matrix[6zu], matrix[9zu]);
    std::ranges::swap(matrix[7zu], matrix[13zu]);
    std::ranges::swap(matrix[11zu], matrix[14zu]);

    return matrix;
}

constexpr auto operator*(const Matrix4 &m1, const Vector4 &v) -> Vector4
{
    auto result = Vector4{};

    result.x = m1.elements_[0] * v.x + m1.elements_[4] * v.y + m1.elements_[8] * v.z + m1.elements_[12] * v.w;
    result.y = m1.elements_[1] * v.x + m1.elements_[5] * v.y + m1.elements_[9] * v.z + m1.elements_[13] * v.w;
    result.z = m1.elements_[2] * v.x + m1.elements_[6] * v.y + m1.elements_[10] * v.z + m1.elements_[14] * v.w;
    result.w = m1.elements_[3] * v.x + m1.elements_[7] * v.y + m1.elements_[11] * v.z + m1.elements_[15] * v.w;

    return result;
}

inline auto Matrix4::to_string() const -> std::string
{
    const auto *d = data().data();
    return std::format(
        "{} {} {} {}\n{} {} {} {}\n{} {} {} {}\n{} {} {} {}",
        d[0],
        d[4],
        d[8],
        d[12],
        d[1],
        d[5],
        d[9],
        d[13],
        d[2],
        d[6],
        d[10],
        d[14],
        d[3],
        d[7],
        d[11],
        d[15]);
}
}
