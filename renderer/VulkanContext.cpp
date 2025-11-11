#include "VulkanContext.hpp"
#include "platform/Window.hpp"
#include "Frame.hpp"
#include "RenderPass.hpp"
#include "Swapchain.hpp"
#include "Texture.hpp"
#include "Buffer.hpp"

#include <GLFW/glfw3.h>
#include <vector>
#include <stdexcept>
#include <fstream>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <algorithm>
#include <cstdint>

#ifdef _WIN32
#include <windows.h>
#endif

/* ---------- globals (как у вас для frame/rp/sc) ---------- */

static Frame     g_frame;
static RenderPass g_rp;
static Swapchain g_sc;

// upload-пул для одноразовых команд (staging копии и переходы layout)
static VkCommandPool g_uploadPool{};

VkCommandPool VulkanContext::uploadCommandPool() const {
    return g_uploadPool;
}

// Sprite pipeline getters
VkCommandBuffer VulkanContext::cmd() const {
    return frame_->cmd();
}

VkPipeline VulkanContext::spritePipeline() const {
    return spritePipeline_;
}

VkPipelineLayout VulkanContext::spritePipelineLayout() const {
    return spritePL_;
}

VkDescriptorSetLayout VulkanContext::spriteDSLayout() const {
    return spriteDSL_;
}

VkDescriptorPool VulkanContext::spritePool() const {
    return spritePool_;
}

// ресурсы текстуры (через TextureLoader)
static Texture g_texture{};

// дескрипторы под sampler2D
static VkDescriptorSetLayout g_texSetLayout{};
static VkDescriptorPool      g_descPool{};
static VkDescriptorSet       g_texSet{};

// текстурированный pipeline
static VkPipelineLayout g_texturedPL{};
static VkPipeline       g_texturedPipe{};

// буферы под квадрат (через VMA)
static AllocatedBuffer g_quadVBO{};
static AllocatedBuffer g_quadIBO{};

/* ---------- small helpers ---------- */

std::vector<char> VulkanContext::readFile(const char* relPath) {
  namespace fs = std::filesystem;
  
  // Получаем путь к exe (для поиска рядом с ним)
  static fs::path exeDir;
  if (exeDir.empty()) {
#ifdef _WIN32
    char exePath[MAX_PATH];
    if (GetModuleFileNameA(nullptr, exePath, MAX_PATH) > 0) {
      exeDir = fs::path(exePath).parent_path();
    } else {
      exeDir = fs::current_path();
    }
#else
    exeDir = fs::current_path();
#endif
  }
  
  // Пробуем несколько путей
  std::vector<fs::path> searchPaths;
  
  // 1. Рядом с exe (shaders/ в той же папке, что и exe)
  searchPaths.push_back(exeDir / "shaders" / relPath);
  
  // 2. В текущей рабочей директории
  searchPaths.push_back(fs::path("shaders") / relPath);
  
  // 3. В SHADER_DIR (если определен)
#ifdef SHADER_DIR
  searchPaths.push_back(fs::path(SHADER_DIR) / relPath);
#endif
  
  // 4. Прямой путь (fallback)
  searchPaths.push_back(fs::path(relPath));
  
  // Пробуем открыть файл по каждому пути
  for (const auto& p : searchPaths) {
    std::ifstream f(p, std::ios::ate | std::ios::binary);
    if (f) {
      size_t size = (size_t)f.tellg();
      std::vector<char> buf(size);
      f.seekg(0);
      f.read(buf.data(), size);
      return buf;
    }
  }
  
  // Если ни один путь не сработал, выбрасываем ошибку
  std::cerr << "[Shaders] Open failed for all paths. Tried:" << std::endl;
  for (const auto& p : searchPaths) {
    std::cerr << "  - " << fs::absolute(p).string() << std::endl;
  }
  throw std::runtime_error(std::string("Cannot open shader file: ") + relPath);
}

VkShaderModule VulkanContext::createShaderModule(const std::vector<char>& code) {
  VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  ci.codeSize = code.size();
  ci.pCode = reinterpret_cast<const uint32_t*>(code.data());
  VkShaderModule mod{};
  if (vkCreateShaderModule(device_, &ci, nullptr, &mod) != VK_SUCCESS)
    throw std::runtime_error("shader module create failed");
  return mod;
}

uint32_t VulkanContext::findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) {
    VkPhysicalDeviceMemoryProperties mp{};
    vkGetPhysicalDeviceMemoryProperties(physical_, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
        if ((typeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props)
            return i;
    }
    throw std::runtime_error("no suitable memory type");
}

/* ---------- low-level helpers for textures & buffers ---------- */

static void beginOneTime(VkDevice device, VkCommandPool pool, VkCommandBuffer& cmd) {
  VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  ai.commandPool = pool;
  ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  ai.commandBufferCount = 1;
  if (vkAllocateCommandBuffers(device, &ai, &cmd) != VK_SUCCESS)
    throw std::runtime_error("allocate command buffer failed");

  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd, &bi);
}

static void endOneTime(VkDevice device, VkQueue queue, VkCommandPool pool, VkCommandBuffer cmd) {
  vkEndCommandBuffer(cmd);
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
  vkQueueWaitIdle(queue);
  vkFreeCommandBuffers(device, pool, 1, &cmd);
}

static void transitionImageOld(VkCommandBuffer cmd, VkImage img,
                               VkImageLayout oldLayout, VkImageLayout newLayout,
                               VkImageAspectFlags aspect) {
  VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  barrier.oldLayout = oldLayout;
  barrier.newLayout = newLayout;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = img;
  barrier.subresourceRange.aspectMask = aspect;
  barrier.subresourceRange.baseMipLevel = 0;
  barrier.subresourceRange.levelCount = 1;
  barrier.subresourceRange.baseArrayLayer = 0;
  barrier.subresourceRange.layerCount = 1;

  VkPipelineStageFlags srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
  VkPipelineStageFlags dstStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
  barrier.srcAccessMask = 0;
  barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;

  if (newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
    dstStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  }

  vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0,
                       0, nullptr, 0, nullptr, 1, &barrier);
}

