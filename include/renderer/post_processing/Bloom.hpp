#pragma once

#include "Provider.hpp"
#include "utils/hot_reload/ShaderHotReload.hpp"

#include <dvk/dvk.hpp>

constexpr uint32_t MAX_BLOOM_BLUR_MIP_LEVELS = 12;

class Bloom {
public:
    struct BlurPushConstants {
        float filterRadius;
        float srcWeight;
    };
    struct BlendPushConstants {
        float bias;
        float intensity;
    };

    Bloom();

    void ResizeRenderTexture(
        glm::uvec2 newSize,
        const dvk::TextureView::Refs<FRAMES_IN_FLIGHT>& baseTextureView);

    ImageBarrierSide Render(
        dvk::CommandBuffer& commandBuffer,
        uint32_t frameIndex,
        dvk::Texture::Ref& dst,
        ImageBarrierSide dstPrevious);

private:
    dvk::BindSetLayout::Ref _samplerBindSetLayout;
    dvk::BindSetLayout::Ref _blurBindSetLayout;
    dvk::PipelineLayout::Ref _blurPipelineLayout;

    Watcher _blurWatcher;
    dvk::ComputePipeline::Ref _downsamplePipeline;
    dvk::ComputePipeline::Ref _upsamplePipeline;

    dvk::Sampler::Ref _sampler;
    dvk::BindSet::Ref _samplerBindSet;
    std::vector<dvk::TextureView::Refs<FRAMES_IN_FLIGHT>> _blurMipTextureViews;
    std::vector<glm::uvec2> _blurMipSizes;
    std::array<dvk::BindSet::Refs<FRAMES_IN_FLIGHT>, MAX_BLOOM_BLUR_MIP_LEVELS> _blurMipDownBindSets;
    std::array<dvk::BindSet::Refs<FRAMES_IN_FLIGHT>, MAX_BLOOM_BLUR_MIP_LEVELS> _blurMipUpBindSets;

    dvk::BindSetLayout::Ref _blendBindSetLayout;
    dvk::PipelineLayout::Ref _blendPipelineLayout;

    Watcher _blendWatcher;
    dvk::ComputePipeline::Ref _blendPipeline;

    dvk::TextureView::Refs<FRAMES_IN_FLIGHT> _blendTextureView;
    dvk::BindSet::Refs<FRAMES_IN_FLIGHT> _blendBindSet;

    const float& _filterRadius;
    const float& _bias;
    const float& _intensity;
    int _sampleSteps;
};
