#include "../Environment.slang"
#include "../Renderer.slang"

static const uint32_t NULL_INDEX = 0xFFFFFFFF;

[[vk::binding(1, 0)]] StructuredBuffer<Instance> Instances;
[[vk::binding(2, 0)]] StructuredBuffer<InstanceFrameData> StaticInstanceFrameDatas;

[[vk::binding(0, 1)]] StructuredBuffer<InstanceFrameData> DynamicInstanceFrameDatas;
[[vk::binding(3, 1)]] StructuredBuffer<uint32_t> VisibleInstanceIndices;

[[vk::binding(0, 2)]] ConstantBuffer<EnvironmentUniforms> Environment;
[[vk::binding(1, 2)]] SamplerState EnvironmentSampler;
[[vk::binding(2, 2)]] TextureCube<float4> EnvironmentMap;
[[vk::binding(3, 2)]] TextureCube<float4> IrradianceMap;
[[vk::binding(4, 2)]] TextureCube<float4> RadianceMap;
[[vk::binding(5, 2)]] Texture2D<float2> BrdfLut;

[[vk::binding(0, 3)]] Texture2D Textures[];
[[vk::binding(1, 3)]] SamplerState Samplers[];

struct Material {
    float4 baseColorFactor;
    uint32_t baseColorTexture;
    uint32_t baseColorUvIndex;

    uint32_t metallicTexture;
    uint32_t metallicUvIndex;
    float metallicFactor;

    uint32_t roughnessTexture;
    uint32_t roughnessUvIndex;
    float roughnessFactor;

    uint32_t normalTexture;
    uint32_t normalUvIndex;
    float normalScale;

    uint32_t occlusionTexture;
    uint32_t occlusionUvIndex;
    float occlusionStrength;

    uint32_t emissiveTexture;
    uint32_t emissiveUvIndex;
    float3 emissiveFactor;

    float alphaCutoff;
};
[[vk::binding(0, 4)]] StructuredBuffer<Material> Materials;

[[vk::binding(0, 5)]] RWTexture2D<float4> OutputImage;

struct PushConstants {
    uint64_t      tlasAddress;
    float3        cameraPos;
    uint32_t      frameIndex;
    float3        cameraForward;
    uint32_t      maxBounces;
    float3        cameraRight;
    uint32_t      width;
    float3        cameraUp;
    uint32_t      height;
};
[[vk::push_constant]] PushConstants pc;

[shader("compute")]
[numthreads(32, 32, 1)]
void PathTrace(uint3 id : SV_DispatchThreadID) {
    if (id.x >= pc.width || id.y >= pc.height) return;

    RaytracingAccelerationStructure tlas = RaytracingAccelerationStructure(pc.tlasAddress);

    float2 ndc = (id.xy + 0.5) / float2(pc.width, pc.height) * 2.0 - 1.0;
    ndc.y = -ndc.y;

    RayDesc ray;
    ray.Origin = pc.cameraPos;
    ray.Direction = normalize(pc.cameraForward + ndc.x * pc.cameraRight + ndc.y * pc.cameraUp);
    ray.TMin = 0.001;
    ray.TMax = 1e6;

    float3 radiance = float3(0.0);
    float3 throughput = float3(1.0);

    for (uint bounce = 0; bounce < 1; ++bounce) {
        RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
        rq.TraceRayInline(tlas, RAY_FLAG_NONE, 0xFF, ray);
        while (rq.Proceed()) {}

        if (rq.CommittedStatus() != COMMITTED_TRIANGLE_HIT) {
            radiance += throughput * EnvironmentMap.SampleLevel(EnvironmentSampler, ray.Direction, 0.0).rgb;
            break;
        }

        // Uses instanceCustomIndex set on VkAccelerationStructureInstanceKHR
        uint instId = rq.CommittedInstanceID();
        // uint primId = rq.CommittedPrimitiveIndex();
        // float2 uv = rq.CommittedTriangleBarycentrics();
        // float3 bary = float3(1.0 - uv.x - uv.y, uv.x, uv.y);

        Instance inst = Instances[instId];
        // uint i0 = inst.indices[primId * 3 + 0];
        // uint i1 = inst.indices[primId * 3 + 1];
        // uint i2 = inst.indices[primId * 3 + 2];

        // Vertex v0 = inst.vertices[i0];
        // Vertex v1 = inst.vertices[i1];
        // Vertex v2 = inst.vertices[i2];

        // float3 localNormal = normalize(
        //     v0.normal * bary.x +
        //     v1.normal * bary.y +
        //     v2.normal * bary.z
        // );
        // float3x4 objToWorld = rq.CommittedObjectToWorld3x4();
        // float3 worldNormal = normalize(mul((float3x3)objToWorld, localNormal));
        // if (!rq.CommittedTriangleFrontFace()) {
        //     worldNormal = -worldNormal;
        // }

        Material material = Materials[inst.materialIndex];
        
        float3 emissive = material.emissiveFactor;
        // if (material.emissiveTexture != NULL_INDEX) {
        //     float3 eTex = Textures[material.emissiveTexture].Sample(Samplers[0], getUV(input, material.emissiveUvIndex)).rgb;
        //     emissive *= eTex;
        // }
        radiance += throughput * emissive;

        // Diffuse bounce (Lambertian BRDF * cos / (cos / pi) cancels to albedo)
        float4 baseColor = material.baseColorFactor;
        // if (material.baseColorTexture != NULL_INDEX) {
        //     float4 baseColorTex = Textures[material.baseColorTexture].Sample(Samplers[0], getUV(input, material.baseColorUvIndex));
        //     baseColor *= baseColorTex;
        // }
        throughput *= baseColor.rgb;

        // // Russian roulette after a few bounces
        // if (bounce >= 3) {
        //     float p = clamp(max(throughput.r, max(throughput.g, throughput.b)), 0.05, 0.95);
        //     if (rand01(rng) > p) {
        //         break;
        //     }
        //     throughput /= p;
        // }

        // ray.Origin = ray.Origin + ray.Direction * rq.CommittedRayT() + worldNormal * 0.001;
        // ray.Direction = cosineSampleHemisphere(worldNormal, rng);
        // ray.TMin = 0.001;
        // ray.TMax = 1e6;
    }

    OutputImage[id.xy].rgb = radiance;

    // float3 prev = pc.frameIndex > 0 ? OutputImage[id.xy].rgb : float3(0.0);
    // float alpha = 1.0 / float(pc.frameIndex + 1);
    // OutputImage[id.xy] = float4(lerp(prev, radiance, alpha), 1.0);
}