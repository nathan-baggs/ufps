#pragma once

#include <cstdint>
#include <string>

#include "graphics/opengl.h"
#include "graphics/sampler.h"
#include "graphics/texture_data.h"
#include "utils/auto_release.h"

namespace ufps
{

class Texture
{
  public:
    Texture(const std::vector<TextureData> &textures, const std::string &name, const Sampler &sampler) //
        pre(!std::ranges::empty(textures));

    Texture(std::span<const TextureData> textures, const std::string &name, const Sampler &sampler) //
        pre(!std::ranges::empty(textures));

    ~Texture();

    Texture(Texture &&) = default;
    auto operator=(Texture &&) -> Texture & = default;

    auto native_handle() const -> ::GLuint;
    auto bindless_handle() const -> ::GLuint64;

    auto name() const -> std::string;

    auto width() const -> std::uint32_t;
    auto height() const -> std::uint32_t;

  private:
    AutoRelease<::GLuint> handle_;
    ::GLuint64 bindless_handle_;
    std::string name_;
    std::uint32_t width_;
    std::uint32_t height_;
};

}
