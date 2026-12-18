// Lit opaque meshes: metallic-roughness PBR with one directional light and a flat ambient term.
#include "Common.hlsli"

struct MeshVertex
{
    float3 position;
    float3 normal;
    float2 uv;
};

struct DrawConstants
{
    float4x4 world;
    float4x4 normalMatrix; // inverse transpose of world
    float4 baseColor;
    float metallic;
    float roughness;
    uint vertexBuffer;
    uint baseColorTexture;
};

struct ViewConstants
{
    float4x4 viewProjection;
    float4 cameraPosition;
    float4 lightDirection; // xyz: direction the light travels, w: intensity
    float4 lightColor;
    float4 ambient;
};

ConstantBuffer<DrawConstants> g_draw : register(b1);
ConstantBuffer<ViewConstants> g_view : register(b2);

struct VSOutput
{
    float4 position : SV_Position;
    float3 worldPosition : POSITION0;
    float3 normal : NORMAL0;
    float2 uv : TEXCOORD0;
};

VSOutput VSMain(uint vertexId : SV_VertexID)
{
    StructuredBuffer<MeshVertex> vertices = ResourceDescriptorHeap[g_draw.vertexBuffer];
    const MeshVertex v = vertices[vertexId];

    const float4 world = mul(g_draw.world, float4(v.position, 1.0));
    VSOutput output;
    output.position = mul(g_view.viewProjection, world);
    output.worldPosition = world.xyz;
    output.normal = mul((float3x3)g_draw.normalMatrix, v.normal);
    output.uv = v.uv;
    return output;
}

float DistributionGgx(float nDotH, float alpha)
{
    const float a2 = alpha * alpha;
    const float d = nDotH * nDotH * (a2 - 1.0) + 1.0;
    return a2 / (kPi * d * d);
}

float VisibilitySmithGgx(float nDotV, float nDotL, float alpha)
{
    // Height-correlated Smith visibility (includes the 1 / (4 n.l n.v) term).
    const float a2 = alpha * alpha;
    const float ggxV = nDotL * sqrt(nDotV * nDotV * (1.0 - a2) + a2);
    const float ggxL = nDotV * sqrt(nDotL * nDotL * (1.0 - a2) + a2);
    return 0.5 / max(ggxV + ggxL, 1e-5);
}

float3 FresnelSchlick(float vDotH, float3 f0)
{
    return f0 + (1.0 - f0) * pow(1.0 - vDotH, 5.0);
}

float4 PSMain(VSOutput input) : SV_Target0
{
    float4 baseColor = g_draw.baseColor;
    if (g_draw.baseColorTexture != kInvalidIndex)
    {
        Texture2D<float4> baseColorTexture = ResourceDescriptorHeap[g_draw.baseColorTexture];
        baseColor *= baseColorTexture.Sample(g_linearWrap, input.uv);
    }

    const float metallic = saturate(g_draw.metallic);
    const float roughness = clamp(g_draw.roughness, 0.045, 1.0);
    const float alpha = roughness * roughness;

    const float3 n = normalize(input.normal);
    const float3 v = normalize(g_view.cameraPosition.xyz - input.worldPosition);
    const float3 l = normalize(-g_view.lightDirection.xyz);
    const float3 h = normalize(v + l);
    const float nDotL = saturate(dot(n, l));
    const float nDotV = max(dot(n, v), 1e-4);
    const float nDotH = saturate(dot(n, h));
    const float vDotH = saturate(dot(v, h));

    const float3 f0 = lerp(float3(0.04, 0.04, 0.04), baseColor.rgb, metallic);
    const float3 f = FresnelSchlick(vDotH, f0);
    const float3 specular = DistributionGgx(nDotH, alpha) * VisibilitySmithGgx(nDotV, nDotL, alpha) * f;
    const float3 diffuse = (1.0 - f) * (1.0 - metallic) * baseColor.rgb / kPi;

    const float3 radiance = g_view.lightColor.rgb * g_view.lightDirection.w;
    float3 color = (diffuse + specular) * radiance * nDotL;
    color += g_view.ambient.rgb * baseColor.rgb * (1.0 - 0.5 * metallic);
    return float4(color, baseColor.a);
}
