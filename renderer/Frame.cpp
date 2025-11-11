#include "Frame.hpp"
#include <stdexcept>

void Frame::create(VkDevice dev, uint32_t qf){
  device_ = dev;
  VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pci.queueFamilyIndex = qf;
  pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  if (vkCreateCommandPool(dev, &pci, nullptr, &pool_) != VK_SUCCESS)
    throw std::runtime_error("cmd pool failed");

  VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  ai.commandPool = pool_;
  ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  ai.commandBufferCount = 1;
  if (vkAllocateCommandBuffers(dev, &ai, &cmd_) != VK_SUCCESS)
    throw std::runtime_error("cmd alloc failed");
}

void Frame::destroy(){
  if (cmd_)  { vkFreeCommandBuffers(device_, pool_, 1, &cmd_); cmd_={}; }
  if (pool_) { vkDestroyCommandPool(device_, pool_, nullptr);  pool_={}; }
}
