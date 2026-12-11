// core/effects — спрайты эффектов и снарядов (effects.json).
//
// Данные готовит tools/export_effects.py по wmisc.dat: каждая запись — кусок
// листа (смещение, размер кадра, число кадров) и имя; отдельная таблица
// сопоставляет тип снаряда (attack_projectile из units.json) спрайту.
//
// Спрайты можно заменить цветным PNG: поле png у спрайта (или общий
// assets/sprites/effects/effects.png). Игра берёт PNG, если он есть.
//
// Зависимости: core/json.h.
// Потокобезопасность: только чтение после загрузки.
#pragma once

#include <string>
#include <vector>

#include "core/error.h"
#include "core/expected.h"

namespace br {

// Спрайт эффекта/снаряда.
struct EffectSprite {
    std::string id;        // "arrow", "fire", "cat_boom"
    std::string file;      // "wmisc.dat"
    std::string png;       // цветной PNG-атлас (пусто — из .dat)
    int offset = 0;        // смещение первого кадра в файле
    int width = 8;         // размер кадра
    int height = 16;
    int frames = 1;        // кадров
    int frameBytes = 32;   // байт на кадр

    // Спрайт выбирается по направлению полёта: 4 у стрел, 8 у камня.
    // Для остальных кадр анимируется по времени.
    bool directional = false;
    int directions = 1;    // 4 или 8
};

// Снаряд: тип из units.json -> спрайт.
struct EffectProjectile {
    int type = 0;
    std::string name;
    std::string sprite;    // id спрайта
};

// Все эффекты.
struct EffectsData {
    std::vector<EffectSprite> sprites;
    std::vector<EffectProjectile> projectiles;

    // Спрайт по id. Выход: указатель или nullptr.
    const EffectSprite* sprite(const std::string& id) const;
    // Номер спрайта в списке по id. Выход: индекс или -1.
    int spriteIndex(const std::string& id) const;
    // Снаряд по типу. Выход: указатель или nullptr.
    const EffectProjectile* projectile(int type) const;
};

// Читает effects.json, возвращая типизированный результат.
//
// Ошибки: NotFound/ParseError — см. loadJsonFile; InvalidData —
// не объект, sprites не массив, у спрайта нет id, некорректная
// геометрия, смещение вне диапазона, не найден файл спрайта, пустой
// список sprites, projectiles не массив, некорректный type, снаряд
// ссылается на неизвестный спрайт. field = id спрайта или ключ.
[[nodiscard]] tl::expected<EffectsData, LoadError> loadEffects(
    const std::string& path);

// Устаревшая обёртка. Удалить, когда grep покажет ноль вызовов старой формы.
std::string loadEffects(const std::string& path, EffectsData& out);

}  // namespace br
