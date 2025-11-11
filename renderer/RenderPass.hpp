#pragma once
#include <vulkan/vulkan.h>

class RenderPass {
public:
  void create(VkDevice dev, VkFormat colorFormat, VkFormat depthFormat = VK_FORMAT_UNDEFINED);
  void destroy();
  VkRenderPass handle() const { return rp_; }
private:
  VkDevice device_{};
  VkRenderPass rp_{};
};
