#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include <windows.h>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include "graphics/dds.h"
#include "graphics/texture.h"
#include "graphics/texture_data.h"
#include "graphics/utils.h"
#include "utils/data_buffer.h"
#include "utils/error.h"
#include "utils/log.h"

namespace
{

auto channels_to_format(int num_channels, bool is_srgb) -> ufps::TextureFormat
{
    switch (num_channels)
    {
        using enum ufps::TextureFormat;

        case 1: return RED;
        case 3: return is_srgb ? SRGB : RGB;
        case 4: return is_srgb ? SRGBA : RGBA;
    }

    throw ufps::Exception("unsupported channel count: {}", num_channels);
}

auto to_native_format(::DXGI_FORMAT format) -> ufps::TextureFormat
{
    switch (format)
    {
        case DXGI_FORMAT_BC5_UNORM: return ufps::TextureFormat::BC5U;
        case DXGI_FORMAT_BC7_UNORM: return ufps::TextureFormat::BC7;
        case DXGI_FORMAT_BC7_UNORM_SRGB: return ufps::TextureFormat::BC7_SRGB;
        default: throw ufps::Exception("unsupported dxgi format: {}", std::to_underlying(format));
    }
}
}

namespace ufps
{
auto load_texture(DataBufferView image_data, bool is_srgb) -> std::vector<TextureData>
{
    auto width = int{};
    auto height = int{};
    auto num_channels = int{};

    static constexpr std::byte dds_magic[] = {
        static_cast<std::byte>(0x44),
        static_cast<std::byte>(0x44),
        static_cast<std::byte>(0x53),
        static_cast<std::byte>(0x20),
    };

    if (std::ranges::equal(dds_magic, image_data | std::views::take(sizeof(dds_magic))))
    {
        image_data = image_data.subspan(sizeof(dds_magic));

        auto dds_header = DDS_HEADER{};
        std::memcpy(&dds_header, image_data.data(), sizeof(dds_header));
        ensure(dds_header.dwSize == sizeof(dds_header), "invalid dds_header size: {}", dds_header.dwSize);

        image_data = image_data.subspan(sizeof(dds_header));

        const auto mip_count = dds_header.dwMipMapCount;

        auto mips = std::vector<TextureData>{};
        mips.reserve(mip_count);

        auto dx10_header = std::optional<DDS_HEADER_DXT10>{};

        if (dds_header.ddspf.dwFourCC == 0x30315844)
        {
            dx10_header = DDS_HEADER_DXT10{};
            std::memcpy(&dx10_header, image_data.data(), sizeof(dx10_header));
            image_data = image_data.subspan(sizeof(*dx10_header));
        }

        auto mip_width = static_cast<std::uint32_t>(dds_header.dwWidth);
        auto mip_height = static_cast<std::uint32_t>(dds_header.dwHeight);

        for (auto i = 0zu; i < mip_count; ++i)
        {
            const auto format = dx10_header.transform([](const auto &e) { return to_native_format(e.dxgiFormat); })
                                    .value_or(TextureFormat::BC5U);

            const auto blocks_x = std::max(1u, (mip_width + 3u) / 4u);
            const auto blocks_y = std::max(1u, (mip_height + 3u) / 4u);

            const auto mip_data = image_data.subspan(0zu, blocks_x * blocks_y * 16zu);

            mips.push_back({
                .width = mip_width,
                .height = mip_height,
                .format = format,
                .data = mip_data | std::ranges::to<std::vector>(),
                .is_compressed = true,
            });

            image_data = image_data.subspan(std::ranges::size(mip_data));
            mip_width = std::max(1u, mip_width / 2u);
            mip_height = std::max(1u, mip_height / 2u);
        }

        return mips;
    }
    else
    {
        log::warn("handling png");

        auto raw_data = std::unique_ptr<::stbi_uc, void (*)(void *)>{
            ::stbi_load_from_memory(
                reinterpret_cast<const ::stbi_uc *>(image_data.data()),
                image_data.size(),
                &width,
                &height,
                &num_channels,
                0),
            ::stbi_image_free};
        ensure(raw_data, "failed to parse texture data");

        const auto *ptr = reinterpret_cast<const std::byte *>(raw_data.get());

        return {
            {
                .width = static_cast<std::uint32_t>(width),
                .height = static_cast<std::uint32_t>(height),
                .format = channels_to_format(num_channels, is_srgb),
                .data = {{ptr, ptr + width * height * num_channels}},
                .is_compressed = false,
            },
        };
    }
}
}
