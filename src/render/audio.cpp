// render/audio — проигрывание музыки: реализация.
//
// Подробное описание — в render/audio.h.
//
// Зависимости: SDL3.
// Потокобезопасность: доступ к буферу защищён мьютексом — обратный вызов
// звука выполняется в отдельном потоке.
#include "render/audio.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace br {

int resolveAutoTrackIndex(const std::vector<MusicTrackInfo>& catalog,
                          int fsMus) {
    const int n = int(catalog.size());
    if (n <= 0) return -1;
    for (int i = 0; i < n; ++i)
        if (catalog[std::size_t(i)].id == fsMus) return i;
    return ((fsMus % n) + n) % n;
}

MusicPlayer::~MusicPlayer() { shutdown(); }

void MusicPlayer::shutdown() {
    stop();
    if (stream_) {
        // Поток создан через SDL_OpenAudioDeviceStream, поэтому его
        // уничтожение закрывает и связанное устройство.
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
}

// Открывает устройство и поток вывода. Описание — в audio.h.
bool MusicPlayer::init() {
    if (stream_) return true;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        std::printf("звук: SDL_InitSubSystem: %s\n", SDL_GetError());
        return false;
    }

    // Формат, который мы отдаём в поток: S16, стерео, 44100. Если карта
    // работает иначе, SDL сконвертирует сам.
    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_S16;
    spec.channels = 2;
    spec.freq = 44100;

    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                        &MusicPlayer::callback, this);
    if (!stream_) {
        std::printf("звук: нет устройства вывода: %s\n", SDL_GetError());
        return false;
    }
    deviceFreq_ = spec.freq;
    return true;
}

// Обратный вызов: отдаёт данные из буфера по кругу.
//
// Логика: если играть нечего — тишина. Иначе копируем кусками, заворачиваясь
// на начало буфера; громкость применяется к каждому отсчёту.
void MusicPlayer::callback(void* userdata, SDL_AudioStream* stream, int additional,
                           int total) {
    (void)total;
    auto* self = static_cast<MusicPlayer*>(userdata);
    if (!self || additional <= 0) return;

    std::lock_guard<std::mutex> guard(self->lock_);

    std::vector<std::uint8_t> out(std::size_t(additional), 0);
    if (self->playing_ && !self->pcm_.empty()) {
        std::size_t written = 0;
        const std::size_t size = self->pcm_.size();
        while (written < out.size()) {
            const std::size_t chunk = std::min(out.size() - written, size - self->pos_);
            std::memcpy(out.data() + written, self->pcm_.data() + self->pos_, chunk);
            written += chunk;
            self->pos_ += chunk;
            if (self->pos_ >= size) {
                if (self->loop_) {
                    self->pos_ = 0;   // по кругу
                } else {
                    self->playing_ = false;
                    self->finished_ = true;
                    break;
                }
            }
        }

        // Громкость: 0..100 в коэффициент.
        if (self->volume_ != 100) {
            auto* samples = reinterpret_cast<Sint16*>(out.data());
            const std::size_t count = out.size() / sizeof(Sint16);
            const int v = std::clamp(self->volume_, 0, 100);
            for (std::size_t i = 0; i < count; ++i)
                samples[i] = Sint16(samples[i] * v / 100);
        }
    }
    self->pushed_ += std::uint64_t(out.size());
    SDL_PutAudioStreamData(stream, out.data(), int(out.size()));
}

bool MusicPlayer::playWav(const std::string& path, bool loop) {
    if (!init()) return false;

    SDL_AudioSpec spec{};
    Uint8* data = nullptr;
    Uint32 length = 0;
    if (!SDL_LoadWAV(path.c_str(), &spec, &data, &length)) {
        std::printf("звук: не прочитать %s: %s\n", path.c_str(), SDL_GetError());
        return false;
    }

    // Приводим к формату потока: S16, стерео, 44100.
    SDL_AudioSpec target{};
    target.format = SDL_AUDIO_S16;
    target.channels = 2;
    target.freq = deviceFreq_;

    std::vector<std::uint8_t> pcm;
    SDL_AudioStream* conv = SDL_CreateAudioStream(&spec, &target);
    if (conv) {
        SDL_PutAudioStreamData(conv, data, int(length));
        SDL_FlushAudioStream(conv);

        std::uint8_t buf[8192];
        int got;
        while ((got = SDL_GetAudioStreamData(conv, buf, int(sizeof buf))) > 0)
            pcm.insert(pcm.end(), buf, buf + got);
        SDL_DestroyAudioStream(conv);
    } else {
        // Конвертер не создался — играем как есть, если формат совпал.
        pcm.assign(data, data + length);
    }
    SDL_free(data);
    if (pcm.empty()) return false;

    {
        std::lock_guard<std::mutex> guard(lock_);
        pcm_ = std::move(pcm);
        pos_ = 0;
        playing_ = true;
        loop_ = loop;
        finished_ = false;
        const std::size_t slash = path.find_last_of("/\\");
        track_ = slash == std::string::npos ? path : path.substr(slash + 1);
    }

    // Поток создаётся на паузе: включаем воспроизведение.
    SDL_ResumeAudioStreamDevice(stream_);
    return true;
}

void MusicPlayer::stop() {
    {
        std::lock_guard<std::mutex> guard(lock_);
        playing_ = false;
        finished_ = false;
        pcm_.clear();
        pos_ = 0;
        track_.clear();
    }
    if (stream_) SDL_PauseAudioStreamDevice(stream_);
}

void MusicPlayer::setVolume(int percent) {
    std::lock_guard<std::mutex> guard(lock_);
    volume_ = std::clamp(percent, 0, 100);
}

void MusicPlayer::setLoop(bool loop) {
    std::lock_guard<std::mutex> guard(lock_);
    loop_ = loop;
}

bool MusicPlayer::pollFinished() {
    std::lock_guard<std::mutex> guard(lock_);
    const bool was = finished_;
    finished_ = false;
    return was;
}

bool MusicPlayer::playing() const {
    std::lock_guard<std::mutex> guard(lock_);
    return playing_;
}

std::uint64_t MusicPlayer::pushedBytes() const {
    std::lock_guard<std::mutex> guard(lock_);
    return pushed_;
}

std::string MusicPlayer::currentTrack() const {
    std::lock_guard<std::mutex> guard(lock_);
    return track_;
}

}  // namespace br
