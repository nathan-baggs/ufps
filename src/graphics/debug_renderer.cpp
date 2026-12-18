#include "graphics/debug_renderer.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <meta>
#include <optional>
#include <ranges>
#include <ratio>
#include <string>
#include <utility>
#include <variant>

#include <imgui.h>

#include <ImGuizmo.h>
#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_win32.h>
#include <windows.h>

#include "animation/skeleton_manager.h"
#include "core/camera_manager.h"
#include "core/entity_manager.h"
#include "core/light_manager.h"
#include "core/player_actor.h"
#include "core/render_entity_manager.h"
#include "core/scene.h"
#include "core/service_locator.h"
#include "events/key.h"
#include "events/mouse_button_event.h"
#include "graphics/colour.h"
#include "graphics/debug_layer.h"
#include "graphics/line_data.h"
#include "graphics/mesh_manager.h"
#include "graphics/opengl.h"
#include "graphics/point_light.h"
#include "graphics/texture_manager.h"
#include "graphics/utils.h"
#include "graphics/window.h"
#include "maths/aabb.h"
#include "maths/bounded_number.h"
#include "maths/matrix4.h"
#include "maths/ray.h"
#include "maths/transform.h"
#include "maths/vector3.h"
#include "maths/vector4.h"
#include "memory/metrics.h"
#include "physics/physics_debug_renderer.h"
#include "physics/physics_layers.h"
#include "physics/physics_system.h"
#include "serialisation/yaml_serialiser.h"
#include "utils/log.h"

using namespace std::literals;

namespace
{

static constexpr auto debug_light_scale = 0.25f;

[[maybe_unused]] auto screen_ray(
    const ufps::MouseButtonEvent &evt,
    const ufps::Window &window,
    const ufps::Camera &camera) -> ufps::Ray
{
    const auto x = 2.0f * evt.x() / window.render_width() - 1.0f;
    const auto y = 1.0f - 2.0f * evt.y() / window.render_height();
    const auto ray_clip = ufps::Vector4{x, y, -1.0f, 1.0f};

    const auto inv_proj = ufps::Matrix4::invert(camera.data().projection);
    auto ray_eye = inv_proj * ray_clip;
    ray_eye.z = -1.0f;
    ray_eye.w = 0.0f;

    const auto inv_view = ufps::Matrix4::invert(camera.data().view);
    const auto dir_ws = ufps::Vector3::normalise(ufps::Vector3{inv_view * ray_eye});
    const auto origin_ws = ufps::Vector3{inv_view[12], inv_view[13], inv_view[14]};

    return {origin_ws, dir_ws};
}

template <float Min, float Max>
auto create_debug_controller(const std::string &label, ufps::BoundedFloat<Min, Max> &value) -> bool
{
    return ::ImGui::SliderFloat(label.c_str(), &value, Min, Max);
}

template <std::uint32_t Min, std::uint32_t Max>
auto create_debug_controller(const std::string &label, ufps::BoundedUint32<Min, Max> &value) -> bool
{
    auto v = static_cast<int>(*value);

    if (::ImGui::SliderInt(label.c_str(), &v, Min, Max))
    {
        value = static_cast<std::uint32_t>(v);
        return true;
    }

    return false;
}

auto create_debug_controller(const std::string &label, ufps::Colour &value) -> void
{
    float v[3]{};
    std::memcpy(v, &value, sizeof(v));

    if (::ImGui::ColorPicker3(label.c_str(), v))
    {
        std::memcpy(&value, v, sizeof(value));
    }
}

auto create_debug_controller(const std::string &, const ufps::Matrix4 &value) -> void
{
    ::ImGui::BeginTable(
        "transform", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit);

    for (auto row = 0; row < 4; ++row)
    {
        ::ImGui::TableNextRow();
        for (auto col = 0; col < 4; ++col)
        {
            ::ImGui::TableSetColumnIndex(col);
            ::ImGui::Text("%0.2f", value[col * 4 + row]);
        }
    }

    ::ImGui::EndTable();
}

}

