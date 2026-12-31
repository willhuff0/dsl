#include <renderer/raytracing/PathTracer.hpp>

#include "renderer/Renderer.hpp"
#include "utils/Paths.hpp"
#include "Provider.hpp"
#include "settings/Settings.hpp"
#include "settings/SettingsProperties.hpp"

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

    GetSettings().RegisterSetting(SettingsRegisterInfo<int, IntSettingsProperties<int>> {
        .categoryKey = "pathTracing",
        .categoryDisplayName = "Path Tracing",
        .key = "maxBounces",
        .displayName = "Max Bounces",
        .defaultValue = 4,
        .properties = IntSettingsProperties<int> {
            .minValue = 0,
            .maxValue = 16,
        },
        .callback = [this](const auto& maxBounces) {
            if (maxBounces < _maxBounces) {
                _sampleIndex = 0;
            }
            _maxBounces = maxBounces;
        }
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

ImageBarrierSide PathTracer::Render(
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
    pc.maxBounces = _maxBounces;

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

    commandBuffer.BlitImage()
        .SetSrc(_outputTextureView->GetTexture())
        .SetDst(dst->GetImage())
        .SetFullColorRegion()
        .FinishImageBlit();

    commandBuffer.EndRegion();

    _hasHistory = true;

    return ImageBarrierSide {
        .layout = vk::ImageLayout::eTransferDstOptimal,
        .stage = vk::PipelineStageFlagBits2::eTransfer,
        .access = vk::AccessFlagBits2::eTransferWrite,
    };
}
