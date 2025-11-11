#include "app/App.hpp"
#include <exception>
#include <iostream>
#include <cstdlib>

#ifdef _WIN32
#include <windows.h>
#endif

int main() {
  try {
    App app;
    app.run();
  } catch (const std::exception& e) {
#ifdef _WIN32
    MessageBoxA(nullptr, e.what(), "Flappy Vulkan: fatal error", MB_OK | MB_ICONERROR);
#endif
    std::cerr << "FATAL: " << e.what() << std::endl;
    return EXIT_FAILURE;
  }
  return 0;
}