namespace ufps
{
DebugRenderer::DebugRenderer(const Window &window, PlayerActor &player_actor)
    : Renderer{window}
    , enabled_{false}
    , snap_enabled_{false}
    , click_{}
    , selected_{std::monostate{}}
    , highlight_render_entity_{}
    , player_actor_{player_actor}
    , update_game_{}
{
    IMGUI_CHECKVERSION();
    ::ImGui::CreateContext();
    auto &io = ::ImGui::GetIO();

    io.ConfigFlags |= ::ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ::ImGuiConfigFlags_NavEnableGamepad;
    io.ConfigFlags |= ::ImGuiConfigFlags_DockingEnable;
    ::ShowCursor(true);
    io.MouseDrawCursor = io.WantCaptureMouse;

    ::ImGui::StyleColorsDark();

    ::ImGui_ImplWin32_InitForOpenGL(window.native_handle());
    ::ImGui_ImplOpenGL3_Init();
}

DebugRenderer::~DebugRenderer()
{
    ::ImGui_ImplOpenGL3_Shutdown();
    ::ImGui_ImplWin32_Shutdown();
    ::ImGui::DestroyContext();
}

auto DebugRenderer::post_render(Scene &scene, const Camera &camera) -> void
{
    Renderer::post_render(scene, camera);

    if (!enabled_)
    {
        return;
    }

    auto &&[em, rem, mm, lm, ps, cm, dl] = services<
        EntityManager,
        RenderEntityManager,
        MeshManager,
        LightManager,
        PhysicsSystem,
        CameraManager,
        DebugLayer>();

    if (std::holds_alternative<EntityHandle>(selected_))
    {
        const auto selected_entity = std::get<EntityHandle>(selected_);
        auto entity = em[selected_entity];
        contract_assert(entity);

        for (const auto &e : entity->render_entities())
        {
            auto render_entity = rem[e];
            contract_assert(render_entity);

            const auto colour = e == highlight_render_entity_ ? colours::magenta : Colour{0.0f, 0.2f, 0.0f};

            dl.push_aabb(render_entity->aabb(), entity->transform(), colour, DebugType::ENTITY);
        }

        const auto colour = selected_entity == highlight_entity_ ? colours::magenta : colours::green;
        dl.push_aabb(entity->aabb(), entity->transform(), colour, DebugType::ENTITY);
    }

    if (highlight_entity_)
    {
        auto entity = em[highlight_entity_];
        contract_assert(entity);
        dl.push_aabb(entity->aabb(), entity->transform(), colours::magenta, DebugType::ENTITY);
    }

    if (highlight_rigid_body_)
    {
        const auto rb = ps[highlight_rigid_body_];
        contract_assert(rb);
        dl.push_aabb({.min = {-1.0f}, .max = {1.0f}}, rb->transform(), colours::magenta, DebugType::PHYSICS);
    }

    for (const auto &light : lm.data())
    {
        const auto light_transform = Transform{light.position, {debug_light_scale}, {}};
        dl.push_cube(light_transform, light.colour, DebugType::LIGHT);
    }

    for (const auto entity_handle : scene.all_entities())
    {
        const auto entity = em[entity_handle];
        if (!entity)
        {
            continue;
        }

        if (entity->name() == "flycam")
        {
            continue;
        }

        const auto light_transform = Transform{entity->transform().position, {debug_light_scale / 4.0f}, {}};
        dl.push_cube(light_transform, colours::yellow, DebugType::LIGHT);

        const auto camera = cm[entity->camera()];
        if (camera)
        {
            const auto camera_transform =
                Transform{camera->transform().position, {debug_light_scale / 4.0f}, camera->transform().rotation};
            dl.push_cube(camera_transform, colours::azure, DebugType::CAMERA);
            dl.push_frustrum(*camera, colours::azure, DebugType::CAMERA);
        }
    }

    execute_debug_layer(DebugLayerType::DEBUG);

    auto &io = ::ImGui::GetIO();

    ::ImGui_ImplOpenGL3_NewFrame();
    ::ImGui_ImplWin32_NewFrame();
    ::ImGui::NewFrame();

    ::ImGuizmo::SetOrthographic(false);
    ::ImGuizmo::BeginFrame();
    ::ImGuizmo::Enable(true);
    ::ImGuizmo::SetRect(0, 0, io.DisplaySize.x, io.DisplaySize.y);

    ::ImGui::DockSpaceOverViewport(0, ::ImGui::GetMainViewport(), ::ImGuiDockNodeFlags_PassthruCentralNode);

    draw_post_processing_window(scene);
    draw_scene(scene, camera);
    draw_logs();
    draw_bloom_mips();
    draw_render_targets();
    draw_metrics();
    draw_inspector(scene);
    draw_gizmo(scene, camera);
    draw_player_info();
    draw_debug_controls();

    static auto first = false;
    if (!first)
    {
        ::ImGui::SetWindowFocus("Render Targets");
        ::ImGui::SetWindowFocus("Scene");
        first = true;
    }

    ::ImGui::Render();
    ::ImGui_ImplOpenGL3_RenderDrawData(::ImGui::GetDrawData());

    if (click_)
    {
        const auto pick_ray = screen_ray(*click_, window_, camera);
        auto intersection = ps.cast_ray(pick_ray);
        selected_ = intersection ? SelectedType{intersection->entity} : SelectedType{std::monostate{}};

        for (const auto &light_handle : lm.handles())
        {
            const auto light = lm[light_handle];

            if (!light)
            {
                continue;
            }

            const auto light_transform = Transform{light->position, {debug_light_scale}, {}};
            const auto light_model = Matrix4{light_transform};

            const auto debug_light_aabb = ufps::AABB{
                .min = light_model * Vector4{-1.0f, -1.0f, -1.0f, 1.0f},
                .max = light_model * Vector4{1.0f},
            };

            if (const auto light_intersection = intersect(pick_ray, debug_light_aabb); light_intersection)
            {
                if (!intersection || light_intersection < intersection->distance)
                {
                    selected_ = light_handle;
                }
            }
        }

        for (const auto entity_handle : scene.all_entities())
        {
            const auto entity = em[entity_handle];
            if (!entity)
            {
                continue;
            }

            if (entity->name() == "flycam")
            {
                continue;
            }

            const auto entity_transform = Transform{entity->transform().position, {debug_light_scale / 4.0f}, {}};
            const auto entity_model = Matrix4{entity_transform};

            const auto debug_entity_aabb = ufps::AABB{
                .min = entity_model * Vector4{-1.0f, -1.0f, -1.0f, 1.0f},
                .max = entity_model * Vector4{1.0f},
            };

            if (const auto entity_intersection = intersect(pick_ray, debug_entity_aabb); entity_intersection)
            {
                if (!intersection || entity_intersection < intersection->distance)
                {
                    selected_ = entity_handle;
                }
            }

            const auto camera = cm[entity->camera()];
            if (camera)
            {
                const auto camera_transform = Transform{camera->transform().position, {debug_light_scale / 4.0f}, {}};
                const auto camera_model = Matrix4{camera_transform};
                const auto debug_entity_aabb = ufps::AABB{
                    .min = camera_model * Vector4{-1.0f, -1.0f, -1.0f, 1.0f},
                    .max = camera_model * Vector4{1.0f},
                };

                if (const auto camera_intersection = intersect(pick_ray, debug_entity_aabb); camera_intersection)
                {
                    if (!intersection || camera_intersection < intersection->distance)
                    {
                        selected_ = entity->camera();
                    }
                }
            }
        }

        click_.reset();
    }
}

auto DebugRenderer::add_mouse_event(const MouseButtonEvent &evt) -> void
{
    auto &io = ::ImGui::GetIO();
    const auto imgui_mouse_button = evt.button() == MouseButton::LEFT ? 0 : 1;
    io.AddMouseButtonEvent(imgui_mouse_button, evt.state() == MouseButtonState::DOWN);

    if (!io.WantCaptureMouse)
    {
        click_ = evt;
    }
}

auto DebugRenderer::add_key_event(const KeyEvent &evt) -> void
{
    auto &io = ::ImGui::GetIO();

    if (evt.state() == KeyState::DOWN)
    {
        ::BYTE key_state[256] = {};
        ::GetKeyboardState(key_state);

        const auto scan_code = ::MapVirtualKeyA(std::to_underlying(evt.key()), MAPVK_VK_TO_VSC);
        auto chr = ::WORD{};
        if (::ToAscii(std::to_underlying(evt.key()), scan_code, key_state, &chr, 0) == 1)
        {
            io.AddInputCharacter(chr);
        }
    }

    switch (evt.key())
    {
        using enum Key;

        case BACKSPACE: io.AddKeyEvent(::ImGuiKey_Backspace, evt.state() == KeyState::DOWN); break;
        default: break;
    }
}

auto DebugRenderer::add_mouse_wheel_event(const MouseWheelEvent &evt) -> void
{
    auto &io = ::ImGui::GetIO();
    io.AddMouseWheelEvent(0.0f, evt.delta_y());
}

auto DebugRenderer::set_enabled(bool enabled) -> void
{
    enabled_ = enabled;
    enable_post_processing_ = !enabled_;
}

auto DebugRenderer::set_update_game_flag(bool *update_game) -> void
{
    update_game_ = update_game;
}

auto DebugRenderer::draw_post_processing_window(Scene &scene) -> void
{
    auto &options = scene.post_processing_options();

    if (::ImGui::Begin("Post Processing"))
    {
        ::ImGui::PushID("post_processing");

        ::ImGui::Checkbox("enable post processing", std::addressof(enable_post_processing_));

        if (::ImGui::CollapsingHeader("Tone Map Options"))
        {
            ::ImGui::PushID("tone_map_options");

            create_debug_controller("max_brightness", options.tone_map_options.max_brightness);
            create_debug_controller("contrast", options.tone_map_options.contrast);
            create_debug_controller("linear_section_start", options.tone_map_options.linear_section_start);
            create_debug_controller("linear_section_length", options.tone_map_options.linear_section_length);
            create_debug_controller("black_tightness", options.tone_map_options.black_tightness);
            create_debug_controller("pedestal", options.tone_map_options.pedestal);
            create_debug_controller("gamma", options.tone_map_options.gamma);

            ::ImGui::PopID();
        }

        if (::ImGui::CollapsingHeader("SSAO Options"))
        {
            ::ImGui::PushID("ssao_options");

            ::ImGui::Checkbox("enabled", std::addressof(options.ssao_options.enabled));
            create_debug_controller("sample_count", options.ssao_options.sample_count);
            create_debug_controller("radius", options.ssao_options.radius);
            create_debug_controller("bias", options.ssao_options.bias);
            create_debug_controller("power", options.ssao_options.power);

            ::ImGui::PopID();
        }

        if (::ImGui::CollapsingHeader("Bloom Options"))
        {
            ::ImGui::PushID("bloom_options");

            create_debug_controller("filter_radius", options.bloom_options.filter_radius);
            create_debug_controller("mix_amount", options.bloom_options.mix_amount);
            create_debug_controller("threshold", options.bloom_options.threshold);

            ::ImGui::PopID();
        }

        if (::ImGui::CollapsingHeader("Fog Options"))
        {
            ::ImGui::PushID("fog_options");

            create_debug_controller("colour", options.fog_options.colour);
            create_debug_controller("density", options.fog_options.density);

            ::ImGui::PopID();
        }

        if (::ImGui::CollapsingHeader("Chromatci Aberration Options"))
        {
            ::ImGui::PushID("chromatic_aberration_options");

            create_debug_controller("red", options.chromatic_aberration_options.red_offset);
            create_debug_controller("green", options.chromatic_aberration_options.green_offset);
            create_debug_controller("blue", options.chromatic_aberration_options.blue_offset);
            create_debug_controller("strength", options.chromatic_aberration_options.strength);

            ::ImGui::PopID();
        }

        if (::ImGui::CollapsingHeader("Vignette Options"))
        {
            ::ImGui::PushID("vignette_options");

            create_debug_controller("colour", options.vignette_options.colour);
            create_debug_controller("strength", options.vignette_options.strength);
            create_debug_controller("feather", options.vignette_options.feather);

            ::ImGui::PopID();
        }

        if (::ImGui::CollapsingHeader("Film Grain Options"))
        {
            ::ImGui::PushID("film_grain_options");

            create_debug_controller("strength", options.film_grain_options.strength);

            ::ImGui::PopID();
        }

        ::ImGui::PopID();
    }
    ::ImGui::End();
}

auto DebugRenderer::draw_scene(Scene &scene, const Camera &camera) -> void
{
    const auto &[em, ps] = services<EntityManager, PhysicsSystem>();

    if (::ImGui::Begin("Scene"))
    {
        ::ImGui::PushID("scene");

        if (::ImGui::Button("Save"))
        {
            const auto scene_yaml = ufps::yaml::serialise(scene.description());
            contract_assert(scene_yaml);
            auto out = std::ofstream("scene.yaml");

            out << *scene_yaml;
        }

        auto gravity = ps.gravity();
        auto gravity_y = BoundedFloat<-10.0f, 0.0f>(gravity.y);

        if (create_debug_controller("gravity", gravity_y))
        {
            gravity.y = gravity_y;
            ps.set_gravity(gravity);
        }

        if (update_game_)
        {
            ::ImGui::Checkbox("Run game", update_game_);
        }

        if (::ImGui::Button("Add Entity"))
        {
            static auto counter = std::ranges::size(scene.all_entities());
            const auto handle = em.insert({std::format("entity_{}", counter++), EntityType::STATIC, {}, {}});
            scene.add(handle);
            selected_ = handle;
        }

        ::ImGui::Text("ambient");
        create_debug_controller("ambient", scene.ambient_light());
        ::ImGui::Text("camera_view");
        create_debug_controller("camera_view", camera.data().view);

        ::ImGui::Text("entities");
        const auto entities = scene.all_entities() |
                              std::views::transform(
                                  [&](const auto &e)
                                  {
                                      const auto entity = em[e];
                                      contract_assert(entity);
                                      return std::make_tuple(entity->name(), e);
                                  }) |
                              std::ranges::to<std::vector>();

        if (::ImGui::BeginListBox("entities"))
        {
            static auto selected_index = std::optional<std::size_t>{};

            auto to_highlight = EntityHandle{};

            for (const auto &[index, entity] : std::views::enumerate(entities))
            {
                const auto &[name, handle] = entity;
                const auto is_selected = selected_index == index;
                const auto flags = is_selected ? ::ImGuiSelectableFlags_Highlight : 0;

                if (::ImGui::Selectable(name.data(), is_selected, flags))
                {
                    selected_index = index;
                    selected_ = handle;
                }

                if (::ImGui::IsItemHovered())
                {
                    to_highlight = handle;
                }

                if (is_selected)
                {
                    ::ImGui::SetItemDefaultFocus();
                }
            }

            highlight_entity_ = to_highlight;

            ::ImGui::EndListBox();
        }

        auto average_luminance = 0.0f;
        ::glGetNamedBufferSubData(
            average_luminance_buffer_.native_handle(), 0, sizeof(average_luminance), &average_luminance);

        std::uint32_t histogram[256]{};
        ::glGetNamedBufferSubData(luminance_histogram_buffer_.native_handle(), 0, sizeof(histogram), &histogram);

        const auto scaled_histogram =
            histogram | std::views::transform([](const auto e) { return std::log2(static_cast<float>(e) + 1.0f); }) |
            std::ranges::to<std::vector>();

        ::ImGui::LabelText("average_luminance", "%0.2f", average_luminance);
        ::ImGui::PlotHistogram(
            "luminance_histogram",
            scaled_histogram.data(),
            256,
            0,
            nullptr,
            0.0f,
            std::ranges::max(scaled_histogram),
            ::ImVec2(::ImGui::GetContentRegionAvail().x, 150.0f));

        ::ImGui::PopID();
    }
    ::ImGui::End();
}

auto DebugRenderer::draw_logs() -> void
{
    if (::ImGui::Begin("Logs"))
    {
        ::ImGui::PushID("logs");

        static auto auto_scroll = true;
        static auto force_scroll_to_bottom = false;
        if (::ImGui::Checkbox("auto scroll", &auto_scroll))
        {
            if (auto_scroll)
            {
                force_scroll_to_bottom = auto_scroll;
            }
        }

        ::ImGui::BeginChild("log output");

        if (auto_scroll && !force_scroll_to_bottom)
        {
            const auto scroll_max = ::ImGui::GetScrollMaxY();
            const auto scroll_current = ::ImGui::GetScrollY();

            if (scroll_max > 0.0f && scroll_current < scroll_max)
            {
                auto_scroll = false;
            }
        }

        for (const auto &line : ufps::log::history)
        {
            switch (line[1])
            {
                case 'D': ::ImGui::TextColored({0.0f, 0.5f, 1.0f, 1.0f}, "%s", line.c_str()); break;
                case 'I': ::ImGui::TextColored({1.0f, 1.0f, 1.0f, 1.0f}, "%s", line.c_str()); break;
                case 'W': ::ImGui::TextColored({1.0f, 1.0f, 0.0f, 1.0f}, "%s", line.c_str()); break;
                case 'E': ::ImGui::TextColored({1.0f, 0.0f, 0.0f, 1.0f}, "%s", line.c_str()); break;
                default: ::ImGui::TextColored({1.0f, 0.412f, 0.706f, 1.0f}, "%s", line.c_str()); break;
            }
        }

        if (auto_scroll)
        {
            ::ImGui::SetScrollHereY(1.0f);
        }

        ::ImGui::EndChild();

        force_scroll_to_bottom = false;

        ::ImGui::PopID();
    }

    ::ImGui::End();
}

auto DebugRenderer::draw_bloom_mips() -> void
{
    auto &tm = service<TextureManager>();

    if (::ImGui::Begin("Bloom Mips"))
    {
        ::ImGui::PushID("bloom_mips");

        static constexpr auto width = 175.0f;
        const auto aspect_ratio =
            static_cast<float>(window_.render_width()) / static_cast<float>(window_.render_height());

        for (const auto &mip : bloom_mips_)
        {
            ::ImGui::Image(
                tm.texture(mip.colour_texture_bindless_handle_0)->native_handle(),
                ::ImVec2(width * aspect_ratio, width),
                ::ImVec2(0.0f, 1.0f),
                ::ImVec2(1.0f, 0.0f));
            ::ImGui::SameLine();
        }

        ::ImGui::PopID();
    }

    ::ImGui::End();
}

auto DebugRenderer::draw_render_targets() -> void
{
    auto &tm = service<TextureManager>();

    if (::ImGui::Begin("Render Targets"))
    {
        ::ImGui::PushID("render_targets");

        static constexpr auto width = 175.0f;
        const auto aspect_ratio =
            static_cast<float>(window_.render_width()) / static_cast<float>(window_.render_height());

        ::ImGui::Image(
            tm.texture(ssao_blur_rt_.colour_texture_bindless_handle_0)->native_handle(),
            ::ImVec2(width * aspect_ratio, width),
            ::ImVec2(0.0f, 1.0f),
            ::ImVec2(1.0f, 0.0f));
        ::ImGui::SameLine();

        ::ImGui::Image(
            tm.texture(gbuffer_rt_.colour_texture_bindless_handle_0)->native_handle(),
            ::ImVec2(width * aspect_ratio, width),
            ::ImVec2(0.0f, 1.0f),
            ::ImVec2(1.0f, 0.0f));
        ::ImGui::SameLine();

        ::ImGui::Image(
            tm.texture(gbuffer_rt_.colour_texture_bindless_handle_1)->native_handle(),
            ::ImVec2(width * aspect_ratio, width),
            ::ImVec2(0.0f, 1.0f),
            ::ImVec2(1.0f, 0.0f));
        ::ImGui::SameLine();

        ::ImGui::Image(
            tm.texture(gbuffer_rt_.colour_texture_bindless_handle_2)->native_handle(),
            ::ImVec2(width * aspect_ratio, width),
            ::ImVec2(0.0f, 1.0f),
            ::ImVec2(1.0f, 0.0f));
        ::ImGui::SameLine();

        ::ImGui::Image(
            tm.texture(gbuffer_rt_.colour_texture_bindless_handle_3)->native_handle(),
            ::ImVec2(width * aspect_ratio, width),
            ::ImVec2(0.0f, 1.0f),
            ::ImVec2(1.0f, 0.0f));
        ::ImGui::SameLine();

        ::ImGui::Image(
            tm.texture(gbuffer_rt_.depth_texture_bindless_handle)->native_handle(),
            ::ImVec2(width * aspect_ratio, width),
            ::ImVec2(0.0f, 1.0f),
            ::ImVec2(1.0f, 0.0f));
        ::ImGui::SameLine();

        ::ImGui::PopID();
    }

    ::ImGui::End();
}

auto DebugRenderer::draw_metrics() -> void
{
    if (::ImGui::Begin("Metrics"))
    {
        ::ImGui::PushID("metrics");

        static auto frame_allocations = std::vector<float>(1000u);
        frame_allocations.erase(std::ranges::begin(frame_allocations));
        frame_allocations.push_back(static_cast<float>(metrics().frame_allocated_bytes / 1024.0f));

        ::ImGui::PlotLines(
            "frame allocations",
            frame_allocations.data(),
            frame_allocations.size(),
            0,
            nullptr,
            0.0f,
            std::numeric_limits<float>::max(),
            ::ImVec2(0.0f, 80.0f));

        const auto m = metrics();

        ::ImGui::LabelText("total_allocation_count", "%zu", m.total_allocation_count);
        ::ImGui::LabelText("live_allocation_count", "%zu", m.live_allocation_count);
        ::ImGui::LabelText("total_allocated_bytes", "%zu", m.total_allocated_bytes);
        ::ImGui::LabelText("live_allocated_bytes", "%zu", m.live_allocated_bytes);
        ::ImGui::LabelText("frame_allocated_bytes", "%zu", m.frame_allocated_bytes);

        ::ImGui::PopID();
    }

    ::ImGui::End();
}

auto DebugRenderer::draw_inspector(Scene &scene) -> void
{
    if (!std::holds_alternative<std::monostate>(selected_))
    {
        ::ImGui::Begin("Inspector");

        const auto &[em, rem, ps, tm, lm, cm, sm] = services<
            EntityManager,
            RenderEntityManager,
            PhysicsSystem,
            TextureManager,
            LightManager,
            CameraManager,
            SkeletonManager>();

        if (auto *selected_entity = std::get_if<EntityHandle>(&selected_))
        {
            auto entity = em[*selected_entity];
            contract_assert(entity);

            ::ImGui::PushStyleColor(ImGuiCol_Button, ::ImVec4(0.80f, 0.15f, 0.15f, 1.00f));
            ::ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ::ImVec4(0.95f, 0.25f, 0.25f, 1.00f));
            ::ImGui::PushStyleColor(ImGuiCol_ButtonActive, ::ImVec4(0.65f, 0.10f, 0.10f, 1.00f));

            if (::ImGui::Button("Delete"))
            {
                scene.remove(*selected_entity);
                selected_ = std::monostate{};
                ::ImGui::PopStyleColor(3);
                ::ImGui::End();

                return;
            }

            ::ImGui::PopStyleColor(3);

            ::ImGui::Text("entity");
            ::ImGui::SameLine();

            static auto buffer = std::array<char, 256>{};
            const auto name = entity->name();
            ensure(std::ranges::size(name) < std::ranges::size(buffer), "{} too long", name);
            std::ranges::copy(std::ranges::begin(name), std::ranges::end(name) + 1zu, std::ranges::begin(buffer));

            ::ImGui::InputText("Name", std::ranges::data(buffer), std::ranges::size(buffer));
            ::ImGui::SameLine();
            if (::ImGui::Button("Set Name"))
            {
                entity->set_name(std::string(std::ranges::data(buffer)));
            }

            ::ImGui::Checkbox("Enable snap", std::addressof(snap_enabled_));

            if (::ImGui::Button("Add Child Entity"))
            {
                static auto counter = 0zu;
                const auto handle =
                    em.insert({std::format("{}_child_{}", entity->name(), counter++), EntityType::STATIC, {}, {}});

                entity->add_child(handle);
                scene.add(handle);
                selected_ = handle;
            }

            {
                auto to_delete = EntityHandle{};
                auto to_highlight = EntityHandle{};
                auto to_duplicate = EntityHandle{};

                for (const auto &[index, handle] : std::views::enumerate(entity->children()))
                {
                    const auto child = em[handle];
                    contract_assert(child);

                    const auto header = std::format("child_entity {}", child->name());

                    if (::ImGui::CollapsingHeader(header.c_str()))
                    {
                        ::ImGui::PushID(index);

                        ::ImGui::PushStyleColor(ImGuiCol_Button, ::ImVec4(0.80f, 0.15f, 0.15f, 1.00f));
                        ::ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ::ImVec4(0.95f, 0.25f, 0.25f, 1.00f));
                        ::ImGui::PushStyleColor(ImGuiCol_ButtonActive, ::ImVec4(0.65f, 0.10f, 0.10f, 1.00f));

                        if (::ImGui::Button("Delete"))
                        {
                            to_delete = handle;
                        }

                        ::ImGui::PopStyleColor(3);

                        ::ImGui::SameLine();

                        if (::ImGui::Button("Select"))
                        {
                            selected_ = handle;
                        }

                        ::ImGui::SameLine();

                        if (::ImGui::Button("Duplicate"))
                        {
                            to_duplicate = handle;
                        }

                        ::ImGui::PopID();
                    }

                    if (::ImGui::IsItemHovered())
                    {
                        to_highlight = handle;
                    }
                }

                if (to_delete)
                {
                }

                if (to_duplicate)
                {
                    const auto child = em[to_duplicate];
                    static int counter = 0;

                    const auto name = std::format("{}_copy_{}", child->name(), counter++);
                    const auto handle =
                        em.insert({name, EntityType::STATIC, child->render_entities(), child->transform()});
                    scene.add(handle);
                    entity->add_child(handle);
                    selected_ = handle;
                }

                highlight_entity_ = to_highlight;
            }

            auto groups = rem.groups() | std::ranges::to<std::vector>();
            std::ranges::sort(groups);

            if (::ImGui::BeginCombo("add render entity group", "Select one", 0))
            {
                for (const auto &name : groups)
                {
                    if (::ImGui::Selectable(name.c_str(), false))
                    {
                        entity->add_render_entities(rem[name]);
                        scene.set_is_static_dirty();
                    }
                }

                ::ImGui::EndCombo();
            }

            {
                auto to_delete = RenderEntityHandle{};
                auto to_highlight = RenderEntityHandle{};

                for (const auto &[index, handle] : std::views::enumerate(entity->render_entities()))
                {
                    auto render_entity = rem[handle];

                    const auto header = std::format("render_entity {}", index);

                    if (::ImGui::CollapsingHeader(header.c_str()))
                    {
                        ::ImGui::PushID(index);

                        ::ImGui::PushStyleColor(ImGuiCol_Button, ::ImVec4(0.80f, 0.15f, 0.15f, 1.00f));
                        ::ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ::ImVec4(0.95f, 0.25f, 0.25f, 1.00f));
                        ::ImGui::PushStyleColor(ImGuiCol_ButtonActive, ::ImVec4(0.65f, 0.10f, 0.10f, 1.00f));
                        if (::ImGui::Button("Delete"))
                        {
                            to_delete = handle;
                        }
                        ::ImGui::PopStyleColor(3);

                        const auto *albedo_texture = tm.texture(render_entity->albedo_texture_bindless_handle());
                        ::ImGui::Image(
                            albedo_texture->native_handle(),
                            ::ImVec2(64.0f, 64.0f),
                            ::ImVec2(0.0f, 1.0f),
                            ::ImVec2(1.0f, 0.0f));

                        const auto *normal_texture = tm.texture(render_entity->normal_texture_bindless_handle());
                        ::ImGui::SameLine();
                        ::ImGui::Image(
                            normal_texture->native_handle(),
                            ::ImVec2(64.0f, 64.0f),
                            ::ImVec2(0.0f, 1.0f),
                            ::ImVec2(1.0f, 0.0f));

                        const auto *specular_texture = tm.texture(render_entity->specular_texture_bindless_handle());
                        ::ImGui::SameLine();
                        ::ImGui::Image(
                            specular_texture->native_handle(),
                            ::ImVec2(64.0f, 64.0f),
                            ::ImVec2(0.0f, 1.0f),
                            ::ImVec2(1.0f, 0.0f));

                        const auto *ao_texture = tm.texture(render_entity->ao_texture_bindless_handle());
                        ::ImGui::Image(
                            ao_texture->native_handle(),
                            ::ImVec2(64.0f, 64.0f),
                            ::ImVec2(0.0f, 1.0f),
                            ::ImVec2(1.0f, 0.0f));

                        const auto *glossiness_texture =
                            tm.texture(render_entity->glossiness_texture_bindless_handle());
                        ::ImGui::SameLine();
                        ::ImGui::Image(
                            glossiness_texture->native_handle(),
                            ::ImVec2(64.0f, 64.0f),
                            ::ImVec2(0.0f, 1.0f),
                            ::ImVec2(1.0f, 0.0f));

                        const auto *emissive_texture = tm.texture(render_entity->emissive_texture_bindless_handle());
                        ::ImGui::SameLine();
                        ::ImGui::Image(
                            emissive_texture->native_handle(),
                            ::ImVec2(64.0f, 64.0f),
                            ::ImVec2(0.0f, 1.0f),
                            ::ImVec2(1.0f, 0.0f));

                        if (const auto skeleton = sm[render_entity->skeleton_handle()]; skeleton)
                        {
                            const auto nodes = skeleton->nodes();

                            auto populate_children = std::copyable_function<void(std::size_t)>{};
                            populate_children = [&](const std::size_t parent_index)
                            {
                                static const auto base_flags = ::ImGuiTreeNodeFlags_DrawLinesFull;

                                if (::ImGui::TreeNodeEx(nodes[parent_index].name.c_str(), base_flags))
                                {
                                    auto children =
                                        std::views::enumerate(nodes) |
                                        std::views::filter([&](const auto &e)
                                                           { return std::get<1>(e).parent == parent_index; });

                                    for (const auto &[index, _] : children)
                                    {
                                        populate_children(index);
                                    }

                                    ::ImGui::TreePop();
                                }
                            };

                            populate_children(0zu);
                        }
                        else
                        {
                            ::ImGui::Text("No Skeleton");
                        }

                        ::ImGui::PopID();
                    }

                    if (::ImGui::IsItemHovered())
                    {
                        to_highlight = handle;
                    }
                }

                if (to_delete)
                {
                    entity->remove(to_delete);
                }

                highlight_render_entity_ = to_highlight;
            }

