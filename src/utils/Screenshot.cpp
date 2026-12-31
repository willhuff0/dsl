#include <utils/Screenshot.hpp>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#include <glm/gtc/packing.hpp>

#include <stdexcept>
#include <string>
#include <vector>
#include <cstring>
#include <iostream>
#include <utility>
#include <chrono>
#include <format>
#include <filesystem>

static uint32_t getFormatSize(vk::Format format) {
    switch (format) {
        case vk::Format::eR32G32B32A32Sfloat:
            return 16;
        case vk::Format::eR16G16B16A16Sfloat:
            return 8;
        case vk::Format::eB8G8R8A8Unorm:
        case vk::Format::eR8G8B8A8Unorm:
            return 4;
        default:
            throw std::runtime_error("Unknown Source Format for Screenshot!");
    }
}

std::string getTimestamp() {
    auto now = std::chrono::floor<std::chrono::seconds>(
        std::chrono::system_clock::now()
    );
    return std::format("{:%Y-%m-%d_%H-%M-%S}", now);
}

ImageBarrierSide ScreenshotCapturer::Capture(
    dvk::CommandBuffer& commandBuffer,
    uint32_t frameIndex,
    vk::Image src,
    vk::Extent2D srcExtent,
    vk::Format srcFormat,
    ImageBarrierSide srcPrevious
) {
    if (_captureInProgress) return srcPrevious;
    _captureInProgress = true;

    commandBuffer.BeginRegion("Screenshot");

    _currentCaptureWidth = srcExtent.width;
    _currentCaptureHeight = srcExtent.height;
    _currentCaptureFormat = srcFormat;
    auto size = _currentCaptureWidth * _currentCaptureHeight * getFormatSize(_currentCaptureFormat);

    auto barrierBuilder = commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(src)
            .SetLayout(srcPrevious.layout, vk::ImageLayout::eTransferSrcOptimal)
            .SetStages(srcPrevious.stage, vk::PipelineStageFlagBits2::eTransfer)
            .SetAccess(srcPrevious.access, vk::AccessFlagBits2::eTransferRead)
            .FinishImageBarrier();
    if (!_maybeResizeBuffer(frameIndex, size)) {
        barrierBuilder.AddBufferBarrier()
            .SetBuffer(_buffer)
            .SetStages(vk::PipelineStageFlagBits2::eHost, vk::PipelineStageFlagBits2::eTransfer)
            .SetAccess(vk::AccessFlagBits2::eHostRead, vk::AccessFlagBits2::eTransferWrite)
            .FinishBufferBarrier();
    }
    barrierBuilder.FinishBarriers();

    commandBuffer.CopyImageToBuffer()
        .SetSrc(src)
        .SetDst(_buffer)
        .SetFullColorRegion({ .width = srcExtent.width, .height = srcExtent.height, .depth = 1 })
        .FinishImageToBufferCopy();

    commandBuffer.InsertBarriers()
        .AddBufferBarrier()
            .SetBuffer(_buffer)
            .SetStages(vk::PipelineStageFlagBits2::eTransfer, vk::PipelineStageFlagBits2::eHost)
            .SetAccess(vk::AccessFlagBits2::eTransferWrite, vk::AccessFlagBits2::eHostRead)
            .FinishBufferBarrier()
        .FinishBarriers();

    commandBuffer.EndRegion();

    static char dummy;
    GetCommandEncoder().DropRefOnceNotInUse(frameIndex, std::shared_ptr<void>(&dummy, [this](void* _) {
        _readBufferOnCpu();
    }));

    return ImageBarrierSide {
        .layout = vk::ImageLayout::eTransferSrcOptimal,
        .stage = vk::PipelineStageFlagBits2::eTransfer,
        .access = vk::AccessFlagBits2::eTransferRead,
    };
}

ImageBarrierSide ScreenshotCapturer::Capture(
    dvk::CommandBuffer& commandBuffer,
    uint32_t frameIndex,
    const dvk::Texture::Ref& src,
    ImageBarrierSide srcPrevious
) {
    return Capture(
        commandBuffer,
        frameIndex,
        src->GetImage(),
        { src->GetExtent().width, src->GetExtent().height },
        src->GetFormat(),
        srcPrevious);
}

bool ScreenshotCapturer::_maybeResizeBuffer(uint32_t frameIndex, vk::DeviceSize size) {
    if (_buffer != nullptr && size <= _buffer->GetSize()) return false;

    GetCommandEncoder().DropRefOnceNotInUse(frameIndex, _buffer);
    _buffer = dvk::Buffer::Create(GetDevice())
        .SetLabel("[Screenshot] Buffer")
        .SetUsage(vk::BufferUsageFlagBits::eTransferDst | vk::BufferUsageFlagBits::eTransferSrc)
        .SetSize(size)
        .AllowRandomAccess()
        .EnablePersistentMapping()
        .Build();

    return true;
}

void ScreenshotCapturer::_readBufferOnCpu() {
    try {
        const int width = static_cast<int>(_currentCaptureWidth);
        const int height = static_cast<int>(_currentCaptureHeight);
        const size_t pixelCount = static_cast<size_t>(_currentCaptureWidth) * _currentCaptureHeight;

        _buffer->Invalidate();
        const void* mapped = _buffer->GetMappedData();

        auto path = std::filesystem::path("screenshots") / getTimestamp();
        std::filesystem::create_directories(path.parent_path());

        auto hdrPath = path.string() + ".hdr";
        auto pngPath = path.string() + ".png";

        int ok = 0;
        switch (_currentCaptureFormat) {
            case vk::Format::eR32G32B32A32Sfloat: {
                std::vector<float> pixels(pixelCount * 4);
                std::memcpy(pixels.data(), mapped, pixels.size() * sizeof(float));
                ok = stbi_write_hdr(hdrPath.c_str(), width, height, 4, pixels.data());
                break;
            }
            case vk::Format::eR16G16B16A16Sfloat: {
                const auto* src = static_cast<const uint16_t*>(mapped);
                std::vector<float> pixels(pixelCount * 4);
                for (size_t i = 0; i < pixels.size(); i++) {
                    pixels[i] = glm::unpackHalf1x16(src[i]);
                }
                ok = stbi_write_hdr(hdrPath.c_str(), width, height, 4, pixels.data());
                break;
            }
            case vk::Format::eB8G8R8A8Unorm:
            case vk::Format::eR8G8B8A8Unorm: {
                std::vector<uint8_t> pixels(pixelCount * 4);
                std::memcpy(pixels.data(), mapped, pixels.size());
                for (size_t i = 0; i < pixels.size(); i += 4) {
                    if (_currentCaptureFormat == vk::Format::eB8G8R8A8Unorm) {
                        std::swap(pixels[i], pixels[i + 2]);
                    }
                    pixels[i + 3] = 255;
                }
                ok = stbi_write_png(pngPath.c_str(), width, height, 4, pixels.data(), width * 4);
                break;
            }
            default:
                break;
        }

        if (!ok) std::cerr << "stbi failed to write screenshot!\n";
    } catch (std::exception& _) {
        std::cerr << "An exception occurred while writing screenshot!\n";
    }

    _captureInProgress = false;
}
