#include "ui/BitmapDigits.hpp"
#include "renderer/SpriteBatch.hpp"
#include "renderer/Texture.hpp"

void BitmapDigits::init(VulkanContext& vk, const char* path, int cw, int ch) {
    VulkanHandles h{};
    h.device = vk.device();
    h.phys = vk.physical();
    h.graphicsQueue = vk.graphicsQueue();
    h.graphicsQueueFamily = vk.graphicsQueueFamily();
    h.allocator = vk.allocator();
    atlas = TextureLoader::loadRGBA8(h, path, true, true);
    cellW = cw; cellH = ch;
}

void BitmapDigits::shutdown(VulkanContext& vk) {
    if (atlas.image) {
        VulkanHandles h{};
        h.device = vk.device();
        h.phys = vk.physical();
        h.graphicsQueue = vk.graphicsQueue();
        h.graphicsQueueFamily = vk.graphicsQueueFamily();
        h.allocator = vk.allocator();
        TextureLoader::destroy(h, atlas);
    }
}

void BitmapDigits::drawNumber(SpriteBatch& batch, int value, float centerX, float y, float h) {
    if (value < 0) value = 0;
    char buf[16];
    snprintf(buf, sizeof(buf), "%d", value);
    int len = (int)strlen(buf);
    if (len <= 0) return;

    float aspect = (float)cellW / (float)cellH;
    float w = h * aspect;
    float totalW = w * len;
    float startX = centerX - totalW * 0.5f;

    for (int i = 0; i < len; ++i) {
        int digit = buf[i] - '0';
        if (digit < 0 || digit > 9) digit = 0;
        float u0 = (digit * (1.0f / 10.0f));
        float u1 = ((digit+1) * (1.0f / 10.0f));
        float v0 = 0.f, v1 = 1.f;
        batch.draw(atlas.set, startX + i*w, y, w, h, u0, v0, u1, v1);
    }
}
