#pragma once

#include "BindingProvider.hpp"
#include "HotReload.hpp"

#include <dvk/dvk.hpp>

class PathTracer {
public:
     struct PushConstants {
        uint64_t      tlasAddress;
        alignas(16) glm::vec3     cameraPos;
        uint32_t      frameIndex;
        alignas(16) glm::vec3     cameraForward;
        uint32_t      maxBounces;
        alignas(16) glm::vec3     cameraRight;
        uint32_t      width;
        alignas(16) glm::vec3     cameraUp;
        uint32_t      height;
    };

    PathTracer(
        BindingProvider* environmentProvider);

    void ResizeRenderTexture(glm::uvec2 newSize);

    void Render(
        dvk::CommandBuffer& commandBuffer,
        uint32_t frameIndex,
        BindingProvider* environmentProvider,
        dvk::Texture::Ref dst,
        PushConstants pc);

private:
    dvk::PipelineLayout::Ref _pipelineLayout;
    dvk::ComputePipeline::Ref _pipeline;
    Watcher _pipelineWatcher;

    dvk::TextureView::Ref _outputTextureView;
    dvk::BindSetLayout::Ref _bindSetLayout;
    dvk::BindSet::Ref _bindSet;
};
