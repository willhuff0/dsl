#include "AgX.slang"

[[vk::binding(0, 0)]] RWTexture2D<float3> Texture;

enum ToneMappingMode : uint32_t {
    Linear = 0,
    Reinhard = 1,
    ACES = 2,
    AgX = 3,
};
struct PushConstants {
    float exposure;
    ToneMappingMode toneMappingMode;
    AgXLook agXLook;
};
[[vk::push_constant]] PushConstants pc;

[shader("compute")]
[numthreads(32, 32, 1)]
void Main(uint3 id : SV_DispatchThreadID) {
    uint2 dstSize;
    Texture.GetDimensions(dstSize.x, dstSize.y);
    if (any(id.xy >= dstSize)) return;

    float3 color = Texture.Load(id.xy).rgb;

    switch (pc.toneMappingMode) {
        case ToneMappingMode::Linear:
            color *= exp2(pc.exposure);
            break;
        case ToneMappingMode::Reinhard:
            color *= exp2(pc.exposure);
            color = color / (color + float3(1.0));
            color = pow(color, float3(1.0 / 2.2));
            break;
        case ToneMappingMode::ACES:
            color = 1.0 - exp(-color * pc.exposure);
            color = pow(color, float3(1.0 / 2.2));
            break;
        case ToneMappingMode::AgX:
            color *= exp2(pc.exposure);
            color = toneMapAgX(color, pc.agXLook);
            break;
    }

    Texture.Store(id.xy, color);
}
