// Dear ImGui draw lists. Vertices and 16-bit indices sit in the per-frame upload ring and are pulled with
// SV_VertexID, like every engine shader (no input layout). Colours stay in sRGB: the editor UI is drawn
// straight into the R8G8B8A8_UNORM back buffer, as ImGui expects.
#include "Common.hlsli"

struct ImGuiPush
{
    float2 scale;     // pixels to clip space
    float2 translate;
    uint buffer;       // ByteAddressBuffer holding the vertices and indices
    uint vertexOffset; // byte offset of the draw's first vertex
    uint indexOffset;  // byte offset of the draw's first index
    uint texture;      // bindless index
};

ConstantBuffer<ImGuiPush> g_push : register(b0);

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

static const uint kVertexStride = 20; // ImDrawVert: float2 pos, float2 uv, uint col

VSOutput VSMain(uint vertexId : SV_VertexID)
{
    ByteAddressBuffer data = ResourceDescriptorHeap[g_push.buffer];

    const uint indexAddress = g_push.indexOffset + vertexId * 2;
    const uint word = data.Load(indexAddress & ~3u);
    const uint index = (indexAddress & 2u) != 0 ? (word >> 16) : (word & 0xFFFFu);

    const uint vertexAddress = g_push.vertexOffset + index * kVertexStride;
    const float2 position = asfloat(data.Load2(vertexAddress));
    const float2 uv = asfloat(data.Load2(vertexAddress + 8));
    const uint packed = data.Load(vertexAddress + 16);

    VSOutput output;
    output.position = float4(position * g_push.scale + g_push.translate, 0.0, 1.0);
    output.uv = uv;
    const uint4 rgba = uint4(packed & 0xFFu, (packed >> 8) & 0xFFu, (packed >> 16) & 0xFFu, packed >> 24);
    output.color = float4(rgba) / 255.0;
    return output;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    Texture2D<float4> texture = ResourceDescriptorHeap[g_push.texture];
    return texture.Sample(g_linearClamp, input.uv) * input.color;
}
