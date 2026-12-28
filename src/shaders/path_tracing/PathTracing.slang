#include "../Environment.slang"
#include "../Renderer.slang"
#include "../DirectionalLight.slang"

static const uint32_t NULL_INDEX = 0xFFFFFFFF;
static const float PI = 3.14159265359;

static const bool ENABLE_SUN_JITTER = true;
static const float SUN_ANGULAR_RADIUS = 0.00465;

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

[[vk::binding(0, 3)]] ConstantBuffer<DirectionalLightUniforms> DirectionalLight;

[[vk::binding(0, 4)]] Texture2D Textures[];
[[vk::binding(1, 4)]] SamplerState Samplers[];

[[vk::binding(0, 5)]] RWTexture2D<float4> OutputImage;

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

enum LightType : uint32_t {
    Point,
    Spot,
    Rect,
};

struct Light {
    LightType type;
    float3 position;
    float3 color;        // Point/Spot: intensity. Rect: surface brightness
    float radius;        // Point/Spot: size of the bulb
    float3 direction;    // Spot: where it points. Rect: side that emits
    float cosInner;
    float cosOuter;
    float3 halfU;        // Rect: center to edge
    float3 halfV;
};

Light pointLight(float3 position, float3 color, float radius) {
    Light light = {};
    light.type = LightType::Point;
    light.position = position;
    light.color = color;
    light.radius = radius;
    return light;
}

Light spotLight(float3 position, float3 direction, float3 color, float innerDegrees, float outerDegrees, float radius) {
    Light light = pointLight(position, color, radius);
    light.type = LightType::Spot;
    light.direction = normalize(direction);
    light.cosInner = cos(radians(innerDegrees));
    light.cosOuter = cos(radians(outerDegrees));
    return light;
}

Light rectLight(float3 position, float3 direction, float2 size, float3 color) {
    float3x3 frame = makeFrame(normalize(direction));
    Light light = {};
    light.type = LightType::Rect;
    light.position = position;
    light.color = color;
    light.direction = frame[2];
    light.halfU = frame[0] * size.x * 0.5;
    light.halfV = frame[1] * size.y * 0.5;
    return light;
}

static const uint32_t LIGHT_COUNT = 0;

Light getLight(uint32_t index) {
    switch (index) {
        case 1:  return pointLight(float3(-6.0, 2.0, 2.0), float3(1.0, 0.6, 0.3) * 20.0, 0.05);
        case 13:  return spotLight(float3(-5.0, 5.0, 0.0), float3(0.0, -1.0, 0.0), float3(3.4, 0.6, 0.0) * 100.0, 20.0, 30.0, 0.05);
        default: return rectLight(float3(-5.0, 1.0, -2.0), float3(0.0, 0.0, 1.0), float2(2.0, 1.0), float3(10.0));
    }
}

struct LightSample {
    float3 direction;
    float distance;
    float3 radiance;    // Already divided by pdf
    float pdf;          // 0 = bounces can never hit this light
};

// Chance per solid angle of sampleLight picking a given point on a rect light
float rectPdf(Light light, float dist2, float cosLight) {
    float area = 4.0 * length(light.halfU) * length(light.halfV);
    return dist2 / (cosLight * area);
}

LightSample sampleLight(Light light, float3 origin, inout uint32_t rng) {
    float u1 = rand01(rng);
    float u2 = rand01(rng);

    float3 target = light.position;
    if (light.type == LightType::Rect) {
        target += light.halfU * (2.0 * u1 - 1.0) + light.halfV * (2.0 * u2 - 1.0);
    } else {
        float z = 1.0 - 2.0 * u1;
        float r = sqrt(saturate(1.0 - z * z));
        target += light.radius * float3(r * cos(2.0 * PI * u2), r * sin(2.0 * PI * u2), z);
    }

    float3 toLight = target - origin;
    float dist2 = max(dot(toLight, toLight), 1e-4);

    LightSample result;
    result.distance = sqrt(dist2);
    result.direction = toLight / result.distance;
    result.radiance = float3(0.0);
    result.pdf = 0.0;

    float cosLight = dot(-result.direction, light.direction);
    switch (light.type) {
        case LightType::Point:
            result.radiance = light.color / dist2;
            break;
        case LightType::Spot:
            result.radiance = light.color / dist2 * smoothstep(light.cosOuter, light.cosInner, cosLight);
            break;
        case LightType::Rect:
            if (cosLight > 0.0) {
                result.pdf = rectPdf(light, dist2, cosLight);
                result.radiance = light.color / result.pdf;
            }
            break;
    }
    return result;
}

