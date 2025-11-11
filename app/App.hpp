#pragma once
#include "platform/Window.hpp"
#include "renderer/VulkanContext.hpp"
#include "game/Scene.hpp"

class App {
public:
    App();
    ~App();

    void run();

private:
    Window        window_;   // сначала окно
    VulkanContext vk_;       // затем VulkanContext, зависит от окна
    Scene         scene_;    // игровая сцена
};
