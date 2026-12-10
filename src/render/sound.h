// render/sound — короткие звуковые эффекты поверх музыки.
//
// Музыка играет в своём потоке (render/audio). Эффекты — отдельные push-потоки
// SDL: каждый канал это независимый SDL_AudioStream на устройстве вывода,
// SDL сам смешивает их с музыкой. Звук занимает свободный канал; если все
// заняты — перехватывает первый.
//
// Зависимости: SDL3, core/sounds.h.
// Потокобезопасность: вызовы из потока игры, обратные вызовы SDL не трогают.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <vector>

#include "core/sounds.h"

namespace br {

// Проигрыватель эффектов.
class SoundPlayer {
public:
    SoundPlayer() = default;
    ~SoundPlayer();

    SoundPlayer(const SoundPlayer&) = delete;
    SoundPlayer& operator=(const SoundPlayer&) = delete;

    // Открывает каналы (push-потоки на устройстве вывода).
    // Выход: true, если хотя бы один канал открылся.
    bool init(int channels = 8);

    // Декодирует все WAV в память (клипы по id эффекта).
    // Вход: data — из sounds.json. Выход: true, если загружен хоть один.
    bool load(const SoundData& data);

    // Играет эффект по id. Нет канала/клипа — молча ничего.
    void play(int effectId);

    // Громкость 0..100.
    void setVolume(int percent);

    // Закрывает потоки.
    void shutdown();

    bool ready() const { return !channels_.empty(); }

private:
    struct Clip {
        std::vector<std::uint8_t> data;   // S16, стерео, 44100
    };
    struct Channel {
        SDL_AudioStream* stream = nullptr;
    };

    SDL_AudioDeviceID device_ = 0;
    std::vector<Clip> clips_;       // по индексу id эффекта
    std::vector<Channel> channels_;
    int volume_ = 100;
};

}  // namespace br