            if (::ImGui::Button("add rigid body"))
            {
                const auto body = ps.create_box(
                    {{-1.0f}, {1.0f}},
                    entity->transform().position,
                    ObjectLayer::WORLD_COLLIDERS,
                    MotionType::STATIC,
                    *selected_entity);
                entity->add_rigid_body(body);
                selected_ = body;
            }

            {
                auto to_delete = RigidBodyHandle{};
                auto to_duplicate = RigidBodyHandle{};
                auto to_highlight = RigidBodyHandle{};

                for (const auto &[index, handle] : std::views::enumerate(entity->rigid_bodies()))
                {
                    const auto header = std::format("rigid_body {}", index);

                    if (::ImGui::CollapsingHeader(header.c_str()))
                    {
                        ::ImGui::PushID(index);

                        if (::ImGui::Button("Select"))
                        {
                            selected_ = handle;
                        }

                        ::ImGui::SameLine();

                        ::ImGui::PushStyleColor(ImGuiCol_Button, ::ImVec4(0.80f, 0.15f, 0.15f, 1.00f));
                        ::ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ::ImVec4(0.95f, 0.25f, 0.25f, 1.00f));
                        ::ImGui::PushStyleColor(ImGuiCol_ButtonActive, ::ImVec4(0.65f, 0.10f, 0.10f, 1.00f));
                        if (::ImGui::Button("Delete"))
                        {
                            to_delete = handle;
                        }
                        ::ImGui::PopStyleColor(3);

                        ::ImGui::SameLine();

                        if (::ImGui::Button("Duplicate"))
                        {
                            to_duplicate = handle;
                        }

                        ::ImGui::PopID();
                    }

                    if (::ImGui::IsItemHovered())
                    {
                        to_highlight = handle;
                    }
                }

