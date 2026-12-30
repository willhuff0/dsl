#include <renderer/post_processing/Bloom.hpp>

#include "utils/Paths.hpp"
#include "settings/Settings.hpp"
#include "settings/SettingsProperties.hpp"

Bloom::Bloom()
    : _filterRadius(GetSettings().RegisterSetting(SettingsRegisterInfo<float, ScalarSettingsProperties<float>> {
        .categoryKey = "bloom",
        .categoryDisplayName = "Bloom",
        .key = "filterRadius",
        .displayName = "Filter Radius",
        .defaultValue = 0.005f,
    })),
    _bias(GetSettings().RegisterSetting(SettingsRegisterInfo<float, ScalarSettingsProperties<float>> {
        .categoryKey = "bloom",
        .key = "bias",
        .displayName = "Bias",
        .defaultValue = 0.04f,
    })),
    _intensity(GetSettings().RegisterSetting(SettingsRegisterInfo<float, ScalarSettingsProperties<float>> {
        .categoryKey = "bloom",
        .key = "intensity",
        .displayName = "Intensity",
        .defaultValue = 1.0f,
        .properties = {
            .maxValue = 10.0f,
        },
    }))
{
    _samplerBindSetLayout = dvk::BindSetLayout::Create(GetDevice())
        .SetLabel("[PP] Bloom Sampler Bind Set Layout")
        .AddEntry(0)
            .SetType(vk::DescriptorType::eSampler)
            .SetStage(vk::ShaderStageFlagBits::eCompute)
            .FinishEntry()
        .Build();
    _blurBindSetLayout = dvk::BindSetLayout::Create(GetDevice())
        .SetLabel("[PP] Bloom Blur Bind Set Layout")
        .AddEntry(0)
            .SetType(vk::DescriptorType::eSampledImage)
            .SetStage(vk::ShaderStageFlagBits::eCompute)
            .FinishEntry()
        .AddEntry(1)
            .SetType(vk::DescriptorType::eStorageImage)
            .SetStage(vk::ShaderStageFlagBits::eCompute)
            .FinishEntry()
        .Build();

    _blurPipelineLayout = dvk::PipelineLayout::Create(GetDevice())
        .SetLabel("[PP] Bloom Blur Pipeline Layout")
        .AddPushConstantRange()
            .SetStage(vk::ShaderStageFlagBits::eCompute)
            .SetSize(sizeof(BlurPushConstants))
            .FinishPushConstantRange()
        .AddBindSetLayout(_samplerBindSetLayout)
        .AddBindSetLayout(_blurBindSetLayout)
        .Build();

    _blendBindSetLayout = dvk::BindSetLayout::Create(GetDevice())
        .SetLabel("[PP] Bloom Blend Bind Set Layout")
        .AddEntry(0)
            .SetType(vk::DescriptorType::eStorageImage)
            .SetStage(vk::ShaderStageFlagBits::eCompute)
            .FinishEntry(2)
        .Build();

    _blendPipelineLayout = dvk::PipelineLayout::Create(GetDevice())
        .SetLabel("[PP] Bloom Blend Pipeline Layout")
        .AddPushConstantRange()
            .SetStage(vk::ShaderStageFlagBits::eCompute)
            .SetSize(sizeof(BlendPushConstants))
            .FinishPushConstantRange()
        .AddBindSetLayout(_blendBindSetLayout)
        .Build();

    _blendWatcher = ShaderHotReload::CreateAndWatch(POST_PROCESSING_BLOOM_BLEND_SHADER_PATH, [this](const std::string& path) {
        auto shader = dvk::Shader::LoadFile(GetDevice(), path, "[PP] Bloom Blend Shader");
        _blendPipeline = dvk::ComputePipeline::Create(GetDevice(), _blendPipelineLayout)
            .SetLabel("[PP] Bloom Blend Pipeline")
            .SetStage(shader, "Blend").FinishStage()
            .Build();
    });

    _blurWatcher = ShaderHotReload::CreateAndWatch(POST_PROCESSING_BLOOM_BLUR_SHADER_PATH, [this](const std::string& path) {
        auto shader = dvk::Shader::LoadFile(GetDevice(), path, "[PP] Bloom Blur Shader");
        _downsamplePipeline = dvk::ComputePipeline::Create(GetDevice(), _blurPipelineLayout)
            .SetLabel("[PP] Bloom Downsample Pipeline")
            .SetStage(shader, "Downsample").FinishStage()
            .Build();
        _upsamplePipeline = dvk::ComputePipeline::Create(GetDevice(), _blurPipelineLayout)
            .SetLabel("[PP] Bloom Upsample Pipeline")
            .SetStage(shader, "Upsample").FinishStage()
            .Build();
    });

    _sampler = dvk::Sampler::Create(GetDevice())
        .SetAddressMode(vk::SamplerAddressMode::eClampToEdge)
        .SetFilter(vk::Filter::eLinear)
        .Build();

    _samplerBindSet = dvk::BindSet::Create(GetDevice(), GetBindPool(), _samplerBindSetLayout, "[PP] Bloom Sampler Bind Set");
    dvk::Binder()
        .BindSampler(0)
            .SetSampler(_sampler)
            .FinishSampler()
        .Update(_samplerBindSet);

    for (uint32_t i = 0; i < MAX_BLOOM_BLUR_MIP_LEVELS; i++) {
        _blurMipDownBindSets[i] = dvk::BindSet::Create<FRAMES_IN_FLIGHT>(GetDevice(), GetBindPool(), _blurBindSetLayout, "[PP] Bloom Blur Down Bind Set (" + std::to_string(i) + ")");
        _blurMipUpBindSets[i] = dvk::BindSet::Create<FRAMES_IN_FLIGHT>(GetDevice(), GetBindPool(), _blurBindSetLayout, "[PP] Bloom Blur Up Bind Set (" + std::to_string(i) + ")");
    }

    _blendBindSet = dvk::BindSet::Create<FRAMES_IN_FLIGHT>(GetDevice(), GetBindPool(), _blendBindSetLayout, "[PP] Bloom Blend Bind Set");

    GetSettings().RegisterSetting(SettingsRegisterInfo<int, IntSettingsProperties<int>> {
        .categoryKey = "bloom",
        .key = "sampleSteps",
        .displayName = "Sample Steps",
        .defaultValue = 7,
        .properties = {
            .minValue = 2,
            .maxValue = MAX_BLOOM_BLUR_MIP_LEVELS,
        },
        .callback = [this](const auto& value) {
            _sampleSteps = std::clamp<int>(value, 2, MAX_BLOOM_BLUR_MIP_LEVELS);
        },
    });
}

