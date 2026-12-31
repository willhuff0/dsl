#pragma once

#include "Provider.hpp"
#include "utils/BindingProvider.hpp"
#include "utils/hot_reload/HotReload.hpp"

#include <dvk/dvk.hpp>

class PathTracer {
public:
     struct PushConstants {
        uint64_t tlasAddress;
        uint64_t verticesAddress;
        alignas(16) glm::vec3 cameraPos;
        uint32_t sampleIndex;
        alignas(16) glm::vec3 cameraForward;
        uint32_t maxBounces;
        alignas(16) glm::vec3 cameraRight;
        uint32_t width;
        alignas(16) glm::vec3 cameraUp;
        uint32_t height;
        uint64_t indicesAddress;
        uint64_t shaderToMaterialAddressesAddress;
    };

    PathTracer(
        BindingProvider* environmentProvider,
        BindingProvider* directionalLightProvider);

    void ResizeRenderTexture(glm::uvec2 newSize);

    ImageBarrierSide Render(
        dvk::CommandBuffer& commandBuffer,
        uint32_t frameIndex,
        BindingProvider* environmentProvider,
        BindingProvider* directionalLightProvider,
        const dvk::Texture::Ref& dst,
        PushConstants pc);

private:
    dvk::PipelineLayout::Ref _pipelineLayout;
    dvk::ComputePipeline::Ref _pipeline;
    Watcher _pipelineWatcher;

    dvk::TextureView::Ref _outputTextureView;
    dvk::BindSetLayout::Ref _bindSetLayout;
    dvk::BindSet::Ref _bindSet;

    uint32_t _sampleIndex = 0;
    bool _hasHistory = false;
    PushConstants _lastPc{};

    uint32_t _maxBounces;
};
