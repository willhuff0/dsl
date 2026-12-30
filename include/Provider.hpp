#pragma once

#include "platform/Platform.hpp"

#include <dvk/dvk.hpp>
#include <glm/glm.hpp>

#include "utils/BindingProvider.hpp"

struct ImageBarrierSide {
    vk::ImageLayout layout;
    vk::PipelineStageFlags2 stage;
    vk::AccessFlags2 access;
};

class Renderer;
class BindingProvider;
class IRaytracingScene;
class Settings;

constexpr uint32_t FRAMES_IN_FLIGHT = 2;
constexpr vk::Format SHADOW_DEPTH_FORMAT = vk::Format::eD32Sfloat;

void SetupProvider(
    Platform* platform,
    dvk::Instance* instance,
    dvk::Device* device,
    dvk::CommandEncoder* commandEncoder,
    vk::Format surfaceFormat);
void SetupRenderer(std::shared_ptr<IRaytracingScene> raytracingScene, BindingProvider* cameraProvider);
void FreeProvider();

Platform* GetPlatform();
dvk::Instance& GetInstance();
dvk::Device& GetDevice();
dvk::CommandEncoder& GetCommandEncoder();
dvk::BindPool::Ref& GetBindPool();
vk::Format GetRenderTextureFormat();
vk::Format GetDisplaySurfaceFormat();

vk::Format GetDepthFormat();
vk::SampleCountFlagBits GetMultisampleCount();

void SetDebugTextureView(dvk::TextureView::Ref debugTextureView);
const dvk::TextureView::Ref& GetDebugTextureView();
const dvk::BindSetLayout::Ref& GetDebugTextureBindSetLayout();
const dvk::BindSet::Ref& GetDebugTextureBindSet();

Renderer& GetRenderer();
Settings& GetSettings();
