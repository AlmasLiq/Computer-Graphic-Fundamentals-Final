#pragma once
#include <string>

namespace audio {

bool init();        // инициализирует движок
void shutdown();    // завершает движок и освобождает ресурсы

// Быстрый способ проигрывать короткие WAV/OGG
bool play(const char* path, float volume = 1.0f);

// Для заранее загруженных клипов:
struct Clip { void* p = nullptr; }; // ма-ресурс спрячем в .cpp
Clip  load(const char* path);
void  free(Clip& c);
void  play(const Clip& c, float volume = 1.0f);

} // namespace audio