                if (to_delete)
                {
                    service<PhysicsSystem>().remove(to_delete);
                }

                if (to_duplicate)
                {
                    const auto handle = ps.duplicate(to_duplicate);
                    entity->add_rigid_body(handle);
                    selected_ = handle;
                }

                highlight_rigid_body_ = to_highlight;

                {
                    auto value = entity->emissive_strength();
                    if (::ImGui::SliderFloat("emissive_strength", &value, 0.0f, 10.0f))
                    {
                        entity->set_emissive_strength(value);
                    }
                }

                const auto transforms =
                    std::array<Matrix4, 3u>{entity->transform(), entity->local_transform(), entity->parent_transform()};
                const auto transform_names = std::array<std::string, 3u>{"world", "local", "parent"};

                for (const auto &[transform, name] : std::views::zip(transforms, transform_names))
                {
                    ::ImGui::Text(name.c_str());
                    ::ImGui::SameLine();

                    ::ImGui::BeginTable(
                        name.c_str(),
                        4,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit);

                    for (auto row = 0; row < 4; ++row)
                    {
                        ::ImGui::TableNextRow();
                        for (auto col = 0; col < 4; ++col)
                        {
                            ::ImGui::TableSetColumnIndex(col);
                            ::ImGui::Text("%0.2f", transform[col * 4 + row]);
                        }
                    }

                    ::ImGui::EndTable();
                }
            }

            {
                const auto camera_handle = entity->camera();
                if (!camera_handle || !cm[camera_handle])
                {
                    if (::ImGui::Button("Add camera"))
                    {
                        const auto new_handle =
                            cm.insert({{}, std::numbers::pi_v<float> / 4.0f, 1920.0f, 1080.0f, 0.1f, 1000.0f});
                        cm[new_handle]->set_parent_transform(entity->transform());

                        entity->set_camera(new_handle);
                        selected_ = new_handle;
                    }
                }
                else
                {
                    if (::ImGui::Button("Look Through"))
                    {
                        service<CameraHandle>() = camera_handle;
                    }

                    if (::ImGui::Button("Select"))
                    {
                        selected_ = camera_handle;
                    }

                    ::ImGui::SameLine();

                    ::ImGui::PushStyleColor(ImGuiCol_Button, ::ImVec4(0.80f, 0.15f, 0.15f, 1.00f));
                    ::ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ::ImVec4(0.95f, 0.25f, 0.25f, 1.00f));
                    ::ImGui::PushStyleColor(ImGuiCol_ButtonActive, ::ImVec4(0.65f, 0.10f, 0.10f, 1.00f));

                    if (::ImGui::Button("Delete"))
                    {
                        entity->set_camera({});
                        cm.remove(camera_handle);
                    }

                    ::ImGui::PopStyleColor(3);
                }
            }

            {
                ::ImGui::Text("Light");

                ::ImGui::PushID("light");

                if (const auto light = entity->light(); light)
                {

                    if (::ImGui::Button("Select"))
                    {
                        selected_ = light;
                    }

                    ::ImGui::SameLine();

                    ::ImGui::PushStyleColor(ImGuiCol_Button, ::ImVec4(0.80f, 0.15f, 0.15f, 1.00f));
                    ::ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ::ImVec4(0.95f, 0.25f, 0.25f, 1.00f));
                    ::ImGui::PushStyleColor(ImGuiCol_ButtonActive, ::ImVec4(0.65f, 0.10f, 0.10f, 1.00f));

                    if (::ImGui::Button("Delete"))
                    {
                        entity->set_camera({});
                        lm.remove(light);
                    }

                    ::ImGui::PopStyleColor(3);
                }
                else
                {
                    if (::ImGui::Button("Add"))
                    {
                        const auto new_light =
                            lm.insert({entity->transform().position, colours::white, 1.0f, 0.313f, 0.157f, 1.0f});
                        entity->set_light(new_light);
                        selected_ = new_light;
                    }
                }

                ::ImGui::PopID();
            }
        }
        else if (auto *selected_light = std::get_if<LightHandle>(&selected_))
        {
            auto light = lm[*selected_light];
            contract_assert(light);

            ::ImGui::Text("point light");

            float pos[] = {light->position.x, light->position.y, light->position.z};
            if (::ImGui::SliderFloat3("position", pos, -100.0f, 100.0f))
            {
                light->position = {pos[0], pos[1], pos[2]};
            }

            float colour[3]{};
            std::memcpy(colour, &light->colour, sizeof(colour));

            if (::ImGui::ColorPicker3("light colour", colour))
            {
                std::memcpy(&light->colour, colour, sizeof(colour));
            }

            float atten[] = {light->constant_attenuation, light->linear_attenuation, light->quadratic_attenuation};
            if (::ImGui::SliderFloat3("attenuation", atten, 0.0f, 2.0f))
            {
                light->constant_attenuation = atten[0];
                light->linear_attenuation = atten[1];
                light->quadratic_attenuation = atten[2];
            }

            auto intensity = light->intensity;
            if (::ImGui::SliderFloat("intensity", &intensity, 0.0f, 100.0f))
            {
                light->intensity = intensity;
            }
        }
        else if (auto *selected_camera = std::get_if<CameraHandle>(&selected_))
        {
            auto camera = cm[*selected_camera];

            if (::ImGui::Button("Look Through"))
            {
                service<CameraHandle>() = *selected_camera;
            }

            auto fov = camera->fov();
            if (::ImGui::SliderFloat("fov", &fov, 0.7609f, 1.5323f))
            {
                camera->set_fov(fov);
            }

            const auto transforms =
                std::array<Matrix4, 3u>{camera->transform(), camera->local_transform(), camera->parent_transform()};
            const auto transform_names = std::array<std::string, 3u>{"world", "local", "parent"};

            for (const auto &[transform, name] : std::views::zip(transforms, transform_names))
            {
                ::ImGui::Text(name.c_str());
                ::ImGui::SameLine();

                ::ImGui::BeginTable(
                    name.c_str(), 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit);

                for (auto row = 0; row < 4; ++row)
                {
                    ::ImGui::TableNextRow();
                    for (auto col = 0; col < 4; ++col)
                    {
                        ::ImGui::TableSetColumnIndex(col);
                        ::ImGui::Text("%0.2f", transform[col * 4 + row]);
                    }
                }

                ::ImGui::EndTable();
            }
        }

        ::ImGui::End();
    }
}