bool hitRectLight(RayDesc ray, float maxDist, out float3 color, out float pdf) {
    color = float3(0.0);
    pdf = 0.0;
    bool found = false;

    for (uint32_t i = 0; i < LIGHT_COUNT; ++i) {
        Light light = getLight(i);
        if (light.type != LightType::Rect) continue;

        float cosLight = dot(-ray.Direction, light.direction);
        if (cosLight <= 0.0) continue;

        float t = dot(ray.Origin - light.position, light.direction) / cosLight;
        if (t <= ray.TMin || t >= maxDist) continue;

        float3 p = ray.Origin + ray.Direction * t - light.position;
        if (abs(dot(p, light.halfU)) > dot(light.halfU, light.halfU)) continue;
        if (abs(dot(p, light.halfV)) > dot(light.halfV, light.halfV)) continue;

        maxDist = t;
        color = light.color;
        pdf = rectPdf(light, t * t, cosLight) / LIGHT_COUNT;
        found = true;
    }
    return found;
}

// Splits credit between two ways of finding the same light (MIS)
float powerHeuristic(float a, float b) {
    return a * a / max(a * a + b * b, 1e-20);
}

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

// Rows are tangent, bitangent, normal
float3x3 makeFrame(float3 n) {
    float s = n.z >= 0.0 ? 1.0 : -1.0;
    float a = -1.0 / (s + n.z);
    float b = n.x * n.y * a;
    return float3x3(
        float3(1.0 + s * n.x * n.x * a, s * b, -s * n.x),
        float3(b, s + n.y * n.y * a, -n.y),
        n);
}

float luminance(float3 c) {
    return dot(c, float3(0.2126, 0.7152, 0.0722));
}

// directions in local space, normal is +Z
struct Surface {
    float3 diffuse;
    float3 f0;
    float alpha;

    float3 fresnel(float cosTheta) {
        return f0 + (1.0 - f0) * pow(saturate(1.0 - cosTheta), 5.0);
    }

    float distribution(float3 h) {
        float a2 = alpha * alpha;
        float d = a2 * h.z * h.z + h.x * h.x + h.y * h.y;
        return a2 / (PI * d * d);
    }

    float smith(float cosTheta) {
        float a2 = alpha * alpha;
        return sqrt(a2 + (1.0 - a2) * cosTheta * cosTheta);
    }

    float3 evaluate(float3 v, float3 l) {
        if (v.z <= 0.0 || l.z <= 0.0) return float3(0.0);
        float3 h = normalize(v + l);
        float3 F = fresnel(dot(v, h));
        float visibility = 0.5 / (l.z * smith(v.z) + v.z * smith(l.z));
        return (1.0 - F) * diffuse / PI + F * distribution(h) * visibility;
    }

    float specularProbability(float3 v) {
        float spec = luminance(fresnel(v.z));
        float diff = luminance(diffuse);
        return max(spec / max(spec + diff, 1e-4), 0.1);
    }

    float pdf(float3 v, float3 l) {
        if (v.z <= 0.0 || l.z <= 0.0) return 0.0;
        float3 h = normalize(v + l);
        float specPdf = distribution(h) / (2.0 * (v.z + smith(v.z)));
        return lerp(l.z / PI, specPdf, specularProbability(v));
    }

