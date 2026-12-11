// render/sound — короткие звуковые эффекты: реализация.
//
// Подробное описание — в render/sound.h.
#include "render/sound.h"

#include <cstdio>

namespace br {

namespace {

// Формат каналов: S16, стерео, 44100 (SDL сконвертирует под карту).
constexpr int kFreq = 44100;
constexpr int kChannels = 2;

}  // namespace

SoundPlayer::~SoundPlayer() { shutdown(); }

bool SoundPlayer::init(int channels) {
    shutdown();
    // Счётчик подсистемы в SDL инкрементальный: init зовётся и для меню, и
    // для каждой сессии, поэтому инициализируем звук только если он ещё не
    // поднят (см. render/audio.cpp).
    if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            std::printf("звук эффектов: SDL_InitSubSystem: %s\n",
                        SDL_GetError());
            return false;
        }
    }
    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_S16;
    spec.channels = kChannels;
    spec.freq = kFreq;
    device_ = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
    if (!device_) {
        std::printf("звук эффектов: нет устройства вывода: %s\n", SDL_GetError());
        return false;
    }
    for (int i = 0; i < channels; ++i) {
        SDL_AudioStream* s = SDL_CreateAudioStream(&spec, &spec);
        if (!s) break;
        if (!SDL_BindAudioStream(device_, s)) {
            SDL_DestroyAudioStream(s);
            break;
        }
        SDL_SetAudioStreamGain(s, float(volume_) / 100.0f);
        channels_.push_back(Channel{s});
    }
    if (channels_.empty()) {
        std::printf("звук эффектов: нет устройства вывода: %s\n", SDL_GetError());
        SDL_CloseAudioDevice(device_);
        device_ = 0;
        return false;
    }
    SDL_ResumeAudioDevice(device_);
    return true;
}

bool SoundPlayer::load(const SoundData& data) {
    clips_.clear();
    int maxId = -1;
    for (const SoundEffect& e : data.effects)
        if (e.id > maxId) maxId = e.id;
    if (maxId < 0) return false;
    clips_.resize(std::size_t(maxId) + 1);

    SDL_AudioSpec outSpec{};
    outSpec.format = SDL_AUDIO_S16;
    outSpec.channels = kChannels;
    outSpec.freq = kFreq;

    int loaded = 0;
    for (const SoundEffect& e : data.effects) {
        if (e.id < 0 || std::size_t(e.id) >= clips_.size()) continue;
        SDL_AudioSpec wavSpec{};
        Uint8* wav = nullptr;
        Uint32 wavLen = 0;
        if (!SDL_LoadWAV(e.wav.c_str(), &wavSpec, &wav, &wavLen)) {
            std::printf("звук эффектов: не прочитать %s\n", e.wav.c_str());
            continue;
        }
        SDL_AudioStream* conv = SDL_CreateAudioStream(&wavSpec, &outSpec);
        if (!conv) {
            SDL_free(wav);
            continue;
        }
        SDL_PutAudioStreamData(conv, wav, int(wavLen));
        SDL_FlushAudioStream(conv);
        // Читаем до конца потока и берём именно прочитанное: длина из
        // SDL_GetAudioStreamAvailable — это оценка, короткое чтение оставило
        // бы нулевой хвост, а неудачное чтение дало бы «успешно
        // загруженную» тишину.
        Clip clip;
        std::uint8_t buf[8192];
        int got = 0;
        while ((got = SDL_GetAudioStreamData(conv, buf, int(sizeof buf))) > 0)
            clip.data.insert(clip.data.end(), buf, buf + got);
        // Кадр S16 stereo — 4 байта: неполный кадр в конце не проигрываем.
        clip.data.resize(clip.data.size() & ~std::size_t(3));
        if (!clip.data.empty()) ++loaded;
        SDL_DestroyAudioStream(conv);
        SDL_free(wav);
        clips_[std::size_t(e.id)] = std::move(clip);
    }
    if (loaded > 0)
        std::printf("звук эффектов: клипов %d\n", loaded);
    return loaded > 0;
}

void SoundPlayer::play(int effectId) {
    if (channels_.empty()) return;
    if (effectId < 0 || std::size_t(effectId) >= clips_.size()) return;
    const Clip& clip = clips_[std::size_t(effectId)];
    if (clip.data.empty()) return;

    // Свободный канал — тот, где очередь пуста; иначе перехватываем первый.
    int ch = -1;
    for (std::size_t i = 0; i < channels_.size(); ++i) {
        if (SDL_GetAudioStreamQueued(channels_[i].stream) == 0) {
            ch = int(i);
            break;
        }
    }
    if (ch < 0) ch = 0;
    SDL_AudioStream* s = channels_[std::size_t(ch)].stream;
    SDL_ClearAudioStream(s);
    SDL_PutAudioStreamData(s, clip.data.data(), int(clip.data.size()));
    SDL_FlushAudioStream(s);
}

void SoundPlayer::setVolume(int percent) {
    volume_ = SDL_clamp(percent, 0, 100);
    for (Channel& c : channels_)
        if (c.stream) SDL_SetAudioStreamGain(c.stream, float(volume_) / 100.0f);
}

void SoundPlayer::shutdown() {
    for (Channel& c : channels_) {
        if (c.stream) {
            SDL_DestroyAudioStream(c.stream);
            c.stream = nullptr;
        }
    }
    if (device_) {
        SDL_CloseAudioDevice(device_);
        device_ = 0;
    }
    channels_.clear();
    clips_.clear();
}

}  // namespace br
