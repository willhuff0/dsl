[[vk::binding(0, 0)]] RWTexture2D<float3> BaseTexture;
[[vk::binding(1, 0)]] RWTexture2D<float3> BloomTexture;

struct PushConstants {
    float bias;
    float intensity;
};
[[vk::push_constant]] PushConstants pc;

[shader("compute")]
[numthreads(32, 32, 1)]
void Blend(uint3 id : SV_DispatchThreadID) {
    uint2 dstSize;
    BaseTexture.GetDimensions(dstSize.x, dstSize.y);

    if (any(id.xy >= dstSize))
        return;

    float3 baseColor = BaseTexture.Load(id.xy);
    float3 bloomColor = BloomTexture.Load(id.xy) * pc.intensity;

    float3 color = lerp(baseColor, bloomColor, pc.bias);

    BaseTexture.Store(id.xy, color);
}
