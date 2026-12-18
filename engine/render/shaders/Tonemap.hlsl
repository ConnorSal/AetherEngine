// HDR scene colour to the back buffer: exposure, the Khronos PBR Neutral tone mapper (keeps base colours
// faithful up to about 0.8, so sprites and UI colours survive), then sRGB encoding.
#include "Common.hlsli"

struct TonemapPush
{
    uint sceneColor;
    float exposure;
};

ConstantBuffer<TonemapPush> g_push : register(b0);

struct VSOutput
{
    float4 position : SV_Position;
};

// One triangle that covers the screen.
VSOutput VSMain(uint vertexId : SV_VertexID)
{
    const float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    VSOutput output;
    output.position = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return output;
}

float3 PbrNeutral(float3 color)
{
    const float startCompression = 0.8 - 0.04;
    const float desaturation = 0.15;

    const float x = min(color.r, min(color.g, color.b));
    const float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
    color -= offset;

    const float peak = max(color.r, max(color.g, color.b));
    if (peak < startCompression)
    {
        return color;
    }
    const float d = 1.0 - startCompression;
    const float newPeak = 1.0 - d * d / (peak + d - startCompression);
    color *= newPeak / peak;
    const float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
    return lerp(color, newPeak.xxx, g);
}

float4 PSMain(VSOutput input) : SV_Target0
{
    Texture2D<float4> scene = ResourceDescriptorHeap[g_push.sceneColor];
    const float3 hdr = scene.Load(int3(input.position.xy, 0)).rgb * g_push.exposure;
    return float4(LinearToSrgb(PbrNeutral(max(hdr, 0.0))), 1.0);
}
