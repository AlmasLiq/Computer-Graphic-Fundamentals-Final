#pragma once
#include "game/Bird.hpp"
#include "game/PipeManager.hpp"
#include "game/Config.hpp"

inline bool aabbOverlap(float ax, float ay, float aw, float ah,
                        float bx, float by, float bw, float bh) {
    return (ax < bx + bw) && (ax + aw > bx) &&
           (ay < by + bh) && (ay + ah > by);
}

// Птичка касается земли?
inline bool birdHitsGround(const Bird& b, const Config& cfg) {
    const float size = cfg.birdRadius * 2.f;
    const float birdBottom = b.y - size * 0.5f;
    return (birdBottom <= cfg.groundY);
}

// Птичка касается труб?
inline bool birdHitsPipes(const Bird& b, const Config& cfg, const PipeManager& pm) {
    const float bw = cfg.birdRadius * 2.f;
    const float bh = cfg.birdRadius * 2.f;
    const float bx = b.x - bw * 0.5f;
    const float by = b.y - bh * 0.5f;

    for (const auto& p : pm.pipes) {
        const float halfGap = p.gapSize * 0.5f;
        const float topPipeY    = p.gapCenterY + halfGap; // нижняя грань верхней трубы
        const float bottomPipeH = p.gapCenterY - halfGap; // высота нижней трубы

        // Верхняя труба (используем pipeCollisionWidth для более справедливой коллизии)
        if (aabbOverlap(bx, by, bw, bh, p.x, topPipeY, cfg.pipeCollisionWidth, cfg.worldHeight - topPipeY))
            return true;

        // Нижняя труба (используем pipeCollisionWidth для более справедливой коллизии)
        if (aabbOverlap(bx, by, bw, bh, p.x, 0.f, cfg.pipeCollisionWidth, bottomPipeH))
            return true;
    }
    return false;
}

// Обновить счёт: добавляется, когда центр птицы прошёл центр трубы
inline void updateScore(const Bird& b, const Config& cfg, PipeManager& pm, Score& score) {
    for (auto& p : pm.pipes) {
        if (!p.scored && (b.x > p.x + cfg.pipeCollisionWidth * 0.5f)) {
            p.scored = true;
            score.onPass();
        }
    }
}
