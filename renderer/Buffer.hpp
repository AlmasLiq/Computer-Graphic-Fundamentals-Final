#pragma once
#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>
#include <stdexcept>
#include <cstdint>
#include <cstring>

struct AllocatedBuffer {
    VkBuffer buffer{};
    VmaAllocation allocation{};
    VkDeviceSize size{};
};

class BufferUtil {
public:
    static AllocatedBuffer create(VmaAllocator alloc, VkDeviceSize size,
                                  VkBufferUsageFlags usage,
                                  VmaMemoryUsage memUsage,
                                  VmaAllocationCreateFlags flags = 0) {
        AllocatedBuffer out{};
        out.size = size;

        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = size;
        bi.usage = usage;
        bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        VmaAllocationCreateInfo aci{};
        aci.usage = memUsage;
        aci.flags = flags;

        if (vmaCreateBuffer(alloc, &bi, &aci, &out.buffer, &out.allocation, nullptr) != VK_SUCCESS) {
            throw std::runtime_error("vmaCreateBuffer failed");
        }
        return out;
    }

    static void* map(VmaAllocator alloc, const AllocatedBuffer& buf) {
        void* data = nullptr;
        vmaMapMemory(alloc, buf.allocation, &data);
        return data;
    }
    static void unmap(VmaAllocator alloc, const AllocatedBuffer& buf) {
        vmaUnmapMemory(alloc, buf.allocation);
    }

    static void destroy(VmaAllocator alloc, AllocatedBuffer& buf) {
        if (buf.buffer) {
            vmaDestroyBuffer(alloc, buf.buffer, buf.allocation);
            buf.buffer = VK_NULL_HANDLE;
            buf.allocation = nullptr;
        }
    }
};
