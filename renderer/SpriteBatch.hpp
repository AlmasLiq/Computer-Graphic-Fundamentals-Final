#pragma once
#include <vulkan/vulkan.h>
#include <vector>
#include <cstdint>

class VulkanContext;

struct BatchVertex { float x, y, u, v; }; // NDC + UV

class SpriteBatch {
public:
    void init(VulkanContext& vk);
    void shutdown(VulkanContext& vk);

    void begin(float worldW, float worldH);
    // Draw quad by world coords (pixels). origin = bottom-left world.
    void draw(VkDescriptorSet texSet, float x, float y, float w, float h,
              float u0=0.f, float v0=0.f, float u1=1.f, float v1=1.f);
    void end(VulkanContext& vk);

    // submit all sprites per texture group
    void render(VulkanContext& vk);

private:
    // CPU buffers
    struct Cmd {
        VkDescriptorSet set;
        uint32_t firstIndex;
        uint32_t indexCount;
    };
    std::vector<BatchVertex> vertices_;
    std::vector<uint32_t>    indices_;
    std::vector<Cmd>         cmds_;       // groups per texture
    float ww_ = 1.f, wh_ = 1.f;

    // GPU buffers (host-visible, recreate if needed)
    VkBuffer vbo_ = VK_NULL_HANDLE;
    VkDeviceMemory vmem_ = VK_NULL_HANDLE;
    VkBuffer ibo_ = VK_NULL_HANDLE;
    VkDeviceMemory imem_ = VK_NULL_HANDLE;
    size_t vboBytes_ = 0, iboBytes_ = 0;

    void ensureBuffers(VulkanContext& vk, size_t vBytes, size_t iBytes);
    void upload(VulkanContext& vk);
};
