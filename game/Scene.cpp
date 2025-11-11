#include "game/Scene.hpp"
#include "game/Collisions.hpp"
#include "renderer/VulkanContext.hpp"
#include "renderer/Texture.hpp"
#include "renderer/SpriteBatch.hpp"
#include "renderer/ModelLoader.hpp"
#include <iostream> // временно — для логов
#include <filesystem>
#include <cstring>
#include <cmath>

// Простые функции для матриц 4x4 (column-major, как в GLSL)
static void mat4_identity(float* m) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void mat4_ortho(float* m, float left, float right, float bottom, float top, float near, float far) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = 2.0f / (right - left);
    m[5] = 2.0f / (top - bottom);
    m[10] = -2.0f / (far - near);
    m[12] = -(right + left) / (right - left);
    m[13] = -(top + bottom) / (top - bottom);
    m[14] = -(far + near) / (far - near);
    m[15] = 1.0f;
}

static void mat4_translate(float* m, float x, float y, float z) {
    mat4_identity(m);
    m[12] = x;
    m[13] = y;
    m[14] = z;
}

static void mat4_rotate_z(float* m, float angle) {
    mat4_identity(m);
    float c = std::cos(angle);
    float s = std::sin(angle);
    m[0] = c; m[1] = s;
    m[4] = -s; m[5] = c;
}

static void mat4_scale(float* m, float sx, float sy, float sz) {
    mat4_identity(m);
    m[0] = sx;
    m[5] = sy;
    m[10] = sz;
}

void Scene::init(VulkanContext& vk) {
    reset();

    // Загрузка текстур
    VulkanHandles h{ vk.device(), vk.physical(), vk.graphicsQueue(), vk.graphicsQueueFamily(), vk.uploadCommandPool(), vk.allocator(), vk.spritePool(), vk.spriteDSLayout() };

    texBg_     = TextureLoader::loadRGBA8(h, "assets/textures/bg.png",     true, true);
    texGround_ = TextureLoader::loadRGBA8(h, "assets/textures/ground.png", true, true);
    texPipe_   = TextureLoader::loadRGBA8(h, "assets/textures/pipe.png",   true, true);
    texBird_   = TextureLoader::loadRGBA8(h, "assets/textures/bird.png",   true, true);

    batch_.init(vk);

    // Загрузка 3D модели птицы
    try {
        birdModel_ = ModelLoader::loadGLB(vk, "assets/models/bird.glb");
        std::cout << "[Scene] 3D bird model loaded\n";
        
        // Создаём дескрипторные сетки для scene и object UBO
        VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dsai.descriptorPool = vk.modelPool();
        dsai.descriptorSetCount = 1;
        
        // Scene set (set1)
        VkDescriptorSetLayout sceneDSL = vk.modelSceneDSL();
        dsai.pSetLayouts = &sceneDSL;
        if (vkAllocateDescriptorSets(vk.device(), &dsai, &sceneSet_) != VK_SUCCESS)
            throw std::runtime_error("failed to allocate scene descriptor set");
        
        VkDescriptorBufferInfo sceneBufInfo{};
        sceneBufInfo.buffer = vk.sceneUBO();
        sceneBufInfo.offset = 0;
        sceneBufInfo.range = sizeof(float) * 36; // mat4 proj + mat4 view + float time
        
        VkWriteDescriptorSet sceneWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        sceneWrite.dstSet = sceneSet_;
        sceneWrite.dstBinding = 0;
        sceneWrite.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        sceneWrite.descriptorCount = 1;
        sceneWrite.pBufferInfo = &sceneBufInfo;
        
        // Object set (set2)
        VkDescriptorSetLayout objectDSL = vk.modelObjectDSL();
        dsai.pSetLayouts = &objectDSL;
        if (vkAllocateDescriptorSets(vk.device(), &dsai, &objectSet_) != VK_SUCCESS)
            throw std::runtime_error("failed to allocate object descriptor set");
        
        VkDescriptorBufferInfo objectBufInfo{};
        objectBufInfo.buffer = vk.objectUBO();
        objectBufInfo.offset = 0;
        objectBufInfo.range = sizeof(float) * 16; // mat4 model
        
        VkWriteDescriptorSet objectWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        objectWrite.dstSet = objectSet_;
        objectWrite.dstBinding = 0;
        objectWrite.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        objectWrite.descriptorCount = 1;
        objectWrite.pBufferInfo = &objectBufInfo;
        
        // Обновляем оба дескрипторных сетка
        VkWriteDescriptorSet writes[] = {sceneWrite, objectWrite};
        vkUpdateDescriptorSets(vk.device(), 2, writes, 0, nullptr);
        
    } catch (const std::exception& e) {
        std::cout << "[Scene] Failed to load 3D bird model: " << e.what() << "\n";
    }

    std::cout << "[Scene] init complete\n";
}