static void createBufferRaw(VulkanContext* ctx, VkDeviceSize size, VkBufferUsageFlags usage,
                            VkMemoryPropertyFlags props, VkBuffer& buf, VkDeviceMemory& mem) {
  VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bci.size = size;
  bci.usage = usage;
  bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (vkCreateBuffer(ctx->device(), &bci, nullptr, &buf) != VK_SUCCESS)
    throw std::runtime_error("create buffer failed");

  VkMemoryRequirements req{};
  vkGetBufferMemoryRequirements(ctx->device(), buf, &req);

  VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  mai.allocationSize = req.size;
  mai.memoryTypeIndex = ctx->findMemoryType(req.memoryTypeBits, props);
  if (vkAllocateMemory(ctx->device(), &mai, nullptr, &mem) != VK_SUCCESS)
    throw std::runtime_error("alloc buffer memory failed");

  vkBindBufferMemory(ctx->device(), buf, mem, 0);
}

/* ---------- swapchain recreation ---------- */

VkExtent2D VulkanContext::currentExtent() const {
    return sc_ ? sc_->extent() : VkExtent2D{0, 0};
}

void VulkanContext::recreateSwapchain(uint32_t w, uint32_t h) {
    if (w == 0 || h == 0) return;
    if (sc_) {
        auto cur = sc_->extent();
        if (cur.width == w && cur.height == h) return; // уже нужный размер
    }
    vkDeviceWaitIdle(device_);

    // уничтожаем старые framebuffers
    for (auto fb : fbs_) vkDestroyFramebuffer(device_, fb, nullptr);
    fbs_.clear();

    // уничтожаем старые объекты прохода, свапчейна и depth
    if (rp_) rp_->destroy();
    if (sc_) sc_->destroy();
    destroyDepthResources();

    // создаём заново
    g_sc.create(physical_, device_, surface_, VK_FORMAT_B8G8R8A8_SRGB, w, h);
    createDepthResources(w, h);
    g_rp.create(device_, g_sc.format(), depthFormat_);

    sc_ = &g_sc;
    rp_ = &g_rp;

    fbs_.resize(sc_->views().size());
    for (size_t i = 0; i < fbs_.size(); ++i) {
        std::vector<VkImageView> attachments = {sc_->views()[i], depthImageView_};
        VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fci.renderPass = rp_->handle();
        fci.attachmentCount = (uint32_t)attachments.size();
        fci.pAttachments = attachments.data();
        fci.width  = sc_->extent().width;
        fci.height = sc_->extent().height;
        fci.layers = 1;
        if (vkCreateFramebuffer(device_, &fci, nullptr, &fbs_[i]) != VK_SUCCESS)
            throw std::runtime_error("framebuffer recreate failed");
    }
}

/* ---------- core creation ---------- */

void VulkanContext::createCore(const Window& window){
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "Flappy Vulkan";
  app.apiVersion = VK_API_VERSION_1_3;

  uint32_t cnt=0;
  const char** exts = glfwGetRequiredInstanceExtensions(&cnt);

  VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ici.pApplicationInfo = &app;
  ici.enabledExtensionCount = cnt;
  ici.ppEnabledExtensionNames = exts;
  if (vkCreateInstance(&ici, nullptr, &instance_) != VK_SUCCESS)
    throw std::runtime_error("vkCreateInstance failed");

  if (glfwCreateWindowSurface(instance_, window.handle(), nullptr, &surface_) != VK_SUCCESS)
    throw std::runtime_error("surface failed");

  uint32_t pc=0;
  vkEnumeratePhysicalDevices(instance_, &pc, nullptr);
  std::vector<VkPhysicalDevice> phys(pc);
  vkEnumeratePhysicalDevices(instance_, &pc, phys.data());
  if (phys.empty()) throw std::runtime_error("no GPUs");
  physical_ = phys[0];

  uint32_t qfc=0;
  vkGetPhysicalDeviceQueueFamilyProperties(physical_, &qfc, nullptr);
  std::vector<VkQueueFamilyProperties> qf(qfc);
  vkGetPhysicalDeviceQueueFamilyProperties(physical_, &qfc, qf.data());
  for (uint32_t i=0;i<qfc;i++){
    VkBool32 present=VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(physical_, i, surface_, &present);
    if ((qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
      graphicsQF_ = i;
      break;
    }
  }

  float prio=1.f;
  VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  qci.queueFamilyIndex = graphicsQF_;
  qci.queueCount = 1;
  qci.pQueuePriorities = &prio;

  static const char* kDeviceExts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };

  VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  dci.queueCreateInfoCount = 1;
  dci.pQueueCreateInfos = &qci;
  dci.enabledExtensionCount = static_cast<uint32_t>(sizeof(kDeviceExts)/sizeof(kDeviceExts[0]));
  dci.ppEnabledExtensionNames = kDeviceExts;

  if (vkCreateDevice(physical_, &dci, nullptr, &device_) != VK_SUCCESS)
    throw std::runtime_error("device create failed");

  vkGetDeviceQueue(device_, graphicsQF_, 0, &graphicsQ_);

  // Инициализация VMA allocator
  VmaAllocatorCreateInfo allocatorInfo{};
  allocatorInfo.physicalDevice = physical_;
  allocatorInfo.device = device_;
  allocatorInfo.instance = instance_;
  allocatorInfo.vulkanApiVersion = VK_API_VERSION_1_3;
  if (vmaCreateAllocator(&allocatorInfo, &allocator_) != VK_SUCCESS)
    throw std::runtime_error("vmaCreateAllocator failed");
}

