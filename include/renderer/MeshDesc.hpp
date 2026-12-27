#pragma once

#include <glm/glm.hpp>

#include <vector>

struct VertexDesc {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec4 tangent;
    glm::vec2 uv0;
    glm::vec2 uv1;
};

struct MeshDesc {
    std::vector<uint32_t> indices;
    std::vector<VertexDesc> vertices;

    glm::vec3 boundingSphereCenter;
    float boundingSphereRadius;

    bool isOpaque;
};
