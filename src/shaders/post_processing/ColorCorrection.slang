#include "PostProcessing.slang"
#include "AgX.slang"

[[vk::binding(0, 0)]] RWTexture2D<float3> Texture;

[[vk::push_constant]] PostProcessingPushConstants pc;

[shader("compute")]
[numthreads(32, 32, 1)]
void Main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= pc.width || id.y >= pc.height) return;

    float3 color = Texture.Load(id.xy).rgb;

    switch (pc.toneMappingMode) {
        case ToneMappingMode::Linear:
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