auto DebugRenderer::draw_gizmo(Scene &scene, const Camera &camera) -> void
{
    const auto &[em, ps, lm, cm] = services<EntityManager, PhysicsSystem, LightManager, CameraManager>();

    if (!std::holds_alternative<std::monostate>(selected_))
    {
        const auto &camera_data = camera.data();

        if (auto *selected_entity = std::get_if<EntityHandle>(&selected_))
        {
            auto entity = em[*selected_entity];
            contract_assert(entity);

            static float snap_translation[3] = {1.0f, 1.0f, 1.0f};
            auto world_matrix = Matrix4{entity->transform()};

            ::ImGuizmo::Manipulate(
                camera_data.view.data().data(),
                camera_data.projection.data().data(),
                ::ImGuizmo::TRANSLATE | ::ImGuizmo::ROTATE,
                ::ImGuizmo::WORLD,
                world_matrix.data().data(),
                nullptr,
                snap_enabled_ ? snap_translation : nullptr,
                nullptr,
                nullptr);

            if (::ImGuizmo::IsUsing())
            {
                const auto parent = Matrix4{entity->parent_transform()};
                const auto inverse_parent = Matrix4::invert(parent);
                const auto local = inverse_parent * world_matrix;

                entity->set_transform(local);
                scene.set_is_static_dirty();
            }
        }
        else if (auto *selected_light = std::get_if<LightHandle>(&selected_))
        {
            auto light = lm[*selected_light];
            contract_assert(light);

            auto transform = Matrix4{light->position};

            ::ImGuizmo::Manipulate(
                camera_data.view.data().data(),
                camera_data.projection.data().data(),
                ::ImGuizmo::TRANSLATE | ::ImGuizmo::ROTATE,
                ::ImGuizmo::WORLD,
                transform.data().data(),
                nullptr,
                nullptr,
                nullptr,
                nullptr);

            if (::ImGuizmo::IsUsing())
            {
                const auto new_transform = Transform{transform};
                light->position = new_transform.position;
            }
        }
        else if (auto *selected_rigid_body = std::get_if<RigidBodyHandle>(&selected_))
        {
            if (auto rigid_body = ps[*selected_rigid_body]; rigid_body)
            {
                auto &rb = *rigid_body;

                auto world_matrix = Matrix4{rb.transform()};

                ::ImGuizmo::Manipulate(
                    camera_data.view.data().data(),
                    camera_data.projection.data().data(),
                    ::ImGuizmo::TRANSLATE | ::ImGuizmo::SCALE | ::ImGuizmo::ROTATE,
                    ::ImGuizmo::WORLD,
                    world_matrix.data().data(),
                    nullptr,
                    nullptr,
                    nullptr,
                    nullptr);

                if (::ImGuizmo::IsUsing())
                {
                    const auto parent = Matrix4{rb.parent_transform()};
                    const auto inverse_parent = Matrix4::invert(parent);
                    const auto local = inverse_parent * world_matrix;

                    rb.set_local_transform(local);
                }
            }
        }
        else if (auto *selected_camera = std::get_if<CameraHandle>(&selected_))
        {
            auto camera = cm[*selected_camera];
            contract_assert(camera);

            auto world_matrix = Matrix4{camera->transform()};

            ::ImGuizmo::Manipulate(
                camera_data.view.data().data(),
                camera_data.projection.data().data(),
                ::ImGuizmo::TRANSLATE | ::ImGuizmo::ROTATE,
                ::ImGuizmo::WORLD,
                world_matrix.data().data(),
                nullptr,
                nullptr,
                nullptr,
                nullptr);

            if (::ImGuizmo::IsUsing())
            {
                const auto parent = Matrix4{camera->parent_transform()};
                const auto inverse_parent = Matrix4::invert(parent);
                const auto local = inverse_parent * world_matrix;

                camera->set_transform(local);
            }
        }
    }
}

