#include <Game.hpp>

#include <Provider.hpp>
#include <utils/Paths.hpp>
#include <assets/ImageLoader.hpp>

#include <imgui.h>

#include <utility>
#include <filesystem>

#include "settings/Settings.hpp"

constexpr std::chrono::milliseconds MIN_SHADER_RECOMPILE_INTERVAL(500);

Game::Game(Platform* platform, Window::Ref window, dvk::Surface& surface, dvk::Presenter& presenter)
  : platform(platform),
    window(std::move(window)),
    surface(surface),
    presenter(presenter),
    flyCamera(static_cast<GLFWwindow*>(this->window->GetNativeHandle()), glm::vec3(0.0f, 0.5f, 0.0f)),
    enablePathTracer(GetSettings().RegisterSetting(SettingsRegisterInfo<bool> {
        .categoryKey = "pathTracing",
        .categoryDisplayName = "Path Tracing",
        .key = "enablePathTracer",
        .displayName = "Enable Path Tracer",
        .defaultValue = true,
    }))
{
    gui = std::make_unique<Gui>(static_cast<GLFWwindow*>(this->window->GetNativeHandle()), presenter);
    postProcessing = std::make_unique<PostProcessing>();
    skybox = std::make_unique<Skybox>(Skybox::FromEquirectangularMap(&flyCamera, LoadHDRI(SKYBOX_HDRI_PATH)));
    directionalLight = std::make_unique<DirectionalLight>(&flyCamera);
    rasterRenderPath = std::make_unique<RasterRenderPath>();
    raytracingScene = std::make_shared<HardwareRaytracingScene>();
    SetupRenderer(raytracingScene, &flyCamera);
    pathTracer = std::make_unique<PathTracer>(skybox.get(), directionalLight.get());
    // terrain = std::make_unique<Terrain>(
    //     &flyCamera,
    //     skybox.get(),
    //     directionalLight.get()
    // );
    modelLoader = std::make_unique<ModelLoader>(
        &flyCamera,
        skybox.get(),
        directionalLight.get()
    );
    GetCommandEncoder().ExecuteAndWait([&](dvk::CommandBuffer& commandBuffer) {
        models.emplace_back(std::make_unique<Model>(modelLoader->LoadFile(commandBuffer, 0, RESOURCE_BASEPATH "/models/scenes/Bistro.glb", true)));

        // models.emplace_back(std::make_unique<Model>(modelLoader->LoadFile(commandBuffer, 0, RESOURCE_BASEPATH "/models/scenes/Sponza.glb", true)));
        // models[0]->GetRoot()->SetWScale(glm::vec3(0.01f, 0.01f, 0.01f));
        // models[0]->GetRoot()->SetWPos(glm::vec3(0.0f, -5.0f, 10.0f));

        // models.emplace_back(std::make_unique<Model>(modelLoader->LoadFile(commandBuffer, 0, RESOURCE_BASEPATH "/models/scenes/classroom2.glb", true)));
    });

    screenshotCapturer = std::make_unique<ScreenshotCapturer>();

    GetDevice().GetQueue().waitIdle();
    regenerateRenderTextures();
}

