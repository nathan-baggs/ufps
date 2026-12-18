#include "core/game.h"

#include <memory>
#include <numbers>
#include <ranges>
#include <sstream>
#include <variant>
#include <vector>

#include "animation/animation.h"
#include "animation/skeleton.h"
#include "animation/skeleton_manager.h"
#include "audio/audio_manager.h"
#include "concurrency/awaitable_manager.h"
#include "concurrency/task.h"
#include "concurrency/thread_pool.h"
#include "core/actor.h"
#include "core/camera.h"
#include "core/camera_manager.h"
#include "core/clock.h"
#include "core/entity_manager.h"
#include "core/flycam_actor.h"
#include "core/light_manager.h"
#include "core/manifest_descriptions.h"
#include "core/player_actor.h"
#include "core/render_entity_manager.h"
#include "core/scene.h"
#include "core/service_locator.h"
#include "events/input_map.h"
#include "events/key.h"
#include "events/key_event.h"
#include "events/mouse_button_event.h"
#include "events/mouse_event.h"
#include "events/mouse_wheel_event.h"
#include "game/enemy.h"
#include "game/enemy_manager.h"
#include "game/nav_mesh.h"
#include "graphics/colour.h"
#include "graphics/debug_layer.h"
#include "graphics/debug_renderer.h"
#include "graphics/mesh_manager.h"
#include "graphics/mesh_view.h"
#include "graphics/particle_manager.h"
#include "graphics/renderer.h"
#include "graphics/sampler.h"
#include "graphics/shapes.h"
#include "graphics/texture_manager.h"
#include "graphics/utils.h"
#include "graphics/window.h"
#include "maths/cone.h"
#include "maths/random.h"
#include "maths/ray.h"
#include "maths/transform.h"
#include "maths/vector3.h"
#include "memory/metrics.h"
#include "physics/physics_layers.h"
#include "physics/physics_system.h"
#include "resources/embedded_resource_loader.h"
#include "resources/file_resource_loader.h"
#include "resources/resource_loader.h"
#include "serialisation/yaml_serialiser.h"
#include "utils/decompress.h"
#include "utils/log.h"
#include "utils/resolve_symbols.h"
#include "utils/stack_trace_buffer.h"
#include "utils/string_map.h"
#include "utils/time_logger.h"

