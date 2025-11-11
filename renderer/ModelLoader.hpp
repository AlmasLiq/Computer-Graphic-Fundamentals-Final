#pragma once
#include "renderer/Model.hpp"
#include "renderer/Texture.hpp"
#include "renderer/VulkanContext.hpp"

namespace ModelLoader {
  // Загружает .glb, создаёт device-local VBO/IBO через staging, материалы - из baseColorTexture (если есть)
  Model loadGLB(VulkanContext& vk, const char* path);
  void  destroy(VulkanContext& vk, Model& m);
}
