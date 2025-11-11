// Texture.cpp
#define STB_IMAGE_IMPLEMENTATION
#include "Texture.hpp"
#include "Buffer.hpp"
#include <stdexcept>
#include <cmath>
#include <filesystem>
#include <stb_image.h>

static bool formatSupportsLinearBlit(VkPhysicalDevice phys, VkFormat format) {
    VkFormatProperties props{};
    vkGetPhysicalDeviceFormatProperties(phys, format, &props);
    return (props.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
}

Texture TextureLoader::loadRGBA8(const VulkanHandles& vh, const char* path, bool genMips, bool aniso) {
    namespace fs = std::filesystem;
    const char* texPath = path;
    if (!fs::exists(texPath)) {
        throw std::runtime_error(std::string("Texture not found: ") + texPath);
    }
    int w, h, comp;
    stbi_uc* pixels = stbi_load(texPath, &w, &h, &comp, STBI_rgb_alpha);
    if (!pixels) {
        throw std::runtime_error(std::string("stb_image failed to load: ") + texPath);
    }

    Texture tex{};
    tex.width = (uint32_t)w;
    tex.height = (uint32_t)h;
    tex.mipLevels = genMips ? (uint32_t)std::floor(std::log2(std::max(w, h))) + 1u : 1u;

    VkDeviceSize imageSize = (VkDeviceSize)w * h * 4;

    // staging buffer
    auto staging = BufferUtil::create(vh.allocator, imageSize,
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        VMA_MEMORY_USAGE_CPU_ONLY);

    void* data = BufferUtil::map(vh.allocator, staging);
    std::memcpy(data, pixels, (size_t)imageSize);
    BufferUtil::unmap(vh.allocator, staging);
    stbi_image_free(pixels);

    // create image
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = tex.format;
    ici.extent = { (uint32_t)w, (uint32_t)h, 1 };
    ici.mipLevels = tex.mipLevels;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                (genMips ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0);
    ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VmaAllocationCreateInfo ainfo{};
    ainfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;

    if (vmaCreateImage(vh.allocator, &ici, &ainfo, &tex.image, &tex.allocation, nullptr) != VK_SUCCESS) {
        BufferUtil::destroy(vh.allocator, staging);
        throw std::runtime_error("vmaCreateImage failed");
    }

    // upload
    VkCommandBuffer cmd = beginSingleTime(vh);

    transitionImage(cmd, tex.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_ASPECT_COLOR_BIT, tex.mipLevels);
    copyBufferToImage(cmd, staging.buffer, tex.image, tex.width, tex.height);

    if (genMips) {
        if (!formatSupportsLinearBlit(vh.phys, tex.format))
            throw std::runtime_error("Format does not support linear blit for mipmaps");
        generateMipmapsCmd(cmd, tex.image, tex.format, w, h, tex.mipLevels);
    } else {
        transitionImage(cmd, tex.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT, tex.mipLevels);
    }

    endSingleTime(vh, cmd);
    BufferUtil::destroy(vh.allocator, staging);

    // view + sampler
    tex.view = createImageView(vh.device, tex.image, tex.format, VK_IMAGE_ASPECT_COLOR_BIT, tex.mipLevels);
    tex.sampler = createSampler(vh.phys, vh.device, tex.mipLevels, aniso);

    // descriptor set
    if (vh.descriptorPool && vh.descriptorSetLayout) {
        VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dsai.descriptorPool = vh.descriptorPool;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &vh.descriptorSetLayout;
        if (vkAllocateDescriptorSets(vh.device, &dsai, &tex.set) != VK_SUCCESS)
            throw std::runtime_error("Failed to allocate descriptor set for texture");

        VkDescriptorImageInfo di{};
        di.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        di.imageView = tex.view;
        di.sampler = tex.sampler;

        VkWriteDescriptorSet wr{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        wr.dstSet = tex.set;
        wr.dstBinding = 0;
        wr.dstArrayElement = 0;
        wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        wr.descriptorCount = 1;
        wr.pImageInfo = &di;
        vkUpdateDescriptorSets(vh.device, 1, &wr, 0, nullptr);
    }

    return tex;
}

void TextureLoader::destroy(const VulkanHandles& vh, Texture& t) {
    if (t.sampler) vkDestroySampler(vh.device, t.sampler, nullptr);
    if (t.view)    vkDestroyImageView(vh.device, t.view, nullptr);
    if (t.image)   vmaDestroyImage(vh.allocator, t.image, t.allocation);
    t = {};
}

VkCommandBuffer TextureLoader::beginSingleTime(const VulkanHandles& vh) {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = vh.commandPool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;

    VkCommandBuffer cmd{};
    vkAllocateCommandBuffers(vh.device, &ai, &cmd);

    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    return cmd;
}

void TextureLoader::endSingleTime(const VulkanHandles& vh, VkCommandBuffer cmd) {
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    vkQueueSubmit(vh.graphicsQueue, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(vh.graphicsQueue);
    vkFreeCommandBuffers(vh.device, vh.commandPool, 1, &cmd);
}

void TextureLoader::transitionImage(VkCommandBuffer cmd, VkImage img, VkImageLayout oldLayout, VkImageLayout newLayout,
                                    VkImageAspectFlags aspect, uint32_t mipLevels, uint32_t baseMip, uint32_t levelCount) {
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = img;
    barrier.subresourceRange.aspectMask = aspect;
    barrier.subresourceRange.baseMipLevel = baseMip;
    barrier.subresourceRange.levelCount  = (levelCount==VK_REMAINING_MIP_LEVELS)?mipLevels:levelCount;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;

    // простая эвристика под аплоад
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    barrier.srcAccessMask = 0;
    barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;

    if (newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    }

    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &barrier;

    vkCmdPipelineBarrier2(cmd, &dep);
}

void TextureLoader::copyBufferToImage(VkCommandBuffer cmd, VkBuffer src, VkImage dst, uint32_t w, uint32_t h) {
    VkBufferImageCopy region{};
    region.bufferOffset = 0;
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.mipLevel = 0;
    region.imageSubresource.baseArrayLayer = 0;
    region.imageSubresource.layerCount = 1;
    region.imageOffset = {0,0,0};
    region.imageExtent = {w,h,1};
    vkCmdCopyBufferToImage(cmd, src, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
}

void TextureLoader::generateMipmapsCmd(VkCommandBuffer cmd, VkImage image, VkFormat format,
                                       int32_t texWidth, int32_t texHeight, uint32_t mipLevels) {
    int32_t mipW = texWidth;
    int32_t mipH = texHeight;

    for (uint32_t i = 1; i < mipLevels; i++) {
        // переход (i-1) в TRANSFER_SRC
        transitionImage(cmd, image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_IMAGE_ASPECT_COLOR_BIT, mipLevels, i-1, 1);

        VkImageBlit blit{};
        blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        blit.srcSubresource.mipLevel = i - 1;
        blit.srcSubresource.baseArrayLayer = 0;
        blit.srcSubresource.layerCount = 1;
        blit.srcOffsets[0] = {0, 0, 0};
        blit.srcOffsets[1] = {mipW, mipH, 1};

        int32_t nextW = std::max(1, mipW / 2);
        int32_t nextH = std::max(1, mipH / 2);

        blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        blit.dstSubresource.mipLevel = i;
        blit.dstSubresource.baseArrayLayer = 0;
        blit.dstSubresource.layerCount = 1;
        blit.dstOffsets[0] = {0, 0, 0};
        blit.dstOffsets[1] = {nextW, nextH, 1};

        vkCmdBlitImage(cmd,
            image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1, &blit, VK_FILTER_LINEAR);

        // после blit переводим (i-1) в SHADER_READ
        transitionImage(cmd, image,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_IMAGE_ASPECT_COLOR_BIT, mipLevels, i-1, 1);

        mipW = nextW; mipH = nextH;
    }

    // последний мип-уровень из DST -> READ
    transitionImage(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT, mipLevels, mipLevels-1, 1);
}

VkImageView TextureLoader::createImageView(VkDevice dev, VkImage img, VkFormat fmt, VkImageAspectFlags aspect, uint32_t mips) {
    VkImageViewCreateInfo iv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    iv.image = img;
    iv.viewType = VK_IMAGE_VIEW_TYPE_2D;
    iv.format = fmt;
    iv.subresourceRange.aspectMask = aspect;
    iv.subresourceRange.baseMipLevel = 0;
    iv.subresourceRange.levelCount = mips;
    iv.subresourceRange.baseArrayLayer = 0;
    iv.subresourceRange.layerCount = 1;

    VkImageView view{};
    if (vkCreateImageView(dev, &iv, nullptr, &view) != VK_SUCCESS)
        throw std::runtime_error("vkCreateImageView failed");
    return view;
}

VkSampler TextureLoader::createSampler(VkPhysicalDevice phys, VkDevice dev, uint32_t mips, bool aniso) {
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(phys, &props);

    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = VK_FILTER_NEAREST;  // 🔥 вместо VK_FILTER_LINEAR
    si.minFilter = VK_FILTER_NEAREST;  // 🔥
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.minLod = 0.0f;
    si.maxLod = (float)mips;
    si.mipLodBias = 0.0f;
    si.anisotropyEnable = aniso ? VK_TRUE : VK_FALSE;
    si.maxAnisotropy = aniso ? props.limits.maxSamplerAnisotropy : 1.0f;
    si.borderColor = VK_BORDER_COLOR_INT_TRANSPARENT_BLACK;
    si.unnormalizedCoordinates = VK_FALSE;

    VkSampler sampler{};
    if (vkCreateSampler(dev, &si, nullptr, &sampler) != VK_SUCCESS)
        throw std::runtime_error("vkCreateSampler failed");
    return sampler;
}
