#define MINIAUDIO_IMPLEMENTATION
#include "audio/Audio.hpp"
#include "third_party/miniaudio/miniaudio.h"

namespace {
    ma_engine g_engine{};
    bool g_ready = false;
}

namespace audio {

bool init() {
    if (g_ready) return true;
    if (ma_engine_init(nullptr, &g_engine) != MA_SUCCESS) return false;
    g_ready = true;
    return true;
}

void shutdown() {
    if (!g_ready) return;
    ma_engine_uninit(&g_engine);
    g_ready = false;
}

bool play(const char* path, float volume) {
    if (!g_ready) return false;
    ma_engine_play_sound_ex(&g_engine, path, nullptr, volume, 0.0f, nullptr);
    return true;
}

// ------- Cached clips --------
struct ClipImpl { ma_sound snd; bool ok=false; };
struct Clip { void* p; };

Clip load(const char* path) {
    Clip c{nullptr};
    if (!g_ready) return c;
    auto* impl = new ClipImpl{};
    if (ma_sound_init_from_file(&g_engine, path, 0, nullptr, nullptr, &impl->snd) == MA_SUCCESS) {
        impl->ok = true;
        ma_sound_set_volume(&impl->snd, 1.0f);
        c.p = impl;
    } else {
        delete impl;
    }
    return c;
}

void free(Clip& c) {
    if (!c.p) return;
    auto* impl = (ClipImpl*)c.p;
    if (impl->ok) ma_sound_uninit(&impl->snd);
    delete impl;
    c.p = nullptr;
}

void play(const Clip& c, float volume) {
    if (!c.p || !g_ready) return;
    auto* impl = (ClipImpl*)c.p;
    if (!impl->ok) return;
    ma_sound_set_volume(&impl->snd, volume);
    ma_sound_start(&impl->snd); // сразу воспроизведение
}

} // namespace audio
