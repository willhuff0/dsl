#include <renderer/post_processing/PostProcessing.hpp>

#include "utils/Paths.hpp"
#include "Provider.hpp"
#include "settings/Settings.hpp"
#include "settings/SettingsProperties.hpp"

PostProcessing::PostProcessing()
    : _enableBloom(GetSettings().RegisterSetting(SettingsRegisterInfo<bool> {
        .categoryKey = "bloom",
        .categoryDisplayName = "Bloom",
        .key = "enableBloom",
        .displayName = "Enable Bloom",
        .defaultValue = true,
    }))
{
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

    GetSettings().RegisterSetting(SettingsRegisterInfo<float, ScalarSettingsProperties<float>> {
        .categoryKey = "toneMapping",
        .categoryDisplayName = "Tone Mapping",
        .key = "exposure",
        .displayName = "Exposure",
        .defaultValue = 1.0,
        .properties = ScalarSettingsProperties<float> {
            .minValue = -10.0f,
            .maxValue = 20.0f
        },
        .callback = [this](const auto& value) {
            _pc.exposure = value;
        },
    });
    GetSettings().RegisterSetting(SettingsRegisterInfo<int, EnumSettingsProperties> {
        .categoryKey = "toneMapping",
        .key = "mode",
        .displayName = "Tone Mapping Mode",
        .defaultValue = static_cast<int>(ToneMappingMode::AgX),
        .properties = EnumSettingsProperties {
            .enumeratorDisplayNames = {
                "Linear",
                "Reinhard",
                "ACES",
                "AgX",
            },
        },
        .callback = [this](const auto& value) {
            _pc.toneMappingMode = static_cast<ToneMappingMode>(value);
        },
    });
    GetSettings().RegisterSetting(SettingsRegisterInfo<int, EnumSettingsProperties> {
        .categoryKey = "toneMapping",
        .key = "agXLook",
        .displayName = "AgX Look",
        .defaultValue = static_cast<int>(AgXLook::Punchy),
        .properties = EnumSettingsProperties {
            .enumeratorDisplayNames = {
                "Default",
                "Golden",
                "Punchy",
            },
        },
        .callback = [this](const auto& value) {
            _pc.agXLook = static_cast<AgXLook>(value);
        },
    });

    _bloom.emplace();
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

    _bloom->ResizeRenderTexture(newSize, _inputTextureView);
}

dvk::TextureView::Ref PostProcessing::GetRenderTextureView(uint32_t frameIndex) {
    return _inputTextureView[frameIndex];
}

ImageBarrierSide PostProcessing::Render(
    dvk::CommandBuffer& commandBuffer,
    uint32_t frameIndex,
    ImageBarrierSide inputTexturePrevious
) {
    commandBuffer.BeginRegion("Post Processing");

    if (_enableBloom) {
        inputTexturePrevious = _bloom->Render(
            commandBuffer,
            frameIndex,
            _inputTextureView[frameIndex]->GetTexture(),
            inputTexturePrevious);
    }

    commandBuffer.BeginRegion("Color Correction");

    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(_inputTextureView[frameIndex]->GetTexture())
            .SetLayout(inputTexturePrevious.layout, vk::ImageLayout::eGeneral)
            .SetStages(inputTexturePrevious.stage, vk::PipelineStageFlagBits2::eComputeShader)
            .SetAccess(inputTexturePrevious.access, vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite)
            .FinishImageBarrier()
        .FinishBarriers();

    commandBuffer.SetComputePipeline(_colorCorrectionPipeline);
    commandBuffer.SetBindSet(0, _bindSet[frameIndex]);
    commandBuffer.PushConstant(0, vk::ShaderStageFlagBits::eCompute, _pc);
    auto extent = _inputTextureView[frameIndex]->GetTexture()->GetExtent();
    commandBuffer.Dispatch((extent.width + 31) / 32, (extent.height + 31) / 32);
    commandBuffer.EndRegion();

    commandBuffer.EndRegion();

    return ImageBarrierSide {
        .layout = vk::ImageLayout::eGeneral,
        .stage = vk::PipelineStageFlagBits2::eComputeShader,
        .access = vk::AccessFlagBits2::eShaderStorageWrite,
    };
}

ImageBarrierSide PostProcessing::BlitToSurface(
    dvk::CommandBuffer& commandBuffer,
    uint32_t frameIndex,
    ImageBarrierSide inputTexturePrevious,
    const vk::Image& surfaceImage,
    ImageBarrierSide surfaceImagePrevious
) {
    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(_inputTextureView[frameIndex]->GetTexture())
            .SetLayout(inputTexturePrevious.layout, vk::ImageLayout::eTransferSrcOptimal)
            .SetStages(inputTexturePrevious.stage, vk::PipelineStageFlagBits2::eTransfer)
            .SetAccess(inputTexturePrevious.access, vk::AccessFlagBits2::eTransferRead)
            .FinishImageBarrier()
        .AddImageBarrier()
            .SetImage(surfaceImage)
            .SetLayout(surfaceImagePrevious.layout, vk::ImageLayout::eTransferDstOptimal)
            .SetStages(surfaceImagePrevious.stage, vk::PipelineStageFlagBits2::eTransfer)
            .SetAccess(surfaceImagePrevious.access, vk::AccessFlagBits2::eTransferWrite)
            .FinishImageBarrier()
        .FinishBarriers();

    commandBuffer.BlitImage()
        .SetSrc(_inputTextureView[frameIndex]->GetTexture())
        .SetDst(surfaceImage)
        .SetFullColorRegion()
        .FinishImageBlit();

    return ImageBarrierSide {
        .layout = vk::ImageLayout::eTransferDstOptimal,
        .stage = vk::PipelineStageFlagBits2::eTransfer,
        .access = vk::AccessFlagBits2::eTransferWrite,
    };
}
