#pragma once
#include "game/GameState.hpp"
#include "game/Config.hpp"
#include "game/Bird.hpp"
#include "game/PipeManager.hpp"
#include "game/Score.hpp"
#include "renderer/Texture.hpp"
#include "renderer/SpriteBatch.hpp"
#include "renderer/Model.hpp"

class VulkanContext; // forward-declare, чтобы не тащить рендер сюда

class Scene {
public:
    void init(VulkanContext& vk);
    void update(float dt);
    void draw(VulkanContext& vk);
    void onFlap();
    void shutdown(VulkanContext& vk);

private:
    void reset();

private:
    GameState state_ = GameState::Menu;
    Config    cfg_;
    Bird      bird_;
    PipeManager pipes_;
    Score     score_;

    // фиксированный шаг
    float accumulator_ = 0.f;
    const float fixedDt_ = 1.0f / 120.0f;

    // текстуры и батч
    Texture texBg_{}, texGround_{}, texPipe_{}, texBird_{};
    SpriteBatch batch_;

    // 3D модель птицы
    Model birdModel_{};
    VkDescriptorSet sceneSet_ = VK_NULL_HANDLE;
    VkDescriptorSet objectSet_ = VK_NULL_HANDLE;
};
