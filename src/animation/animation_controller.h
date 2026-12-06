#pragma once

#include <span>
#include <vector>

#include "animation/animation.h"
#include "animation/skeleton.h"
#include "core/clock.h"
#include "maths/transform.h"

namespace ufps
{

class AnimationController
{
  public:
    constexpr AnimationController(Skeleton const *skeleton, Animation const *animation);

    constexpr auto update(Duration delta) -> void;

    constexpr auto bone_data() const -> std::span<const Transform>;

    constexpr auto parent_transforms() const -> std::span<const Transform>;

  private:
    Duration accumulated_;
    Skeleton const *skeleton_;
    Animation const *animation_;
    std::vector<Transform> bone_data_;
    std::vector<Transform> parent_transforms_;
    std::size_t current_keyframe_;
};

constexpr AnimationController::AnimationController(Skeleton const *skeleton, Animation const *animation)
    : accumulated_{}
    , skeleton_{skeleton}
    , animation_{animation}
    , bone_data_(std::ranges::size(skeleton_->nodes()))
    , parent_transforms_(std::ranges::size(skeleton_->nodes()))
    , current_keyframe_{}
{
    parent_transforms_.front() = skeleton_->nodes()[0zu].bind_local;
    bone_data_[0zu] = parent_transforms_.front() * skeleton_->nodes()[0zu].inverse_bind;
}

constexpr auto AnimationController::update(Duration delta) -> void
{
    accumulated_ += delta;

    auto keyframes_total = 1zu;

    for (const auto &[index, node] : std::views::enumerate(skeleton_->nodes()) | std::views::drop(1zu))
    {
        auto animation_transform = node.bind_local;

        const auto keyframes = animation_->keyframes(node.name);
        if (!std::ranges::empty(keyframes))
        {
            animation_transform = keyframes[current_keyframe_].transform;
            keyframes_total = std::ranges::size(keyframes);
        }

        parent_transforms_[index] = parent_transforms_[*node.parent] * animation_transform;
        bone_data_[index] = parent_transforms_[index] * node.inverse_bind;
    }

    const auto frame_duration = animation_->frame_duration().count();

    while (accumulated_.count() >= frame_duration)
    {
        current_keyframe_ = (current_keyframe_ + 1zu) % keyframes_total;
        accumulated_ -= animation_->frame_duration();
    }
}

constexpr auto AnimationController::bone_data() const -> std::span<const Transform>
{
    return bone_data_;
}

constexpr auto AnimationController::parent_transforms() const -> std::span<const Transform>
{
    return parent_transforms_;
}

}
