// core/fog — видимость карты: где юниты стороны видят, а где нет.
//
// В оригинале (WLIB3VI.A80, onsee) карта хранит признак «видимо» в старшем
// бите клетки: ONSEE ставит/снимает его вокруг юнита, а при отрисовке
// невидимое показывается затемнённым. Радиус берётся из таблицы sRANGE
// и равен sRANGE + 2 клетки.
//
// Здесь то же самое, но отдельным слоем: на каждом шаге видимость
// пересчитывается по живым юнитам стороны, а «уже видели» запоминается
// отдельно (для тумана войны в будущем).
//
// Область видимости — квадрат со стороной 2*radius+1 (как в оригинале,
// без проверки линии взгляда за стенами).
//
// Зависимости: core/sim.h, core/rules.h.
#pragma once

#include <cstdint>
#include <vector>

#include "core/sim.h"

namespace br {

// Делитель клетки для тумана: 2x2 подклетки (8x8 px) на один тайл (16x16 px).
constexpr int kFogSubDiv = 2;

// Состояние видимости карты.
struct FogState {
    int width = 0;                      // ширина карты в клетках
    int height = 0;                     // высота
    int subWidth = 0;                   // ширина сетки тумана (width * kFogSubDiv)
    int subHeight = 0;                  // высота сетки тумана (height * kFogSubDiv)
    std::vector<std::uint8_t> visible;  // 1 — видно прямо сейчас
    std::vector<std::uint8_t> seen;     // 1 — видели хотя бы раз
};

// Готовит слой под карту заданного размера. Всё изначально невидимо.
//
// Вход: fog; width, height — размеры карты в клетках.
void initFog(FogState& fog, int width, int height);

// Пересчитывает видимость по живым юнитам и зданиям стороны.
//
// Логика: на каждом вызове карта «сейчас видно» очищается, затем вокруг
// каждого живого юнита стороны отмечается квадрат радиусом vision из
// правил, а вокруг каждого целого здания стороны — квадрат радиусом
// vision здания. Отметки дублируются в «уже видели».
//
// Вход: fog; state — симуляция; rules; side — чья сторона.
void updateFog(FogState& fog, const SimState& state, const Rules& rules, int side);

// Видно ли клетку карты прямо сейчас (хотя бы одна из 4 подклеток).
//
// Вход: fog; x, y — клетка.
// Выход: true, если клетка в поле зрения своих юнитов; вне карты — false.
bool fogVisible(const FogState& fog, int x, int y);

// Видели ли клетку карты хотя бы раз (хотя бы одна из 4 подклеток).
//
// Вход: fog; x, y — клетка.
// Выход: true, если клетка уже открыта; вне карты — false.
bool fogSeen(const FogState& fog, int x, int y);

// Видимость и разведанность конкретной подклетки (sx: 0..subWidth-1, sy: 0..subHeight-1).
bool fogSubVisible(const FogState& fog, int sx, int sy);
bool fogSubSeen(const FogState& fog, int sx, int sy);

// Раскрывает область (дальнее/чёрное зрение): помечает «видно» и «видели».
//
// Вход: fog; cx, cy — центр; radius — радиус в клетках.
void fogReveal(FogState& fog, int cx, int cy, int radius);

}  // namespace br
