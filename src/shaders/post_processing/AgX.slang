enum AgXLook : uint32_t {
    Default = 0,
    Golden = 1,
    Punchy = 2,
};

static const float3x3 kAgXInset = float3x3(
    0.842479062253094f,  0.0784335999999992f, 0.0792237451477643f,
    0.0423282422610123f, 0.878468636469772f,  0.0791661274605434f,
    0.0423756549057051f, 0.0784336f,          0.879142973793104f
);

static const float3x3 kAgXOutset = float3x3(
     1.19687900512017f,   -0.0980208811401368f, -0.0990297440797205f,
    -0.0528968517574562f,  1.15190312990417f,   -0.0989611768448433f,
    -0.0529716355144438f, -0.0980434501171241f,  1.15107367264116f
);

float3 agxDefaultContrastApprox(float3 x) {
    float3 x2 = x * x;
    float3 x4 = x2 * x2;
    return + 15.5f   * x4 * x2
           - 40.14f  * x4 * x
           + 31.96f  * x4
           - 6.868f  * x2 * x
           + 0.4298f * x2
           + 0.1191f * x
           - 0.00232f;
}

float3 agxApplyLook(float3 val, AgXLook look) {
    if (look == AgXLook::Default) return val;

    float3 offset = float3(0.0f);
    float3 slope  = float3(1.0f);
    float3 power  = float3(1.0f);
    float  sat    = 1.0f;

    if (look == AgXLook::Golden) {
        slope = float3(1.0f, 0.9f, 0.5f);
        power = float3(0.8f);
        sat   = 0.8f;
    } else if (look == AgXLook::Punchy) {
        slope = float3(1.0f);
        power = float3(1.35f, 1.35f, 1.35f);
        sat   = 1.4f;
    }

    val = pow(max(val * slope + offset, 0.0f), power);

    static const float3 lw = float3(0.2126f, 0.7152f, 0.0722f);
    float luma = dot(val, lw);
    return luma + sat * (val - luma);
}

float3 toneMapAgX(float3 linearColor, AgXLook look) {
    static const float kMinEv = -12.47393f;
    static const float kMaxEv = 4.026069f;

    float3 val = mul(kAgXInset, max(linearColor, 0.0f));

    val = max(val, 1e-10f);
    val = clamp(log2(val), kMinEv, kMaxEv);
    val = (val - kMinEv) / (kMaxEv - kMinEv);

    val = agxDefaultContrastApprox(val);
    val = agxApplyLook(val, look);

    val = max(mul(kAgXOutset, val), 0.0f);

    return val;
}