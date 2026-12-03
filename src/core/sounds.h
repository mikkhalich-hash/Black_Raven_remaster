// core/sounds — звуковые эффекты боя (sounds.json).
//
// В файле: список эффектов (id, имя, wav, когда играет) и таблица
// «тип юнита -> эффект попадания». Игра берёт wav по id и проигрывает его
// при ударе/выстреле (см. render/sound.h).
//
// Зависимости: core/json.h.
// Потокобезопасность: только чтение после загрузки.
#pragma once

#include <string>
#include <vector>

namespace br {

// Один звуковой эффект.
struct SoundEffect {
    int id = -1;
    std::string name;
    std::string wav;       // путь к .wav
    std::string trigger;   // описание, когда играет
};

// Все звуки.
struct SoundData {
    std::vector<SoundEffect> effects;
    std::vector<int> impactByUnit;   // тип юнита -> id эффекта (-1 нет)

    // Эффект по id. Выход: указатель или nullptr.
    const SoundEffect* byId(int id) const;
};

// Читает sounds.json.
//
// Вход: path; out — куда записать.
// Выход: пустая строка при успехе; иначе текст ошибки.
std::string loadSounds(const std::string& path, SoundData& out);

}  // namespace br
