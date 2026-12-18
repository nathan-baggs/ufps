#pragma once

#include <functional>
#include <ranges>
#include <span>
#include <string_view>
#include <vector>

#include "animation/keyframe.h"
#include "core/clock.h"
#include "utils/string_map.h"

namespace ufps
{
namespace impl
{
auto all_keyframes_equal_length(const auto &key_frame_data) -> bool
{
    const auto vec_lengths =
        std::views::values(key_frame_data) | std::views::transform([](const auto &e) { return std::ranges::size(e); });

    return std::ranges::adjacent_find(vec_lengths, std::ranges::not_equal_to()) == std::ranges::cend(vec_lengths);
}
}
class Animation
{
  public:
    using KeyframeData = StringMap<std::vector<Keyframe>>;

    Animation(std::string name, KeyframeData keyframe_data, Duration frame_duration) //
        pre(frame_duration.count() > 0)                                              //
        pre(impl::all_keyframes_equal_length(keyframe_data));

    auto name() const -> std::string_view;

    auto keyframes(std::string_view name) const -> std::span<const Keyframe>;

    auto node_names() const -> std::span<const std::string_view>;

    auto frame_duration() const -> Duration;

    auto keyframes_count() const -> std::size_t;

  private:
    std::string name_;
    StringMap<std::vector<Keyframe>> keyframe_data_;
    std::vector<std::string_view> node_names_;
    Duration frame_duration_;
    std::size_t keyframes_count_;
};
}
