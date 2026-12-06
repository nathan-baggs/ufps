#include "animation/animation.h"
#include "animation/keyframe.h"
#include "core/clock.h"

#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{

auto extract_node_names(const auto &keyframe_data) -> std::vector<std::string_view>
{
    return std::views::keys(keyframe_data) | std::views::transform([](const auto &e) { return std::string_view{e}; }) |
           std::ranges::to<std::vector>();
}

auto get_keyframes_count(const auto &keyframe_data) -> std::size_t
{
    const auto values = std::views::values(keyframe_data);
    const auto first = std::ranges::cbegin(values);
    return first == std::ranges::cend(values) ? 0zu : std::ranges::size(*first);
}

}
namespace ufps
{
Animation::Animation(std::string name, KeyframeData keyframe_data, Duration frame_duration)
    : name_{std::move(name)}
    , keyframe_data_{std::move(keyframe_data)}
    , node_names_{extract_node_names(keyframe_data_)}
    , frame_duration_{frame_duration}
    , keyframes_count_{get_keyframes_count(keyframe_data_)}
{
}

auto Animation::name() const -> std::string_view
{
    return name_;
}

auto Animation::keyframes(std::string_view name) const -> std::span<const Keyframe>
{
    auto keyframes = keyframe_data_.find(name);
    return keyframes == std::ranges::cend(keyframe_data_) ? std::span<const Keyframe>{} : keyframes->second;
}

auto Animation::node_names() const -> std::span<const std::string_view>
{
    return node_names_;
}

auto Animation::frame_duration() const -> Duration
{
    return frame_duration_;
}

auto Animation::keyframes_count() const -> std::size_t
{
    return keyframes_count_;
}
}
