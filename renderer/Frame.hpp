#pragma once
#include <vulkan/vulkan.h>

class Frame {
public:
  void create(VkDevice dev, uint32_t queueFamily);
  void destroy();
  VkCommandBuffer cmd() const { return cmd_; }
private:
  VkDevice device_{};
  VkCommandPool pool_{}; 
  VkCommandBuffer cmd_{};
};
