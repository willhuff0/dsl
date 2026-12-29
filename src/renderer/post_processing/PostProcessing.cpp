#include <renderer/post_processing/PostProcessing.hpp>

#include "utils/hot_reload/ShaderHotReload.hpp"
#include "utils/Paths.hpp"

static void blitImage(
    const vk::raii::CommandBuffer& commandBuffer,
    const vk::Image& from,
    const vk::Image& to,
    vk::Extent3D extent,
    uint32_t fromMipLevel,
    uint32_t toMipLevel,
    uint32_t arrayLayer
) {
    std::array srcOffsets = {
        vk::Offset3D {0, 0, 0},
        vk::Offset3D {static_cast<int32_t>(extent.width >> fromMipLevel), static_cast<int32_t>(extent.height >> fromMipLevel), 1}
    };
    std::array dstOffsets = {
        vk::Offset3D {0, 0, 0},
        vk::Offset3D {static_cast<int32_t>(extent.width >> toMipLevel), static_cast<int32_t>(extent.height >> toMipLevel), 1}
    };

    vk::ImageBlit imageBlit {
        .srcSubresource = {
            .aspectMask = vk::ImageAspectFlagBits::eColor,
            .mipLevel = fromMipLevel,
            .baseArrayLayer = arrayLayer,
            .layerCount = 1,
        },
        .srcOffsets = srcOffsets,
        .dstSubresource = {
            .aspectMask = vk::ImageAspectFlagBits::eColor,
            .mipLevel = toMipLevel,
            .baseArrayLayer = arrayLayer,
            .layerCount = 1,
        },
        .dstOffsets = dstOffsets,
    };
    commandBuffer.blitImage(
        from,
        vk::ImageLayout::eTransferSrcOptimal,
        to,
        vk::ImageLayout::eTransferDstOptimal,
        imageBlit,
        vk::Filter::eNearest
    );
}

PostProcessing::PostProcessing() {
    _bindSetLayout = dvk::BindSetLayout::Create(GetDevice())
        .SetLabel("[PP] Bind Set Layout")
        .AddEntry(0)
            .SetType(vk::DescriptorType::eStorageImage)
            .SetStage(vk::ShaderStageFlagBits::eCompute)
            .FinishEntry()
        .Build();

    _bindSet = dvk::BindSet::Create<FRAMES_IN_FLIGHT>(GetDevice(), GetBindPool(), _bindSetLayout, "[PP] Bind Set");

    _pipelineLayout = dvk::PipelineLayout::Create(GetDevice())
        .SetLabel("[PP] Pipeline Layout")
        .AddPushConstantRange()
            .SetStage(vk::ShaderStageFlagBits::eCompute)
            .SetSize(sizeof(PushConstants))
            .FinishPushConstantRange()
        .AddBindSetLayout(_bindSetLayout)
        .Build();

    _colorCorrectionWatcher = ShaderHotReload::CreateAndWatch(POST_PROCESSING_COLOR_CORRECTION_SHADER_PATH, [this](const std::string& path) {
        auto shader = dvk::Shader::LoadFile(GetDevice(), path, "[PP] Color Correction Shader");
        _colorCorrectionPipeline = dvk::ComputePipeline::Create(GetDevice(), _pipelineLayout)
            .SetLabel("[PP] Color Correction Pipeline")
            .SetStage(shader, "Main").FinishStage()
            .Build();
    });
}

void PostProcessing::ResizeRenderTexture(glm::uvec2 newSize) {
    auto inputTexture = dvk::Texture::Create(GetDevice())
        .SetLabel("[PP] Input Texture")
        .SetUsage(vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eTransferSrc | vk::ImageUsageFlagBits::eTransferDst)
        .SetFormat(GetRenderTextureFormat())
        .SetExtent({ newSize.x, newSize.y, 1 })
        .Build<FRAMES_IN_FLIGHT>();

    for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; i++) {
        _inputTextureView[i] =  dvk::TextureView::Create(GetDevice(), inputTexture[i])
            .SetLabel("[PP] Input Texture View (" + std::to_string(i) + ")")
            .Build();

        dvk::Binder()
            .BindTexture(0)
                .SetTextureType(vk::DescriptorType::eStorageImage)
                .SetImageLayout(vk::ImageLayout::eGeneral)
                .SetTextureView(_inputTextureView[i])
                .FinishTexture()
            .Update(_bindSet[i]);
    }
}

dvk::TextureView::Ref PostProcessing::GetRenderTextureView(uint32_t frameIndex) {
    return _inputTextureView[frameIndex];
}

void PostProcessing::Render(
    dvk::CommandBuffer& commandBuffer,
    uint32_t frameIndex,
    PushConstants pc
) {
    commandBuffer.BeginRegion("Post Processing");

    auto extent = _inputTextureView[frameIndex]->GetTexture()->GetExtent();

    commandBuffer.SetComputePipeline(_colorCorrectionPipeline);
    commandBuffer.SetBindSet(0, _bindSet[frameIndex]);
    commandBuffer.PushConstant(0, vk::ShaderStageFlagBits::eCompute, pc);
    commandBuffer.Dispatch((extent.width + 31) / 32, (extent.height + 31) / 32);

    commandBuffer.EndRegion();
}

void PostProcessing::BlitToSurface(
    dvk::CommandBuffer& commandBuffer,
    uint32_t frameIndex,
    const vk::Image& surfaceImage
) {
    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(_inputTextureView[frameIndex]->GetTexture())
            .SetLayout(vk::ImageLayout::eGeneral, vk::ImageLayout::eTransferSrcOptimal)
            .SetAccess(vk::AccessFlagBits2::eShaderStorageWrite, vk::AccessFlagBits2::eTransferRead)
            .SetStages(vk::PipelineStageFlagBits2::eComputeShader, vk::PipelineStageFlagBits2::eTransfer)
            .FinishImageBarrier()
        .FinishBarriers();

    blitImage(
        commandBuffer.GetCommandBuffer(),
        *_inputTextureView[frameIndex]->GetTexture()->GetImage(),
        surfaceImage,
        _inputTextureView[frameIndex]->GetTexture()->GetExtent(),
        0,
        0,
        0
    );
}