void Game::MainLoop() {
    platform->ProcessEvents();

    // Tick
    flyCamera.Tick();

    // Draw
    auto& onSurfaceReadySemaphore = GetCommandEncoder().WaitForNextFrame();
    auto [frameIndex, commandBuffer] = GetCommandEncoder().GetNextFrame();

    HotReload::Attempt(frameIndex, GetDevice());
    gui->BeginFrame();
    gui->DrawFpsOverlay();
    gui->DrawSettings();
    auto [wantsHdrCapture, wantsSdrCapture] = gui->DrawScreenshotCapture();

    flyCamera.UpdateUniforms(frameIndex);
    // terrain->Update(flyCamera.GetPos(), commandBuffer);
    GetRenderer().UploadWorldState(commandBuffer, frameIndex);

    if (enablePathTracer) {
        directionalLight->UploadUniformsForPathTracing(frameIndex);
    } else {
        commandBuffer.BeginRegion("CSM Depth");
        directionalLight->RegenerateLightSpaceMatrices(
            frameIndex,
            flyCamera.GetViewMat(),
            flyCamera.GetZNear(),
            flyCamera.GetZFar(),
            flyCamera.GetFovRad(),
            flyCamera.GetAspectRatio()
        );
        directionalLight->DrawShadowMap(commandBuffer, frameIndex);
        commandBuffer.EndRegion();
    }

    commandBuffer.BeginRegion("Main");
    GetRenderer().ComputeDrawCommands(commandBuffer, frameIndex, &flyCamera, true, enablePathTracer);

    auto renderTextureView = postProcessing->GetRenderTextureView(frameIndex);

    ImageBarrierSide renderTexturePrevious;
    if (enablePathTracer) {
        const float tanHalfFov = std::tan(flyCamera.GetFovRad() * 0.5f);
        renderTexturePrevious = pathTracer->Render(
            commandBuffer,
            frameIndex,
            skybox.get(),
            directionalLight.get(),
            renderTextureView->GetTexture(),
            PathTracer::PushConstants {
                .tlasAddress = raytracingScene->GetTLASAddress(frameIndex),
                .verticesAddress = GetRenderer().GetVerticesAddress(),
                .cameraPos = flyCamera.GetPos(),
                .cameraForward = flyCamera.GetForward(),
                .cameraRight = flyCamera.GetRight() * tanHalfFov * flyCamera.GetAspectRatio(),
                .width = presenter.GetExtent().width,
                .cameraUp = flyCamera.GetUp() * tanHalfFov,
                .height = presenter.GetExtent().height,
                .indicesAddress = GetRenderer().GetIndicesAddress(),
                .shaderToMaterialAddressesAddress = GetRenderer().GetShaderToMaterialAddressesAddress(frameIndex),
            }
        );
    } else {
        renderTexturePrevious = rasterRenderPath->Render(
            commandBuffer,
            frameIndex,
            renderTextureView,
            [&]() {
                GetRenderer().DrawOpaque(commandBuffer, frameIndex,
                    &flyCamera, skybox.get(), directionalLight.get());
                // terrain->Draw(window->getHandle(), commandBuffer, frameIndex,
                //     &flyCamera, skybox.get(), directionalLight.get());
                skybox->Draw(   commandBuffer, frameIndex,
                    &flyCamera);
                GetRenderer().DrawTransparent(commandBuffer, frameIndex,
                    &flyCamera, skybox.get(), directionalLight.get());
            });
    }
    commandBuffer.EndRegion();

    if (wantsHdrCapture) {
        renderTexturePrevious = screenshotCapturer->Capture(
            commandBuffer,
            frameIndex,
            renderTextureView->GetTexture(),
            renderTexturePrevious);
    }

    renderTexturePrevious = postProcessing->Render(
        commandBuffer,
        frameIndex,
        renderTexturePrevious);
    gui->Render();

    commandBuffer.BeginRegion("Blit");
    auto [result, imageIndex, surfaceImage, surfaceImageView, onRenderFinishedSemaphore] = presenter.GetNextImage(onSurfaceReadySemaphore);
    switch (result) {
        case dvk::PresenterResult::Fail_MustResize:
            resizeSurface();
            return;
        default:
            break;
    }

    ImageBarrierSide surfaceImagePrevious {
        .layout = vk::ImageLayout::eUndefined,
        .stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .access = {},
    };
    surfaceImagePrevious = postProcessing->BlitToSurface(
        commandBuffer,
        frameIndex,
        renderTexturePrevious,
        surfaceImage,
        surfaceImagePrevious);

    if (wantsSdrCapture) {
        surfaceImagePrevious = screenshotCapturer->Capture(
            commandBuffer,
            frameIndex,
            surfaceImage,
            presenter.GetExtent(),
            GetDisplaySurfaceFormat(),
            surfaceImagePrevious);
    }

    surfaceImagePrevious = gui->BlitToSurface(
        commandBuffer,
        surfaceImage,
        surfaceImageView,
        surfaceImagePrevious,
        presenter.GetExtent());

    commandBuffer.EndRegion();

    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(surfaceImage)
            .SetLayout(surfaceImagePrevious.layout, vk::ImageLayout::ePresentSrcKHR)
            .SetStages(surfaceImagePrevious.stage, vk::PipelineStageFlagBits2::eBottomOfPipe)
            .SetAccess(surfaceImagePrevious.access, {})
            .FinishImageBarrier()
        .FinishBarriers();

    GetCommandEncoder().SubmitFrame(frameIndex, onRenderFinishedSemaphore);
    result = presenter.Present(imageIndex);
    switch (result) {
        case dvk::PresenterResult::Fail_MustResize:
            resizeSurface();
            return;
        default:
            break;
    }
}

void Game::resizeSurface() {
    GetDevice().GetQueue().waitIdle();

    presenter.Resize(surface, { window->GetWidth(), window->GetHeight() });
    gui->Resize(presenter);

    regenerateRenderTextures();
}

void Game::regenerateRenderTextures() {
    rasterRenderPath->ResizeRenderTexture(glm::uvec2(presenter.GetExtent().width, presenter.GetExtent().height));
    pathTracer->ResizeRenderTexture(glm::uvec2(presenter.GetExtent().width, presenter.GetExtent().height));
    postProcessing->ResizeRenderTexture(glm::uvec2(presenter.GetExtent().width, presenter.GetExtent().height));
}