namespace
{

auto build_mesh_lookup(ufps::ResourceLoader &resource_loader) -> ufps::StringMap<std::vector<ufps::MeshView>>
{
    const auto time_logger = ufps::TimeLogger{};

    auto mesh_lookup = ufps::StringMap<std::vector<ufps::MeshView>>{};

    const auto manifest_str = resource_loader.load_string("configs\\model_manifest.yaml");
    const auto manifest = ufps::yaml::deserialise<ufps::ModelManifestDescription>(manifest_str);
    ensure(manifest);

    return manifest->models |
           std::views::transform(
               [](const auto &e)
               {
                   const auto &[name, manifests] = e;
                   return std::pair{
                       name,
                       manifests | std::views::transform([](const auto &m) { return m.mesh_view; }) |
                           std::ranges::to<std::vector>()};
               }) |
           std::ranges::to<ufps::StringMap<std::vector<ufps::MeshView>>>();
}

auto create_services() -> std::unique_ptr<ufps::Services>
{
    const auto time_logger = ufps::TimeLogger{};

    auto resource_loader = std::unique_ptr<ufps::ResourceLoader>();
    if constexpr (ufps::config::use_embedded_resouce_loader)
    {
        ufps::log::info("using embedded resource loader");
        resource_loader = std::make_unique<ufps::EmbeddedResourceLoader>();
    }
    else
    {
        ufps::log::info("using file resource loader");
        resource_loader = std::make_unique<ufps::FileResourceLoader>(
            std::vector<std::filesystem::path>{"assets", "secret-assets", "build\\build_assets"});
    }

    auto texture_manager = std::make_unique<ufps::TextureManager>();

    auto pool = std::make_unique<ufps::ThreadPool>();
    auto awaitable_manager = std::make_unique<ufps::AwaitableManager>(*pool);
    auto mesh_manager = std::make_unique<ufps::MeshManager>(
        ufps::decompress(resource_loader->load_data_buffer("blobs\\vertex_data.bin")),
        ufps::decompress(resource_loader->load_data_buffer("blobs\\index_data.bin")),
        build_mesh_lookup(*resource_loader));

    auto physics = std::make_unique<ufps::PhysicsSystem>(ufps::DebugRenderMode::ON);

    auto services = std::make_unique<ufps::Services>(
        std::move(awaitable_manager),
        std::move(mesh_manager),
        std::move(physics),
        std::move(texture_manager),
        std::move(pool),
        std::make_unique<ufps::RenderEntityManager>(),
        std::make_unique<ufps::EntityManager>(),
        std::make_unique<ufps::LightManager>(),
        std::make_unique<ufps::CameraManager>(),
        ufps::CameraHandle{},
        std::make_unique<ufps::DebugLayer>(),
        std::make_unique<ufps::AudioManager>(*resource_loader),
        std::make_unique<ufps::ParticleManager>(),
        std::move(resource_loader),
        std::make_unique<ufps::SkeletonManager>());
    ufps::set_service(services.release());

    return services;
}

auto load_all_textures(const ufps::Sampler &sampler) -> void
{
    const auto time_logger = ufps::TimeLogger{};

    ufps::log::debug("services: {}", static_cast<void *>(ufps::impl::g_services));
    const auto &[rl, tm] = ufps::services<ufps::ResourceLoader, ufps::TextureManager>();

    const auto texture_manifest_str = rl.load_string("configs\\texture_manifest.yaml");
    const auto texture_manifest = ufps::yaml::deserialise<ufps::TextureManifestDescription>(texture_manifest_str);
    ensure(texture_manifest);

    auto texture_blob = ufps::DataBuffer{};

    {
        const auto decompress_time_logger = ufps::TimeLogger{};
        texture_blob = ufps::decompress(rl.load_data_buffer("blobs\\texture_data.bin"));
    }

    auto textures = std::vector<ufps::Texture>{};
    textures.reserve(std::ranges::size(texture_manifest->textures));

    for (const auto &[name, manifest] : texture_manifest->textures)
    {
        const auto raw_texture_data = std::span{texture_blob.data() + manifest.offset, manifest.size};
        const auto texture_data = ufps::load_texture(raw_texture_data, manifest.is_srgb);
        textures.push_back({texture_data, name, sampler});
    }

    tm.add(std::move(textures));
}

auto load_render_entity_manager()
{
    const auto time_logger = ufps::TimeLogger{};

    auto &&[rem, mm, tm, rl, sm] = ufps::services<
        ufps::RenderEntityManager,
        ufps::MeshManager,
        ufps::TextureManager,
        ufps::ResourceLoader,
        ufps::SkeletonManager>();

    const auto model_manifest_str = rl.load_string("configs\\model_manifest.yaml");
    const auto model_manifest = ufps::yaml::deserialise<ufps::ModelManifestDescription>(model_manifest_str);
    ensure(model_manifest);

    for (const auto &[name, manifests] : model_manifest->models)
    {
        auto render_entities = std::vector<ufps::RenderEntity>{};

        for (const auto &[mesh_view, albedo, normal, specular, ao, glosiness, emissive] : manifests)
        {
            const auto albedo_index = tm.bindless_handle(albedo);
            const auto normal_index = tm.bindless_handle(normal);
            const auto specular_index = tm.bindless_handle(specular);
            const auto ao_index = tm.bindless_handle(ao);
            const auto glossiness_index = tm.bindless_handle(glosiness);
            const auto emissive_index = tm.bindless_handle(emissive);

            render_entities.push_back(
                {name,
                 mesh_view,
                 albedo_index,
                 normal_index,
                 specular_index,
                 ao_index,
                 glossiness_index,
                 emissive_index,
                 sm[name]});
        }

        rem.register_group(name, std::move(render_entities));
    }

    const auto cube_mesh_views = mm.load("cube", std::vector{ufps::shapes::cube()});
    rem.register_group(
        "cube",
        {{"cube",
          cube_mesh_views.front(),
          tm.bindless_handle("textures\\default_Normal.dds"),
          tm.bindless_handle("textures\\default_Normal.dds"),
          tm.bindless_handle("textures\\default_Metallic.dds"),
          tm.bindless_handle("textures\\default_AO.dds"),
          tm.bindless_handle("textures\\default_Roughness.dds"),
          tm.bindless_handle("textures\\default_Emissive.dds")}});

    const auto mesh_views = mm.load("sprite", std::vector{ufps::shapes::sprite()});

    rem.register_group(
        "sprite",
        {{"sprite",
          mesh_views.front(),
          tm.bindless_handle("textures\\default_BaseColor.dds"),
          tm.bindless_handle("textures\\default_Normal.dds"),
          tm.bindless_handle("textures\\default_Metallic.dds"),
          tm.bindless_handle("textures\\default_AO.dds"),
          tm.bindless_handle("textures\\default_Roughness.dds"),
          tm.bindless_handle("textures\\default_Emissive.dds")}});
}

auto load_skeleton_manager() -> void
{
    const auto time_logger = ufps::TimeLogger{};

    const auto &[rl, sm] = ufps::services<ufps::ResourceLoader, ufps::SkeletonManager>();

    const auto skeleton_manifest_str = rl.load_string("configs\\skeleton_manifest.yaml");
    const auto skeleton_manifest = ufps::yaml::deserialise<ufps::SkeletonManifestDescription>(skeleton_manifest_str);
    ufps::ensure(skeleton_manifest);

    const auto skeleton_data_blob = ufps::decompress(rl.load_data_buffer("blobs\\skeleton_data.bin"));
    const auto skeleton_data_str = std::string(
        reinterpret_cast<const char *>(std::ranges::data(skeleton_data_blob)), std::ranges::size(skeleton_data_blob));
    auto skeleton_nodes = ufps::yaml::deserialise<ufps::SkeletonNodeManifest>(skeleton_data_str);
    ufps::ensure(skeleton_nodes);

    for (const auto &[name, manifest] : skeleton_manifest->skeletons)
    {
        const auto &[offset, size, animation_manifest] = manifest;
        const auto current_nodes = std::span{std::ranges::data(skeleton_nodes->nodes) + offset, size};

        auto animations = ufps::StringMap<ufps::Animation>{};
        for (const auto &[name, keyframe_manifest] : animation_manifest)
        {
            auto keyframes = keyframe_manifest.keyframes |
                             std::views::transform(
                                 [](const auto &e)
                                 {
                                     return std::make_pair(
                                         e.first,
                                         e.second |
                                             std::views::transform(
                                                 [](const auto &e)
                                                 {
                                                     return ufps::Keyframe{
                                                         .transform = {e.position, e.scale, e.rotation},
                                                     };
                                                 }) |
                                             std::ranges::to<std::vector>());
                                 }) |
                             std::ranges::to<ufps::StringMap<std::vector<ufps::Keyframe>>>();

            animations.emplace(name, ufps::Animation{name, std::move(keyframes), keyframe_manifest.frame_duration});
        }

        sm.insert({name, current_nodes, std::move(animations)});
    }
}

auto load_scene_description() -> ufps::Scene::Description
{
    const auto &[rl] = ufps::services<ufps::ResourceLoader>();

    auto strm = std::stringstream{};
    auto scene_description_yaml = std::ifstream{"scene.yaml"};

    if (scene_description_yaml.is_open())
    {
        strm << scene_description_yaml.rdbuf();
    }
    else
    {
        if constexpr (ufps::config::use_embedded_resouce_loader)
        {
            auto scene_description_str = rl.load_string("configs\\scene.yaml");
            strm << scene_description_str;
        }
    }

    auto scene_description = ufps::yaml::deserialise<ufps::Scene::Description>(strm.str());
    ufps::ensure(scene_description);

    return *scene_description;
}

auto load_gun_description() -> ufps::Gun::Description
{
    const auto time_logger = ufps::TimeLogger{};

    const auto &[rl] = ufps::services<ufps::ResourceLoader>();

    auto strm = std::stringstream{};
    auto gun_description_yaml = std::ifstream{"gun.yaml"};
    if (gun_description_yaml.is_open())
    {
        strm << gun_description_yaml.rdbuf();
    }
    else
    {
        if constexpr (ufps::config::use_embedded_resouce_loader)
        {
            auto scene_description_str = rl.load_string("configs\\gun.yaml");
            strm << scene_description_str;
        }
    }

    auto gun_description = ufps::yaml::deserialise<ufps::Gun::Description>(strm.str());
    ufps::ensure(gun_description);

    return *gun_description;
}

auto pulse_light(ufps::EntityHandle handle) -> ufps::Task
{
    const auto &[awaitable, em, lm] = ufps::services<ufps::AwaitableManager, ufps::EntityManager, ufps::LightManager>();
    auto fake_time = 0.0f;

    for (;;)
    {
        const auto entity = em[handle];
        if (!entity)
        {
            ufps::log::info("ending pulse_light coroutine");
            co_return;
        }

        const auto light = lm[entity->light()];
        if (!light)
        {
            ufps::log::info("ending pulse_light coroutine");
            co_return;
        }

        entity->set_emissive_strength(2.0f + (5.0f * ((std::sin(fake_time) + 1.0f) / 2.0f)));
        light->intensity = 2.0f + (5.0f * ((std::sin(fake_time) + 1.0f) / 2.0f));

        fake_time += 0.1f;

        co_await awaitable;
    }
}
}

