#pragma once

#include <optional>
#include <variant>
#include <vector>

#include "core/camera_manager.h"
#include "core/entity.h"
#include "core/entity_manager.h"
#include "core/light_manager.h"
#include "core/player_actor.h"
#include "core/scene.h"
#include "events/key_event.h"
#include "events/mouse_button_event.h"
#include "events/mouse_wheel_event.h"
#include "graphics/line_data.h"
#include "graphics/point_light.h"
#include "graphics/renderer.h"
#include "graphics/window.h"
#include "physics/physics_system.h"
#include "resources/resource_loader.h"

namespace ufps
{

class DebugRenderer : public Renderer
{
  public:
    DebugRenderer(const Window &window, PlayerActor &player_actor);
    ~DebugRenderer();

    auto add_mouse_event(const MouseButtonEvent &evt) -> void;
    auto add_key_event(const KeyEvent &evt) -> void;
    auto add_mouse_wheel_event(const MouseWheelEvent &evt) -> void;

    auto set_enabled(bool enabled) -> void;
    auto set_update_game_flag(bool *update_game) -> void;

  protected:
    auto post_render(Scene &scene, const Camera &camera) -> void override;

  private:
    auto draw_post_processing_window(Scene &scene) -> void;
    auto draw_scene(Scene &scene, const Camera &camera) -> void;
    auto draw_logs() -> void;
    auto draw_bloom_mips() -> void;
    auto draw_render_targets() -> void;
    auto draw_metrics() -> void;
    auto draw_inspector(Scene &scene) -> void;
    auto draw_gizmo(Scene &scene, const Camera &camera) -> void;
    auto draw_player_info() -> void;
    auto draw_debug_controls() -> void;

    using SelectedType = std::variant<std::monostate, EntityHandle, LightHandle, RigidBodyHandle, CameraHandle>;

    bool enabled_;
    bool snap_enabled_;
    std::optional<MouseButtonEvent> click_;
    SelectedType selected_;
    RenderEntityHandle highlight_render_entity_;
    EntityHandle highlight_entity_;
    RigidBodyHandle highlight_rigid_body_;
    PlayerActor &player_actor_;
    bool *update_game_;
};

}
