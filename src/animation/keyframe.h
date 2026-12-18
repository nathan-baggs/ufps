#pragma once

#include "maths/transform.h"

namespace ufps
{
struct Keyframe
{
    Transform transform;

    constexpr auto operator==(const Keyframe &) const -> bool = default;
};

}
