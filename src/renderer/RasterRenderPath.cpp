#include <renderer/RasterRenderPath.hpp>

void RasterRenderPath::ResizeRenderTexture(glm::uvec2 newSize) {
    auto multisampleTexture = dvk::Texture::Create(GetDevice())
        .SetLabel("Multisample Texture")
        .SetUsage(vk::ImageUsageFlagBits::eColorAttachment)
        .SetFormat(GetRenderTextureFormat())
        .SetSampleCount(GetMultisampleCount())
        .SetExtent({ newSize.x, newSize.y, 1 })
        .Build<FRAMES_IN_FLIGHT>();

    auto depthTexture = dvk::Texture::Create(GetDevice())
        .SetLabel("Depth Texture")
        .SetUsage(vk::ImageUsageFlagBits::eDepthStencilAttachment)
        .SetFormat(GetDepthFormat())
        .SetSampleCount(GetMultisampleCount())
        .SetExtent({ newSize.x, newSize.y, 1 })
        .Build<FRAMES_IN_FLIGHT>();

    for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; i++) {
        _multisampleTextureView[i] =  dvk::TextureView::Create(GetDevice(), multisampleTexture[i])
            .SetLabel("Multisample Texture View (" + std::to_string(i) + ")")
            .Build();

        _depthTextureView[i] =  dvk::TextureView::Create(GetDevice(), depthTexture[i])
            .SetLabel("Depth Texture View (" + std::to_string(i) + ")")
            .SetAspect(vk::ImageAspectFlagBits::eDepth)
            .Build();
    }
}

ImageBarrierSide RasterRenderPath::Render(
    dvk::CommandBuffer& commandBuffer,
    uint32_t frameIndex,
    const dvk::TextureView::Ref& dst,
    const std::function<void()>& draw
) {
    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(dst->GetTexture())
            .SetLayout(vk::ImageLayout::eUndefined, vk::ImageLayout::eColorAttachmentOptimal)
            .SetStages({}, vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .SetAccess({}, vk::AccessFlagBits2::eColorAttachmentWrite)
            .FinishImageBarrier()
        .AddImageBarrier()
            .SetImage(_multisampleTextureView[frameIndex]->GetTexture())
            .SetLayout(vk::ImageLayout::eUndefined, vk::ImageLayout::eColorAttachmentOptimal)
            .SetStages({}, vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .SetAccess({}, vk::AccessFlagBits2::eColorAttachmentWrite)
            .FinishImageBarrier()
        .AddImageBarrier()
            .SetImage(_depthTextureView[frameIndex]->GetTexture())
            .SetAspect(vk::ImageAspectFlagBits::eDepth)
            .SetLayout(vk::ImageLayout::eUndefined, vk::ImageLayout::eDepthAttachmentOptimal)
            .SetStages({}, vk::PipelineStageFlagBits2::eEarlyFragmentTests)
            .SetAccess({}, vk::AccessFlagBits2::eDepthStencilAttachmentWrite)
            .FinishImageBarrier()
        .FinishBarriers();

    auto extent = dst->GetTexture()->GetExtent();

    commandBuffer.BeginRendering()
        .SetRenderArea({0, 0}, {extent.width, extent.height})
        .AddColorAttachment()
            .SetView(_multisampleTextureView[frameIndex])
            .EnableMultisample(dst)
            .FinishAttachment()
        .SetDepthAttachmentSimple(_depthTextureView[frameIndex])
        .FinishBeginRendering();

    commandBuffer.SetViewport(
        {0.0f, static_cast<float>(extent.height)},
        {static_cast<float>(extent.width), -static_cast<float>(extent.height)});
    commandBuffer.SetScissor({0, 0}, {extent.width, extent.height});

    draw();

    commandBuffer.EndRendering();

    return ImageBarrierSide {
        .layout = vk::ImageLayout::eColorAttachmentOptimal,
        .stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .access = vk::AccessFlagBits2::eColorAttachmentWrite,
    };
}
