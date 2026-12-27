#include "../Environment.slang"
#include "../Renderer.slang"

static const uint32_t NULL_INDEX = 0xFFFFFFFF;

[[vk::binding(0, 0)]] StructuredBuffer<MeshMetadata> MeshMetadatas;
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

[[vk::binding(0, 4)]] RWTexture2D<float4> OutputImage;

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

struct PushConstants {
    uint64_t      tlasAddress;
    VertexInput*  vertices;
    float3        cameraPos;
    uint32_t      sampleIndex;
    float3        cameraForward;
    uint32_t      maxBounces;
    float3        cameraRight;
    uint32_t      width;
    float3        cameraUp;
    uint32_t      height;
    uint32_t*     indices;
    Material**    shaderToMaterials;
};
[[vk::push_constant]] PushConstants pc;

float2 getUV(VertexInput v, uint32_t uvIndex) {
    return uvIndex == 1 ? v.uv1 : v.uv0;
}

float4 sampleTexture(uint32_t textureIndex, float2 uv) {
    return Textures[NonUniformResourceIndex(textureIndex)].SampleLevel(Samplers[0], uv, 0.0);
}

uint32_t nextRandom(inout uint32_t state) {
    state = state * 747796405u + 2891336453u;
    uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

float rand01(inout uint32_t state) {
    return float(nextRandom(state) >> 8) * (1.0 / 16777216.0);
}

uint32_t seedRandom(uint2 pixel, uint32_t sampleIndex) {
    uint32_t state = pixel.x;
    state = nextRandom(state) + pixel.y;
    state = nextRandom(state) + sampleIndex;
    return nextRandom(state);
}

float3 cosineSampleHemisphere(float3 n, inout uint32_t rng) {
    float phi = 2.0 * 3.14159265 * rand01(rng);
    float r2 = rand01(rng);
    float r = sqrt(r2);

    float s = n.z >= 0.0 ? 1.0 : -1.0;
    float a = -1.0 / (s + n.z);
    float b = n.x * n.y * a;
    float3 t = float3(1.0 + s * n.x * n.x * a, s * b, -s * n.x);
    float3 bt = float3(b, s + n.y * n.y * a, -n.y);

    return normalize(t * (r * cos(phi)) + bt * (r * sin(phi)) + n * sqrt(1.0 - r2));
}

struct Hit {
    Material material;
    VertexInput v0;
    VertexInput v1;
    VertexInput v2;
    float3 bary;

    float2 uv(uint32_t uvIndex) {
        return getUV(v0, uvIndex) * bary.x + getUV(v1, uvIndex) * bary.y + getUV(v2, uvIndex) * bary.z;
    }

    float4 baseColor() {
        float4 color = material.baseColorFactor;
        if (material.baseColorTexture != NULL_INDEX) {
            color *= sampleTexture(material.baseColorTexture, uv(material.baseColorUvIndex));
        }
        return color;
    }
};

Hit loadHit(uint32_t instanceIndex, uint32_t primitiveIndex, float2 b) {
    Instance inst = Instances[instanceIndex];
    MeshMetadata mesh = MeshMetadatas[inst.meshIndex];
    uint32_t first = mesh.firstIndex + primitiveIndex * 3;

    Hit hit;
    hit.material = pc.shaderToMaterials[mesh.shaderIndex][inst.materialIndex];
    hit.v0 = pc.vertices[mesh.vertexOffset + int(pc.indices[first + 0])];
    hit.v1 = pc.vertices[mesh.vertexOffset + int(pc.indices[first + 1])];
    hit.v2 = pc.vertices[mesh.vertexOffset + int(pc.indices[first + 2])];
    hit.bary = float3(1.0 - b.x - b.y, b.x, b.y);
    return hit;
}

bool passesAlphaTest(Hit hit, inout uint32_t rng) {
    float cutoff = hit.material.alphaCutoff;
    if (cutoff > 1.5) return true;                  // OPAQUE
    float alpha = hit.baseColor().a;
    if (cutoff < 0.0) return rand01(rng) < alpha;   // BLEND
    return alpha >= cutoff;                         // MASK
}

[shader("compute")]
[numthreads(32, 32, 1)]
void PathTrace(uint3 id : SV_DispatchThreadID) {
    if (id.x >= pc.width || id.y >= pc.height) return;

    RaytracingAccelerationStructure tlas = RaytracingAccelerationStructure(pc.tlasAddress);

    uint32_t rng = seedRandom(id.xy, pc.sampleIndex);

    float2 jitter = float2(rand01(rng), rand01(rng));
    float2 ndc = (id.xy + jitter) / float2(pc.width, pc.height) * 2.0 - 1.0;
    ndc.y = -ndc.y;

    RayDesc ray;
    ray.Origin = pc.cameraPos;
    ray.Direction = normalize(pc.cameraForward + ndc.x * pc.cameraRight + ndc.y * pc.cameraUp);
    ray.TMin = 0.001;
    ray.TMax = 1e6;

    float3 radiance = float3(0.0);
    float3 throughput = float3(1.0);

    for (uint32_t bounce = 0; bounce <= pc.maxBounces; ++bounce) {
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
        rq.TraceRayInline(tlas, RAY_FLAG_NONE, 0xFF, ray);
        while (rq.Proceed()) {
            if (rq.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
            Hit candidate = loadHit(rq.CandidateInstanceID(), rq.CandidatePrimitiveIndex(), rq.CandidateTriangleBarycentrics());
            if (passesAlphaTest(candidate, rng)) rq.CommitNonOpaqueTriangleHit();
        }

        if (rq.CommittedStatus() != COMMITTED_TRIANGLE_HIT) {
            radiance += throughput * EnvironmentMap.SampleLevel(EnvironmentSampler, ray.Direction, 0.0).rgb;
            break;
        }

        Hit hit = loadHit(rq.CommittedInstanceID(), rq.CommittedPrimitiveIndex(), rq.CommittedTriangleBarycentrics());

        float3 emissive = hit.material.emissiveFactor;
        if (hit.material.emissiveTexture != NULL_INDEX)
            emissive *= sampleTexture(hit.material.emissiveTexture, hit.uv(hit.material.emissiveUvIndex)).rgb;
        radiance += throughput * emissive;

        throughput *= hit.baseColor().rgb;

        if (bounce >= 3) {   // Russian roulette
            float p = clamp(max(throughput.r, max(throughput.g, throughput.b)), 0.05, 0.95);
            if (rand01(rng) > p) break;
            throughput /= p;
        }

        float3x3 toWorld = (float3x3)rq.CommittedObjectToWorld3x4();
        float3 geometricNormal = normalize(cross(
            mul(toWorld, hit.v1.position - hit.v0.position),
            mul(toWorld, hit.v2.position - hit.v0.position)));
        if (dot(geometricNormal, ray.Direction) > 0.0) geometricNormal = -geometricNormal;

        float3 normal = normalize(mul(toWorld,
            hit.v0.normal * hit.bary.x + hit.v1.normal * hit.bary.y + hit.v2.normal * hit.bary.z));
        if (dot(normal, geometricNormal) < 0.0) normal = -normal;

        ray.Origin += ray.Direction * rq.CommittedRayT() + geometricNormal * 0.001;
        ray.Direction = cosineSampleHemisphere(normal, rng);
        if (dot(ray.Direction, geometricNormal) <= 0.0) break;
    }

    float3 previous = pc.sampleIndex > 0 ? OutputImage[id.xy].rgb : float3(0.0);
    OutputImage[id.xy] = float4(lerp(previous, radiance, 1.0 / float(pc.sampleIndex + 1)), 1.0);
}