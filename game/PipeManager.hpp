#pragma once
#include <vector>
#include <random>
#include "game/Config.hpp"

struct PipePair {
    float x = 0.f;            // левая координата пары труб
    float gapCenterY = 0.f;   // центр зазора
    float gapSize = 180.f;    // размер зазора
    bool  scored = false;     // очко уже засчитали?
};

class PipeManager {
public:
    void reset() {
        pipes.clear();
        timeSinceSpawn = 0.f;
        rng.seed(42); // фиксированный seed для воспроизводимости
    }

    void update(const Config& cfg, float dt) {
        timeSinceSpawn += dt;
        if (timeSinceSpawn >= cfg.spawnInterval) {
            spawn(cfg);
            timeSinceSpawn = 0.f;
        }
        for (auto& p : pipes) {
            p.x += cfg.pipeSpeed * dt;
        }
        // удалить ушедшие
        while (!pipes.empty() && pipes.front().x < cfg.despawnX) {
            pipes.erase(pipes.begin());
        }
    }

    void spawn(const Config& cfg) {
        std::uniform_real_distribution<float> dGap(cfg.gapMin, cfg.gapMax);
        std::uniform_real_distribution<float> dCenter(cfg.gapCenterMin, cfg.gapCenterMax);

        PipePair pp;
        pp.x = cfg.pipeSpawnX;
        pp.gapSize = dGap(rng);
        pp.gapCenterY = dCenter(rng);
        pp.scored = false;
        pipes.push_back(pp);
    }

    std::vector<PipePair> pipes;

private:
    float timeSinceSpawn = 0.f;
    std::mt19937 rng{42};
};
