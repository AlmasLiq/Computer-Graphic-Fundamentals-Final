#include "renderer/SpriteBatch.hpp"
#include "renderer/VulkanContext.hpp"
#include <cstring>
#include <stdexcept>
#include <algorithm>

void SpriteBatch::init(VulkanContext& /*vk*/) {}
void SpriteBatch::shutdown(VulkanContext& vk) {
    if (vbo_) { vkDestroyBuffer(vk.device(), vbo_, nullptr); vbo_={}; }
    if (vmem_){ vkFreeMemory   (vk.device(), vmem_, nullptr); vmem_={}; }
    if (ibo_) { vkDestroyBuffer(vk.device(), ibo_, nullptr); ibo_={}; }
    if (imem_){ vkFreeMemory   (vk.device(), imem_, nullptr); imem_={}; }
}

void SpriteBatch::begin(float worldW, float worldH) {
    vertices_.clear(); indices_.clear(); cmds_.clear();
    ww_ = worldW; wh_ = worldH;
}

// helper: pixel→NDC
static inline float nx(float x, float ww) { return (x / ww) * 2.f - 1.f; }
static inline float ny(float y, float wh) { return (y / wh) * 2.f - 1.f; }

void SpriteBatch::draw(VkDescriptorSet set, float x, float y, float w, float h,
                       float u0, float v0, float u1, float v1)
{
    // NDC verts (origin: bottom-left world)
    // После переворота viewport, y0 визуально вверху, y1 внизу
    // Поэтому меняем местами v0 и v1
    float x0 = nx(x, ww_),     y0 = ny(y,     wh_);
    float x1 = nx(x+w, ww_),   y1 = ny(y+h,   wh_);
    uint32_t base = (uint32_t)vertices_.size();

    vertices_.push_back({ x0, y0, u0, v1 });  // y0 вверху -> v1 (верх текстуры)
    vertices_.push_back({ x1, y0, u1, v1 });
    vertices_.push_back({ x1, y1, u1, v0 });  // y1 внизу -> v0 (низ текстуры)
    vertices_.push_back({ x0, y1, u0, v0 });

    // indices (two triangles)
    static const uint32_t quadIdx[6] = {0,1,2, 2,3,0};
    for (int i=0;i<6;i++) indices_.push_back(base + quadIdx[i]);

    // group by texture: если это первый спрайт с этим set — начинаем новый cmd,
    // иначе увеличиваем indexCount последней команды, если set совпал
    if (cmds_.empty() || cmds_.back().set != set) {
        cmds_.push_back(Cmd{ set, (uint32_t)indices_.size()-6, 6 });
    } else {
        cmds_.back().indexCount += 6;
    }
}

void SpriteBatch::ensureBuffers(VulkanContext& vk, size_t vBytes, size_t iBytes) {
    auto dev = vk.device();
    if (vBytes > vboBytes_) {
        if (vbo_) { vkDestroyBuffer(dev, vbo_, nullptr); vbo_={}; }
        if (vmem_){ vkFreeMemory   (dev, vmem_, nullptr); vmem_={}; }

        VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bci.size = vBytes;
        bci.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateBuffer(dev, &bci, nullptr, &vbo_) != VK_SUCCESS) throw std::runtime_error("vbo create failed");
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(dev, vbo_, &req);
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = vk.findMemoryType(req.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (vkAllocateMemory(dev, &mai, nullptr, &vmem_) != VK_SUCCESS) throw std::runtime_error("vbo alloc failed");
        vkBindBufferMemory(dev, vbo_, vmem_, 0);
        vboBytes_ = vBytes;
    }
    if (iBytes > iboBytes_) {
        if (ibo_) { vkDestroyBuffer(dev, ibo_, nullptr); ibo_={}; }
        if (imem_){ vkFreeMemory   (dev, imem_, nullptr); imem_={}; }

        VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bci.size = iBytes;
        bci.usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateBuffer(dev, &bci, nullptr, &ibo_) != VK_SUCCESS) throw std::runtime_error("ibo create failed");
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(dev, ibo_, &req);
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = vk.findMemoryType(req.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (vkAllocateMemory(dev, &mai, nullptr, &imem_) != VK_SUCCESS) throw std::runtime_error("ibo alloc failed");
        vkBindBufferMemory(dev, ibo_, imem_, 0);
        iboBytes_ = iBytes;
    }
}

void SpriteBatch::upload(VulkanContext& vk) {
    if (vertices_.empty()) return;
    ensureBuffers(vk, vertices_.size()*sizeof(BatchVertex), indices_.size()*sizeof(uint32_t));
    void* p=nullptr;
    vkMapMemory(vk.device(), vmem_, 0, vertices_.size()*sizeof(BatchVertex), 0, &p);
    std::memcpy(p, vertices_.data(), vertices_.size()*sizeof(BatchVertex));
    vkUnmapMemory(vk.device(), vmem_);

    vkMapMemory(vk.device(), imem_, 0, indices_.size()*sizeof(uint32_t), 0, &p);
    std::memcpy(p, indices_.data(), indices_.size()*sizeof(uint32_t));
    vkUnmapMemory(vk.device(), imem_);
}

void SpriteBatch::end(VulkanContext& vk) {
    upload(vk);
}

void SpriteBatch::render(VulkanContext& vk) {
    if (indices_.empty()) return;
    auto cb = vk.cmd();
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.spritePipeline());
    VkDeviceSize offs = 0;
    vkCmdBindVertexBuffers(cb, 0, 1, &vbo_, &offs);
    vkCmdBindIndexBuffer(cb, ibo_, 0, VK_INDEX_TYPE_UINT32);

    for (const auto& c : cmds_) {
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.spritePipelineLayout(),
                                0, 1, &c.set, 0, nullptr);
        vkCmdDrawIndexed(cb, c.indexCount, 1, c.firstIndex, 0, 0);
    }
}
