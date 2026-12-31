#pragma once

#include "Provider.hpp"

#include <dvk/dvk.hpp>

class ScreenshotCapturer {
public:
    ImageBarrierSide Capture(
        dvk::CommandBuffer& commandBuffer,
        uint32_t frameIndex,
        vk::Image src,
        vk::Extent2D srcExtent,
        vk::Format srcFormat,
        ImageBarrierSide srcPrevious
    );
    ImageBarrierSide Capture(
        dvk::CommandBuffer& commandBuffer,
        uint32_t frameIndex,
        const dvk::Texture::Ref& src,
        ImageBarrierSide srcPrevious
    );

private:
    dvk::Buffer::Ref _buffer;

    bool _captureInProgress = false;
    uint32_t _currentCaptureWidth = 0;
    uint32_t _currentCaptureHeight = 0;
    vk::Format _currentCaptureFormat = vk::Format::eUndefined;

    bool _maybeResizeBuffer(uint32_t frameIndex, vk::DeviceSize size);
    void _readBufferOnCpu();
};