    float3 sample(float3 v, inout uint32_t rng) {
        bool specular = rand01(rng) < specularProbability(v);
        float phi = 2.0 * PI * rand01(rng);
        float u = rand01(rng);

        if (!specular) {
            float r = sqrt(u);
            return float3(r * cos(phi), r * sin(phi), sqrt(1.0 - u));
        }

        float3 vh = normalize(float3(alpha * v.xy, v.z));
        float z = (1.0 - u) * (1.0 + vh.z) - vh.z;
        float r = sqrt(saturate(1.0 - z * z));
        float3 c = float3(r * cos(phi), r * sin(phi), z) + vh;
        float3 h = normalize(float3(alpha * c.xy, max(c.z, 1e-6)));
        return reflect(-v, h);
    }
};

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

    Surface surface() {
        float metallic = material.metallicFactor;
        if (material.metallicTexture != NULL_INDEX)
            metallic *= sampleTexture(material.metallicTexture, uv(material.metallicUvIndex)).b;

        float roughness = material.roughnessFactor;
        if (material.roughnessTexture != NULL_INDEX)
            roughness *= sampleTexture(material.roughnessTexture, uv(material.roughnessUvIndex)).g;
        roughness = clamp(roughness, 0.05, 1.0);

        float3 albedo = baseColor().rgb;

        Surface result;
        result.diffuse = albedo * (1.0 - metallic);
        result.f0 = lerp(float3(0.04), albedo, metallic);
        result.alpha = roughness * roughness;
        return result;
    }

    float3 shadingNormal(float3x3 toWorld, float3 geometricNormal, float3 V) {
        float3 n = normalize(mul(toWorld, v0.normal * bary.x + v1.normal * bary.y + v2.normal * bary.z));
        float side = dot(n, geometricNormal) < 0.0 ? -1.0 : 1.0;

        float4 tangent = v0.tangent * bary.x + v1.tangent * bary.y + v2.tangent * bary.z;
        if (material.normalTexture != NULL_INDEX && length(tangent.xyz) > 0.001) {
            float3 t = normalize(mul(toWorld, tangent.xyz));
            float3 b = cross(n, t) * (tangent.w < 0.0 ? -1.0 : 1.0);

            float3 nTex = sampleTexture(material.normalTexture, uv(material.normalUvIndex)).rgb * 2.0 - 1.0;
            nTex.xy *= material.normalScale;
            n = normalize(t * nTex.x + b * nTex.y + n * nTex.z);
        }
        n *= side;

        float NdotV = dot(n, V);
        if (NdotV < 0.01) n = normalize(n + V * (0.01 - NdotV));
        return n;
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

float3 sampleSunDirection(inout uint32_t rng) {
    float3 center = normalize(DirectionalLight.direction);
    if (!ENABLE_SUN_JITTER) return center;

    float phi = 2.0 * PI * rand01(rng);
    float r = tan(SUN_ANGULAR_RADIUS) * sqrt(rand01(rng));
    return normalize(mul(float3(r * cos(phi), r * sin(phi), 1.0), makeFrame(center)));
}

bool isOccluded(
    RaytracingAccelerationStructure tlas,
    float3 origin,
    float3 dirToLight,
    float maxDist,
    inout uint32_t rng
) {
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dirToLight;
    ray.TMin = 0.001;
    ray.TMax = maxDist - 0.001;

    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> rq;
    rq.TraceRayInline(tlas, RAY_FLAG_NONE, 0xFF, ray);
    while (rq.Proceed()) {
        if (rq.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
        Hit candidate = loadHit(rq.CandidateInstanceID(), rq.CandidatePrimitiveIndex(), rq.CandidateTriangleBarycentrics());
        if (passesAlphaTest(candidate, rng)) rq.CommitNonOpaqueTriangleHit();
    }

    return rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

float3 clampIndirect(float3 contribution, uint32_t bounce) {
    return contribution;
    // return bounce == 0 ? contribution : min(contribution, float3(10.0));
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
    float bouncePdf = 0.0;

    for (uint32_t bounce = 0; bounce <= pc.maxBounces; ++bounce) {
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
        rq.TraceRayInline(tlas, RAY_FLAG_NONE, 0xFF, ray);
        while (rq.Proceed()) {
            if (rq.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
            Hit candidate = loadHit(rq.CandidateInstanceID(), rq.CandidatePrimitiveIndex(), rq.CandidateTriangleBarycentrics());
            if (passesAlphaTest(candidate, rng)) rq.CommitNonOpaqueTriangleHit();
        }

        bool hitTriangle = rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;

        float3 lightColor;
        float lightPdf;
        if (hitRectLight(ray, hitTriangle ? rq.CommittedRayT() : ray.TMax, lightColor, lightPdf)) {
            float weight = bounce == 0 ? 1.0 : powerHeuristic(bouncePdf, lightPdf);
            radiance += clampIndirect(throughput * lightColor * weight, bounce);
            break;
        }

        if (!hitTriangle) {
            float3 sky = EnvironmentMap.SampleLevel(EnvironmentSampler, ray.Direction, 0.0).rgb;
            radiance += clampIndirect(throughput * sky, bounce);
            break;
        }

        Hit hit = loadHit(rq.CommittedInstanceID(), rq.CommittedPrimitiveIndex(), rq.CommittedTriangleBarycentrics());

        float3 emissive = hit.material.emissiveFactor;
        if (hit.material.emissiveTexture != NULL_INDEX)
            emissive *= sampleTexture(hit.material.emissiveTexture, hit.uv(hit.material.emissiveUvIndex)).rgb;
        radiance += throughput * emissive;

        float3x3 toWorld = (float3x3)rq.CommittedObjectToWorld3x4();
        float3 geometricNormal = normalize(cross(
            mul(toWorld, hit.v1.position - hit.v0.position),
            mul(toWorld, hit.v2.position - hit.v0.position)));
        if (dot(geometricNormal, ray.Direction) > 0.0) geometricNormal = -geometricNormal;

        float3 V = -ray.Direction;
        float3x3 frame = makeFrame(hit.shadingNormal(toWorld, geometricNormal, V));
        float3 v = mul(frame, V);
        Surface surface = hit.surface();

        ray.Origin += ray.Direction * rq.CommittedRayT() + geometricNormal * 0.001;

        // Directional light
        float3 L = sampleSunDirection(rng);
        float3 l = mul(frame, L);
        if (l.z > 0.0 && dot(L, geometricNormal) > 0.0 && !isOccluded(tlas, ray.Origin, L, 1e6, rng)) {
            float3 direct = surface.evaluate(v, l) * l.z * DirectionalLight.color * 10.0;
            radiance += clampIndirect(throughput * direct, bounce);
        }

        // Point, spot and rect lights: pick one at random
        uint32_t lightIndex = min(uint32_t(rand01(rng) * LIGHT_COUNT), LIGHT_COUNT - 1);
        LightSample light = sampleLight(getLight(lightIndex), ray.Origin, rng);
        float3 toLight = mul(frame, light.direction);
        if (any(light.radiance > 0.0) && toLight.z > 0.0 && dot(light.direction, geometricNormal) > 0.0 &&
            !isOccluded(tlas, ray.Origin, light.direction, light.distance, rng)) {
            float weight = 1.0;
            if (light.pdf > 0.0 && bounce < pc.maxBounces)
                weight = powerHeuristic(light.pdf / LIGHT_COUNT, surface.pdf(v, toLight));

            float3 direct = surface.evaluate(v, toLight) * toLight.z * light.radiance * LIGHT_COUNT;
            radiance += clampIndirect(throughput * direct * weight, bounce);
        }

        // diffuse or specular
        float3 next = surface.sample(v, rng);
        float pdf = surface.pdf(v, next);
        ray.Direction = normalize(mul(next, frame));
        if (pdf <= 0.0 || dot(ray.Direction, geometricNormal) <= 0.0) break;
        throughput *= surface.evaluate(v, next) * next.z / pdf;
        bouncePdf = pdf;

        if (bounce >= 3) {   // Russian roulette
            float p = clamp(max(throughput.r, max(throughput.g, throughput.b)), 0.05, 0.95);
            if (rand01(rng) > p) break;
            throughput /= p;
        }
    }

    float3 previous = pc.sampleIndex > 0 ? OutputImage[id.xy].rgb : float3(0.0);
    OutputImage[id.xy] = float4(lerp(previous, radiance, 1.0 / float(pc.sampleIndex + 1)), 1.0);
}