namespace ufps
{

Game::Game()
    : window_{ufps::Window{ufps::WindowMode::WINDOWED, 3840, 2160, 0u, 0u}}
    , input_map_{}
    , default_sampler_{ufps::FilterType::LINEAR_MIPMAP, ufps::FilterType::LINEAR, ufps::WrapMode::REPEAT, ufps::WrapMode::REPEAT, "default_sampler"}
    , delta_{}
    , start_time_{}
    , scene_{}
    , renderer_{}
    , player_actor_{}
    , flycam_actor_{}
    , view_actor_{}
    , update_actor_{}
    , debug_mode_{false}
    , update_game_{true}
    , allocation_tracker_{}
    , services_{create_services()}
    , enemy_manager_{}
{
    load_all_textures(default_sampler_);
    load_skeleton_manager();
    load_render_entity_manager();
}

Game::~Game()
{
    const auto &[am, tp] = services<AwaitableManager, ThreadPool>();

    am.pump();
    tp.drain();

    auto profile_data = tp.profile_data();

    for (const auto &[index, thread_data] : std::views::enumerate(profile_data))
    {
        log::info("thread id: {}", index);

        const auto sorted_data =
            thread_data |
            std::views::transform([](const auto &p) { return std::make_pair(std::get<1>(p), std::get<0>(p)); }) |
            std::ranges::to<std::map<std::size_t, StackTraceBuffer, std::greater<std::size_t>>>();

        for (auto &data : sorted_data)
        {
            auto &stack = const_cast<StackTraceBuffer &>(std::get<1>(data));
            auto &counter = std::get<0>(data);

            log::info("{}", counter);
            const auto symbols = resolve_symbols(stack);

            auto symbol_str = std::stringstream{};
            for (const auto &symbol : symbols)
            {
                symbol_str << symbol << '\n';
            }

            log::info("{}", symbol_str.str());
        }

        break;
    }
}

auto Game::run() -> void
{
    load_scene();

    for (;;)
    {
        const auto running =
            frame_start() && pump_events() && update() && process_awaitables() && render() && frame_end();

        if (!running)
        {
            break;
        }
    }
}

auto Game::load_scene() -> void
{
    const auto &[rl, am, lm, em, ps, rem, cm] = services<
        ResourceLoader,
        AudioManager,
        LightManager,
        EntityManager,
        PhysicsSystem,
        RenderEntityManager,
        CameraManager>();

    scene_ = std::make_unique<Scene>(load_scene_description());

    const auto point_light_handles = lm.handles();

    auto alert_light = EntityHandle{};
    for (const auto handle : em.handles())
    {
        const auto entity = em[handle];
        if (!entity)
        {
            continue;
        }

        if (entity->name() == "north_corridor_0_alert_light")
        {
            alert_light = handle;
        }
    }

    for (auto x = 0zu; x < 10zu; ++x)
    {
        for (auto y = 0zu; y < 10zu; ++y)
        {
            ps.create_box(
                {.min = {-0.1f}, .max = {0.1f}},
                {x * 0.2f + 1.0f, y * 0.2f + 0.1f, -5.0f},
                ObjectLayer::PROP,
                MotionType::DYNAMIC,
                {});
        }
    }

    pulse_light(alert_light);

    auto gun = Gun{load_gun_description()};

    const auto entity_handles = em.handles();
    auto player_entity_handle = std::ranges::find_if(entity_handles, [&](auto e) { return em[e]->name() == "player"; });
    ensure(player_entity_handle != std::ranges::cend(entity_handles), "no player in scene");
    player_actor_ = std::make_unique<PlayerActor>(
        *player_entity_handle,
        scene_->gun(),
        std::move(gun),
        input_map_,
        ps.create_virtual_character_controller(),
        *scene_);

    auto flycam_entity_handle = std::ranges::find_if(entity_handles, [&](auto e) { return em[e]->name() == "flycam"; });
    ensure(flycam_entity_handle != std::ranges::cend(entity_handles), "no flycam in scene");
    flycam_actor_ = std::make_unique<FlyCamActor>(*flycam_entity_handle, input_map_);

    view_actor_ = player_actor_.get();
    update_actor_ = player_actor_.get();

    const auto enemy_transform = Transform{{0.0f, 2.0f, -10.0f}, {1.0f}, {}};
    enemy_manager_.spawn(enemy_transform, 100.0f, player_actor_.get(), *scene_, window_);

    renderer_ = std::make_unique<DebugRenderer>(window_, *player_actor_);
    renderer_->set_update_game_flag(&update_game_);

    am.play("ToTheSpace.wav", PlayMode::LOOP);
    start_time_ = Clock::now();
}

auto Game::frame_start() -> bool
{
    allocation_tracker_ = g_metrics.total_allocated_bytes.load(std::memory_order_relaxed);

    input_map_.delta_x = 0.0f;
    input_map_.delta_y = 0.0f;

    return true;
}

auto Game::pump_events() -> bool
{
    auto event = window_.pump_event();
    auto quit_key_pressed = false;

    while (event)
    {
        std::visit(
            [&](auto &&arg)
            {
                using T = std::decay_t<decltype(arg)>;

                if constexpr (std::same_as<T, ufps::KeyEvent>)
                {
                    if (arg.key() == ufps::Key::ESC)
                    {
                        ufps::log::info("stopping");
                        quit_key_pressed = true;
                    }
                    if (arg == ufps::KeyEvent{ufps::Key::TAB, ufps::KeyState::DOWN})
                    {
                        debug_mode_ = !debug_mode_;
                        update_game_ = !update_game_;
                        ::ShowCursor(debug_mode_);
                        renderer_->set_enabled(debug_mode_);

                        if (debug_mode_)
                        {
                            view_actor_ = static_cast<Actor *>(flycam_actor_.get());
                            update_actor_ = static_cast<Actor *>(flycam_actor_.get());
                        }
                        else
                        {
                            view_actor_ = static_cast<Actor *>(player_actor_.get());
                            update_actor_ = static_cast<Actor *>(player_actor_.get());
                        }

                        ufps::service<ufps::CameraHandle>() = view_actor_->camera();

                        auto &cm = service<CameraManager>();

                        cm[flycam_actor_->camera()]->set_transform(cm[player_actor_->camera()]->local_transform());
                        flycam_actor_->set_transform(player_actor_->transform());
                    }

                    if (debug_mode_)
                    {
                        if (arg == ufps::KeyEvent{ufps::Key::C, ufps::KeyState::DOWN})
                        {
                            update_actor_ = update_actor_ == player_actor_.get()
                                                ? static_cast<Actor *>(flycam_actor_.get())
                                                : static_cast<Actor *>(player_actor_.get());
                        }
                    }

                    input_map_.set(arg);
                    renderer_->add_key_event(arg);
                }
                else if constexpr (std::same_as<T, ufps::MouseEvent>)
                {
                    if (!debug_mode_ || input_map_[ufps::Key::SHIFT])
                    {
                        static constexpr auto sensitivity = 0.002f;
                        input_map_.delta_x += arg.delta_x() * sensitivity;
                        input_map_.delta_y += arg.delta_y() * sensitivity;
                    }
                }
                else if constexpr (std::same_as<T, ufps::MouseButtonEvent>)
                {
                    if (arg.button() == MouseButton::LEFT)
                    {
                        input_map_.left_mouse_down = arg.state() == MouseButtonState::DOWN;
                    }

                    if (arg.button() == MouseButton::RIGHT)
                    {
                        input_map_.right_mouse_down = arg.state() == MouseButtonState::DOWN;
                    }

                    renderer_->add_mouse_event(arg);
                }
                else if constexpr (std::same_as<T, ufps::MouseWheelEvent>)
                {
                    renderer_->add_mouse_wheel_event(arg);
                }
            },
            *event);

        if (quit_key_pressed)
        {
            return false;
        }

        event = window_.pump_event();
    }

    return true;
}

auto Game::update() -> bool
{
    const auto &[em, ps, pm, am, dl] =
        services<EntityManager, PhysicsSystem, ParticleManager, AudioManager, DebugLayer>();

    update_actor_->update(delta_);

    ps.draw_debug(view_actor_->transform().position, debug_mode_);

    auto fire_cone = player_actor_->gun().fire_cone();
    auto fire_cone_colour = colours::white;
    auto max_fire_cone = player_actor_->gun().max_fire_cone();
    const auto max_distance = fire_cone.extent.length();

    if (const auto gun_ray_intersection = ps.cast_ray({fire_cone.origin, fire_cone.extent}); gun_ray_intersection)
    {
        if (gun_ray_intersection->distance <= max_distance)
        {
            fire_cone_colour = colours::yellow;

            const auto rb = ps[gun_ray_intersection->body];
            if (rb && rb->object_layer() == ObjectLayer::HIT_BOX)
            {
                fire_cone_colour = colours::red;
            }

            if (rb && rb->object_layer() == ObjectLayer::PROP && gun_ray_intersection->distance < 5.0f)
            {
                fire_cone_colour = colours::blue;
            }

            fire_cone.extent = Vector3::normalise(fire_cone.extent) * Vector3{gun_ray_intersection->distance * 0.99f};
            max_fire_cone.extent = fire_cone.extent;
        }
    }

    dl.push_cone(fire_cone, fire_cone_colour, DebugType::GUN_CONE, true);
    dl.push_cone(max_fire_cone, colours::magenta, DebugType::GUN_CONE, false);

    if (!update_game_)
    {
        return true;
    }

    for (auto &handle : scene_->all_entities())
    {
        const auto entity = em[handle];
        contract_assert(entity);

        entity->update(delta_);
    }

    ps.update();

    const auto bullets_fired = player_actor_->yield_bullets_fired();

    static const auto textures = std::array<std::string_view, 4zu>{{
        "textures\\bullet_hole1.dds",
        "textures\\bullet_hole2.dds",
        "textures\\bullet_hole3.dds",
        "textures\\bullet_hole4.dds",
    }};

    for (const auto &bullet_ray : bullets_fired)
    {
        am.play(player_actor_->gun().fire_sound_name(), PlayMode::SINGLE, random::rand_real(1.0f, 1.4f));

        if (const auto intersection = ps.cast_ray(bullet_ray); intersection)
        {
            if (intersection->distance < max_distance)
            {
                const auto rb = ps[intersection->body];
                if (!rb)
                {
                    continue;
                }

                switch (rb->object_layer())
                {
                    using enum ObjectLayer;
                    case HIT_BOX:
                    {
                        if (const auto enemy = enemy_manager_[intersection->entity]; enemy)
                        {
                            enemy->hit(bullet_ray, *intersection);
                        }
                        break;
                    }
                    case PROP:
                    {
                        rb->apply_impulse(bullet_ray.direction * 3.0f, intersection->position);
                        break;
                    }
                    default:
                    {
                        scene_->add_decal(
                            {intersection->position,
                             {0.05f, 0.01f, 0.05f},
                             Quaternion{{0.0f, 1.0f, 0.0f}, intersection->normal} *
                                 Quaternion{
                                     {0.0f, 1.0f, 0.0f}, random::rand_real(0.0f, 2.0f * std::numbers::pi_v<float>)}},
                            random::rand_element(textures));
                        break;
                    }
                }

                pm.spawn_sparks(
                    {.origin = intersection->position, .extent = intersection->normal * Vector3{2.0f}, .theta = 0.5f},
                    10u);
            }
        }
    }

    enemy_manager_.update(delta_);

    const auto dead_enemies = enemy_manager_.yield_dead_enemies();
    for ([[maybe_unused]] const auto enemy_handle : dead_enemies)
    {
        // enemy_manager_.despawn(enemy_handle, *scene_);

        for (auto i = 0; i < 1; i++)
        {
            auto enemy_transform =
                Transform{{random::rand_real(-30.0f, 30.0f), 2.0f, random::rand_real(-30.0f, 30.0f)}, {1.0f}, {}};

            while (Vector3::distance(enemy_transform.position, player_actor_->transform().position) < 5.0f)
            {
                enemy_transform.position = {random::rand_real(-30.0f, 30.0f), 2.0f, random::rand_real(-30.0f, 30.0f)};
            }

            enemy_manager_.spawn(enemy_transform, 100.0f, player_actor_.get(), *scene_, window_);
        }
    }

    return true;
}

auto Game::process_awaitables() -> bool
{
    const auto &[am, tp] = services<AwaitableManager, ThreadPool>();

    am.pump();
    tp.drain();

    return true;
}

auto Game::render() -> bool
{
    renderer_->render(*scene_, delta_);
    window_.swap();

    return true;
}

auto Game::frame_end() -> bool
{
    if (!debug_mode_)
    {
        ::SetCursorPos(
            static_cast<int>(window_.window_width() / 2.0f), static_cast<int>(window_.window_height() / 2.0f));
    }

    const auto end_frame_allocated_bytes = g_metrics.total_allocated_bytes.load(std::memory_order_relaxed);
    g_metrics.frame_allocated_bytes.store(end_frame_allocated_bytes - allocation_tracker_, std::memory_order_relaxed);

    delta_ = std::chrono::duration_cast<Duration>(Clock::now() - start_time_);
    start_time_ = Clock::now();

    service<DebugLayer>().clear();

    return true;
}
}
