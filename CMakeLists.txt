cmake_minimum_required(VERSION 4.0)
include(FetchContent)

project(dsl)

set(CMAKE_CXX_STANDARD 20)

add_executable(dsl)

if (APPLE)
    target_link_libraries(dsl PUBLIC "-framework CoreFoundation" "-framework CoreServices")
endif ()

find_package(glfw3 CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../dvk ${CMAKE_CURRENT_BINARY_DIR}/dvk)
find_package(assimp CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
target_link_libraries(dsl
    PRIVATE
        glfw
        glm::glm
        dvk
        assimp::assimp
        imgui::imgui
)

target_include_directories(dsl PRIVATE third-party)

target_sources(dsl
    PRIVATE
        src/main.cpp
        src/platform/Platform.cpp
        src/platform/Window.cpp
        src/Game.cpp
        src/Provider.cpp
        src/utils/RNG.cpp
        src/assets/ImageLoader.cpp
        src/FlyCamera.cpp
        src/renderer/Skybox.cpp
        src/Node.cpp
        src/terrain/Terrain.cpp
        src/terrain/HeightmapGenerator.cpp
        src/utils/hot_reload/HotReload.cpp
        src/utils/hot_reload/ShaderHotReload.cpp
        src/utils/InputStream.cpp
        src/utils/GrowingBuffer.cpp
        src/components/InstanceComponent.cpp
        src/renderer/Renderer.cpp
        src/assets/Model.cpp
        src/Gui.cpp
        src/renderer/directional_light/DirectionalLight.cpp
        src/renderer/directional_light/CascadedShadowMap.cpp
        src/renderer/raytracing/HardwareRaytracingScene.cpp
        src/renderer/raytracing/AccelerationStructureArray.cpp
        src/renderer/raytracing/PathTracer.cpp
        src/renderer/post_processing/PostProcessing.cpp
        src/renderer/RasterRenderPath.cpp
        src/renderer/post_processing/Bloom.cpp
        src/settings/SettingsGui.cpp
        src/utils/Screenshot.cpp
    PUBLIC
    FILE_SET HEADERS
    BASE_DIRS include
    FILES
        include/platform/Platform.hpp
        include/platform/Window.hpp
        include/Game.hpp
        include/Provider.hpp
        include/utils/Paths.hpp
        include/utils/RNG.hpp
        include/utils/ObserverPattern.hpp
        include/assets/DataImage.hpp
        include/assets/ImageLoader.hpp
        include/FlyCamera.hpp
        include/renderer/Skybox.hpp
        include/Node.hpp
        include/terrain/Terrain.hpp
        include/terrain/HeightmapGenerator.hpp
        include/utils/hot_reload/HotReload.hpp
        include/utils/hot_reload/ShaderHotReload.hpp
        include/utils/InputStream.hpp
        include/utils/Serialization.hpp
        include/utils/GrowingBuffer.hpp
        include/components/InstanceComponent.hpp
        include/renderer/Renderer.hpp
        include/assets/Model.hpp
        include/Gui.hpp
        include/renderer/directional_light/DirectionalLight.hpp
        include/renderer/directional_light/CascadedShadowMap.hpp
        include/utils/BindingProvider.hpp
        include/renderer/MeshDesc.hpp
        include/renderer/raytracing/IRaytracingScene.hpp
        include/renderer/raytracing/HardwareRaytracingScene.hpp
        include/renderer/raytracing/AccelerationStructureArray.hpp
        include/renderer/raytracing/PathTracer.hpp
        include/renderer/post_processing/PostProcessing.hpp
        include/renderer/RasterRenderPath.hpp
        include/renderer/post_processing/Bloom.hpp
        include/settings/Settings.hpp
        include/settings/SettingsProperties.hpp
        include/settings/SettingsGui.hpp
        include/utils/Screenshot.hpp
)

target_include_directories(dsl
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
           $<INSTALL_INTERFACE:include>
)

set(HEIGHTMAP_GENERATOR_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/terrain/HeightmapGenerator.slang")
set(HEIGHTMAP_GENERATOR_OUTPUT_HPP "${CMAKE_CURRENT_SOURCE_DIR}/include/terrain/HeightmapGenerator.hpp")
set(HEIGHTMAP_GENERATOR_OUTPUT_CPP "${CMAKE_CURRENT_SOURCE_DIR}/src/terrain/HeightmapGenerator.cpp")
find_program(SLANGC_EXECUTABLE NAMES slangc HINTS "$ENV{VULKAN_SDK}/bin")
if(NOT SLANGC_EXECUTABLE)
    message(FATAL_ERROR "slangc compiler not found! Please install the Vulkan SDK or add slangc to your PATH.")
endif()
add_custom_command(
    OUTPUT ${HEIGHTMAP_GENERATOR_OUTPUT_HPP}
    COMMAND ${SLANGC_EXECUTABLE} ${HEIGHTMAP_GENERATOR_SOURCE} -target hpp -o ${HEIGHTMAP_GENERATOR_OUTPUT_HPP}
    DEPENDS ${HEIGHTMAP_GENERATOR_SOURCE}
    VERBATIM
    COMMENT "Transpiling HeightmapGenerator header..."
)
add_custom_command(
    OUTPUT ${HEIGHTMAP_GENERATOR_OUTPUT_CPP}
    COMMAND ${SLANGC_EXECUTABLE} ${HEIGHTMAP_GENERATOR_SOURCE} -target cpp -o ${HEIGHTMAP_GENERATOR_OUTPUT_CPP}
    DEPENDS ${HEIGHTMAP_GENERATOR_SOURCE}
    VERBATIM
    COMMENT "Transpiling HeightmapGenerator source..."
)
add_custom_target(CompileHeightmapGenerator ALL
    DEPENDS
        ${HEIGHTMAP_GENERATOR_OUTPUT_HPP}
        ${HEIGHTMAP_GENERATOR_OUTPUT_CPP}
)
add_dependencies(dsl CompileHeightmapGenerator)