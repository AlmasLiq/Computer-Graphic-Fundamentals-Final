#pragma once
#include <string>
#include <cstdint>
struct GLFWwindow;

class Window {
public:
  Window(int width, int height, const std::string& title);
  ~Window();
  bool shouldClose() const;
  void pollEvents();

  bool takeFramebufferResized(uint32_t& outW, uint32_t& outH); // NEW
  GLFWwindow* handle() const { return window_; }
  int width()  const { return width_; }
  int height() const { return height_; }

private:
  static void framebufferSizeCallback(GLFWwindow* w, int width, int height);

  GLFWwindow* window_{};
  int width_{}, height_{};
  bool fbResized_{false};
  uint32_t fbW_{0}, fbH_{0};
};
