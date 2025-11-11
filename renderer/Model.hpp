#pragma once
#include <vulkan/vulkan.h>
#include <vector>

struct ModelVertex {
  float pos[3];
  float nrm[3];
  float uv[2];
};

struct GpuMesh {
  VkBuffer vbo{VK_NULL_HANDLE};
  VkDeviceMemory vmem{VK_NULL_HANDLE};
  VkBuffer ibo{VK_NULL_HANDLE};
  VkDeviceMemory imem{VK_NULL_HANDLE};
  uint32_t indexCount{0};
  // простой материал: опциональная текстура
  VkDescriptorSet materialSet{VK_NULL_HANDLE}; // set=0,binding0: albedo sampler2D
};

struct Model {
  std::vector<GpuMesh> meshes;
  // AABB в модельном пространстве
  float aabbMin[3]{}, aabbMax[3]{};
};
