// Texture.hpp
#pragma once
#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>
#include <string>
#include <cstdint>

struct Texture {
    VkImage image{};
    VmaAllocation allocation{};
    VkImageView view{};
    VkSampler sampler{};
    uint32_t width{}, height{};
    uint32_t mipLevels{};
    VkFormat format{VK_FORMAT_R8G8B8A8_SRGB};
    VkDescriptorSet set{}; // descriptor set for this texture
};

struct VulkanHandles {
    VkDevice device{};
    VkPhysicalDevice phys{};
    VkQueue graphicsQueue{};
    uint32_t graphicsQueueFamily{};
    VkCommandPool commandPool{}; // per-frame pool тоже ок, здесь достаточно одного
    VmaAllocator allocator{};
    VkDescriptorPool descriptorPool{}; // pool для descriptor sets
    VkDescriptorSetLayout descriptorSetLayout{}; // layout для descriptor sets
};

class TextureLoader {
public:
    static Texture loadRGBA8(const VulkanHandles& vh, const char* path, bool generateMipmaps=true, bool enableAniso=true);

    // хелперы
    static void destroy(const VulkanHandles& vh, Texture& tex);

private:
    static VkCommandBuffer beginSingleTime(const VulkanHandles& vh);
    static void endSingleTime(const VulkanHandles& vh, VkCommandBuffer cmd);

    static void transitionImage(VkCommandBuffer cmd, VkImage img, VkImageLayout oldLayout, VkImageLayout newLayout,
                                VkImageAspectFlags aspect, uint32_t mipLevels, uint32_t baseMip=0, uint32_t levelCount=VK_REMAINING_MIP_LEVELS);
    static void copyBufferToImage(VkCommandBuffer cmd, VkBuffer src, VkImage dst, uint32_t w, uint32_t h);
    static void generateMipmapsCmd(VkCommandBuffer cmd, VkImage image, VkFormat format, int32_t texWidth, int32_t texHeight, uint32_t mipLevels);
    static VkImageView createImageView(VkDevice dev, VkImage img, VkFormat fmt, VkImageAspectFlags aspect, uint32_t mipLevels);
    static VkSampler   createSampler(VkPhysicalDevice phys, VkDevice dev, uint32_t mipLevels, bool aniso);
};
