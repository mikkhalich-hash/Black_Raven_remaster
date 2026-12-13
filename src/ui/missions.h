// ui/missions — выбор миссии.
//
// Сканирует assets/data/missions/*.json, читает id и название, показывает
// список с прокруткой (видно 14 строк); карта берётся по соглашению
// data/maps/<id>.brmap.
//
// Оформление в стиле оригинала: чёрный фон, жёлтый заголовок, выбранная
// строка — жёлтая плашка. Управление мышью (наведение, клик, колесо) и
// клавиатурой (стрелки, пробел, Esc).
//
// Зависимости: SDL3, core/mission.h, render/font.h.
#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "core/assets.h"
#include "render/font.h"

namespace br {

// Найденная миссия.
struct MissionEntry {
    std::string id;
    std::string name;
    std::string mapPath;   // assets/data/maps/<id>.brmap
    std::string campaign;  // human/kung для JSON-уровня; пусто для legacy
    int number = 0;        // номер уровня кампании
};

// Сколько строк помещается на экране.
constexpr int kMissionVisibleRows = 14;

// Сканирует каталог миссий. Выход: список, отсортированный по кампании
// (human 1..16, kung 1..16), затем legacy-миссии по id.
std::vector<MissionEntry> listMissions(const AssetManifest* manifest = nullptr);

// Только играбельные JSON-уровни кампании (32), без legacy mission JSON.
std::vector<MissionEntry> listCampaignMissions(
    const AssetManifest* manifest = nullptr);

// Прямоугольники видимых строк (одна раскладка для отрисовки и мыши).
//
// Вход: count — всего миссий; scroll — первая видимая строка.
std::vector<SDL_FRect> missionRowRects(std::size_t count,
                                       std::size_t scroll = 0);

// Рисует экран выбора миссии (без цикла).
//
// Вход: ren; font; list; sel — выбранная строка; scroll — первая видимая.
void drawMissionSelect(SDL_Renderer* ren, br::FontAtlas& font,
                       const std::vector<MissionEntry>& list, int sel,
                       std::size_t scroll = 0);

// Экран выбора миссии.
//
// Вход: ren; font; list; current — текущая миссия (подсветка).
// Выход: индекс выбранной миссии; -1 — отмена.
int runMissionSelect(SDL_Renderer* ren, br::FontAtlas& font,
                     const std::vector<MissionEntry>& list, int current);

}  // namespace br
