#pragma once

#include "utils/GrowingBuffer.hpp"

#include <dvk/dvk.hpp>

#include <vector>
#include <string>
#include <map>

class AccelerationStructureArray {
public:
    AccelerationStructureArray(std::string label);

    vk::DeviceAddress Allocate(vk::DeviceSize minSpace);

    bool FlushMeshToAsAddressBuffer(dvk::CommandBuffer& commandBuffer, uint32_t frameIndex);
    [[nodiscard]] vk::DeviceAddress GetMeshToAsAddressBufferAddress(dvk::CommandBuffer& commandBuffer, uint32_t frameIndex);

private:
    std::string _label;

    std::vector<dvk::Buffer::Ref> _buffers;
    std::vector<vk::DeviceAddress> _bufferAddresses;
    std::multimap<vk::DeviceSize, uint32_t> _remainingSpaceToBufferIndex;
    GrowingBuffer _meshToAsAddress;

    std::vector<vk::DeviceAddress> _meshToAsAddressStaging;
};
