#include <renderer/raytracing/AccelerationStructureArray.hpp>
#include <utility>

#include "Provider.hpp"

constexpr vk::DeviceSize BUFFER_SIZE = 1024 * 1024 * 128;

static vk::DeviceSize alignUp(vk::DeviceSize value, vk::DeviceSize alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

template <std::unsigned_integral T>
constexpr T divCeil(T a, T b) {
    return a == 0 ? 0 : 1 + ((a - 1) / b);
}

AccelerationStructureArray::AccelerationStructureArray(std::string label)
    : _label(std::move(label)),
    _meshToAsAddress(
        "[Raytracing] " + _label + " Index To AS Address",
        vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress,
        vk::PipelineStageFlagBits2::eComputeShader) { }

vk::DeviceAddress AccelerationStructureArray::Allocate(vk::DeviceSize minSpace) {
    auto iter = _remainingSpaceToBufferIndex.begin();
    for (; iter != _remainingSpaceToBufferIndex.end(); ++iter) {
        if (iter->first >= minSpace) break;
    }

    vk::DeviceSize remainingSpace;
    uint32_t bufferIndex;
    if (iter != _remainingSpaceToBufferIndex.end()) {
        remainingSpace = iter->first;
        bufferIndex = iter->second;

        _remainingSpaceToBufferIndex.erase(iter);
    } else {
        auto size = divCeil(minSpace, BUFFER_SIZE) * BUFFER_SIZE;
        auto newBuffer = dvk::Buffer::Create(GetDevice())
            .SetLabel("[Raytracing] " + _label + " Acceleration Structure Array Buffer (" + std::to_string(_buffers.size()) + ")")
            .SetUsage(vk::BufferUsageFlagBits::eAccelerationStructureStorageKHR | vk::BufferUsageFlagBits::eShaderDeviceAddress)
            .SetSize(size)
            .Build();

        auto newBufferIndex = _buffers.size();
        auto newBufferAddress = newBuffer->GetDeviceAddress();

        _buffers.push_back(newBuffer);
        _bufferAddresses.push_back(newBufferAddress);

        remainingSpace = size;
        bufferIndex = newBufferIndex;
    }

    auto newRemainingSpace = remainingSpace - alignUp(minSpace, 256);
    _remainingSpaceToBufferIndex.emplace(newRemainingSpace, bufferIndex);

    auto startOffset = _buffers[bufferIndex]->GetSize() - remainingSpace;
    auto allocationAddress = _bufferAddresses[bufferIndex] + startOffset;

    _meshToAsAddressStaging.emplace_back(allocationAddress);

    return allocationAddress;
}

bool AccelerationStructureArray::FlushMeshToAsAddressBuffer(dvk::CommandBuffer& commandBuffer, uint32_t frameIndex) {
    if (_meshToAsAddressStaging.empty()) return false;

    bool didResize = _meshToAsAddress.Push(commandBuffer, frameIndex, _meshToAsAddressStaging.data(), _meshToAsAddressStaging.size() * sizeof(vk::DeviceAddress));
    _meshToAsAddressStaging.clear();

    return didResize;
}

vk::DeviceAddress AccelerationStructureArray::GetMeshToAsAddressBufferAddress(dvk::CommandBuffer& commandBuffer, uint32_t frameIndex) {
    if (_meshToAsAddress.GetBuffer() == nullptr) {
        _meshToAsAddress.Recreate(commandBuffer, frameIndex);
    }
    return _meshToAsAddress.GetBuffer()->GetDeviceAddress();
}
