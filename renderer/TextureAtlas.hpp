#pragma once
#include "Texture.hpp"
#include <vulkan/vulkan.h>
#include <unordered_map>
#include <string>

class VulkanContext;

class TextureAtlas {
public:
    TextureAtlas(VulkanContext* ctx);
    ~TextureAtlas();

    // Запрещаем копирование
    TextureAtlas(const TextureAtlas&) = delete;
    TextureAtlas& operator=(const TextureAtlas&) = delete;

    // Загрузить текстуру по имени (путь относительно assets/textures/)
    // Например: load("bird") загрузит "assets/textures/bird.png"
    void load(const std::string& name, const std::string& path = "");

    // Получить дескрипторный сет по имени текстуры
    VkDescriptorSet getDescriptorSet(const std::string& name) const;

    // Проверить, загружена ли текстура
    bool hasTexture(const std::string& name) const;

    // Получить текстуру (для получения размеров и т.д.)
    const Texture* getTexture(const std::string& name) const;

    // Очистить все текстуры
    void clear();

private:
    VulkanContext* ctx_;
    VkDescriptorSetLayout setLayout_{};
    VkDescriptorPool descriptorPool_{};

    std::unordered_map<std::string, Texture> textures_;
    std::unordered_map<std::string, VkDescriptorSet> descriptorSets_;

    void createDescriptorPool();
    void destroyDescriptorPool();
    VkDescriptorSet createDescriptorSet(const Texture& tex);
};

