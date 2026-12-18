// Batched sprites: one instanced draw for every sprite in the frame. Instances live in the per-frame upload
// ring and each one names its own texture, so the batch never breaks on a texture change.
#include "Common.hlsli"

struct SpriteInstance
{
    float2 position;
    float2 size;
    float4 uvRect; // min u, min v, max u, max v
    float4 color;
    float rotation;
    float depth;
    uint texture;
    uint flags;
};

struct SpritePush
{
    uint instanceBuffer; // ByteAddressBuffer holding the instances
    uint instanceOffset; // byte offset of the first instance
};

struct SpriteView
{
    float4x4 viewProjection;
};

ConstantBuffer<SpritePush> g_push : register(b0);
ConstantBuffer<SpriteView> g_spriteView : register(b1);

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    nointerpolation uint texture : TEXTURE0;
};

// Two counter-clockwise triangles (+Y up).
static const float2 kCorners[6] = {
    float2(-0.5, -0.5), float2(0.5, -0.5), float2(0.5, 0.5),
    float2(-0.5, -0.5), float2(0.5, 0.5), float2(-0.5, 0.5),
};

VSOutput VSMain(uint vertexId : SV_VertexID, uint instanceId : SV_InstanceID)
{
    ByteAddressBuffer instances = ResourceDescriptorHeap[g_push.instanceBuffer];
    const SpriteInstance sprite = instances.Load<SpriteInstance>(g_push.instanceOffset + instanceId * 64);

    const float2 corner = kCorners[vertexId];
    float sinR, cosR;
    sincos(sprite.rotation, sinR, cosR);
    const float2 local = corner * sprite.size;
    const float2 rotated = float2(local.x * cosR - local.y * sinR, local.x * sinR + local.y * cosR);

    VSOutput output;
    output.position = mul(g_spriteView.viewProjection, float4(sprite.position + rotated, sprite.depth, 1.0));
    // Texture v runs downwards, so the top of the quad (+0.5) samples min v.
    const float2 t = float2(corner.x + 0.5, 0.5 - corner.y);
    output.uv = lerp(sprite.uvRect.xy, sprite.uvRect.zw, t);
    output.color = sprite.color;
    output.texture = sprite.texture;
    return output;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    Texture2D<float4> texture = ResourceDescriptorHeap[NonUniformResourceIndex(input.texture)];
    return texture.Sample(g_linearClamp, input.uv) * input.color;
}
