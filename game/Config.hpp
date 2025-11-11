#pragma once

struct Config {
    // Мир
    float worldWidth  = 800.0f;
    float worldHeight = 600.0f;

    // Птичка
    float birdX        = 200.0f;
    float birdYStart   = 300.0f;
    float gravity      = -1800.0f;  // px/s^2
    float flapImpulse  = 510.0f;    // px/s (было 600.0f, уменьшено на 15%)
    float maxFallSpeed = -1200.0f;  // px/s
    float birdRadius   = 18.0f;     // коллизия как квадрат 36×36

    // Трубы
    float pipeSpeed         = -220.0f; // px/s (влево)
    float spawnInterval     = 1.25f;   // сек между парами
    float gapMin            = 150.0f;
    float gapMax            = 200.0f;
    float gapCenterMin      = 160.0f;
    float gapCenterMax      = 440.0f;
    float pipeWidth         = 110.0f;  // визуальная ширина трубы (для отрисовки)
    float pipeCollisionWidth = 110.0f; // ширина коллизии трубы (может быть меньше визуальной)
    float pipeSpawnX        = 900.0f;  // правее экрана
    float despawnX          = -200.0f; // левее экрана
    float groundY           = 80.0f;   // высота "земли"
};
