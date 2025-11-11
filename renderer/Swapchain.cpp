#include "Swapchain.hpp"
#include <vector>
#include <algorithm>
#include <stdexcept>

static VkSurfaceFormatKHR chooseFormat(const std::vector<VkSurfaceFormatKHR>& fmts){
  for (auto& f: fmts)
    if (f.format==VK_FORMAT_B8G8R8A8_SRGB && f.colorSpace==VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) return f;
  return fmts[0];
}

void Swapchain::create(VkPhysicalDevice phys, VkDevice dev, VkSurfaceKHR surf, VkFormat prefer, uint32_t w, uint32_t h){
  phys_=phys; device_=dev; surface_=surf;

  VkSurfaceCapabilitiesKHR caps{};
  vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys_, surface_, &caps);

  uint32_t n=0; 
  vkGetPhysicalDeviceSurfaceFormatsKHR(phys_, surface_, &n, nullptr);
  std::vector<VkSurfaceFormatKHR> fmts(n);
  vkGetPhysicalDeviceSurfaceFormatsKHR(phys_, surface_, &n, fmts.data());

  auto fmt = chooseFormat(fmts);
  if (prefer != VK_FORMAT_UNDEFINED) fmt.format = prefer;

  extent_ = (caps.currentExtent.width!=UINT32_MAX) ? caps.currentExtent : VkExtent2D{w,h};
  uint32_t imageCount = std::max(3u, caps.minImageCount);
  if (caps.maxImageCount && imageCount>caps.maxImageCount) imageCount=caps.maxImageCount;

  VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
  ci.surface = surface_;
  ci.minImageCount = imageCount;
  ci.imageFormat = fmt.format;
  ci.imageColorSpace = fmt.colorSpace;
  ci.imageExtent = extent_;
  ci.imageArrayLayers = 1;
  ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  ci.preTransform = caps.currentTransform;
  ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  ci.presentMode = VK_PRESENT_MODE_FIFO_KHR; // всегда доступен
  ci.clipped = VK_TRUE;

  if (vkCreateSwapchainKHR(device_, &ci, nullptr, &sc_) != VK_SUCCESS)
    throw std::runtime_error("swapchain create failed");

  uint32_t count=0;
  vkGetSwapchainImagesKHR(device_, sc_, &count, nullptr);
  images_.resize(count);
  vkGetSwapchainImagesKHR(device_, sc_, &count, images_.data());

  format_ = fmt.format;
  views_.resize(count);
  for (uint32_t i=0;i<count;i++){
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = images_[i];
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = format_;
    vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vi.subresourceRange.levelCount = 1;
    vi.subresourceRange.layerCount = 1;
    if (vkCreateImageView(device_, &vi, nullptr, &views_[i]) != VK_SUCCESS)
      throw std::runtime_error("swap view failed");
  }
}

void Swapchain::destroy(){
  for (auto v: views_) vkDestroyImageView(device_, v, nullptr);
  views_.clear(); images_.clear();
  if (sc_) { vkDestroySwapchainKHR(device_, sc_, nullptr); sc_={}; }
}