#include <aether/rhi/RhiTypes.h>

#include <doctest/doctest.h>

#include <ostream> // doctest prints std::string_view operands through operator<<

using namespace aether;
using namespace aether::rhi;

TEST_SUITE("RhiTypes")
{
    TEST_CASE("Format info")
    {
        CHECK(GetFormatInfo(Format::R8G8B8A8_UNORM).bytesPerPixel == 4);
        CHECK(GetFormatInfo(Format::R16G16B16A16_FLOAT).bytesPerPixel == 8);
        CHECK(GetFormatInfo(Format::R8G8B8A8_SRGB).isSrgb);
        CHECK(IsDepthFormat(Format::D32_FLOAT));
        CHECK(GetFormatInfo(Format::D24_UNORM_S8_UINT).hasStencil);
        CHECK_FALSE(IsDepthFormat(Format::R32_FLOAT));
        CHECK(GetFormatInfo(Format::B8G8R8A8_UNORM).name == "B8G8R8A8_UNORM");
    }

    TEST_CASE("Texture copy rows are 256-byte aligned")
    {
        CHECK(GetTextureCopyRowPitch(Format::R8G8B8A8_UNORM, 64) == 256);
        CHECK(GetTextureCopyRowPitch(Format::R8G8B8A8_UNORM, 65) == 512);
        CHECK(GetTextureCopyRowPitch(Format::R16G16B16A16_FLOAT, 1) == 256);
    }

    TEST_CASE("Usage flags combine")
    {
        const TextureUsage usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource;
        CHECK(HasFlag(usage, TextureUsage::RenderTarget));
        CHECK(HasFlag(usage, TextureUsage::ShaderResource));
        CHECK_FALSE(HasFlag(usage, TextureUsage::DepthStencil));
    }
}
