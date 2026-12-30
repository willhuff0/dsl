#pragma once

#include "Provider.hpp"

#include <dvk/dvk.hpp>

#include <functional>

class RasterRenderPath {
public:
    void ResizeRenderTexture(glm::uvec2 newSize);

    ImageBarrierSide Render(
        dvk::CommandBuffer& commandBuffer,
        uint32_t frameIndex,
        const dvk::TextureView::Ref& dst,
        const std::function<void()>& draw);

private:
    dvk::TextureView::Refs<FRAMES_IN_FLIGHT> _multisampleTextureView;
    dvk::TextureView::Refs<FRAMES_IN_FLIGHT> _depthTextureView;
};