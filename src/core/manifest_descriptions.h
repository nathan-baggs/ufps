#pragma once

#include <vector>

#include "animation/animation.h"
#include "animation/skeleton.h"
#include "core/clock.h"
#include "graphics/mesh_view.h"
#include "maths/quaternion.h"
#include "maths/vector3.h"
#include "utils/string_map.h"

namespace ufps
{

struct ModelManifest
{
    MeshView mesh_view;
    std::string albedo_texture;
    std::string normal_texture;
    std::string specular_texture;
    std::string ao_texture;
    std::string glossiness_texture;
    std::string emissive_texture;
};

struct ModelManifestDescription
{
    StringMap<std::vector<ModelManifest>> models;
};

struct TextureManifest
{
    std::uint32_t offset;
    std::uint32_t size;
    bool is_srgb;
};

struct TextureManifestDescription
{
    StringMap<TextureManifest> textures;
};

struct KeyframeManifest
{
    Vector3 position;
    Quaternion rotation;
    Vector3 scale;
};

struct AnimationManifest
{
    Duration frame_duration;
    StringMap<std::vector<KeyframeManifest>> keyframes;
};

struct SkeletonManifest
{
    std::size_t offset;
    std::size_t size;
    StringMap<AnimationManifest> animations;
};

struct SkeletonNodeManifest
{
    std::vector<ufps::Skeleton::Node> nodes;
};

struct SkeletonManifestDescription
{
    StringMap<SkeletonManifest> skeletons;
};

}
