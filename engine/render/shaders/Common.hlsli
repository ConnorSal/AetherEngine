// Shared declarations for every engine shader. Must match the root signature built in
// engine/rhi/src/d3d12/D3D12Device.cpp (CreateRootSignature):
//   b0      root constants (push constants), up to 16 dwords
//   b1, b2  root constant buffers
//   s0..s3  static samplers
//   every texture and buffer through ResourceDescriptorHeap[index] (shader model 6.6 bindless)
#ifndef AETHER_COMMON_HLSLI
#define AETHER_COMMON_HLSLI

SamplerState g_linearWrap : register(s0);
SamplerState g_linearClamp : register(s1);
SamplerState g_pointWrap : register(s2);
SamplerState g_pointClamp : register(s3);

static const float kPi = 3.14159265358979f;
static const uint kInvalidIndex = 0xFFFFFFFF;

float3 LinearToSrgb(float3 c)
{
    c = saturate(c);
    return select(c <= 0.0031308, c * 12.92, 1.055 * pow(c, 1.0 / 2.4) - 0.055);
}

#endif
