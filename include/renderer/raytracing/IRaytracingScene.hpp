#pragma once

#include "renderer/MeshDesc.hpp"

#include <dvk/dvk.hpp>

class IRaytracingScene {
public:
    virtual ~IRaytracingScene() = default;

    virtual bool WantsAccelerationStructures() = 0;

    virtual void AddMesh(
        uint32_t meshIndex,
        int32_t vertexOffset,
        uint32_t indexOffset,
        uint32_t numIndices,
        uint32_t numVertices,
        bool isTransparent) = 0;

    virtual void MaybeResizeInstanceBuffer(uint32_t frameIndex, uint32_t instanceCount) = 0;

    virtual dvk::BindSetLayout::Ref GetTLASGenBindSetLayout() = 0;
    virtual void BindTLASGenSet(uint32_t binding, dvk::CommandBuffer& commandBuffer, uint32_t frameIndex) = 0;

    virtual dvk::BindSetLayout::Ref GetBindSetLayout() = 0;
    virtual void Bind(uint32_t binding, dvk::CommandBuffer& commandBuffer, uint32_t frameIndex) = 0;

    virtual vk::DeviceAddress GetTLASAddress(uint32_t frameIndex) = 0;

    virtual void BuildBLAS(
        dvk::CommandBuffer& commandBuffer,
        uint32_t frameIndex,
        vk::DeviceAddress vertexBufferAddress,
        vk::DeviceAddress indexBufferAddress) = 0;

    virtual void BuildTLAS(
        dvk::CommandBuffer& commandBuffer,
        uint32_t frameIndex,
        uint32_t instanceCount) = 0;
};
