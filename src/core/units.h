// core/units — каталог типов юнитов и их спрайтов из units_sprites.json.
//
// Данные готовит port/tools/gen_units_json.py по конвертеру WHERO.CPP и
// таблицам WMAPPER2.CPP. В файле лежит всё, что нужно движку: какой лист,
// смещение блока, размеры спрайта, число кадров, направления, шаги, кадры
// удара и скорость анимации в тиках.
//
// Зависимости: core/json.h.
// Потокобезопасность: после загрузки — только чтение.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace br {

// Описание спрайтов одного типа юнита.
struct UnitSprite {
    int id = 0;              // номер типа: 0..26 оригинал, далее моды
    std::string name;        // название по-русски (из таблицы theropg)
    std::string role;        // роль: worker, warrior, archer, wizard, siege, ...
    std::string sheet;       // лист: hum, orc, creat1, creat2
    std::string png;         // свой PNG для нового типа (пусто — брать из .dat)

    int offset = 0;          // смещение блока типа в листе, байт
    int cols = 2;            // байтовых колонок в спрайте
    int rows = 16;           // строк в спрайте
    int width = 16;          // ширина в пикселях (cols * 8)
    int height = 16;         // высота в пикселях (rows)
    int frameBytes = 64;     // байт на кадр (cols * rows * 2)

    int frames = 0;          // всего кадров в блоке
    int directions = 8;      // направлений
    int steps = 2;           // шагов анимации на направление
    int attackFrames = 0;    // кадров удара (0 — удара нет)

    int stepTicks = 6;       // скорость шага анимации, тиков
    int attackTicks = 10;    // длительность кадра удара, тиков
    double animFps = 8.33;   // кадров анимации в секунду (справочно)

    // Скорость перемещения из таблиц оригинала (W~VAR.A80, HvTHs и HvTDs).
    // Значение 1..4; задержка между шагами = 16 / скорость тактов
    // (WLIC.A80, go_IX3). По горизонтали и вертикали берётся moveSpeed,
    // по диагонали — moveDiag.
    int moveSpeed = 2;        // 1..4

    // Вид юнита «с грузом»: куда превращается рабочий, несущий лес или
    // деньги. -1 — превращения нет (не рабочий).
    int carryWood = -1;
    int carryMoney = -1;
    int moveDiag = 2;         // 1..4
    int moveTicksPerPixel = 8; // тактов на пиксель пути

    // Конница и грюнвер: скорость зависит от уровня технологии HORSE.
    // Пары «горизонтальная, диагональная» для уровней 0..3
    // (WMISC_6.A80, HvThor).
    bool techSpeed = false;
    int techSpeedH[4] = {2, 3, 3, 4};
    int techSpeedD[4] = {2, 2, 3, 4};

    bool big = false;        // крупный спрайт (24×24)

    // Правая половина кадров может не храниться в листе, а получаться
    // зеркальным отражением левой (дневник автора, 21 Jun 97: демон,
    // стеногрыз, костолом — экономия 2,5К памяти).
    // mirrorFill — достраивать недостающие кадры отражением;
    // fullFrames — сколько кадров должно быть после достройки.
    bool mirrorFill = false;
    int fullFrames = 0;

    // Направление-источник для зеркального кадра: mirrorMap[d] — номер
    // направления, отражение которого даёт направление d. Порядок кадров
    // идёт по часовой стрелке, поэтому по умолчанию (8 - d) mod 8.
    int mirrorMap[8] = {0, 7, 6, 5, 4, 3, 2, 1};

    // Сколько всего кадров нужно движку.
    int totalFrames() const {
        return mirrorFill && fullFrames > frames ? fullFrames : frames;
    }
};

// Цвета стороны: тело (чернила) и фон клетки (бумага).
struct SidePalette {
    std::uint32_t ink = 0xCDCDCD;    // 0xRRGGBB
    std::uint32_t paper = 0x000000;
    std::uint32_t tint = 0xFFFFFF;   // множитель для цветных спрайтов (0xRRGGBB)
};

// Каталог типов юнитов.
struct UnitCatalog {
    int tickHz = 50;                  // частота тиков, Гц
    std::vector<UnitSprite> units;    // по индексу = id
    // Быстрый поиск id -> индекс в units (-1 — нет); строится при загрузке.
    std::vector<int> indexById;

    // Палитры сторон: 0 — люди, 1 — кунги, 2 — пленники.
    SidePalette palettes[4];

    // Палитра по владельцу из карты (0/1/2).
    const SidePalette& paletteOf(int owner) const {
        if (owner < 0 || owner > 3) owner = 0;
        return palettes[owner];
    }

    // Описание по номеру типа.
    //
    // Вход: id — 0..kMaxUnitTypeId (core/unit_limits.h).
    // Выход: указатель на описание или nullptr, если типа нет.
    const UnitSprite* byId(int id) const;
};

// Читает каталог из units_sprites.json.
//
// Логика:
//   1. Файл читается и разбирается как JSON.
//   2. Читаются поля верхнего уровня: version, tick_hz.
//   3. Массив units разбирается в вектор UnitSprite; проверяются
//      обязательные поля и согласованность размеров.
//
// Вход: path — путь к файлу.
// Выход: пустая строка при успехе; иначе текст ошибки с указанием типа
//        и поля, где нашлась проблема.
// Побочные эффекты: заполняет out.
std::string loadUnitCatalog(const std::string& path, UnitCatalog& out);

// Номер кадра для отрисовки.
//
// Логика: кадр = направление * steps + шаг; при ударе — direction + 16
// (формула из wlib2.asm). Если кадров удара нет, возвращается кадр движения.
//
// Вход:
//   u — описание типа; direction — 0..7; step — 0..steps-1;
//   attacking — идёт ли фаза удара.
// Выход: номер кадра в пределах u.frames.
int unitFrameIndex(const UnitSprite& u, int direction, int step, bool attacking);

}  // namespace br
