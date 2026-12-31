#pragma once

#include "platform/Window.hpp"
#include "Provider.hpp"

#include <dvk/dvk.hpp>

class Gui {
public:
    Gui(GLFWwindow* window, const dvk::Presenter& presenter);
    ~Gui();

    void Resize(const dvk::Presenter& presenter);

    void BeginFrame();
    
    void Render();
    ImageBarrierSide BlitToSurface(
        dvk::CommandBuffer& commandBuffer,
        const vk::Image& surfaceImage,
        const vk::raii::ImageView& surfaceImageView,
        ImageBarrierSide surfaceImagePrevious,
        vk::Extent2D surfaceExtent);

    void DrawFpsOverlay();
    void DrawSettings();
    std::pair<bool, bool> DrawScreenshotCapture();

private:
    dvk::BindPool::Ref _bindPool;
};
