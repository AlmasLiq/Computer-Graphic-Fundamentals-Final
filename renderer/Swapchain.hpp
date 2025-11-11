#pragma once
#include <vulkan/vulkan.h>
#include <vector>

class Swapchain {
public:
  void create(VkPhysicalDevice phys, VkDevice dev, VkSurfaceKHR surface, VkFormat preferFormat, uint32_t w, uint32_t h);
  void destroy();
  VkSwapchainKHR handle() const { return sc_; }
  VkFormat format() const { return format_; }
  VkExtent2D extent() const { return extent_; }
  const std::vector<VkImageView>& views() const { return views_; }
private:
  VkPhysicalDevice phys_{};
  VkDevice device_{};
  VkSurfaceKHR surface_{};
  VkSwapchainKHR sc_{};
  VkFormat format_{};
  VkExtent2D extent_{};
  std::vector<VkImage> images_;
  std::vector<VkImageView> views_;
};