void Scene::reset() {
    state_ = GameState::Menu;
    pipes_.reset();
    score_.reset();
    bird_.reset(cfg_);
}

void Scene::onFlap() {
    if (state_ == GameState::Menu) {
        state_ = GameState::Running;
        bird_.flap(cfg_);
        return;
    }
    if (state_ == GameState::Running) {
        bird_.flap(cfg_);
    } else if (state_ == GameState::GameOver) {
        reset();
    }
}

void Scene::update(float dt) {
    // фиксированный шаг физики
    accumulator_ += dt;
    int maxSteps = 8; // safety на случай больших dt
    while (accumulator_ >= fixedDt_ && maxSteps-- > 0) {
        if (state_ == GameState::Running) {
            bird_.simulate(cfg_, fixedDt_);
            pipes_.update(cfg_, fixedDt_);

            if (birdHitsGround(bird_, cfg_) || birdHitsPipes(bird_, cfg_, pipes_)) {
                state_ = GameState::GameOver;
                std::cout << "[Scene] GameOver. Score=" << score_.current << " Best=" << score_.best << "\n";
            }
            updateScore(bird_, cfg_, pipes_, score_);
        } else {
            // Menu / GameOver — можно сделать лёгкий idle-аним птицы позже
        }
        accumulator_ -= fixedDt_;
    }
}

