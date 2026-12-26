#pragma once

#include "Provider.hpp"
#include "IRaytracingScene.hpp"
#include "AccelerationStructureArray.hpp"

#include <vector>
#include <unordered_map>

struct AddMeshRequest {
    uint32_t rendererMeshIndex;
    int32_t vertexOffset;
    uint32_t indexOffset;
    uint32_t numIndices;
    uint32_t numVertices;
    bool isTransparent;
};

template <typename T, std::size_t... Is>
constexpr std::array<T, sizeof...(Is)> makeNullRaiiArray(std::index_sequence<Is...>) {
    return { ((void)Is, T(nullptr))... };
}

template <typename T, std::size_t N>
constexpr std::array<T, N> makeNullRaiiArray() {
    return makeNullRaiiArray<T>(std::make_index_sequence<N>{});
}

class HardwareRaytracingScene : public IRaytracingScene {
public:
    HardwareRaytracingScene();

    bool WantsAccelerationStructures() override;

    void AddMesh(
        uint32_t meshIndex,
        int32_t vertexOffset,
        uint32_t indexOffset,
        uint32_t numIndices,
        uint32_t numVertices,
        bool isTransparent) override;

    void MaybeResizeInstanceBuffer(uint32_t frameIndex, uint32_t numInstances) override;

    dvk::BindSetLayout::Ref GetTLASGenBindSetLayout() override;
    void BindTLASGenSet(uint32_t binding, dvk::CommandBuffer& commandBuffer, uint32_t frameIndex) override;

    dvk::BindSetLayout::Ref GetBindSetLayout() override;
    void Bind(uint32_t binding, dvk::CommandBuffer& commandBuffer, uint32_t frameIndex) override;

    vk::DeviceAddress GetTLASAddress(uint32_t frameIndex) override;

    void BuildBLAS(
        dvk::CommandBuffer& commandBuffer,
        uint32_t frameIndex,
        vk::DeviceAddress vertexBufferAddress,
        vk::DeviceAddress indexBufferAddress) override;

    void BuildTLAS(
        dvk::CommandBuffer& commandBuffer,
        uint32_t frameIndex,
        uint32_t instanceCount) override;

private:
    vk::PhysicalDeviceAccelerationStructurePropertiesKHR _deviceAccelStructProperties;

    AccelerationStructureArray _blasArray;
    std::array<bool, FRAMES_IN_FLIGHT> _needRebindIndexToBlasAddress{};
    std::unordered_map<uint32_t, vk::raii::AccelerationStructureKHR> _meshToBlas;

    dvk::Buffer::Refs<FRAMES_IN_FLIGHT> _tlasBuffer;
    std::array<vk::DeviceAddress, FRAMES_IN_FLIGHT> _tlasAddress {};
    std::array<vk::raii::AccelerationStructureKHR, FRAMES_IN_FLIGHT> _tlas =
        makeNullRaiiArray<vk::raii::AccelerationStructureKHR, FRAMES_IN_FLIGHT>();
    dvk::BindSetLayout::Ref _tlasBindSetLayout;
    dvk::BindSet::Refs<FRAMES_IN_FLIGHT> _tlasBindSet;

    dvk::Buffer::Refs<FRAMES_IN_FLIGHT> _tlasInstances;
    std::array<vk::DeviceAddress, FRAMES_IN_FLIGHT> _tlasInstancesAddress {};
    dvk::BindSetLayout::Ref _tlasGenBindSetLayout;
    dvk::BindSet::Refs<FRAMES_IN_FLIGHT> _tlasGenBindSet;

    dvk::Buffer::Refs<FRAMES_IN_FLIGHT> _scratchBuffer;
    std::array<vk::DeviceAddress, FRAMES_IN_FLIGHT> _scratchBufferAddress {};

    std::vector<AddMeshRequest> _meshesToAdd;

    void _maybeResizeScratchBuffer(uint32_t frameIndex, vk::DeviceSize minSize);
    bool _maybeResizeTLASBuffer(uint32_t frameIndex, vk::DeviceSize minSize);
};
