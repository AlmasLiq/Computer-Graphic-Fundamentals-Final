#pragma once
#include "game/Config.hpp"

struct Bird {
    float x = 0.f;
    float y = 0.f;
    float vy = 0.f;
    bool  alive = true;

    void reset(const Config& cfg) {
        x = cfg.birdX;
        y = cfg.birdYStart;
        vy = 0.f;
        alive = true;
    }

    void flap(const Config& cfg) {
        vy = cfg.flapImpulse;
    }

    // фиксированный шаг физики
    void simulate(const Config& cfg, float dt) {
        vy += cfg.gravity * dt;
        if (vy < cfg.maxFallSpeed) vy = cfg.maxFallSpeed;
        y  += vy * dt;
    }
};
