#pragma once

#include <platform/Platform.hpp>
#include <dvk/dvk.hpp>

#include "utils/hot_reload/HotReload.hpp"
#include "FlyCamera.hpp"
#include "renderer/post_processing/PostProcessing.hpp"
#include "terrain/Terrain.hpp"
#include "renderer/Skybox.hpp"
#include "renderer/directional_light/DirectionalLight.hpp"
#include "assets/Model.hpp"
#include "Gui.hpp"
#include "renderer/raytracing/HardwareRaytracingScene.hpp"
#include "renderer/raytracing/PathTracer.hpp"
#include "renderer/RasterRenderPath.hpp"

#include <memory>
#include <chrono>
#include <mutex>

class Game {
public:
    Game(Platform* platform, Window::Ref window, dvk::Surface& surface, dvk::Presenter& presenter);

    void MainLoop();

private:
    void resizeSurface();
    void regenerateRenderTextures();

#if !defined(NDEBUG)
    Watcher shaderSrcWatcher;
    std::mutex shaderRecompileMutex;
    std::chrono::time_point<std::chrono::high_resolution_clock> lastShaderRecompile;
#endif

    Platform* platform;
    Window::Ref window;

    dvk::Surface& surface;
    dvk::Presenter& presenter;

    FlyCamera flyCamera;
    std::unique_ptr<Gui> gui = nullptr;
    std::unique_ptr<PostProcessing> postProcessing = nullptr;
    std::unique_ptr<Skybox> skybox = nullptr;
    std::unique_ptr<DirectionalLight> directionalLight = nullptr;
    std::unique_ptr<RasterRenderPath> rasterRenderPath = nullptr;
    std::shared_ptr<HardwareRaytracingScene> raytracingScene = nullptr;
    std::unique_ptr<PathTracer> pathTracer = nullptr;
    // std::unique_ptr<Terrain> terrain = nullptr;

    std::unique_ptr<ModelLoader> modelLoader = nullptr;
    std::vector<std::unique_ptr<Model>> models;

    ToneMappingMode toneMappingMode = ToneMappingMode::AgX;
    AgXLook agXLook = AgXLook::Punchy;

    bool enablePathTracer = false;
    bool enablePathTracerInputToggle = false;

    bool enableBloom = true;
    bool enableBloomInputToggle = false;
};
