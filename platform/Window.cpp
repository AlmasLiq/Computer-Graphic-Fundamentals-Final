#include "Window.hpp"
#include <GLFW/glfw3.h>
#include <stdexcept>
#include <algorithm>

Window::Window(int width, int height, const std::string& title)
  : width_(width), height_(height) {
  if (!glfwInit()) throw std::runtime_error("GLFW init failed");
  glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
  window_ = glfwCreateWindow(width_, height_, title.c_str(), nullptr, nullptr);
  if (!window_) throw std::runtime_error("GLFW window create failed");

  glfwSetWindowUserPointer(window_, this);
  glfwSetFramebufferSizeCallback(window_, framebufferSizeCallback);
  
  int cw, ch;
  glfwGetFramebufferSize(window_, &cw, &ch);
  fbW_ = (uint32_t)cw;
  fbH_ = (uint32_t)ch;
}

Window::~Window() {
  if (window_) glfwDestroyWindow(window_);
  glfwTerminate();
}

bool Window::shouldClose() const { return glfwWindowShouldClose(window_); }
void  Window::pollEvents() { glfwPollEvents(); }

void Window::framebufferSizeCallback(GLFWwindow* w, int width, int height) {
  auto* self = reinterpret_cast<Window*>(glfwGetWindowUserPointer(w));
  if (!self) return;
  self->fbResized_ = true;
  self->fbW_ = (uint32_t)std::max(width, 0);
  self->fbH_ = (uint32_t)std::max(height, 0);
}

bool Window::takeFramebufferResized(uint32_t& outW, uint32_t& outH) {
  if (!fbResized_) return false;
  fbResized_ = false;
  outW = fbW_;
  outH = fbH_;
  return (outW > 0 && outH > 0);
}
