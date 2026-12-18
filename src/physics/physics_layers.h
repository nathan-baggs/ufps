#pragma once

namespace ufps
{

enum class BroadPhaseLayer
{
    STATIC,
    DYNAMIC,
};

enum class ObjectLayer
{
    WORLD_COLLIDERS,
    LEVEL_GEOMETRY,
    CHARACTER_CONTROLLER,
    HIT_BOX,
    PROP,
};

enum class MotionType
{
    STATIC,
    DYNAMIC,
};

}