void Bloom::ResizeRenderTexture(
    glm::uvec2 newSize,
    const dvk::TextureView::Refs<FRAMES_IN_FLIGHT>& baseTextureView
) {
    auto maxMipLevels = static_cast<uint32_t>(std::floor(std::log2(std::max(newSize.x, newSize.y)))) + 1;
    auto mipLevels = std::min(MAX_BLOOM_BLUR_MIP_LEVELS, maxMipLevels);

    auto bloomTexture = dvk::Texture::Create(GetDevice())
        .SetLabel("[PP] Bloom Texture")
        .SetUsage(vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst)
        .SetFormat(GetRenderTextureFormat())
        .SetExtent({ newSize.x, newSize.y, 1 })
        .SetMipLevelCount(mipLevels)
        .Build<FRAMES_IN_FLIGHT>();

    _blurMipTextureViews.clear();
    _blurMipSizes.clear();

    glm::uvec2 mipSize = newSize;
    for (uint32_t j = 0; j < mipLevels; j++) {
        auto& blurMipTextureView = _blurMipTextureViews.emplace_back();

        _blurMipSizes.emplace_back(mipSize);
        mipSize /= 2;

        for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; i++) {
            blurMipTextureView[i] = dvk::TextureView::Create(GetDevice(), bloomTexture[i])
                .SetLabel("[PP] Bloom Blur Texture View (" + std::to_string(i) + ", " + std::to_string(j) + ")")
                .SetMipLevel(j)
                .Build();
        }
    }

    for (uint32_t j = 1; j < mipLevels; j++) {
        auto& srcMipTextureView = _blurMipTextureViews[j - 1];
        auto& dstMipTextureView = _blurMipTextureViews[j];

        for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; i++) {
            dvk::Binder()
                .BindTexture(0)
                    .SetTextureType(vk::DescriptorType::eSampledImage)
                    .SetImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal)
                    .SetTextureView(srcMipTextureView[i])
                    .FinishTexture()
                .BindTexture(1)
                    .SetTextureType(vk::DescriptorType::eStorageImage)
                    .SetImageLayout(vk::ImageLayout::eGeneral)
                    .SetTextureView(dstMipTextureView[i])
                    .FinishTexture()
                .Update(_blurMipDownBindSets[j - 1][i]);
        }
    }
    for (uint32_t j = mipLevels - 1; j > 0; j--) {
        auto& srcMipTextureView = _blurMipTextureViews[j];
        auto& dstMipTextureView = _blurMipTextureViews[j - 1];

        for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; i++) {
            dvk::Binder()
                .BindTexture(0)
                    .SetTextureType(vk::DescriptorType::eSampledImage)
                    .SetImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal)
                    .SetTextureView(srcMipTextureView[i])
                    .FinishTexture()
                .BindTexture(1)
                    .SetTextureType(vk::DescriptorType::eStorageImage)
                    .SetImageLayout(vk::ImageLayout::eGeneral)
                    .SetTextureView(dstMipTextureView[i])
                    .FinishTexture()
                .Update(_blurMipUpBindSets[j - 1][i]);
        }
    }

    for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; i++) {
        _blendTextureView[i] = dvk::TextureView::Create(GetDevice(), bloomTexture[i])
            .SetLabel("[PP] Bloom Blend Texture View (" + std::to_string(i) + ")")
            .SetMipLevel(0)
            .Build();

        dvk::Binder()
            .BindTexture(0)
                .SetTextureType(vk::DescriptorType::eStorageImage)
                .SetImageLayout(vk::ImageLayout::eGeneral)
                .SetTextureView(baseTextureView[i])
                .FinishTexture()
            .BindTexture(1)
                .SetTextureType(vk::DescriptorType::eStorageImage)
                .SetImageLayout(vk::ImageLayout::eGeneral)
                .SetTextureView(_blendTextureView[i])
                .FinishTexture()
            .Update(_blendBindSet[i]);
    }
}

