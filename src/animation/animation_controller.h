#pragma once

#include <algorithm>
#include <ranges>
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
    enum class TransformSource
    {
        KEYFRAME,
        MANUAL
    };

  public:
    enum class PlayMode
    {
        SINGLE,
        LOOP,
    };

    constexpr AnimationController(Skeleton const *skeleton, Animation const *animation, PlayMode play_mode);

    constexpr auto update(Duration delta) -> void;

    constexpr auto bone_data() const -> std::span<const Transform>;

    constexpr auto parent_transforms() const -> std::span<const Transform>;

    constexpr auto set_parent_transforms(std::span<const Transform> transforms) -> void //
        pre(is_manual_)                                                                 //
        pre(std::ranges::size(transforms) == std::ranges::size(parent_transforms_));

    constexpr auto set_transform(std::size_t index, const Transform &wold_transform) -> void //
        pre(is_manual_)                                                                      //
        pre(index < std::ranges::size(parent_transforms_));

    constexpr auto enable_manual(const Transform &model) -> void;

  private:
    Duration accumulated_;
    Skeleton const *skeleton_;
    Animation const *animation_;
    std::vector<Transform> bone_data_;
    std::vector<Transform> parent_transforms_;
    std::size_t current_keyframe_;
    PlayMode play_mode_;
    bool is_manual_;
    Transform world_to_model_;
    std::vector<TransformSource> transform_source_;
};

constexpr AnimationController::AnimationController(
    Skeleton const *skeleton,
    Animation const *animation,
    PlayMode play_mode)
    : accumulated_{}
    , skeleton_{skeleton}
    , animation_{animation}
    , bone_data_{std::ranges::size(skeleton_->nodes())}
    , parent_transforms_{std::ranges::size(skeleton_->nodes())}
    , current_keyframe_{}
    , play_mode_{play_mode}
    , is_manual_{false}
{
    parent_transforms_.front() = skeleton_->nodes()[0zu].bind_local;
    bone_data_[0zu] = parent_transforms_.front() * skeleton_->nodes()[0zu].inverse_bind;
}

constexpr auto AnimationController::update(Duration delta) -> void
{
    const auto frame_duration = animation_->frame_duration().count();
    const auto keyframes_count = animation_->keyframes_count();

    if (!is_manual_)
    {

        if (play_mode_ == PlayMode::SINGLE && current_keyframe_ == keyframes_count - 1zu)
        {
            return;
        }

        accumulated_ += delta;

        while (accumulated_.count() >= frame_duration)
        {
            ++current_keyframe_;
            accumulated_ -= animation_->frame_duration();

            if (play_mode_ == PlayMode::SINGLE && current_keyframe_ == keyframes_count - 1zu)
            {
                break;
            }

            current_keyframe_ = current_keyframe_ % keyframes_count;
        }
    }

    const auto next_frame = (current_keyframe_ + 1zu) % keyframes_count;
    const auto interp_amount = static_cast<float>(accumulated_.count()) / frame_duration;
    const auto nodes = skeleton_->nodes();

    for (const auto &[index, node] : std::views::enumerate(nodes))
    {
        auto &parent_transform = parent_transforms_[index];

        if (is_manual_ && transform_source_[index] == TransformSource::MANUAL)
        {
            transform_source_[index] = TransformSource::KEYFRAME;
        }
        else if (const auto parent = node.parent; parent)
        {
            auto local = node.bind_local;
            const auto keyframes = animation_->keyframes(node.name);

            if (!std::ranges::empty(keyframes))
            {
                local = Transform::interpolate(
                    interp_amount, keyframes[current_keyframe_].transform, keyframes[next_frame].transform);
            }

            parent_transform = parent_transforms_[*parent] * local;
        }
        else
        {
            parent_transform = node.bind_local;
        }

        bone_data_[index] = parent_transform * node.inverse_bind;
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

constexpr auto AnimationController::set_transform(std::size_t index, const Transform &world_transform) -> void
{
    parent_transforms_[index] = world_to_model_ * world_transform;
    transform_source_[index] = TransformSource::MANUAL;
}

constexpr auto AnimationController::set_parent_transforms(std::span<const Transform> transforms) -> void
{
    std::ranges::copy(transforms, std::ranges::begin(parent_transforms_));
    bone_data_.front() = {};

    for (const auto &[index, node] : std::views::enumerate(skeleton_->nodes()))
    {
        bone_data_[index] = parent_transforms_[index] * node.inverse_bind;
    }
}

constexpr auto AnimationController::enable_manual(const Transform &model) -> void
{
    is_manual_ = true;
    world_to_model_ = Transform::invert(model);
    transform_source_.assign(std::ranges::size(parent_transforms_), TransformSource::MANUAL);
}

}
