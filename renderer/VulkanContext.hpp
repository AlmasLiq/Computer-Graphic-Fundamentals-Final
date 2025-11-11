#pragma once
#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>
#include <vector>
#include <memory>

// Только forward-declare: заголовок не тянет Swapchain.hpp напрямую
class Window;
class Frame;
class RenderPass;
class Swapchain;

class VulkanContext {
public:
    explicit VulkanContext(const Window& window);
    ~VulkanContext();

    // Жизненный цикл кадра
    bool beginFrame(uint32_t& imageIndex);
    void endFrame(uint32_t imageIndex);

    // Пересоздание swapchain (только объявление, реализация в .cpp)
    void recreateSwapchain(uint32_t w, uint32_t h);

    // Геттер текущего экстракта (реализация в .cpp, чтобы не требовать полный тип)
    VkExtent2D currentExtent() const;

    // Доступ к устройству/очереди (безопасные геттеры)
    VkDevice device() const { return device_; }
    VkPhysicalDevice physical() const { return physical_; }
    VkQueue graphicsQueue() const { return graphicsQ_; }
    uint32_t graphicsQueueFamily() const { return graphicsQF_; }
    VmaAllocator allocator() const { return allocator_; }
    VkCommandPool uploadCommandPool() const;

    // Sprite pipeline access
    VkCommandBuffer cmd() const;
    VkPipeline spritePipeline() const;
    VkPipelineLayout spritePipelineLayout() const;
    VkDescriptorSetLayout spriteDSLayout() const;
    VkDescriptorPool spritePool() const;

    // 3D Model pipeline access
    VkPipeline modelPipeline() const;
    VkPipelineLayout modelPipelineLayout() const;
    VkDescriptorSetLayout modelMaterialDSL() const;
    VkDescriptorSetLayout modelSceneDSL() const;
    VkDescriptorSetLayout modelObjectDSL() const;
    VkDescriptorPool modelPool() const;
    VkImageView depthImageView() const;
    
    // UBO access for models
    VkBuffer sceneUBO() const;
    VkBuffer objectUBO() const;
    void* mapSceneUBO();
    void* mapObjectUBO();
    void unmapUBOs();

    // ⬇⬇⬇ ПЕРЕНЕСЁН ИЗ private В public
    uint32_t findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props);

private:
    // Внутренние этапы
    void createCore(const Window& window);
    void destroyCore();

    void createDrawing(uint32_t w, uint32_t h);
    void destroyDrawing();

    // --- поля Vulkan ---
    VkInstance       instance_  = VK_NULL_HANDLE;
    VkSurfaceKHR     surface_   = VK_NULL_HANDLE;
    VkPhysicalDevice physical_  = VK_NULL_HANDLE;
    VkDevice         device_    = VK_NULL_HANDLE;
    VkQueue          graphicsQ_ = VK_NULL_HANDLE;
    uint32_t         graphicsQF_ = 0;
    VmaAllocator     allocator_ = VK_NULL_HANDLE;

    // Синхронизация кадра
    VkSemaphore semImage_  = VK_NULL_HANDLE;
    VkSemaphore semRender_ = VK_NULL_HANDLE;
    VkFence     fence_     = VK_NULL_HANDLE;

    // Пайплайн треугольника/спрайта
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline       pipeline_       = VK_NULL_HANDLE;

    // Простой VBO (для треугольника)
    VkBuffer       vbo_    = VK_NULL_HANDLE;
    VkDeviceMemory vboMem_ = VK_NULL_HANDLE;

    // Вспомогательные объекты (через указатели, чтобы хватало forward-declare)
    Frame*     frame_ = nullptr;
    RenderPass* rp_   = nullptr;
    Swapchain*  sc_   = nullptr;

    // Хранение FB текущего swapchain
    std::vector<VkFramebuffer> fbs_;

    // Внутренние утилиты
    std::vector<char> readFile(const char* relPath);
    VkShaderModule createShaderModule(const std::vector<char>& code);

    // Создание/удаление ресурсов треугольника
    void createTriangleResources();
    void destroyTriangleResources();

    // Sprite pipeline
    void createSpritePipeline();
    void destroySpritePipeline();

    VkPipeline       spritePipeline_ = VK_NULL_HANDLE;
    VkPipelineLayout spritePL_       = VK_NULL_HANDLE;
    VkDescriptorSetLayout spriteDSL_ = VK_NULL_HANDLE;
    VkDescriptorPool spritePool_ = VK_NULL_HANDLE;

    // 3D Model pipeline
    void createModelPipeline();
    void destroyModelPipeline();
    void createDepthResources(uint32_t w, uint32_t h);
    void destroyDepthResources();
    VkFormat findDepthFormat();

    VkPipeline       modelPipeline_ = VK_NULL_HANDLE;
    VkPipelineLayout modelPL_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout modelMaterialDSL_ = VK_NULL_HANDLE;  // set0: material (albedo)
    VkDescriptorSetLayout modelSceneDSL_ = VK_NULL_HANDLE;     // set1: scene (proj, view, time)
    VkDescriptorSetLayout modelObjectDSL_ = VK_NULL_HANDLE;   // set2: object (model matrix)
    VkDescriptorPool modelPool_ = VK_NULL_HANDLE;

    // Depth buffer
    VkImage depthImage_ = VK_NULL_HANDLE;
    VmaAllocation depthAllocation_ = VK_NULL_HANDLE;
    VkImageView depthImageView_ = VK_NULL_HANDLE;
    VkFormat depthFormat_ = VK_FORMAT_UNDEFINED;

    // UBO buffers (ring buffer for N frames)
    static constexpr uint32_t MAX_FRAMES_IN_FLIGHT = 2;
    struct FrameUBO {
        VkBuffer sceneBuffer = VK_NULL_HANDLE;
        VmaAllocation sceneAlloc = VK_NULL_HANDLE;
        void* sceneMapped = nullptr;
        VkBuffer objectBuffer = VK_NULL_HANDLE;
        VmaAllocation objectAlloc = VK_NULL_HANDLE;
        void* objectMapped = nullptr;
    };
    FrameUBO frameUBOs_[MAX_FRAMES_IN_FLIGHT]{};
    uint32_t currentFrameIndex_ = 0;
};
