#include "TextureAtlas.hpp"
#include "VulkanContext.hpp"
#include <stdexcept>
#include <filesystem>

TextureAtlas::TextureAtlas(VulkanContext* ctx) : ctx_(ctx) {
    // Получаем дескрипторный layout из VulkanContext
    // Для этого нужно добавить геттер в VulkanContext или передать layout в конструктор
    // Пока создадим свой layout (можно будет оптимизировать позже)
    
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo createInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    createInfo.bindingCount = 1;
    createInfo.pBindings = &binding;

    if (vkCreateDescriptorSetLayout(ctx_->device(), &createInfo, nullptr, &setLayout_) != VK_SUCCESS) {
        throw std::runtime_error("Failed to create descriptor set layout for TextureAtlas");
    }

    createDescriptorPool();
}

TextureAtlas::~TextureAtlas() {
    clear();
    destroyDescriptorPool();
    
    if (setLayout_) {
        vkDestroyDescriptorSetLayout(ctx_->device(), setLayout_, nullptr);
        setLayout_ = {};
    }
}

void TextureAtlas::load(const std::string& name, const std::string& path) {
    if (textures_.find(name) != textures_.end()) {
        // Текстура уже загружена
        return;
    }

    std::string fullPath;
    if (path.empty()) {
        fullPath = "assets/textures/" + name + ".png";
    } else {
        fullPath = path;
    }

    // Подготовка VulkanHandles
    VulkanHandles vh{};
    vh.device = ctx_->device();
    vh.phys = ctx_->physical();
    vh.graphicsQueue = ctx_->graphicsQueue();
    vh.graphicsQueueFamily = ctx_->graphicsQueueFamily();
    // Используем upload pool из VulkanContext
    vh.commandPool = ctx_->uploadCommandPool();
    vh.allocator = ctx_->allocator();

    // Загружаем текстуру
    Texture tex = TextureLoader::loadRGBA8(vh, fullPath.c_str(), true, true);
    textures_[name] = tex;

    // Создаем дескрипторный сет
    VkDescriptorSet ds = createDescriptorSet(tex);
    descriptorSets_[name] = ds;
}

VkDescriptorSet TextureAtlas::getDescriptorSet(const std::string& name) const {
    auto it = descriptorSets_.find(name);
    if (it == descriptorSets_.end()) {
        throw std::runtime_error("Texture not found: " + name);
    }
    return it->second;
}

bool TextureAtlas::hasTexture(const std::string& name) const {
    return textures_.find(name) != textures_.end();
}

const Texture* TextureAtlas::getTexture(const std::string& name) const {
    auto it = textures_.find(name);
    if (it == textures_.end()) {
        return nullptr;
    }
    return &it->second;
}

void TextureAtlas::clear() {
    VulkanHandles vh{};
    vh.device = ctx_->device();
    vh.allocator = ctx_->allocator();

    // Уничтожаем все текстуры
    for (auto& [name, tex] : textures_) {
        TextureLoader::destroy(vh, tex);
    }
    textures_.clear();
    descriptorSets_.clear();
}

void TextureAtlas::createDescriptorPool() {
    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = 32; // Достаточно для нескольких текстур

    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    poolInfo.maxSets = 32;

    if (vkCreateDescriptorPool(ctx_->device(), &poolInfo, nullptr, &descriptorPool_) != VK_SUCCESS) {
        throw std::runtime_error("Failed to create descriptor pool for TextureAtlas");
    }
}

void TextureAtlas::destroyDescriptorPool() {
    if (descriptorPool_) {
        vkDestroyDescriptorPool(ctx_->device(), descriptorPool_, nullptr);
        descriptorPool_ = {};
    }
}

VkDescriptorSet TextureAtlas::createDescriptorSet(const Texture& tex) {
    VkDescriptorSetAllocateInfo allocInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocInfo.descriptorPool = descriptorPool_;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &setLayout_;

    VkDescriptorSet descriptorSet{};
    if (vkAllocateDescriptorSets(ctx_->device(), &allocInfo, &descriptorSet) != VK_SUCCESS) {
        throw std::runtime_error("Failed to allocate descriptor set");
    }

    VkDescriptorImageInfo imageInfo{};
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    imageInfo.imageView = tex.view;
    imageInfo.sampler = tex.sampler;

    VkWriteDescriptorSet descriptorWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    descriptorWrite.dstSet = descriptorSet;
    descriptorWrite.dstBinding = 0;
    descriptorWrite.dstArrayElement = 0;
    descriptorWrite.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    descriptorWrite.descriptorCount = 1;
    descriptorWrite.pImageInfo = &imageInfo;

    vkUpdateDescriptorSets(ctx_->device(), 1, &descriptorWrite, 0, nullptr);

    return descriptorSet;
}

