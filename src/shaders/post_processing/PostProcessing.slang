#pragma once

enum ToneMappingMode : uint32_t {
    Linear = 0,
    Reinhard = 1,
    ACES = 2,
    AgX = 3,
};

enum AgXLook : uint32_t {
    Default = 0,
    Golden = 1,
    Punchy = 2,
};

struct PostProcessingPushConstants {
    uint32_t width;
    uint32_t height;
    float exposure;
    ToneMappingMode toneMappingMode;
    AgXLook agXLook;
};