#include "graphics/texture.h"

#include <string>

#include <GL/gl.h>

#include "graphics/opengl.h"
#include "graphics/sampler.h"
#include "graphics/texture_data.h"
#include "third_party/opengl/glext.h"
#include "utils/exception.h"
#include "utils/formatter.h"
#include "utils/log.h"

namespace
{
auto to_opengl(ufps::TextureFormat format, bool include_size) -> ::GLenum
{
    switch (format)
    {
        using enum ufps::TextureFormat;
        case RED: return include_size ? GL_R8 : GL_RED;
        case RGB: return include_size ? GL_RGB8 : GL_RGB;
        case SRGB: return include_size ? GL_SRGB8 : GL_RGB;
        case RGBA: return include_size ? GL_RGBA8 : GL_RGBA;
        case SRGBA: return include_size ? GL_SRGB8_ALPHA8 : GL_RGBA;
        case R16F: return include_size ? GL_R16F : GL_R;
        case RG16F: return include_size ? GL_RG16F : GL_RG;
        case RGB16F: return include_size ? GL_RGB16F : GL_RGB;
        case RGBA16F: return include_size ? GL_RGBA16F : GL_RGBA;
        case RGBA32F: return include_size ? GL_RGBA32F : GL_RGB;
        case DEPTH24: return GL_DEPTH_COMPONENT24;
        case BC5U: return GL_COMPRESSED_RG_RGTC2;
        case BC7: return GL_COMPRESSED_RGBA_BPTC_UNORM;
        case BC7_SRGB: return GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM;
    }
    throw ufps::Exception("unknown texture format: {}", format);
}

}

namespace ufps
{

Texture::Texture(const std::vector<TextureData> &textures, const std::string &name, const Sampler &sampler)
    : Texture{std::span<const TextureData>(std::ranges::cbegin(textures), std::ranges::cend(textures)), name, sampler}
{
}

Texture::Texture(std::span<const TextureData> textures, const std::string &name, const Sampler &sampler)
    : handle_{0z, [](auto texture) { ::glDeleteTextures(1, &texture); }}
    , bindless_handle_{}
    , name_{name}
    , width_{textures.front().width}
    , height_{textures.front().height}
{
    const auto mip_count = std::ranges::size(textures);

    ::glCreateTextures(GL_TEXTURE_2D, 1, &handle_);
    ::glObjectLabel(GL_TEXTURE, handle_, name.length(), name.data());
    ::glTextureStorage2D(handle_, mip_count, to_opengl(textures.front().format, true), width_, height_);

    for (const auto &[index, texture] : std::views::enumerate(textures))
    {
        if (const auto &data = texture.data; data)
        {
            if (texture.is_compressed)
            {
                const auto size = ((texture.width + 3u) / 4u) * ((texture.height + 3) / 4u) * 16;
                ::glCompressedTextureSubImage2D(
                    handle_,
                    index,
                    0,
                    0,
                    texture.width,
                    texture.height,
                    to_opengl(texture.format, false),
                    size,
                    data->data());
            }
            else
            {
                const auto type = texture.format == TextureFormat::R16F || texture.format == TextureFormat::RGB16F ||
                                          texture.format == TextureFormat::RGBA16F
                                      ? GL_FLOAT
                                      : GL_UNSIGNED_BYTE;

                ::glTextureSubImage2D(
                    handle_,
                    index,
                    0,
                    0,
                    texture.width,
                    texture.height,
                    to_opengl(texture.format, false),
                    type,
                    data->data());
            }
        }
    }

    bindless_handle_ = ::glGetTextureSamplerHandleARB(handle_, sampler.native_handle());
    ::glMakeTextureHandleResidentARB(bindless_handle_);
}

Texture::~Texture()
{
    if (handle_)
    {
        ::glMakeTextureHandleNonResidentARB(bindless_handle_);
    }
}

auto Texture::native_handle() const -> ::GLuint
{
    return handle_;
}

auto Texture::bindless_handle() const -> ::GLuint64
{
    return bindless_handle_;
}

auto Texture::name() const -> std::string
{
    return name_;
};

auto Texture::width() const -> std::uint32_t
{
    return width_;
}

auto Texture::height() const -> std::uint32_t
{
    return height_;
}
}