ImageBarrierSide Bloom::Render(
    dvk::CommandBuffer& commandBuffer,
    uint32_t frameIndex,
    dvk::Texture::Ref& dst,
    ImageBarrierSide dstPrevious
) {
    commandBuffer.BeginRegion("Bloom");

    auto mipLevels = std::min(static_cast<int>(_blurMipTextureViews.size()), _sampleSteps);
    auto extent = _blendTextureView[frameIndex]->GetTexture()->GetExtent();
    auto& blurTexture = _blurMipTextureViews[0][frameIndex]->GetTexture();

    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(dst)
            .SetLayout(dstPrevious.layout, vk::ImageLayout::eTransferSrcOptimal)
            .SetStages(dstPrevious.stage, vk::PipelineStageFlagBits2::eTransfer)
            .SetAccess(dstPrevious.access, vk::AccessFlagBits2::eTransferRead)
            .FinishImageBarrier()
        .AddImageBarrier()
           .SetImage(blurTexture)
           .SetMipLevels(0)
           .SetLayout(vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal)
           .SetStages({}, vk::PipelineStageFlagBits2::eTransfer)
           .SetAccess({}, vk::AccessFlagBits2::eTransferWrite)
           .FinishImageBarrier()
        .FinishBarriers();

    commandBuffer.BlitImage()
        .SetSrc(dst)
        .SetDst(blurTexture)
        .SetFullColorRegion()
        .FinishImageBlit();

    commandBuffer.InsertBarriers()
        .AddImageBarrier()
           .SetImage(blurTexture)
           .SetMipLevels(0)
           .SetLayout(vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal)
           .SetStages(vk::PipelineStageFlagBits2::eTransfer, vk::PipelineStageFlagBits2::eComputeShader)
           .SetAccess(vk::AccessFlagBits2::eTransferWrite, vk::AccessFlagBits2::eShaderSampledRead)
           .FinishImageBarrier()
        .AddImageBarrier()
            .SetImage(blurTexture)
            .SetMipLevels(1, vk::RemainingMipLevels)
            .SetLayout(vk::ImageLayout::eUndefined, vk::ImageLayout::eGeneral)
            .SetStages({}, vk::PipelineStageFlagBits2::eComputeShader)
            .SetAccess({}, vk::AccessFlagBits2::eShaderStorageWrite)
            .FinishImageBarrier()
        .FinishBarriers();

    commandBuffer.BeginRegion("Downsample");

    commandBuffer.SetComputePipeline(_downsamplePipeline);
    commandBuffer.SetBindSet(0, _samplerBindSet);
    for (uint32_t j = 0; j < mipLevels - 1; j++) {
        commandBuffer.SetBindSet(1, _blurMipDownBindSets[j][frameIndex]);
        auto mipSize = _blurMipSizes[j + 1];
        commandBuffer.Dispatch((mipSize.x + 31) / 32, (mipSize.y + 31) / 32);

        commandBuffer.InsertBarriers()
            .AddImageBarrier()
                .SetImage(blurTexture)
                .SetMipLevels(j + 1)
                .SetLayout(vk::ImageLayout::eGeneral, vk::ImageLayout::eShaderReadOnlyOptimal)
                .SetStages(vk::PipelineStageFlagBits2::eComputeShader, vk::PipelineStageFlagBits2::eComputeShader)
                .SetAccess(vk::AccessFlagBits2::eShaderStorageWrite, vk::AccessFlagBits2::eShaderSampledRead)
                .FinishImageBarrier()
        .FinishBarriers();
    }

    commandBuffer.EndRegion();
    commandBuffer.BeginRegion("Upsample");

    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(blurTexture)
            .SetMipLevels(0, mipLevels - 1)
            .SetLayout(vk::ImageLayout::eShaderReadOnlyOptimal, vk::ImageLayout::eGeneral)
            .SetStages(vk::PipelineStageFlagBits2::eComputeShader, vk::PipelineStageFlagBits2::eComputeShader)
            .SetAccess(vk::AccessFlagBits2::eShaderSampledRead, vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite)
            .FinishImageBarrier()
        .FinishBarriers();

    commandBuffer.SetComputePipeline(_upsamplePipeline);
    const uint32_t lastMip = mipLevels - 1;
    for (uint32_t j = lastMip; j > 0; j--) {
        const auto accumulatedMips = static_cast<float>(lastMip - j + 1);
        commandBuffer.PushConstant(0, vk::ShaderStageFlagBits::eCompute, BlurPushConstants {
            .filterRadius = _filterRadius,
            .srcWeight = j == 1 ? 1.0f : accumulatedMips / (accumulatedMips + 1.0f),
        });
        commandBuffer.SetBindSet(1, _blurMipUpBindSets[j - 1][frameIndex]);
        auto mipSize = _blurMipSizes[j - 1];
        commandBuffer.Dispatch((mipSize.x + 31) / 32, (mipSize.y + 31) / 32);

        if (j - 1 > 0) {
            commandBuffer.InsertBarriers()
                .AddImageBarrier()
                    .SetImage(blurTexture)
                    .SetMipLevels(j - 1)
                    .SetLayout(vk::ImageLayout::eGeneral, vk::ImageLayout::eShaderReadOnlyOptimal)
                    .SetStages(vk::PipelineStageFlagBits2::eComputeShader, vk::PipelineStageFlagBits2::eComputeShader)
                    .SetAccess(vk::AccessFlagBits2::eShaderStorageWrite, vk::AccessFlagBits2::eShaderSampledRead)
                    .FinishImageBarrier()
            .FinishBarriers();
        }
    }

    commandBuffer.EndRegion();

    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(dst)
            .SetLayout(vk::ImageLayout::eTransferSrcOptimal, vk::ImageLayout::eGeneral)
            .SetStages(vk::PipelineStageFlagBits2::eTransfer, vk::PipelineStageFlagBits2::eComputeShader)
            .SetAccess(vk::AccessFlagBits2::eTransferRead, vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite)
            .FinishImageBarrier()
        .AddImageBarrier()
            .SetImage(blurTexture)
            .SetMipLevels(0)
            .SetStages(vk::PipelineStageFlagBits2::eComputeShader, vk::PipelineStageFlagBits2::eComputeShader)
            .SetAccess(vk::AccessFlagBits2::eShaderStorageWrite, vk::AccessFlagBits2::eShaderStorageRead)
            .FinishImageBarrier()
        .FinishBarriers();

    commandBuffer.SetComputePipeline(_blendPipeline);
    commandBuffer.SetBindSet(0, _blendBindSet[frameIndex]);
    commandBuffer.PushConstant(0, vk::ShaderStageFlagBits::eCompute, BlendPushConstants {
        .bias = _bias,
        .intensity = _intensity,
    });
    commandBuffer.Dispatch((extent.width + 31) / 32, (extent.height + 31) / 32);

    commandBuffer.EndRegion();

    return ImageBarrierSide {
        .layout = vk::ImageLayout::eGeneral,
        .stage = vk::PipelineStageFlagBits2::eComputeShader,
        .access = vk::AccessFlagBits2::eShaderStorageWrite,
    };
}
