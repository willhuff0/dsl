[[vk::binding(0, 0)]] SamplerState Sampler;

[[vk::binding(0, 1)]] Texture2D<float3> SrcTexture;
[[vk::binding(1, 1)]] RWTexture2D<float3> DstTexture;

struct PushConstants {
    float filterRadius;
    float srcWeight;
};
[[vk::push_constant]] PushConstants pc;

[shader("compute")]
[numthreads(32, 32, 1)]
void Downsample(uint3 id : SV_DispatchThreadID) {
    uint2 dstSize;
    DstTexture.GetDimensions(dstSize.x, dstSize.y);

    if (any(id.xy >= dstSize))
        return;

    float2 uv = (float2(id.xy) + 0.5) / float2(dstSize);

    // a - b - c
    // - j - k -
    // d - e - f
    // - l - m -
    // g - h - i
    float3 a = SrcTexture.SampleLevel(Sampler, uv, 0, int2(-2,  2));
    float3 b = SrcTexture.SampleLevel(Sampler, uv, 0, int2( 0,  2));
    float3 c = SrcTexture.SampleLevel(Sampler, uv, 0, int2( 2,  2));
    float3 d = SrcTexture.SampleLevel(Sampler, uv, 0, int2(-2,  0));
    float3 e = SrcTexture.SampleLevel(Sampler, uv, 0);
    float3 f = SrcTexture.SampleLevel(Sampler, uv, 0, int2( 2,  0));
    float3 g = SrcTexture.SampleLevel(Sampler, uv, 0, int2(-2, -2));
    float3 h = SrcTexture.SampleLevel(Sampler, uv, 0, int2( 0, -2));
    float3 i = SrcTexture.SampleLevel(Sampler, uv, 0, int2( 2, -2));
    float3 j = SrcTexture.SampleLevel(Sampler, uv, 0, int2(-1,  1));
    float3 k = SrcTexture.SampleLevel(Sampler, uv, 0, int2( 1,  1));
    float3 l = SrcTexture.SampleLevel(Sampler, uv, 0, int2(-1, -1));
    float3 m = SrcTexture.SampleLevel(Sampler, uv, 0, int2( 1, -1));

    float3 result = e * 0.125;
    result += (a + c + g + i) * 0.03125;
    result += (b + d + f + h) * 0.0625;
    result += (j + k + l + m) * 0.125;

    if (any(isnan(result))) result = float3(0.0);
    DstTexture[id.xy] = min(result, float3(65504.0));
}

[shader("compute")]
[numthreads(32, 32, 1)]
void Upsample(uint3 id : SV_DispatchThreadID) {
    uint2 dstSize;
    DstTexture.GetDimensions(dstSize.x, dstSize.y);

    if (any(id.xy >= dstSize))
        return;

    float2 uv = (float2(id.xy) + 0.5) / float2(dstSize);

    float x = pc.filterRadius * float(dstSize.y) / float(dstSize.x);
    float y = pc.filterRadius;

    // a - b - c
    // d - e - f
    // g - h - i
    float3 a = SrcTexture.SampleLevel(Sampler, uv + float2(-x,  y), 0);
    float3 b = SrcTexture.SampleLevel(Sampler, uv + float2( 0,  y), 0);
    float3 c = SrcTexture.SampleLevel(Sampler, uv + float2( x,  y), 0);
    float3 d = SrcTexture.SampleLevel(Sampler, uv + float2(-x,  0), 0);
    float3 e = SrcTexture.SampleLevel(Sampler, uv, 0);
    float3 f = SrcTexture.SampleLevel(Sampler, uv + float2( x,  0), 0);
    float3 g = SrcTexture.SampleLevel(Sampler, uv + float2(-x, -y), 0);
    float3 h = SrcTexture.SampleLevel(Sampler, uv + float2( 0, -y), 0);
    float3 i = SrcTexture.SampleLevel(Sampler, uv + float2( x, -y), 0);

    // | 1 2 1 |
    // | 2 4 2 |
    // | 1 2 1 |
    float3 result = e * 4.0;
    result += (b + d + f + h) * 2.0;
    result += (a + c + g + i);
    result *= 1.0 / 16.0;

    if (pc.srcWeight < 1.0)
        result = lerp(DstTexture[id.xy], result, pc.srcWeight);

    DstTexture[id.xy] = result;
}