auto DebugRenderer::draw_player_info() -> void
{
    if (::ImGui::Begin("PlayerInfo"))
    {
        ::ImGui::PushID("player_info");

        auto desc = player_actor_.gun().description();

        if (::ImGui::Button("Save"))
        {
            const auto gun_yaml = ufps::yaml::serialise(desc);
            contract_assert(gun_yaml);
            auto out = std::ofstream("gun.yaml");

            out << *gun_yaml;
        }

        auto fire_rate = BoundedUint32<0u, 10'000u>{
            static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(desc.fire_rate).count())};

        if (create_debug_controller("fire_rate", fire_rate))
        {
            desc.fire_rate = std::chrono::milliseconds{fire_rate};
            player_actor_.set_gun(Gun{desc});
        }

        if (create_debug_controller("shot_recoil", desc.shot_recoil))
        {
            player_actor_.set_gun(Gun{desc});
        }

        if (create_debug_controller("yaw_gain", desc.yaw_gain))
        {
            player_actor_.set_gun(Gun{desc});
        }

        auto yaw_settle_time = BoundedUint32<0u, 1'000u>{static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(desc.yaw_settle_time).count())};
        if (create_debug_controller("yaw_settle_time", yaw_settle_time))
        {
            desc.yaw_settle_time = std::chrono::milliseconds{yaw_settle_time};
            player_actor_.set_gun(Gun{desc});
        }

        if (create_debug_controller("pitch_gain", desc.pitch_gain))
        {
            player_actor_.set_gun(Gun{desc});
        }

        auto pitch_settle_time = BoundedUint32<0u, 1'000u>{static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(desc.pitch_settle_time).count())};
        if (create_debug_controller("pitch_settle_time", pitch_settle_time))
        {
            desc.pitch_settle_time = std::chrono::milliseconds{pitch_settle_time};
            player_actor_.set_gun(Gun{desc});
        }

        if (create_debug_controller("kick_distance", desc.kick_distance))
        {
            player_actor_.set_gun(Gun{desc});
        }

        if (create_debug_controller("kick_pitch", desc.kick_pitch))
        {
            player_actor_.set_gun(Gun{desc});
        }

        auto kick_settle_time = BoundedUint32<0u, 1'000u>{static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(desc.kick_settle_time).count())};
        if (create_debug_controller("kick_settle_time", kick_settle_time))
        {
            desc.kick_settle_time = std::chrono::milliseconds{kick_settle_time};
            player_actor_.set_gun(Gun{desc});
        }

        if (create_debug_controller("bob_amplitude", desc.bob_amplitude))
        {
            player_actor_.set_gun(Gun{desc});
        }

        if (create_debug_controller("bob_frequency", desc.bob_frequency))
        {
            player_actor_.set_gun(Gun{desc});
        }

        auto bob_settle_time = BoundedUint32<0u, 1'000u>{static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(desc.bob_settle_time).count())};
        if (create_debug_controller("bob_settle_time", bob_settle_time))
        {
            desc.bob_settle_time = std::chrono::milliseconds{bob_settle_time};
            player_actor_.set_gun(Gun{desc});
        }

        auto jump_strength = BoundedFloat<0.0f, 10.0f>(player_actor_.jump_strength());
        if (create_debug_controller("jump_strength", jump_strength))
        {
            player_actor_.set_jump_strength(jump_strength);
        }

        ::ImGui::PopID();
    }

    ::ImGui::End();
}

