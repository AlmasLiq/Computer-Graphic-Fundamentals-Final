#pragma once
#include <string>
#include "renderer/Texture.hpp"
#include "renderer/VulkanContext.hpp"

class SpriteBatch; // forward-declare

struct BitmapDigits {
    Texture atlas{};
    int cellW = 16;
    int cellH = 24;

    void init(VulkanContext& vk, const char* path, int cw, int ch);
    void shutdown(VulkanContext& vk);
    void drawNumber(SpriteBatch& batch, int value, float centerX, float y, float h);
};
