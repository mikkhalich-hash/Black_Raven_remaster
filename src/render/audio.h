// render/audio — проигрывание музыки через SDL3.
//
// Поддерживается WAV: SDL3 декодирует его сам. OGG в ассетах лежит, но для
// него нужен внешний декодер (SDL_mixer или stb_vorbis) — отдельная задача.
//
// Музыка играет по кругу: буфер целиком загружается в память, обратный
// вызов звуковой карты читает его и заворачивается на начало.
//
// Устройство открывается через SDL_OpenAudioDeviceStream: он сам создаёт
// поток и связывает его с устройством вывода. Обратный вызов отдаёт данные
// в формате, который мы запросили (S16, стерео, 44100); SDL при
// необходимости конвертирует их в формат карты.
//
// Зависимости: SDL3, <mutex>, <vector>.
// Потокобезопасность: обратный вызов звука выполняется в отдельном потоке,
// поэтому позиция и громкость защищены мьютексом.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace br {

// Описание трека для автовыбора и UI-плеера.
struct MusicTrackInfo {
    std::string title;
    std::string path;
    int id = -1;
};

// Подбирает индекс трека по значению fsMUS из метаданных уровня.
int resolveAutoTrackIndex(const std::vector<MusicTrackInfo>& catalog,
                          int fsMus);

// Проигрыватель музыки.
class MusicPlayer {
public:
    MusicPlayer() = default;
    ~MusicPlayer();

    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;

    // Открывает звуковое устройство и поток вывода.
    //
    // Логика: SDL_OpenAudioDeviceStream создаёт поток с обратным вызовом и
    // связывает его с устройством по умолчанию; поток стартует на паузе и
    // включается при первом playWav.
    //
    // Вход: нет.
    // Выход: true, если звук есть; false — устройства нет, программа
    //   продолжает работать молча.
    bool init();

    // Загружает WAV и начинает играть по кругу.
    //
    // Логика:
    //   1. Файл декодируется штатным SDL_LoadWAV.
    //   2. Буфер переводится в формат потока (S16, стерео, 44100).
    //   3. Позиция сбрасывается, воспроизведение включается.
    //
    // Вход: path — путь к .wav; loop — зацикливать ли трек.
    // Выход: true при успехе; false — файл не прочитан или устройство не
    //   открылось.
    bool playWav(const std::string& path, bool loop = true);

    // Останавливает воспроизведение и освобождает буфер.
    void stop();

    // Громкость 0..100.
    void setVolume(int percent);

    // Зацикливать ли текущий трек.
    void setLoop(bool loop);

    // Возвращает true один раз, когда незацикленный трек доиграл до конца.
    bool pollFinished();

    // Идёт ли воспроизведение.
    bool playing() const;

    // Название текущего трека (имя файла без пути).
    std::string currentTrack() const;

    // Закрывает поток и устройство.
    void shutdown();

    // Сколько байт уже отдано в устройство (для проверки, что звук идёт).
    std::uint64_t pushedBytes() const;

    // Открылось ли звуковое устройство.
    bool ready() const { return stream_ != nullptr; }

private:
    // Обратный вызов звука: копирует буфер по кругу.
    static void callback(void* userdata, SDL_AudioStream* stream, int additional,
                         int total);

    SDL_AudioStream* stream_ = nullptr;
    int deviceFreq_ = 44100;

    mutable std::mutex lock_;
    std::vector<std::uint8_t> pcm_;   // буфер в формате потока
    std::size_t pos_ = 0;             // текущая позиция чтения
    // Буфер обратного вызова: переиспользуется, чтобы не выделять память в
    // потоке реального времени. Доступ — только под lock_.
    std::vector<std::uint8_t> out_;
    bool playing_ = false;
    bool loop_ = true;
    bool finished_ = false;
    int volume_ = 70;
    std::uint64_t pushed_ = 0;   // отдано байт в устройство
    std::string track_;
};

}  // namespace br
