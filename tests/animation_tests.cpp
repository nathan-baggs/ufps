#include <algorithm>
#include <array>
#include <chrono>
#include <ranges>
#include <string_view>

#include <gtest/gtest.h>

#include "animation/animation.h"
#include "animation/keyframe.h"
#include "maths/matrix4.h"
#include "maths/transform.h"

using namespace std::literals;

namespace
{

auto build_keyframe(float val) -> ufps::Keyframe
{
    auto arr = std::array<float, 16zu>{};
    std::ranges::fill(arr, val);

    return {.transform = {ufps::Matrix4{arr}}};
}

}

TEST(animation, ctor)
{
    auto a = ufps::Animation{"animation", {}, 1ms};

    ASSERT_EQ(a.name(), "animation");
    ASSERT_TRUE(std::ranges::empty(a.node_names()));
}

TEST(animation, keyframes)
{
    auto a = ufps::Animation{
        "animation",
        {
            {"walk", {build_keyframe(1.0f), build_keyframe(2.0f)}},
            {"run", {build_keyframe(3.0f), build_keyframe(4.0f)}},
        },
        1ms};

    const auto node_names = a.node_names();
    ASSERT_EQ(std::ranges::size(node_names), 2zu);
    ASSERT_TRUE(std::ranges::contains(node_names, "walk"sv));
    ASSERT_TRUE(std::ranges::contains(node_names, "run"sv));

    const auto walk_keyframes = a.keyframes("walk");
    ASSERT_EQ(std::ranges::size(walk_keyframes), 2zu);
    ASSERT_EQ(walk_keyframes[0zu], build_keyframe(1.0f));
    ASSERT_EQ(walk_keyframes[1zu], build_keyframe(2.0f));

    const auto run_keyframes = a.keyframes("run");
    ASSERT_EQ(std::ranges::size(run_keyframes), 2zu);
    ASSERT_EQ(run_keyframes[0zu], build_keyframe(3.0f));
    ASSERT_EQ(run_keyframes[1zu], build_keyframe(4.0f));
}
