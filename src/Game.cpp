#include <Game.hpp>

#include <Provider.hpp>
#include <utils/Paths.hpp>
#include <assets/ImageLoader.hpp>

#include <imgui.h>

#include <utility>
#include <filesystem>

constexpr std::chrono::milliseconds MIN_SHADER_RECOMPILE_INTERVAL(500);

Game::Game(Platform* platform, Window::Ref window, dvk::Surface& surface, dvk::Presenter& presenter)
    : platform(platform),
      window(std::move(window)),
      surface(surface),
      presenter(presenter),
      flyCamera(static_cast<GLFWwindow*>(this->window->GetNativeHandle()), glm::vec3(0.0f, 0.5f, 10.0f)) {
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
        models.emplace_back(std::make_unique<Model>(modelLoader->LoadFile(commandBuffer, 0, RESOURCE_BASEPATH "/models/Bistro_Godot.glb", true)));
        // models[0]->GetRoot()->SetWScale(glm::vec3(0.01f, 0.01f, 0.01f));
        // models[0]->GetRoot()->SetWPos(glm::vec3(0.0f, -5.0f, 0.0f));
    });

    GetDevice().GetQueue().waitIdle();
    regenerateRenderTextures();
}

void Game::MainLoop() {
    platform->ProcessEvents();

    // Tick
    flyCamera.Tick();

    if (glfwGetKey(static_cast<GLFWwindow*>(window->GetNativeHandle()), GLFW_KEY_P)) {
        if (!enablePathTracerInputToggle) {
            enablePathTracer = !enablePathTracer;
            enablePathTracerInputToggle = true;
        }
    } else {
        enablePathTracerInputToggle = false;
    }

    if (glfwGetKey(static_cast<GLFWwindow*>(window->GetNativeHandle()), GLFW_KEY_1)) toneMappingMode = ToneMappingMode::Linear;
    if (glfwGetKey(static_cast<GLFWwindow*>(window->GetNativeHandle()), GLFW_KEY_2)) toneMappingMode = ToneMappingMode::Reinhard;
    if (glfwGetKey(static_cast<GLFWwindow*>(window->GetNativeHandle()), GLFW_KEY_3)) toneMappingMode = ToneMappingMode::ACES;
    if (glfwGetKey(static_cast<GLFWwindow*>(window->GetNativeHandle()), GLFW_KEY_4)) toneMappingMode = ToneMappingMode::AgX;
    if (glfwGetKey(static_cast<GLFWwindow*>(window->GetNativeHandle()), GLFW_KEY_8)) agXLook = AgXLook::Default;
    if (glfwGetKey(static_cast<GLFWwindow*>(window->GetNativeHandle()), GLFW_KEY_9)) agXLook = AgXLook::Golden;
    if (glfwGetKey(static_cast<GLFWwindow*>(window->GetNativeHandle()), GLFW_KEY_0)) agXLook = AgXLook::Punchy;

    // Draw
    auto& onSurfaceReadySemaphore = GetCommandEncoder().WaitForNextFrame();
    auto [frameIndex, commandBuffer] = GetCommandEncoder().GetNextFrame();

    HotReload::Attempt(frameIndex, GetDevice());
    gui->BeginFrame();
    gui->DrawFpsOverlay();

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

    if (enablePathTracer) {
        const float tanHalfFov = std::tan(flyCamera.GetFovRad() * 0.5f);
        pathTracer->Render(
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
                .maxBounces = 4,
                .cameraRight = flyCamera.GetRight() * tanHalfFov * flyCamera.GetAspectRatio(),
                .width = presenter.GetExtent().width,
                .cameraUp = flyCamera.GetUp() * tanHalfFov,
                .height = presenter.GetExtent().height,
                .indicesAddress = GetRenderer().GetIndicesAddress(),
                .shaderToMaterialAddressesAddress = GetRenderer().GetShaderToMaterialAddressesAddress(frameIndex),
            }
        );
    } else {
        rasterRenderPath->Render(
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

    postProcessing->Render(commandBuffer, frameIndex, PostProcessing::PushConstants {
        .width = presenter.GetExtent().width,
        .height = presenter.GetExtent().height,
        .toneMappingMode = toneMappingMode,
        .agXLook = agXLook,
    });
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
    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(surfaceImage)
            .SetLayout(vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal)
            .SetStages({}, vk::PipelineStageFlagBits2::eTransfer)
            .SetAccess({}, vk::AccessFlagBits2::eTransferWrite)
            .FinishImageBarrier()
        .FinishBarriers();
    postProcessing->BlitToSurface(commandBuffer, frameIndex, surfaceImage);

    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(surfaceImage)
            .SetLayout(vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eColorAttachmentOptimal)
            .SetStages(vk::PipelineStageFlagBits2::eTransfer, vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .SetAccess(vk::AccessFlagBits2::eTransferWrite, vk::AccessFlagBits2::eColorAttachmentWrite)
            .FinishImageBarrier()
        .FinishBarriers();
    gui->BlitToSurface(commandBuffer, surfaceImageView, presenter.GetExtent());

    commandBuffer.EndRegion();

    commandBuffer.InsertBarriers()
        .AddImageBarrier()
            .SetImage(surfaceImage)
            .SetLayout(vk::ImageLayout::eColorAttachmentOptimal, vk::ImageLayout::ePresentSrcKHR)
            .SetStages(vk::PipelineStageFlagBits2::eColorAttachmentOutput, vk::PipelineStageFlagBits2::eBottomOfPipe)
            .SetAccess(vk::AccessFlagBits2::eColorAttachmentWrite, {})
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