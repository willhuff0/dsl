#include <renderer/raytracing/PathTracer.hpp>

#include "Provider.hpp"
#include "renderer/Renderer.hpp"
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

PathTracer::PathTracer(
    BindingProvider* environmentProvider,
    BindingProvider* directionalLightProvider
) {
    _bindSetLayout = dvk::BindSetLayout::Create(GetDevice())
        .SetLabel("[Path Tracer] Bind Set Layout")
        .AddEntry(0)
            .SetType(vk::DescriptorType::eStorageImage)
            .SetStage(vk::ShaderStageFlagBits::eCompute)
            .FinishEntry()
        .Build();

    _bindSet = dvk::BindSet::Create(GetDevice(), GetBindPool(), _bindSetLayout, "[Path Tracer] Bind Set");

    _pipelineLayout = dvk::PipelineLayout::Create(GetDevice())
        .SetLabel("[Path Tracer] Pipeline Layout")
        .AddBindSetLayout(GetRenderer().GetStaticBindSetLayout())
        .AddBindSetLayout(GetRenderer().GetPerFrameBindSetLayout())
        .AddBindSetLayout(environmentProvider->GetLayout())
        .AddBindSetLayout(directionalLightProvider->GetLayout())
        .AddBindSetLayout(GetRenderer().GetTexturesBindSetLayout())
        .AddBindSetLayout(_bindSetLayout)
        .AddPushConstantRange()
            .SetStage(vk::ShaderStageFlagBits::eCompute)
            .SetSize(sizeof(PushConstants))
            .FinishPushConstantRange()
        .Build();
    _pipelineWatcher = ShaderHotReload::CreateAndWatch(PATH_TRACER_SHADER_PATH, [this](const std::string& path) {
        auto shader = dvk::Shader::LoadFile(GetDevice(), path, "[Path Tracer] Shader");
        _pipeline = dvk::ComputePipeline::Create(GetDevice(), _pipelineLayout)
            .SetLabel("[Path Tracer] Pipeline")
            .SetStage(shader, "PathTrace").FinishStage()
            .Build();

        _sampleIndex = 0;
    });
}

void PathTracer::ResizeRenderTexture(glm::uvec2 newSize) {
    _outputTextureView = dvk::TextureView::Create(GetDevice(),
        dvk::Texture::Create(GetDevice())
        .SetLabel("[Path Tracer] Output")
        .SetUsage(vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eTransferSrc)
        .SetFormat(vk::Format::eR32G32B32A32Sfloat)
        .SetExtent({ newSize.x, newSize.y, 1 })
        .Build()).Build();

    dvk::Binder()
        .BindTexture(0)
            .SetTextureType(vk::DescriptorType::eStorageImage)
            .SetImageLayout(vk::ImageLayout::eGeneral)
            .SetTextureView(_outputTextureView)
            .FinishTexture()
        .Update(_bindSet);

    _sampleIndex = 0;
    _hasHistory = false;
}

void PathTracer::Render(
    dvk::CommandBuffer& commandBuffer,
    uint32_t frameIndex,
    BindingProvider* environmentProvider,
    BindingProvider* directionalLightProvider,
    const dvk::Texture::Ref& dst,
    PushConstants pc
) {
    if (pc.cameraPos != _lastPc.cameraPos ||
        pc.cameraForward != _lastPc.cameraForward ||
        pc.cameraRight != _lastPc.cameraRight ||
        pc.cameraUp != _lastPc.cameraUp
    ) {
        _sampleIndex = 0;
    }
    _lastPc = pc;
    pc.sampleIndex = _sampleIndex++;

    commandBuffer.BeginRegion("Path Tracing", glm::vec4(0.6f, 0.6f, 0.4f, 1.0f));

    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(_outputTextureView->GetTexture())
            .SetLayout(_hasHistory ? vk::ImageLayout::eTransferSrcOptimal : vk::ImageLayout::eUndefined, vk::ImageLayout::eGeneral)
            .InferStagesAndAccess()
            .FinishImageBarrier()
        .FinishBarriers();

    commandBuffer.SetComputePipeline(_pipeline);
    GetRenderer().BindStaticBindSet(0, commandBuffer, frameIndex);
    GetRenderer().BindPerFrameBindSet(1, commandBuffer, frameIndex);
    environmentProvider->Bind(2, commandBuffer, frameIndex);
    directionalLightProvider->Bind(3, commandBuffer, frameIndex);
    GetRenderer().BindTexturesBindSet(4, commandBuffer, frameIndex);
    commandBuffer.SetBindSet(5, _bindSet);
    commandBuffer.PushConstant(0, vk::ShaderStageFlagBits::eCompute, pc);
    commandBuffer.Dispatch((_outputTextureView->GetTexture()->GetExtent().width + 31) / 32, (_outputTextureView->GetTexture()->GetExtent().height + 31) / 32);

    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(_outputTextureView->GetTexture())
            .SetLayout(vk::ImageLayout::eGeneral, vk::ImageLayout::eTransferSrcOptimal)
            .InferStagesAndAccess()
            .FinishImageBarrier()
        .AddImageBarrier()
            .SetImage(dst)
            .SetLayout(vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal)
            .SetStages({}, vk::PipelineStageFlagBits2::eTransfer)
            .SetAccess({}, vk::AccessFlagBits2::eTransferWrite)
            .FinishImageBarrier()
        .FinishBarriers();

    blitImage(
        commandBuffer.GetCommandBuffer(),
        *_outputTextureView->GetTexture()->GetImage(),
        *dst->GetImage(),
        _outputTextureView->GetTexture()->GetExtent(),
        0,
        0,
        0
    );

    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(dst)
            .SetLayout(vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eGeneral)
            .SetStages(vk::PipelineStageFlagBits2::eTransfer, vk::PipelineStageFlagBits2::eComputeShader)
            .SetAccess(vk::AccessFlagBits2::eTransferWrite, vk::AccessFlagBits2::eShaderStorageRead)
            .FinishImageBarrier()
        .FinishBarriers();

    commandBuffer.EndRegion();

    _hasHistory = true;
}
