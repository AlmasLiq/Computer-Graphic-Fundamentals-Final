cmake_minimum_required(VERSION 3.24)
project(flappy_vk LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# =========================
# Опции
# =========================
option(BUILD_DOCS     "Build API docs with Doxygen" OFF)
option(USE_LOCAL_VMA  "Use vendored VMA header (no network)" ON)

# Если раньше зависимости уже скачаны, но сети нет — не обновляем их
set(FETCHCONTENT_FULLY_DISCONNECTED ON)

# =========================
# Vulkan
# =========================
find_package(Vulkan REQUIRED)

# =========================
# GLFW (FetchContent)
# =========================
include(FetchContent)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  glfw
  GIT_REPOSITORY https://github.com/glfw/glfw.git
  GIT_TAG        3.4
)
FetchContent_MakeAvailable(glfw)

# =========================
# STB (header-only)
# =========================
FetchContent_Declare(
  stb
  GIT_REPOSITORY https://github.com/nothings/stb.git
  GIT_TAG        master
)
FetchContent_MakeAvailable(stb)
add_library(stb_image INTERFACE)
target_include_directories(stb_image INTERFACE ${stb_SOURCE_DIR})

# =========================
# cgltf (header-only, для GLB)
# =========================
FetchContent_Declare(
  cgltf
  GIT_REPOSITORY https://github.com/jkuhlmann/cgltf.git
  GIT_TAG        v1.13
)
FetchContent_MakeAvailable(cgltf)
add_library(cgltf_header INTERFACE)
target_include_directories(cgltf_header INTERFACE ${cgltf_SOURCE_DIR})

# =========================
# VMA (локально, без сети)
# =========================
if (USE_LOCAL_VMA)
  # Ожидаем файл: third_party/vma/include/vk_mem_alloc.h
  add_library(vma_header INTERFACE)
  target_include_directories(vma_header INTERFACE
    ${CMAKE_SOURCE_DIR}/third_party/vma/include
  )
else()
  # Сетевой путь (не рекомендуется при офлайн)
  FetchContent_Declare(
    vma
    GIT_REPOSITORY https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git
    GIT_TAG        master
  )
  FetchContent_MakeAvailable(vma)
endif()

# =========================
# Источники
# =========================
# Можно явным списком, но для удобства — glob (учти: при добавлении файлов
# стоит делать re-config).
file(GLOB_RECURSE SRC
  src/*.cpp
  app/*.cpp
  platform/*.cpp
  renderer/*.cpp
  assets/*.cpp
  game/*.cpp
  utils/*.cpp
  ui/*.cpp
)

# =========================
# Исполняемая цель
# =========================
add_executable(flappy_vk ${SRC})

# Макрос с путём к шейдерам (exe будет искать их в runtime по SHADER_DIR/…)
# Используем путь к исходной папке shaders как fallback
target_compile_definitions(flappy_vk PRIVATE SHADER_DIR="${CMAKE_SOURCE_DIR}/shaders")

# Инклуды проекта и VMA (локальная шапка)
target_include_directories(flappy_vk PRIVATE
  ${CMAKE_SOURCE_DIR}
)

if (USE_LOCAL_VMA)
  target_link_libraries(flappy_vk PRIVATE vma_header)
else()
  target_include_directories(flappy_vk PRIVATE ${vma_SOURCE_DIR}/include)
endif()

# Линки
target_link_libraries(flappy_vk PRIVATE
  glfw
  Vulkan::Vulkan
  stb_image
  cgltf_header
)

# MSVC мелочи
if (MSVC)
  target_compile_definitions(flappy_vk PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

# =========================
# GLSL -> SPIR-V (glslc)
# =========================
find_program(GLSLC_EXECUTABLE NAMES glslc HINTS ENV VULKAN_SDK PATH_SUFFIXES Bin)

set(SHADER_SRC_DIR ${CMAKE_SOURCE_DIR}/shaders)
set(SHADER_BIN_DIR ${CMAKE_BINARY_DIR}/shaders)

set(GLSL_SOURCES
  ${SHADER_SRC_DIR}/flat.vert
  ${SHADER_SRC_DIR}/flat.frag
  ${SHADER_SRC_DIR}/textured.vert
  ${SHADER_SRC_DIR}/textured.frag
  ${SHADER_SRC_DIR}/lit.vert
  ${SHADER_SRC_DIR}/lit.frag
)

set(SPIRV_OUTPUTS "")
if (GLSLC_EXECUTABLE)
  file(MAKE_DIRECTORY ${SHADER_BIN_DIR})
  foreach(GLSL ${GLSL_SOURCES})
    if (EXISTS ${GLSL})
      get_filename_component(NAME_WE ${GLSL} NAME)
      set(SPIRV ${SHADER_BIN_DIR}/${NAME_WE}.spv)
      add_custom_command(
        OUTPUT ${SPIRV}
        COMMAND ${GLSLC_EXECUTABLE} ${GLSL} -o ${SPIRV}
        DEPENDS ${GLSL}
        COMMENT "glslc ${NAME_WE} -> ${SPIRV}"
        VERBATIM
      )
      list(APPEND SPIRV_OUTPUTS ${SPIRV})
    endif()
  endforeach()
  add_custom_target(compile_shaders ALL DEPENDS ${SPIRV_OUTPUTS})
  add_dependencies(flappy_vk compile_shaders)
else()
  message(WARNING "glslc not found. Skipping GLSL->SPIR-V compilation. Ensure .spv exist manually in shaders/")
endif()

# =========================
# Копирование ассетов и шейдеров (безопасно)
# =========================
add_custom_command(TARGET flappy_vk POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:flappy_vk>/assets
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_SOURCE_DIR}/assets
          $<TARGET_FILE_DIR:flappy_vk>/assets
  COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:flappy_vk>/shaders
  VERBATIM
)

# Копируем каждый .spv файл отдельно, если он существует
foreach(SPV_FILE ${SPIRV_OUTPUTS})
  get_filename_component(SPV_NAME ${SPV_FILE} NAME)
  add_custom_command(TARGET flappy_vk POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${SPV_FILE}
            $<TARGET_FILE_DIR:flappy_vk>/shaders/${SPV_NAME}
    COMMENT "Copying ${SPV_NAME} to output directory"
    VERBATIM
  )
endforeach()

# =========================
# (Опционально) Документация
# =========================
if (BUILD_DOCS)
  find_package(Doxygen 1.9.8 QUIET)
  if (DOXYGEN_FOUND)
    message(STATUS "Doxygen found: ${DOXYGEN_EXECUTABLE}")
    # add_custom_target(docs ...) — по желанию
  else()
    message(WARNING "Doxygen >= 1.9.8 not found; docs target will be skipped")
  endif()
endif()