void VulkanContext::destroyCore(){
  if (device_) vkDeviceWaitIdle(device_);
  if (allocator_) { vmaDestroyAllocator(allocator_); allocator_ = {}; }
  if (device_) { vkDestroyDevice(device_, nullptr); device_={}; }
  if (surface_){ vkDestroySurfaceKHR(instance_, surface_, nullptr); surface_={}; }
  if (instance_){ vkDestroyInstance(instance_, nullptr); instance_={}; }
}

/* ---------- textured resources (замена бывших triangle-ресурсов) ---------- */

static void destroyTexture(VulkanContext* ctx) {
  VulkanHandles vh{};
  vh.device = ctx->device();
  vh.allocator = ctx->allocator();
  TextureLoader::destroy(vh, g_texture);
}

static void destroyQuadBuffers(VulkanContext* ctx) {
  if (g_quadIBO.buffer) BufferUtil::destroy(ctx->allocator(), g_quadIBO);
  if (g_quadVBO.buffer) BufferUtil::destroy(ctx->allocator(), g_quadVBO);
}

void VulkanContext::createTriangleResources() {
  // 0) upload command pool (одноразовые аплоады)
  VkCommandPoolCreateInfo cpci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  cpci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cpci.queueFamilyIndex = graphicsQF_;
  if (vkCreateCommandPool(device_, &cpci, nullptr, &g_uploadPool) != VK_SUCCESS)
    throw std::runtime_error("upload command pool failed");

  // 1) дескрипторный layout { set0 binding0: combined image sampler }
  VkDescriptorSetLayoutBinding b{};
  b.binding = 0;
  b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  b.descriptorCount = 1;
  b.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

  VkDescriptorSetLayoutCreateInfo dlci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  dlci.bindingCount = 1;
  dlci.pBindings = &b;
  if (vkCreateDescriptorSetLayout(device_, &dlci, nullptr, &g_texSetLayout) != VK_SUCCESS)
    throw std::runtime_error("descriptor set layout failed");

  // 2) pool + set
  VkDescriptorPoolSize psz{};
  psz.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  psz.descriptorCount = 8;

  VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpci.poolSizeCount = 1;
  dpci.pPoolSizes = &psz;
  dpci.maxSets = 8;
  if (vkCreateDescriptorPool(device_, &dpci, nullptr, &g_descPool) != VK_SUCCESS)
    throw std::runtime_error("descriptor pool failed");

  VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  dsai.descriptorPool = g_descPool;
  dsai.descriptorSetCount = 1;
  dsai.pSetLayouts = &g_texSetLayout;
  if (vkAllocateDescriptorSets(device_, &dsai, &g_texSet) != VK_SUCCESS)
    throw std::runtime_error("descriptor set alloc failed");

  // 3) загрузка текстуры через TextureLoader
  VulkanHandles vh{};
  vh.device = device_;
  vh.phys = physical_;
  vh.graphicsQueue = graphicsQ_;
  vh.graphicsQueueFamily = graphicsQF_;
  vh.commandPool = g_uploadPool;
  vh.allocator = allocator_;

  g_texture = TextureLoader::loadRGBA8(vh, "assets/textures/bird.png", true, true);

  // записываем дескриптор
  VkDescriptorImageInfo di{};
  di.sampler = g_texture.sampler;
  di.imageView = g_texture.view;
  di.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

  VkWriteDescriptorSet wr{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  wr.dstSet = g_texSet;
  wr.dstBinding = 0;
  wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  wr.descriptorCount = 1;
  wr.pImageInfo = &di;
  vkUpdateDescriptorSets(device_, 1, &wr, 0, nullptr);

  // 4) pipeline layout (с одной сеткой дескрипторов)
  VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  plci.setLayoutCount = 1;
  plci.pSetLayouts = &g_texSetLayout;
  if (vkCreatePipelineLayout(device_, &plci, nullptr, &g_texturedPL) != VK_SUCCESS)
    throw std::runtime_error("pipeline layout failed");

  // 5) шейдеры textured.*
  auto vertCode = readFile("textured.vert.spv");
  auto fragCode = readFile("textured.frag.spv");
  VkShaderModule vert = createShaderModule(vertCode);
  VkShaderModule frag = createShaderModule(fragCode);

  VkPipelineShaderStageCreateInfo vs{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  vs.stage = VK_SHADER_STAGE_VERTEX_BIT; vs.module = vert; vs.pName = "main";
  VkPipelineShaderStageCreateInfo fs{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  fs.stage = VK_SHADER_STAGE_FRAGMENT_BIT; fs.module = frag; fs.pName = "main";
  VkPipelineShaderStageCreateInfo stages[] = {vs, fs};

  // 6) формат вершин: vec2 pos, vec2 uv
  struct VertexUV { float pos[2]; float uv[2]; };

  VkVertexInputBindingDescription bind{};
  bind.binding = 0;
  bind.stride = sizeof(VertexUV);
  bind.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

  VkVertexInputAttributeDescription attrs[2]{};
  attrs[0] = { 0, 0, VK_FORMAT_R32G32_SFLOAT, (uint32_t)offsetof(VertexUV, pos) };
  attrs[1] = { 1, 0, VK_FORMAT_R32G32_SFLOAT, (uint32_t)offsetof(VertexUV, uv) };

  VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &bind;
  vi.vertexAttributeDescriptionCount = 2; vi.pVertexAttributeDescriptions = attrs;

  VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

  VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vp.viewportCount = 1; vp.scissorCount = 1;

  VkDynamicState dynStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
  VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dyn.dynamicStateCount = 2; dyn.pDynamicStates = dynStates;

  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rs.polygonMode = VK_POLYGON_MODE_FILL;
  rs.cullMode = VK_CULL_MODE_NONE;
  rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  rs.lineWidth = 1.0f;

  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  VkPipelineColorBlendAttachmentState cbAtt{};
  cbAtt.colorWriteMask = VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
  // включить альфа-смешивание при необходимости:
  // cbAtt.blendEnable = VK_TRUE;
  // cbAtt.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
  // cbAtt.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  // cbAtt.colorBlendOp = VK_BLEND_OP_ADD;
  // cbAtt.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
  // cbAtt.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  // cbAtt.alphaBlendOp = VK_BLEND_OP_ADD;

  VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  cb.attachmentCount = 1; cb.pAttachments = &cbAtt;

  VkGraphicsPipelineCreateInfo pci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  pci.stageCount = 2; pci.pStages = stages;
  pci.pVertexInputState   = &vi;
  pci.pInputAssemblyState = &ia;
  pci.pViewportState      = &vp;
  pci.pRasterizationState = &rs;
  pci.pMultisampleState   = &ms;
  pci.pColorBlendState    = &cb;
  pci.pDynamicState       = &dyn;
  pci.layout              = g_texturedPL;
  pci.renderPass          = g_rp.handle();
  pci.subpass             = 0;

  if (vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pci, nullptr, &g_texturedPipe) != VK_SUCCESS)
    throw std::runtime_error("graphics pipeline (textured) failed");

  vkDestroyShaderModule(device_, frag, nullptr);
  vkDestroyShaderModule(device_, vert, nullptr);

  // 7) геометрия квада (clip-space)
  const VertexUV quadVerts[] = {
      {{-0.8f, -0.8f}, {0.0f, 0.0f}},
      {{ 0.8f, -0.8f}, {1.0f, 0.0f}},
      {{ 0.8f,  0.8f}, {1.0f, 1.0f}},
      {{-0.8f,  0.8f}, {0.0f, 1.0f}},
  };
  const uint16_t quadIdx[] = { 0,1,2, 2,3,0 };

  // VBO через VMA
  g_quadVBO = BufferUtil::create(allocator_, sizeof(quadVerts),
                                  VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                  VMA_MEMORY_USAGE_CPU_TO_GPU);
  void* vptr = BufferUtil::map(allocator_, g_quadVBO);
  std::memcpy(vptr, quadVerts, sizeof(quadVerts));
  BufferUtil::unmap(allocator_, g_quadVBO);

  // IBO через VMA
  g_quadIBO = BufferUtil::create(allocator_, sizeof(quadIdx),
                                  VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                  VMA_MEMORY_USAGE_CPU_TO_GPU);
  void* iptr = BufferUtil::map(allocator_, g_quadIBO);
  std::memcpy(iptr, quadIdx, sizeof(quadIdx));
  BufferUtil::unmap(allocator_, g_quadIBO);
}

void VulkanContext::destroyTriangleResources() {
  destroyQuadBuffers(this);

  if (g_descPool)     { vkDestroyDescriptorPool(device_, g_descPool, nullptr); g_descPool = {}; }

  destroyTexture(this);

  if (g_uploadPool)   { vkDestroyCommandPool(device_, g_uploadPool, nullptr); g_uploadPool = {}; }
}

/* ---------- sprite pipeline ---------- */

void VulkanContext::createSpritePipeline() {
  // 1) descriptor set layout: binding0 = combined image sampler
  VkDescriptorSetLayoutBinding b{};
  b.binding = 0;
  b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  b.descriptorCount = 1;
  b.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

  VkDescriptorSetLayoutCreateInfo dslci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  dslci.bindingCount = 1;
  dslci.pBindings = &b;
  if (vkCreateDescriptorSetLayout(device_, &dslci, nullptr, &spriteDSL_) != VK_SUCCESS)
    throw std::runtime_error("sprite DSL failed");

  // 1.5) descriptor pool для текстур
  VkDescriptorPoolSize sz{};
  sz.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  sz.descriptorCount = 256;
  VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpci.maxSets = 256;
  dpci.poolSizeCount = 1;
  dpci.pPoolSizes = &sz;
  if (vkCreateDescriptorPool(device_, &dpci, nullptr, &spritePool_) != VK_SUCCESS)
    throw std::runtime_error("sprite descriptor pool failed");

  // 2) pipeline layout
  VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  plci.setLayoutCount = 1;
  plci.pSetLayouts = &spriteDSL_;
  if (vkCreatePipelineLayout(device_, &plci, nullptr, &spritePL_) != VK_SUCCESS)
    throw std::runtime_error("sprite PL failed");

  // 3) shader modules
  auto vertCode = readFile("textured.vert.spv");
  auto fragCode = readFile("textured.frag.spv");
  VkShaderModule vert = createShaderModule(vertCode);
  VkShaderModule frag = createShaderModule(fragCode);

  VkPipelineShaderStageCreateInfo vs{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  vs.stage = VK_SHADER_STAGE_VERTEX_BIT; vs.module = vert; vs.pName = "main";
  VkPipelineShaderStageCreateInfo fs{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  fs.stage = VK_SHADER_STAGE_FRAGMENT_BIT; fs.module = frag; fs.pName = "main";
  VkPipelineShaderStageCreateInfo stages[] = {vs, fs};

  // 4) vertex input: binding0 = vec2 posNDC (float2), vec2 uv (float2)
  VkVertexInputBindingDescription bind{};
  bind.binding = 0; bind.stride = sizeof(float)*4; bind.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

  VkVertexInputAttributeDescription attrs[2]{};
  attrs[0].location=0; attrs[0].binding=0; attrs[0].format=VK_FORMAT_R32G32_SFLOAT; attrs[0].offset=0;
  attrs[1].location=1; attrs[1].binding=0; attrs[1].format=VK_FORMAT_R32G32_SFLOAT; attrs[1].offset=sizeof(float)*2;

  VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &bind;
  vi.vertexAttributeDescriptionCount = 2; vi.pVertexAttributeDescriptions = attrs;

  VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

  VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vp.viewportCount = 1; vp.scissorCount = 1;

  VkDynamicState dynStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
  VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dyn.dynamicStateCount = 2; dyn.pDynamicStates = dynStates;

  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  rs.lineWidth = 1.0f;

  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  // альфа-смешивание
  VkPipelineColorBlendAttachmentState cbAtt{};
  cbAtt.blendEnable = VK_TRUE;
  cbAtt.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
  cbAtt.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  cbAtt.colorBlendOp = VK_BLEND_OP_ADD;
  cbAtt.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
  cbAtt.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  cbAtt.alphaBlendOp = VK_BLEND_OP_ADD;
  cbAtt.colorWriteMask = VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;

  VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  cb.attachmentCount = 1; cb.pAttachments = &cbAtt;

  VkGraphicsPipelineCreateInfo pci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  pci.stageCount = 2; pci.pStages = stages;
  pci.pVertexInputState   = &vi;
  pci.pInputAssemblyState = &ia;
  pci.pViewportState      = &vp;
  pci.pRasterizationState = &rs;
  pci.pMultisampleState   = &ms;
  pci.pColorBlendState    = &cb;
  pci.pDynamicState       = &dyn;
  pci.layout              = spritePL_;
  pci.renderPass          = rp_->handle();
  pci.subpass             = 0;

  if (vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pci, nullptr, &spritePipeline_) != VK_SUCCESS)
    throw std::runtime_error("sprite pipeline failed");

  vkDestroyShaderModule(device_, frag, nullptr);
  vkDestroyShaderModule(device_, vert, nullptr);
}

void VulkanContext::destroySpritePipeline() {
  if (spritePipeline_) { vkDestroyPipeline(device_, spritePipeline_, nullptr); spritePipeline_={}; }
  if (spritePL_)       { vkDestroyPipelineLayout(device_, spritePL_, nullptr); spritePL_={}; }
  if (spritePool_)     { vkDestroyDescriptorPool(device_, spritePool_, nullptr); spritePool_={}; }
  if (spriteDSL_)       { vkDestroyDescriptorSetLayout(device_, spriteDSL_, nullptr); spriteDSL_={}; }
}

/* ---------- drawing sets ---------- */

void VulkanContext::createDrawing(uint32_t w, uint32_t h){
  VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  vkCreateSemaphore(device_, &sci, nullptr, &semImage_);
  vkCreateSemaphore(device_, &sci, nullptr, &semRender_);
  VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
  vkCreateFence(device_, &fci, nullptr, &fence_);

  g_frame.create(device_, graphicsQF_);
  frame_ = &g_frame;

  g_sc.create(physical_, device_, surface_, VK_FORMAT_B8G8R8A8_SRGB, w, h);
  sc_ = &g_sc;

  // Find depth format and create depth resources
  depthFormat_ = findDepthFormat();
  createDepthResources(w, h);

  // Create render pass with depth
  g_rp.create(device_, g_sc.format(), depthFormat_);
  rp_ = &g_rp;

  // Create framebuffers with depth attachment
  fbs_.resize(g_sc.views().size());
  for (size_t i=0;i<fbs_.size();++i){
    std::vector<VkImageView> attachments = {g_sc.views()[i], depthImageView_};
    VkFramebufferCreateInfo fci2{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fci2.renderPass = rp_->handle();
    fci2.attachmentCount = (uint32_t)attachments.size();
    fci2.pAttachments = attachments.data();
    fci2.width = g_sc.extent().width;
    fci2.height= g_sc.extent().height;
    fci2.layers= 1;
    if (vkCreateFramebuffer(device_, &fci2, nullptr, &fbs_[i]) != VK_SUCCESS)
      throw std::runtime_error("framebuffer failed");
  }

  createTriangleResources(); // теперь создаёт текстуры + textured pipeline
  createSpritePipeline(); // создаём отдельный sprite pipeline с альфа-смешиванием
  createModelPipeline(); // создаём пайплайн для 3D-моделей
}

void VulkanContext::destroyDrawing(){
  destroyModelPipeline();
  destroySpritePipeline(); // уничтожаем sprite pipeline
  destroyTriangleResources();
  destroyDepthResources();

  for (auto fb: fbs_) vkDestroyFramebuffer(device_, fb, nullptr);
  fbs_.clear();
  g_rp.destroy();
  g_sc.destroy();

  if (fence_)     { vkDestroyFence(device_, fence_, nullptr); fence_={}; }
  if (semRender_) { vkDestroySemaphore(device_, semRender_, nullptr); semRender_={}; }
  if (semImage_)  { vkDestroySemaphore(device_, semImage_, nullptr);  semImage_={}; }
  g_frame.destroy();
}

/* ---------- ctor/dtor ---------- */

VulkanContext::VulkanContext(const Window& window){
  createCore(window);
  int w=0,h=0;
  glfwGetFramebufferSize(window.handle(), &w, &h);
  createDrawing((uint32_t)w,(uint32_t)h);
}

VulkanContext::~VulkanContext(){
  destroyDrawing();
  destroyCore();
}

/* ---------- frame begin/end ---------- */

bool VulkanContext::beginFrame(uint32_t& imageIndex){
  vkWaitForFences(device_, 1, &fence_, VK_TRUE, UINT64_MAX);
  vkResetFences(device_, 1, &fence_);

  VkResult res = vkAcquireNextImageKHR(device_, g_sc.handle(), UINT64_MAX, semImage_, VK_NULL_HANDLE, &imageIndex);
  if (res == VK_ERROR_OUT_OF_DATE_KHR) return false;
  if (res != VK_SUCCESS && res != VK_SUBOPTIMAL_KHR)
    throw std::runtime_error("vkAcquireNextImageKHR failed");

  // БЫЛ БАГ: была строка без вызова → vkResetCommandBuffer;
  vkResetCommandBuffer(frame_->cmd(), 0);

  // Update current frame index for UBO ring buffer
  currentFrameIndex_ = imageIndex % MAX_FRAMES_IN_FLIGHT;

  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  vkBeginCommandBuffer(frame_->cmd(), &bi);

  VkClearValue clears[2]{};
  clears[0].color = {0.08f, 0.10f, 0.12f, 1.0f};
  clears[1].depthStencil = {1.0f, 0};

  VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  rbi.renderPass   = rp_->handle();
  rbi.framebuffer  = fbs_[imageIndex];
  rbi.renderArea.offset = {0,0};
  rbi.renderArea.extent = g_sc.extent();
  rbi.clearValueCount = 2;
  rbi.pClearValues = clears;

  vkCmdBeginRenderPass(frame_->cmd(), &rbi, VK_SUBPASS_CONTENTS_INLINE);

  // viewport + scissor
  VkViewport vp{};
  vp.x = 0; vp.y = 0;
  vp.width  = (float)g_sc.extent().width;
  vp.height = (float)g_sc.extent().height;
  vp.minDepth = 0.f; vp.maxDepth = 1.f;
  vkCmdSetViewport(frame_->cmd(), 0, 1, &vp);

  VkRect2D scissor{{0,0}, g_sc.extent()};
  vkCmdSetScissor(frame_->cmd(), 0, 1, &scissor);

  // Теперь рисование происходит в Scene::draw()

  return true;
}

void VulkanContext::endFrame(uint32_t imageIndex){
  vkCmdEndRenderPass(frame_->cmd());
  vkEndCommandBuffer(frame_->cmd());

  VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;

  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.waitSemaphoreCount = 1;          si.pWaitSemaphores = &semImage_;
  si.pWaitDstStageMask = &waitStage;
  si.commandBufferCount = 1;          VkCommandBuffer cb = frame_->cmd(); si.pCommandBuffers = &cb;
  si.signalSemaphoreCount = 1;        si.pSignalSemaphores = &semRender_;
  vkQueueSubmit(graphicsQ_, 1, &si, fence_);

  VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  pi.waitSemaphoreCount = 1;          pi.pWaitSemaphores = &semRender_;
  VkSwapchainKHR sc = g_sc.handle();  pi.swapchainCount = 1; pi.pSwapchains = &sc;
  pi.pImageIndices = &imageIndex;

  VkResult res = vkQueuePresentKHR(graphicsQ_, &pi);
  if (res == VK_ERROR_OUT_OF_DATE_KHR || res == VK_SUBOPTIMAL_KHR) {
    // наружу сообщим по возвращении — пересоздадим swapchain
  } else if (res != VK_SUCCESS) {
    throw std::runtime_error("vkQueuePresentKHR failed");
  }
}

/* ---------- 3D Model Pipeline ---------- */

VkFormat VulkanContext::findDepthFormat() {
  std::vector<VkFormat> candidates = {
    VK_FORMAT_D32_SFLOAT,
    VK_FORMAT_D32_SFLOAT_S8_UINT,
    VK_FORMAT_D24_UNORM_S8_UINT
  };
  for (VkFormat format : candidates) {
    VkFormatProperties props;
    vkGetPhysicalDeviceFormatProperties(physical_, format, &props);
    if (props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
      return format;
    }
  }
  throw std::runtime_error("failed to find depth format");
}

void VulkanContext::createDepthResources(uint32_t w, uint32_t h) {
  if (depthFormat_ == VK_FORMAT_UNDEFINED) {
    depthFormat_ = findDepthFormat();
  }
  
  VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ici.imageType = VK_IMAGE_TYPE_2D;
  ici.format = depthFormat_;
  ici.extent = {w, h, 1};
  ici.mipLevels = 1;
  ici.arrayLayers = 1;
  ici.samples = VK_SAMPLE_COUNT_1_BIT;
  ici.tiling = VK_IMAGE_TILING_OPTIMAL;
  ici.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
  ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  VmaAllocationCreateInfo aci{};
  aci.usage = VMA_MEMORY_USAGE_AUTO;
  aci.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;

  if (vmaCreateImage(allocator_, &ici, &aci, &depthImage_, &depthAllocation_, nullptr) != VK_SUCCESS)
    throw std::runtime_error("failed to create depth image");

  VkImageViewCreateInfo ivci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  ivci.image = depthImage_;
  ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
  ivci.format = depthFormat_;
  ivci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
  ivci.subresourceRange.baseMipLevel = 0;
  ivci.subresourceRange.levelCount = 1;
  ivci.subresourceRange.baseArrayLayer = 0;
  ivci.subresourceRange.layerCount = 1;

  if (vkCreateImageView(device_, &ivci, nullptr, &depthImageView_) != VK_SUCCESS)
    throw std::runtime_error("failed to create depth image view");
}

void VulkanContext::destroyDepthResources() {
  if (depthImageView_) { vkDestroyImageView(device_, depthImageView_, nullptr); depthImageView_ = VK_NULL_HANDLE; }
  if (depthImage_) { vmaDestroyImage(allocator_, depthImage_, depthAllocation_); depthImage_ = VK_NULL_HANDLE; depthAllocation_ = VK_NULL_HANDLE; }
}

void VulkanContext::createModelPipeline() {
  // 1) Descriptor set layouts
  // set0: material (albedo texture)
  VkDescriptorSetLayoutBinding matBinding{};
  matBinding.binding = 0;
  matBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  matBinding.descriptorCount = 1;
  matBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  
  VkDescriptorSetLayoutCreateInfo matDSLCI{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  matDSLCI.bindingCount = 1;
  matDSLCI.pBindings = &matBinding;
  if (vkCreateDescriptorSetLayout(device_, &matDSLCI, nullptr, &modelMaterialDSL_) != VK_SUCCESS)
    throw std::runtime_error("model material DSL failed");

  // set1: scene UBO (proj, view, time)
  VkDescriptorSetLayoutBinding sceneBinding{};
  sceneBinding.binding = 0;
  sceneBinding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
  sceneBinding.descriptorCount = 1;
  sceneBinding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
  
  VkDescriptorSetLayoutCreateInfo sceneDSLCI{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  sceneDSLCI.bindingCount = 1;
  sceneDSLCI.pBindings = &sceneBinding;
  if (vkCreateDescriptorSetLayout(device_, &sceneDSLCI, nullptr, &modelSceneDSL_) != VK_SUCCESS)
    throw std::runtime_error("model scene DSL failed");

  // set2: object UBO (model matrix)
  VkDescriptorSetLayoutBinding objBinding{};
  objBinding.binding = 0;
  objBinding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
  objBinding.descriptorCount = 1;
  objBinding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
  
  VkDescriptorSetLayoutCreateInfo objDSLCI{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  objDSLCI.bindingCount = 1;
  objDSLCI.pBindings = &objBinding;
  if (vkCreateDescriptorSetLayout(device_, &objDSLCI, nullptr, &modelObjectDSL_) != VK_SUCCESS)
    throw std::runtime_error("model object DSL failed");

  // 2) Pipeline layout
  VkDescriptorSetLayout layouts[] = {modelMaterialDSL_, modelSceneDSL_, modelObjectDSL_};
  VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  plci.setLayoutCount = 3;
  plci.pSetLayouts = layouts;
  if (vkCreatePipelineLayout(device_, &plci, nullptr, &modelPL_) != VK_SUCCESS)
    throw std::runtime_error("model pipeline layout failed");

  // 3) Shader modules
  auto vertCode = readFile("lit.vert.spv");
  auto fragCode = readFile("lit.frag.spv");
  VkShaderModule vert = createShaderModule(vertCode);
  VkShaderModule frag = createShaderModule(fragCode);

  VkPipelineShaderStageCreateInfo vs{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  vs.stage = VK_SHADER_STAGE_VERTEX_BIT; vs.module = vert; vs.pName = "main";
  VkPipelineShaderStageCreateInfo fs{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  fs.stage = VK_SHADER_STAGE_FRAGMENT_BIT; fs.module = frag; fs.pName = "main";
  VkPipelineShaderStageCreateInfo stages[] = {vs, fs};

  // 4) Vertex input: vec3 pos, vec3 nrm, vec2 uv
  VkVertexInputBindingDescription bind{};
  bind.binding = 0;
  bind.stride = sizeof(float) * 8; // 3 pos + 3 nrm + 2 uv
  bind.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

  VkVertexInputAttributeDescription attrs[3]{};
  attrs[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}; // pos
  attrs[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, sizeof(float) * 3}; // nrm
  attrs[2] = {2, 0, VK_FORMAT_R32G32_SFLOAT, sizeof(float) * 6}; // uv

  VkPipelineVertexInputStateCreateInfo vis{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vis.vertexBindingDescriptionCount = 1;
  vis.pVertexBindingDescriptions = &bind;
  vis.vertexAttributeDescriptionCount = 3;
  vis.pVertexAttributeDescriptions = attrs;

  // 5) Input assembly
  VkPipelineInputAssemblyStateCreateInfo ias{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ias.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  ias.primitiveRestartEnable = VK_FALSE;

  // 6) Viewport & scissor (dynamic)
  VkPipelineViewportStateCreateInfo vsi{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vsi.viewportCount = 1;
  vsi.scissorCount = 1;

  // 7) Rasterization
  VkPipelineRasterizationStateCreateInfo rsi{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rsi.polygonMode = VK_POLYGON_MODE_FILL;
  rsi.cullMode = VK_CULL_MODE_BACK_BIT;
  rsi.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  rsi.lineWidth = 1.0f;

  // 8) Multisampling
  VkPipelineMultisampleStateCreateInfo msi{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  msi.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  // 9) Depth stencil
  VkPipelineDepthStencilStateCreateInfo dss{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  dss.depthTestEnable = VK_TRUE;
  dss.depthWriteEnable = VK_TRUE;
  dss.depthCompareOp = VK_COMPARE_OP_LESS;
  dss.depthBoundsTestEnable = VK_FALSE;
  dss.stencilTestEnable = VK_FALSE;

  // 10) Color blending (disabled)
  VkPipelineColorBlendAttachmentState cbas{};
  cbas.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  cbas.blendEnable = VK_FALSE;

  VkPipelineColorBlendStateCreateInfo cbs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  cbs.attachmentCount = 1;
  cbs.pAttachments = &cbas;

  // 11) Dynamic state
  VkDynamicState dynStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dsi{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dsi.dynamicStateCount = 2;
  dsi.pDynamicStates = dynStates;

  // 12) Create pipeline
  VkGraphicsPipelineCreateInfo gpci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  gpci.stageCount = 2;
  gpci.pStages = stages;
  gpci.pVertexInputState = &vis;
  gpci.pInputAssemblyState = &ias;
  gpci.pViewportState = &vsi;
  gpci.pRasterizationState = &rsi;
  gpci.pMultisampleState = &msi;
  gpci.pDepthStencilState = &dss;
  gpci.pColorBlendState = &cbs;
  gpci.pDynamicState = &dsi;
  gpci.layout = modelPL_;
  gpci.renderPass = rp_->handle();
  gpci.subpass = 0;

  if (vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &gpci, nullptr, &modelPipeline_) != VK_SUCCESS)
    throw std::runtime_error("model pipeline failed");

  vkDestroyShaderModule(device_, vert, nullptr);
  vkDestroyShaderModule(device_, frag, nullptr);

  // 13) Descriptor pool
  VkDescriptorPoolSize poolSizes[] = {
    {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 256},
    {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 256}
  };
  VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpci.maxSets = 256;
  dpci.poolSizeCount = 2;
  dpci.pPoolSizes = poolSizes;
  if (vkCreateDescriptorPool(device_, &dpci, nullptr, &modelPool_) != VK_SUCCESS)
    throw std::runtime_error("model descriptor pool failed");

  // 14) Create UBO buffers
  constexpr size_t sceneUBOSize = sizeof(float) * 16 * 2 + sizeof(float); // mat4 proj + mat4 view + float time = 36 floats
  constexpr size_t objectUBOSize = sizeof(float) * 16; // mat4 model = 16 floats
  
  for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
    // Scene UBO
    auto sceneBuf = BufferUtil::create(allocator_, sceneUBOSize, 
      VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VMA_MEMORY_USAGE_AUTO,
      VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);
    frameUBOs_[i].sceneBuffer = sceneBuf.buffer;
    frameUBOs_[i].sceneAlloc = sceneBuf.allocation;
    frameUBOs_[i].sceneMapped = BufferUtil::map(allocator_, sceneBuf);

    // Object UBO
    auto objBuf = BufferUtil::create(allocator_, objectUBOSize,
      VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VMA_MEMORY_USAGE_AUTO,
      VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);
    frameUBOs_[i].objectBuffer = objBuf.buffer;
    frameUBOs_[i].objectAlloc = objBuf.allocation;
    frameUBOs_[i].objectMapped = BufferUtil::map(allocator_, objBuf);
  }
}

void VulkanContext::destroyModelPipeline() {
  // Destroy UBO buffers
  for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
    if (frameUBOs_[i].sceneBuffer) {
      AllocatedBuffer tmpScene{frameUBOs_[i].sceneBuffer, frameUBOs_[i].sceneAlloc, 0};
      BufferUtil::unmap(allocator_, tmpScene);
      BufferUtil::destroy(allocator_, tmpScene);
      frameUBOs_[i].sceneBuffer = VK_NULL_HANDLE;
    }
    if (frameUBOs_[i].objectBuffer) {
      AllocatedBuffer tmpObject{frameUBOs_[i].objectBuffer, frameUBOs_[i].objectAlloc, 0};
      BufferUtil::unmap(allocator_, tmpObject);
      BufferUtil::destroy(allocator_, tmpObject);
      frameUBOs_[i].objectBuffer = VK_NULL_HANDLE;
    }
  }

  if (modelPool_) { vkDestroyDescriptorPool(device_, modelPool_, nullptr); modelPool_ = VK_NULL_HANDLE; }
  if (modelPipeline_) { vkDestroyPipeline(device_, modelPipeline_, nullptr); modelPipeline_ = VK_NULL_HANDLE; }
  if (modelPL_) { vkDestroyPipelineLayout(device_, modelPL_, nullptr); modelPL_ = VK_NULL_HANDLE; }
  if (modelObjectDSL_) { vkDestroyDescriptorSetLayout(device_, modelObjectDSL_, nullptr); modelObjectDSL_ = VK_NULL_HANDLE; }
  if (modelSceneDSL_) { vkDestroyDescriptorSetLayout(device_, modelSceneDSL_, nullptr); modelSceneDSL_ = VK_NULL_HANDLE; }
  if (modelMaterialDSL_) { vkDestroyDescriptorSetLayout(device_, modelMaterialDSL_, nullptr); modelMaterialDSL_ = VK_NULL_HANDLE; }
}

// Getters
VkPipeline VulkanContext::modelPipeline() const { return modelPipeline_; }
VkPipelineLayout VulkanContext::modelPipelineLayout() const { return modelPL_; }
VkDescriptorSetLayout VulkanContext::modelMaterialDSL() const { return modelMaterialDSL_; }
VkDescriptorSetLayout VulkanContext::modelSceneDSL() const { return modelSceneDSL_; }
VkDescriptorSetLayout VulkanContext::modelObjectDSL() const { return modelObjectDSL_; }
VkDescriptorPool VulkanContext::modelPool() const { return modelPool_; }
VkImageView VulkanContext::depthImageView() const { return depthImageView_; }
VkBuffer VulkanContext::sceneUBO() const { return frameUBOs_[currentFrameIndex_].sceneBuffer; }
VkBuffer VulkanContext::objectUBO() const { return frameUBOs_[currentFrameIndex_].objectBuffer; }
void* VulkanContext::mapSceneUBO() { return frameUBOs_[currentFrameIndex_].sceneMapped; }
void* VulkanContext::mapObjectUBO() { return frameUBOs_[currentFrameIndex_].objectMapped; }
void VulkanContext::unmapUBOs() {
  // UBOs are persistently mapped, no need to unmap
}
