#pragma once

#include "Provider.hpp"
#include "utils/hot_reload/ShaderHotReload.hpp"
#include "renderer/post_processing/Bloom.hpp"

#include <dvk/dvk.hpp>

enum class ToneMappingMode : uint32_t {
    Linear = 0,
    Reinhard = 1,
    ACES = 2,
    AgX = 3,
};

enum class AgXLook : uint32_t {
    Default = 0,
    Golden = 1,
    Punchy = 2,
};

class PostProcessing {
public:
    struct PushConstants {
        uint32_t width{};
        uint32_t height{};
        float exposure = 1.0f;
        ToneMappingMode toneMappingMode = ToneMappingMode::ACES;
        AgXLook agXLook = AgXLook::Punchy;
    };

    PostProcessing();

    void ResizeRenderTexture(glm::uvec2 newSize);

    dvk::TextureView::Ref GetRenderTextureView(uint32_t frameIndex);

    ImageBarrierSide Render(
        dvk::CommandBuffer& commandBuffer,
        uint32_t frameIndex,
        ImageBarrierSide inputTexturePrevious,
        PushConstants pc,
        bool enableBloom);
    ImageBarrierSide BlitToSurface(
        dvk::CommandBuffer& commandBuffer,
        uint32_t frameIndex,
        ImageBarrierSide inputTexturePrevious,
        const vk::Image& surfaceImage,
        ImageBarrierSide surfaceImagePrevious);

private:
    dvk::BindSetLayout::Ref _bindSetLayout;

    dvk::TextureView::Refs<FRAMES_IN_FLIGHT> _inputTextureView;
    dvk::BindSet::Refs<FRAMES_IN_FLIGHT> _bindSet;

    dvk::PipelineLayout::Ref _pipelineLayout;

    Watcher _colorCorrectionWatcher;
    dvk::ComputePipeline::Ref _colorCorrectionPipeline;

    Bloom _bloom;
};