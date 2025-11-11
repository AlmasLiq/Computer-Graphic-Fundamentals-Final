#include "App.hpp"
#include <chrono>
#include <thread>
#include <GLFW/glfw3.h>

App::App()
    : window_{800, 600, "Flappy Vulkan"}
    , vk_{window_}            // важно: инициализировать после window_
{
    scene_.init(vk_);         // если нужно (пока может быть пусто)
}

App::~App() {
    scene_.shutdown(vk_);  // NEW: освободить все VMA-ресурсы сцены
    // vk_ и window_ разрушатся в правильном порядке автоматически
}

void App::run() {
    using Clock = std::chrono::high_resolution_clock;
    auto prev = Clock::now();

    // 👇 защёлки объявляем один раз (видны и в if, и в else)
    static bool flapLatch      = false;
    static bool flapLatchMouse = false;

    while (!window_.shouldClose()) {
        window_.pollEvents();

        // ожидание валидного размера при сворачивании
        int w=0,h=0; glfwGetFramebufferSize(window_.handle(), &w, &h);
        while (w == 0 || h == 0) {
            glfwWaitEvents();
            glfwGetFramebufferSize(window_.handle(), &w, &h);
        }

        // ресайз
        uint32_t rw, rh;
        if (window_.takeFramebufferResized(rw, rh)) {
            vk_.recreateSwapchain(rw, rh);
            continue;
        }

        // dt
        auto now = Clock::now();
        float dt = std::chrono::duration<float>(now - prev).count();
        prev = now;

        // ----- INPUT: Space / LMB с «защёлкой» -----
        bool spacePressed = glfwGetKey(window_.handle(), GLFW_KEY_SPACE) == GLFW_PRESS;
        if (spacePressed) {
            if (!flapLatch) { scene_.onFlap(); flapLatch = true; }
        } else {
            flapLatch = false;
        }

        bool mousePressed = glfwGetMouseButton(window_.handle(), GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        if (mousePressed) {
            if (!flapLatchMouse) { scene_.onFlap(); flapLatchMouse = true; }
        } else {
            flapLatchMouse = false;
        }
        // --------------------------------------------

        scene_.update(dt);

        // Начало кадра: получаем индекс изображения swapchain
        uint32_t imageIndex = 0;
        if (!vk_.beginFrame(imageIndex)) {
            // Swapchain устарел — пересоздаём
            glfwGetFramebufferSize(window_.handle(), &w, &h);
            if (w > 0 && h > 0) vk_.recreateSwapchain((uint32_t)w, (uint32_t)h);
            continue;
        }

        // Scene::draw() вызывает vkCmd* команды (viewport, scissor, bind pipeline — внутри batch)
        scene_.draw(vk_);

        // Завершение кадра: отправка команд и представление
        vk_.endFrame(imageIndex);

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