auto DebugRenderer::draw_debug_controls() -> void
{
    const auto &[dl] = services<DebugLayer>();

    if (::ImGui::Begin("Debug Controls"))
    {
        ::ImGui::PushID("debug_contols");

        template for (constexpr auto type : std::define_static_array(std::meta::enumerators_of(^^DebugType)))
        {
            const auto layer_type = dl.layer_type([:type:]);

            const auto label = std::string{std::meta::display_string_of(type)};
            ::ImGui::PushID(label.c_str());

            ::ImGui::Text(label.c_str());
            ::ImGui::SameLine();

            auto is_default = layer_type == DebugLayerType::DEFAULT || layer_type == DebugLayerType::ALL;
            ::ImGui::Checkbox("default", &is_default);

            ::ImGui::SameLine();

            auto is_debug = layer_type == DebugLayerType::DEBUG || layer_type == DebugLayerType::ALL;
            ::ImGui::Checkbox("debug", &is_debug);

            auto new_layer_type = DebugLayerType::NONE;
            if (is_default && is_debug)
            {
                new_layer_type = DebugLayerType::ALL;
            }
            else if (is_default)
            {
                new_layer_type = DebugLayerType::DEFAULT;
            }
            else if (is_debug)
            {
                new_layer_type = DebugLayerType::DEBUG;
            }

            if (new_layer_type != layer_type)
            {
                dl.set_layer_type([:type:], new_layer_type);
            }

            ::ImGui::PopID();
        }

        ::ImGui::PopID();
    }

    ::ImGui::End();
}
}