void Scene::draw(VulkanContext& vk) {
    const float W = cfg_.worldWidth;
    const float H = cfg_.worldHeight;

    // viewport/scissor (динамические, как раньше)
    VkViewport vp{};
    vp.x = 0.0f;
    // КЛЮЧ: высота отрицательная, y = высота экрана
    vp.y = (float)vk.currentExtent().height;
    vp.width  = (float)vk.currentExtent().width;
    vp.height = -(float)vk.currentExtent().height;
    vp.minDepth = 0.f; 
    vp.maxDepth = 1.f;
    vkCmdSetViewport(vk.cmd(), 0, 1, &vp);

    // scissor без изменений
    VkRect2D sc{{0,0}, vk.currentExtent()};
    vkCmdSetScissor(vk.cmd(), 0, 1, &sc);

    batch_.begin(W, H);

    // 1) Фон на весь мир
    batch_.draw(texBg_.set, 0, 0, W, H);

    // 2) Трубы
    for (auto& p : pipes_.pipes) {
        float halfGap = p.gapSize * 0.5f;
        float topY    = p.gapCenterY + halfGap;
        float bottomH = p.gapCenterY - halfGap;

        // нижняя труба: (x, 0) .. (x+pipeWidth, bottomH)
        batch_.draw(texPipe_.set, p.x, 0.0f, cfg_.pipeWidth, bottomH, 0.f, 0.f, 1.f, 1.f);
        // верхняя труба: (x, topY) .. (x+pipeWidth, H) - перевёрнута по вертикали
        batch_.draw(texPipe_.set, p.x, topY, cfg_.pipeWidth, H - topY, 0.f, 1.f, 1.f, 0.f);
    }

    // 3) Птица (центрирована) - 2D спрайт
    float s = cfg_.birdRadius * 2.f;
    batch_.draw(texBird_.set, bird_.x - s*0.5f, bird_.y - s*0.5f, s, s);

    // 4) Земля (полоса снизу) - убрано
    // batch_.draw(texGround_.set, 0, 0, W, cfg_.groundY);

    batch_.end(vk);
    batch_.render(vk);

    // 5) 3D модель птицы
    if (!birdModel_.meshes.empty()) {
        auto cb = vk.cmd();
        
        // Обновляем Scene UBO (proj, view, time)
        float sceneUBO[36]; // mat4 proj + mat4 view + float time
        float proj[16], view[16];
        
        // Ортографическая проекция: X вправо, Y вверх, Z к нам
        mat4_ortho(proj, 0.0f, W, 0.0f, H, -100.0f, 100.0f);
        mat4_identity(view); // камера на (0,0,0)
        
        std::memcpy(sceneUBO, proj, 16 * sizeof(float));
        std::memcpy(sceneUBO + 16, view, 16 * sizeof(float));
        sceneUBO[32] = 0.0f; // time (можно добавить позже)
        
        void* sceneData = vk.mapSceneUBO();
        std::memcpy(sceneData, sceneUBO, sizeof(sceneUBO));
        
        // Обновляем Object UBO (model matrix)
        float model[16];
        float translate[16], rotate[16], scaleMat[16], temp[16];
        
        // T * R * S
        mat4_translate(translate, bird_.x, bird_.y, 0.0f);
        
        // Наклон по Z в зависимости от скорости по Y (визуальный крен)
        float tiltAngle = std::atan2(bird_.vy, 100.0f) * 0.3f; // ограничиваем наклон
        mat4_rotate_z(rotate, tiltAngle);
        
        // Масштаб под размер спрайта (примерно)
        float scale = s * 0.5f; // подбираем масштаб
        mat4_scale(scaleMat, scale, scale, scale);
        
        // Умножаем: model = translate * rotate * scale
        // Простое умножение матриц (column-major)
        std::memcpy(temp, rotate, 16 * sizeof(float));
        // temp = rotate * scale
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                temp[i * 4 + j] = rotate[i * 4 + 0] * scaleMat[0 * 4 + j] +
                                 rotate[i * 4 + 1] * scaleMat[1 * 4 + j] +
                                 rotate[i * 4 + 2] * scaleMat[2 * 4 + j] +
                                 rotate[i * 4 + 3] * scaleMat[3 * 4 + j];
            }
        }
        // model = translate * temp
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                model[i * 4 + j] = translate[i * 4 + 0] * temp[0 * 4 + j] +
                                   translate[i * 4 + 1] * temp[1 * 4 + j] +
                                   translate[i * 4 + 2] * temp[2 * 4 + j] +
                                   translate[i * 4 + 3] * temp[3 * 4 + j];
            }
        }
        
        void* objectData = vk.mapObjectUBO();
        std::memcpy(objectData, model, 16 * sizeof(float));
        
        // Привязываем пайплайн
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.modelPipeline());
        
        // Отрисовка мешей
        for (const auto& mesh : birdModel_.meshes) {
            if (mesh.indexCount == 0) continue;
            if (mesh.materialSet == VK_NULL_HANDLE || sceneSet_ == VK_NULL_HANDLE || objectSet_ == VK_NULL_HANDLE) continue;
            
            // Привязываем vertex и index буферы
            VkDeviceSize offsets = 0;
            vkCmdBindVertexBuffers(cb, 0, 1, &mesh.vbo, &offsets);
            vkCmdBindIndexBuffer(cb, mesh.ibo, 0, VK_INDEX_TYPE_UINT32);
            
            // Привязываем дескрипторные сетки (material, scene, object)
            VkDescriptorSet sets[] = {mesh.materialSet, sceneSet_, objectSet_};
            vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.modelPipelineLayout(),
                                    0, 3, sets, 0, nullptr);
            
            // Отрисовка
            vkCmdDrawIndexed(cb, mesh.indexCount, 1, 0, 0, 0);
        }
    }
}

void Scene::shutdown(VulkanContext& vk) {
    // Важно: сначала уничтожаем GPU-ресурсы сцены...
    VulkanHandles h{};
    h.device = vk.device();
    h.phys = vk.physical();
    h.graphicsQueue = vk.graphicsQueue();
    h.graphicsQueueFamily = vk.graphicsQueueFamily();
    h.commandPool = vk.uploadCommandPool();
    h.allocator = vk.allocator();
    h.descriptorPool = vk.spritePool();
    h.descriptorSetLayout = vk.spriteDSLayout();

    if (texBg_.image)     TextureLoader::destroy(h, texBg_);
    if (texGround_.image) TextureLoader::destroy(h, texGround_);
    if (texPipe_.image)   TextureLoader::destroy(h, texPipe_);
    if (texBird_.image)   TextureLoader::destroy(h, texBird_);

    // Уничтожаем 3D модель
    if (!birdModel_.meshes.empty()) {
        ModelLoader::destroy(vk, birdModel_);
    }

    batch_.shutdown(vk);

    // ...потом VulkanContext сможет уничтожить allocator без ассёрта
}
