#include <renderer/raytracing/HardwareRaytracingScene.hpp>

#include <string>

constexpr uint64_t BUFFER_GROW_FACTOR = 2;

static vk::DeviceSize alignUp(vk::DeviceSize value, vk::DeviceSize alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

HardwareRaytracingScene::HardwareRaytracingScene()
    : _blasArray("BLAS") {
    vk::StructureChain<
        vk::PhysicalDeviceProperties2,
        vk::PhysicalDeviceAccelerationStructurePropertiesKHR
    > structureChain;
    GetDevice().GetPhysicalDevice().getProperties2(&structureChain.get<vk::PhysicalDeviceProperties2>());

    _deviceAccelStructProperties = structureChain.get<vk::PhysicalDeviceAccelerationStructurePropertiesKHR>();
}

bool HardwareRaytracingScene::WantsAccelerationStructures() {
    return true;
}

void HardwareRaytracingScene::AddMesh(
    uint32_t meshIndex,
    int32_t vertexOffset,
    uint32_t indexOffset,
    uint32_t numIndices,
    uint32_t numVertices,
    bool isTransparent
) {
    _meshesToAdd.emplace_back(AddMeshRequest {
        .rendererMeshIndex = meshIndex,
        .vertexOffset = vertexOffset,
        .indexOffset = indexOffset,
        .numIndices = numIndices,
        .numVertices = numVertices,
        .isTransparent = isTransparent,
    });
}

void HardwareRaytracingScene::MaybeResizeInstanceBuffer(uint32_t frameIndex, uint32_t numInstances) {
    if (numInstances == 0) return;

    vk::DeviceSize minSize = std::max(numInstances, 1u) * sizeof(VkAccelerationStructureInstanceKHR);
    vk::DeviceSize capacity = _tlasInstances[frameIndex] == nullptr ? 0 : _tlasInstances[frameIndex]->GetSize();

    if (minSize > capacity) {
        if (capacity == 0) {
            capacity = 1;
            while (minSize > capacity) {
                capacity *= BUFFER_GROW_FACTOR;
            }
        } else {
            do {
                capacity *= BUFFER_GROW_FACTOR;
            } while (minSize > capacity);
        }

        _tlasInstances[frameIndex] = dvk::Buffer::Create(GetDevice())
            .SetLabel("[Raytracing] TLAS Instances (" + std::to_string(frameIndex) + ")")
            .SetUsage(vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eAccelerationStructureBuildInputReadOnlyKHR | vk::BufferUsageFlagBits::eShaderDeviceAddress)
            .SetSize(capacity)
            .Build();
        _tlasInstancesAddress[frameIndex] = _tlasInstances[frameIndex]->GetDeviceAddress();
    }
}

vk::DeviceAddress HardwareRaytracingScene::GetMeshToBLASAddressAddress(dvk::CommandBuffer& commandBuffer, uint32_t frameIndex) {
    return _blasArray.GetMeshToAsAddressBufferAddress(commandBuffer, frameIndex);
}

vk::DeviceAddress HardwareRaytracingScene::GetTLASInstancesAddress(uint32_t frameIndex) {
    return _tlasInstancesAddress[frameIndex];
}

vk::DeviceAddress HardwareRaytracingScene::GetTLASAddress(uint32_t frameIndex) {
    return _tlasAddress[frameIndex];
}

void HardwareRaytracingScene::BuildBLAS(
    dvk::CommandBuffer& commandBuffer,
    uint32_t frameIndex,
    vk::DeviceAddress vertexBufferAddress,
    vk::DeviceAddress indexBufferAddress
) {
    if (_meshesToAdd.empty()) return;
    commandBuffer.BeginRegion("[Raytracing] BLAS Build", glm::vec4(0.4f, 0.6f, 0.8f, 1.0f));

    std::vector<vk::AccelerationStructureGeometryKHR> geometries;
    std::vector<vk::AccelerationStructureBuildGeometryInfoKHR> geometryInfos;
    std::vector<vk::AccelerationStructureBuildRangeInfoKHR> rangeInfos;

    geometries.resize(_meshesToAdd.size());
    geometryInfos.resize(_meshesToAdd.size());
    rangeInfos.resize(_meshesToAdd.size());

    vk::DeviceSize minScratchSize = 0;
    for (size_t i = 0; i < _meshesToAdd.size(); i++) {
        const auto& addMeshRequest = _meshesToAdd[i];
        auto primitiveCount = static_cast<uint32_t>(addMeshRequest.numIndices / 3);

        auto& geometry = geometries[i] = vk::AccelerationStructureGeometryKHR {
            .geometryType = vk::GeometryTypeKHR::eTriangles,
            .geometry = vk::AccelerationStructureGeometryTrianglesDataKHR {
                .vertexFormat = vk::Format::eR32G32B32Sfloat,
                .vertexData = vertexBufferAddress + addMeshRequest.vertexOffset * sizeof(VertexDesc),
                .vertexStride = sizeof(VertexDesc),
                .maxVertex = addMeshRequest.numVertices - 1,
                .indexType = vk::IndexType::eUint32,
                .indexData = indexBufferAddress + addMeshRequest.indexOffset * sizeof(uint32_t),
                .transformData = nullptr,
            },
            .flags = addMeshRequest.isTransparent ? vk::GeometryFlagBitsKHR::eNoDuplicateAnyHitInvocation : vk::GeometryFlagBitsKHR::eOpaque,
        };
        vk::AccelerationStructureBuildGeometryInfoKHR buildGeometryInfo {
            .type = vk::AccelerationStructureTypeKHR::eBottomLevel,
            .flags = vk::BuildAccelerationStructureFlagBitsKHR::ePreferFastTrace,
            .mode = vk::BuildAccelerationStructureModeKHR::eBuild,
            .geometryCount = 1,
            .pGeometries = &geometry,
        };

        auto buildSizesInfo = GetDevice().GetDevice().getAccelerationStructureBuildSizesKHR(
            vk::AccelerationStructureBuildTypeKHR::eDevice,
            buildGeometryInfo,
            { primitiveCount }
        );

        buildGeometryInfo.scratchData.deviceAddress = minScratchSize;
        minScratchSize += alignUp(buildSizesInfo.buildScratchSize, _deviceAccelStructProperties.minAccelerationStructureScratchOffsetAlignment);

        vk::DeviceAddress address = _blasArray.Allocate(buildSizesInfo.accelerationStructureSize);

        // use AccelerationStructureCreateInfoKHR instead because 2 is too new

        auto iter = _meshToBlas.emplace(
            addMeshRequest.rendererMeshIndex,
            vk::raii::AccelerationStructureKHR(GetDevice().GetDevice(),
                vk::AccelerationStructureCreateInfo2KHR {
                    .addressRange = {
                        .address = address,
                        .size = buildSizesInfo.accelerationStructureSize,
                    },
                    .type = vk::AccelerationStructureTypeKHR::eBottomLevel,
                }
            )
        );

        buildGeometryInfo.dstAccelerationStructure = iter.first->second;
        geometryInfos[i] = buildGeometryInfo;

        rangeInfos[i] = vk::AccelerationStructureBuildRangeInfoKHR {
            .primitiveCount = primitiveCount,
            .primitiveOffset = 0,
            .firstVertex = 0,
            .transformOffset = 0,
        };
    }

    _blasArray.FlushMeshToAsAddressBuffer(commandBuffer, frameIndex);

    _maybeResizeScratchBuffer(frameIndex, minScratchSize);
    for (auto& geometryInfo : geometryInfos) {
        geometryInfo.scratchData.deviceAddress += _scratchBufferAddress[frameIndex];
    }

    std::vector<const vk::AccelerationStructureBuildRangeInfoKHR*> rangeInfoPtrs;
    rangeInfoPtrs.reserve(rangeInfos.size());
    for (const auto& rangeInfo : rangeInfos) {
        rangeInfoPtrs.emplace_back(&rangeInfo);
    }

    commandBuffer.GetCommandBuffer().buildAccelerationStructuresKHR(geometryInfos, rangeInfoPtrs);

    commandBuffer.EndRegion();

    commandBuffer.InsertBarriers()
        .AddBufferBarrier()
            .SetBuffer(_scratchBuffer[frameIndex])
            .SetAccess(vk::AccessFlagBits2::eAccelerationStructureWriteKHR | vk::AccessFlagBits2::eAccelerationStructureReadKHR, vk::AccessFlagBits2::eAccelerationStructureWriteKHR  | vk::AccessFlagBits2::eAccelerationStructureReadKHR)
            .SetStages(vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR, vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR)
            .FinishBufferBarrier()
        .AddMemoryBarrier()
            .SetAccess(vk::AccessFlagBits2::eAccelerationStructureWriteKHR | vk::AccessFlagBits2::eAccelerationStructureReadKHR, vk::AccessFlagBits2::eAccelerationStructureWriteKHR  | vk::AccessFlagBits2::eAccelerationStructureReadKHR)
            .SetStages(vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR, vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR)
            .FinishMemoryBarrier()
        .FinishBarriers();

    _meshesToAdd.clear();
}

void HardwareRaytracingScene::BuildTLAS(
    dvk::CommandBuffer& commandBuffer,
    uint32_t frameIndex,
    uint32_t instanceCount
) {
    commandBuffer.BeginRegion("[Raytracing] TLAS Build", glm::vec4(0.4f, 0.6f, 0.6f, 1.0f));

    commandBuffer.InsertBarriers()
        .AddBufferBarrier()
            .SetBuffer(_tlasInstances[frameIndex])
            .SetAccess(vk::AccessFlagBits2::eShaderStorageWrite, vk::AccessFlagBits2::eShaderRead)
            .SetStages(vk::PipelineStageFlagBits2::eComputeShader, vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR)
            .FinishBufferBarrier()
        .FinishBarriers();

    vk::AccelerationStructureGeometryKHR geometry {
        .geometryType = vk::GeometryTypeKHR::eInstances,
        .geometry = vk::AccelerationStructureGeometryInstancesDataKHR {
            .arrayOfPointers = vk::False,
            .data = _tlasInstancesAddress[frameIndex],
        },
    };
    vk::AccelerationStructureBuildGeometryInfoKHR buildGeometryInfo {
        .type = vk::AccelerationStructureTypeKHR::eTopLevel,
        .flags = vk::BuildAccelerationStructureFlagBitsKHR::ePreferFastTrace,
        .mode = vk::BuildAccelerationStructureModeKHR::eBuild,
        .geometryCount = 1,
        .pGeometries = &geometry,
    };

    auto buildSizesInfo = GetDevice().GetDevice().getAccelerationStructureBuildSizesKHR(
        vk::AccelerationStructureBuildTypeKHR::eDevice,
        buildGeometryInfo,
        { instanceCount }
    );

    auto minScratchSize = alignUp(buildSizesInfo.buildScratchSize, _deviceAccelStructProperties.minAccelerationStructureScratchOffsetAlignment);
    _maybeResizeScratchBuffer(frameIndex, minScratchSize);
    buildGeometryInfo.scratchData.deviceAddress = _scratchBufferAddress[frameIndex];

    if (_maybeResizeTLASBuffer(frameIndex, buildSizesInfo.accelerationStructureSize)) {
        _tlas[frameIndex] = vk::raii::AccelerationStructureKHR(GetDevice().GetDevice(),
            vk::AccelerationStructureCreateInfo2KHR {
                .addressRange = {
                    .address = _tlasAddress[frameIndex],
                    .size = _tlasBuffer[frameIndex]->GetSize(),
                },
                .type = vk::AccelerationStructureTypeKHR::eTopLevel,
            }
        );

        // GetDevice().GetDevice().updateDescriptorSets({ vk::WriteDescriptorSet {
        //     .dstSet = _tlasBindSet[frameIndex]->GetDescriptorSet(),
        //     .dstBinding = 0,
        //     .dstArrayElement = 0,
        //     .descriptorCount = 1,
        //     .descriptorType = vk::DescriptorType::eAccelerationStructureKHR,
        //     .pBufferInfo = ,
        //     .pTexelBufferView =
        // } });
    }
    buildGeometryInfo.dstAccelerationStructure = _tlas[frameIndex];

    vk::AccelerationStructureBuildRangeInfoKHR buildRangeInfo {
        .primitiveCount = instanceCount,
        .primitiveOffset = 0,
        .firstVertex = 0,
        .transformOffset = 0,
    };

    commandBuffer.GetCommandBuffer().buildAccelerationStructuresKHR({ buildGeometryInfo }, { &buildRangeInfo });

    commandBuffer.EndRegion();

    commandBuffer.InsertBarriers()
        .AddMemoryBarrier()
            .SetAccess(vk::AccessFlagBits2::eAccelerationStructureWriteKHR, vk::AccessFlagBits2::eAccelerationStructureReadKHR)
            .SetStages(vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR, vk::PipelineStageFlagBits2::eComputeShader)
            .FinishMemoryBarrier()
        .FinishBarriers();
}

void HardwareRaytracingScene::_maybeResizeScratchBuffer(uint32_t frameIndex, vk::DeviceSize minSize) {
    vk::DeviceSize capacity = _scratchBuffer[frameIndex] == nullptr ? 0 : _scratchBuffer[frameIndex]->GetSize();

    if (minSize > capacity) {
        if (capacity == 0) {
            capacity = 1;
            while (minSize > capacity) {
                capacity *= BUFFER_GROW_FACTOR;
            }
        } else {
            do {
                capacity *= BUFFER_GROW_FACTOR;
            } while (minSize > capacity);
        }

        GetCommandEncoder().DropRefOnceNotInUse(frameIndex, _scratchBuffer[frameIndex]);
        _scratchBuffer[frameIndex] = dvk::Buffer::Create(GetDevice())
            .SetLabel("[Raytracing] Scratch Buffer (" + std::to_string(frameIndex) + ")")
            .SetUsage(vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress)
            .SetSize(capacity)
            .Build();
        _scratchBufferAddress[frameIndex] = _scratchBuffer[frameIndex]->GetDeviceAddress();
    }
}

bool HardwareRaytracingScene::_maybeResizeTLASBuffer(uint32_t frameIndex, vk::DeviceSize minSize) {
    vk::DeviceSize capacity = _tlasBuffer[frameIndex] == nullptr ? 0 : _tlasBuffer[frameIndex]->GetSize();

    if (minSize > capacity) {
        if (capacity == 0) {
            capacity = 1;
            while (minSize > capacity) {
                capacity *= BUFFER_GROW_FACTOR;
            }
        } else {
            do {
                capacity *= BUFFER_GROW_FACTOR;
            } while (minSize > capacity);
        }

        GetCommandEncoder().DropRefOnceNotInUse(frameIndex, _tlasBuffer[frameIndex]);
        _tlasBuffer[frameIndex] = dvk::Buffer::Create(GetDevice())
            .SetLabel("[Raytracing] TLAS Buffer (" + std::to_string(frameIndex) + ")")
            .SetUsage(vk::BufferUsageFlagBits::eAccelerationStructureStorageKHR | vk::BufferUsageFlagBits::eShaderDeviceAddress)
            .SetSize(capacity)
            .Build();
        _tlasAddress[frameIndex] = _tlasBuffer[frameIndex]->GetDeviceAddress();
        return true;
    }

    return false;
}
