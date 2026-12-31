// ui/settings — настройки игры: реализация.
//
// Подробное описание — в ui/settings.h.
#include "ui/ui_config.h"
#include "ui/settings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/file_io.h"
#include "core/json.h"

namespace br {

namespace {

constexpr const char* kRows[16] = {
    "Громкость музыки", "Громкость эффектов", "Скорость игры",
    "Сложность", "Режим музыки", "Трек плеера", "Клавиши команд",
    "Камера и мышь", "Показывать значки режимов",
    "Показывать значки режимов у невыделенных юнитов",
    "Смещение юнитов",
    "Экран", "Разрешение окна", "Масштаб интерфейса",
    "Зум карты", "Туман войны"};
constexpr int kRowCount = 16;
constexpr float kRowW = 500.0f;
constexpr float kRowH = 20.0f;
constexpr float kRowGap = 1.0f;
constexpr float kBtn = 18.0f;
constexpr float kHeaderH = 14.0f;
constexpr float kDefaultsW = 170.0f;  // кнопка «По умолчанию»

constexpr int kResCount = 6;
constexpr int kResW[kResCount] = {800, 1024, 1280, 1366, 1600, 1920};
constexpr int kResH[kResCount] = {600, 768, 720, 768, 900, 1080};
constexpr const char* kResNames[kResCount] = {
    "800x600", "1024x768", "1280x720", "1366x768", "1600x900", "1920x1080"};
constexpr int kScaleCount = 4;
constexpr int kScaleVals[kScaleCount] = {75, 100, 125, 150};

// Значение строки для показа.
std::string rowValue(const GameSettings& s, int row,
                     const std::vector<MusicTrackInfo>& tracks) {
    if (row == 0) return std::to_string(s.musicVolume) + " %";
    if (row == 1) return std::to_string(s.soundVolume) + " %";
    if (row == 2) return std::to_string(s.gameSpeed) + " %";
    if (row == 3) return s.difficult ? "Сложно" : "Норма";
    if (row == 4) {
        if (s.musicMode == 1) return "Вручную";
        if (s.musicMode == 2) return "Выкл";
        return "Авто";
    }
    if (row == 6) {
        std::string list;
        for (int i = 0; i < 6; ++i) {
            if (i > 0) list += ' ';
            list += s.commandKeys[std::size_t(i)];
        }
        return list;
    }
    if (row == 7) {
        std::string list;
        for (int i = 0; i < 6; ++i) {
            if (i > 0) list += ' ';
            list += s.cameraKeys[std::size_t(i)];
        }
        list += " / ";
        list += (s.mouseSelect == "RIGHT") ? "ПКМ"
                : (s.mouseSelect == "MIDDLE") ? "СКМ"
                                              : "ЛКМ";
        list += ' ';
        list += (s.mouseOrder == "LEFT") ? "ЛКМ"
                : (s.mouseOrder == "MIDDLE") ? "СКМ"
                                             : "ПКМ";
        return list;
    }
    if (row == 8)
        return s.showUnitStanceBadges ? "Вкл" : "Выкл";
    if (row == 9)
        return s.showUnselectedStanceBadges ? "Вкл" : "Выкл";
    if (row == 10) {
        const int off = s.unitSpriteOffsetY;
        return (off > 0 ? "+" : "") + std::to_string(off) + " %";
    }
    if (row == 11) return s.fullscreen ? "На весь экран" : "Оконный";
    if (row == 12) {
        if (s.fullscreen) return "Рабочий стол";
        return kResNames[std::clamp(s.resolution, 0, kResCount - 1)];
    }
    if (row == 13) return std::to_string(s.uiScale) + " %";
    if (row == 14) return std::to_string(s.mapZoom) + "x";
    if (row == 15) return s.fogOfWar ? "Вкл" : "Выкл";
    if (tracks.empty()) return "нет треков";
    const int n = int(tracks.size());
    const int idx = ((s.musicTrack % n) + n) % n;
    return std::to_string(idx + 1) + ". " + tracks[std::size_t(idx)].title;
}

// Меняет значение строки на delta.
void changeValue(GameSettings& s, int row, int delta, int step,
                 const std::vector<MusicTrackInfo>& tracks) {
    if (row == 0) {
        s.musicVolume = SDL_clamp(s.musicVolume + delta * step, 0, 100);
    } else if (row == 1) {
        s.soundVolume = SDL_clamp(s.soundVolume + delta * step, 0, 100);
    } else if (row == 2) {
        // Плавная шкала: 25..300 %, шаг 5 (Shift — 1), 100 % — обычная
        // скорость. Раньше значение прыгало по четырём фиксированным.
        s.gameSpeed = SDL_clamp(s.gameSpeed + delta * step, 25, 300);
    } else if (row == 3) {
        s.difficult = s.difficult ? 0 : 1;
    } else if (row == 4) {
        s.musicMode = (s.musicMode + delta + 3) % 3;
    } else if (row == 5 && !tracks.empty()) {
        const int n = int(tracks.size());
        s.musicTrack = (s.musicTrack + delta + n) % n;
        s.musicMode = 1;
    } else if (row == 8) {
        s.showUnitStanceBadges = !s.showUnitStanceBadges;
    } else if (row == 9 && s.showUnitStanceBadges) {
        s.showUnselectedStanceBadges = !s.showUnselectedStanceBadges;
    } else if (row == 10) {
        s.unitSpriteOffsetY =
            SDL_clamp(s.unitSpriteOffsetY + delta * 5, -25, 25);
    } else if (row == 11) {
        s.fullscreen = !s.fullscreen;
    } else if (row == 12 && !s.fullscreen) {
        s.resolution = (s.resolution + delta + kResCount) % kResCount;
    } else if (row == 13) {
        int idx = 1;
        for (int i = 0; i < kScaleCount; ++i)
            if (kScaleVals[i] == s.uiScale) idx = i;
        idx = (idx + delta + kScaleCount) % kScaleCount;
        s.uiScale = kScaleVals[idx];
    } else if (row == 14) {
        s.mapZoom = SDL_clamp(s.mapZoom + delta, 1, 4);
    } else if (row == 15) {
        s.fogOfWar = !s.fogOfWar;
    }
}

bool inside(const SDL_FRect& r, float x, float y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

int sliderPercentAt(const SDL_FRect& slider, float mouseX, bool fine) {
    if (slider.w <= 1.0f) return 0;
    const float t = SDL_clamp((mouseX - slider.x) / slider.w, 0.0f, 1.0f);
    const int raw = int(t * 100.0f + 0.5f);
    if (fine) return SDL_clamp(raw, 0, 100);
    const int snapped = ((raw + 2) / 5) * 5;
    return SDL_clamp(snapped, 0, 100);
}

const char* sectionTitleBefore(int row) {
    if (row == 0) return "ЗВУК И ИГРА";
    if (row == 6) return "УПРАВЛЕНИЕ";
    if (row == 8) return "ВИД ЮНИТОВ";
    if (row == 11) return "ЭКРАН";
    if (row == 15) return "КАРТА";
    return nullptr;
}

}  // namespace

std::vector<SettingsRowRect> settingsLayout() {
    std::vector<SettingsRowRect> rows;
    float y = float(kHeight) * 0.08f;
    const float x0 = (float(kWidth) - kRowW) / 2.0f;
    for (int i = 0; i < kRowCount; ++i) {
        if (sectionTitleBefore(i)) y += kHeaderH;
        SettingsRowRect r;
        r.row = SDL_FRect{x0, y, kRowW, kRowH};
        const float btnY = y + (kRowH - kBtn) / 2.0f;
        r.minus = SDL_FRect{x0 + kRowW - 2.0f * kBtn - 8.0f, btnY, kBtn, kBtn};
        r.plus = SDL_FRect{x0 + kRowW - kBtn - 4.0f, btnY, kBtn, kBtn};
        const float sliderW = 140.0f;
        const float sliderH = 12.0f;
        r.slider = SDL_FRect{r.minus.x - sliderW - 56.0f,
                             y + (kRowH - sliderH) * 0.5f, sliderW, sliderH};
        rows.push_back(r);
        y += kRowH + kRowGap;
    }
    return rows;
}

SDL_FRect settingsDoneRect() {
    // Пара кнопок внизу: «По умолчанию» слева, «Готово» справа.
    const float w = 160.0f;
    const float h = 30.0f;
    const float gap = 12.0f;
    const float x0 = (float(kWidth) - (kDefaultsW + gap + w)) / 2.0f;
    // На 150 % (логическая высота 480) 16 строк и пять заголовков должны
    // поместиться над кнопками — держим расчёт от фактического kRowCount.
    const float rowsEnd = float(kHeight) * 0.08f + 5.0f * kHeaderH +
                          float(kRowCount) * (kRowH + kRowGap);
    const float y = std::max(float(kHeight) * 0.85f, rowsEnd + 4.0f);
    return SDL_FRect{x0 + kDefaultsW + gap, y, w, h};
}

SDL_FRect settingsDefaultsRect() {
    const SDL_FRect done = settingsDoneRect();
    return SDL_FRect{done.x - kDefaultsW - 12.0f, done.y, kDefaultsW,
                     done.h};
}

std::string loadSettings(const std::string& path, GameSettings& out) {
    json::Value root;
    std::string err;
    // Нет файла или ошибка — значения по умолчанию, без шума.
    if (!json::parseFile(path, root, err)) return {};
    if (!root.isObject()) return {};
    if (const json::Value* v = root.find("music_volume"))
        out.musicVolume = SDL_clamp(v->asInt(100), 0, 100);
    if (const json::Value* v = root.find("sound_volume"))
        out.soundVolume = SDL_clamp(v->asInt(100), 0, 100);
    if (const json::Value* v = root.find("game_speed")) {
        int g = v->asInt(100);
        // Шкала скорости стала непрерывной: 100 % — обычная скорость,
        // диапазон 25..300. В старых файлах (version < 2) 25 было самым
        // медленным значением и по факту ощущалось обычным — переводим его
        // в 100 %, как и просили; остальные старые значения уже проценты.
        const json::Value* ver = root.find("version");
        const int fileVersion = ver ? ver->asInt(1) : 1;
        if (fileVersion < 2 && g == 25) g = 100;
        out.gameSpeed = SDL_clamp(g, 25, 300);
    }
    if (const json::Value* v = root.find("difficult"))
        out.difficult = v->asInt(0) != 0 ? 1 : 0;
    if (const json::Value* v = root.find("music_mode"))
        out.musicMode = SDL_clamp(v->asInt(0), 0, 2);
    if (const json::Value* v = root.find("music_track"))
        out.musicTrack = SDL_max(0, v->asInt(0));
    if (const json::Value* v = root.find("music_auto_next"))
        out.musicAutoNext = v->asBool(false);
    if (const json::Value* v = root.find("music_shuffle"))
        out.musicShuffle = v->asBool(false);
    if (const json::Value* v = root.find("music_loop"))
        out.musicLoop = v->asBool(true);
    if (const json::Value* v = root.find("show_unit_stance_badges"))
        out.showUnitStanceBadges = v->asBool(true);
    if (const json::Value* v = root.find("show_unselected_stance_badges"))
        out.showUnselectedStanceBadges = v->asBool(true);
    if (const json::Value* v = root.find("fullscreen"))
        out.fullscreen = v->asBool(false);
    if (const json::Value* v = root.find("resolution"))
        out.resolution = SDL_clamp(v->asInt(2), 0, kResCount - 1);
    if (const json::Value* v = root.find("ui_scale")) {
        const int sc = v->asInt(100);
        out.uiScale = (sc == 75 || sc == 125 || sc == 150) ? sc : 100;
    }
    if (const json::Value* v = root.find("map_zoom"))
        out.mapZoom = SDL_clamp(v->asInt(out.mapZoom), 1, 4);
    if (const json::Value* v = root.find("fog_of_war"))
        out.fogOfWar = v->asBool(true);
    if (const json::Value* v = root.find("unit_sprite_offset_y")) {
        const int offset = SDL_clamp(v->asInt(0), -25, 25);
        out.unitSpriteOffsetY = (offset / 5) * 5;
    }
    if (const json::Value* v = root.find("peasant_mine_search"))
        out.peasantMineSearch = SDL_clamp(v->asInt(1), 0, 3);
    if (const json::Value* v = root.find("peasant_wait_ticks")) {
        const int w = v->asInt(15);
        out.peasantWaitTicks =
            (w == 15 || w == 30 || w == 60 || w == 100 || w == 200)
                ? w
                : 15;
    }
    if (const json::Value* v = root.find("peasant_pass_waiting"))
        out.peasantPassWaiting = v->asBool(false);
    if (const json::Value* v = root.find("mage_behavior"))
        out.mageBehavior = SDL_clamp(v->asInt(1), 0, 2);
    if (const json::Value* v = root.find("group_allow_detour"))
        out.groupAllowDetour = v->asBool(true);
    if (const json::Value* v = root.find("group_max_detour"))
        out.groupMaxDetour = SDL_clamp(v->asInt(12), 0, 30);
    if (const json::Value* v = root.find("group_wait_ticks")) {
        const int w = SDL_clamp(v->asInt(150), 100, 250);
        out.groupWaitTicks = (w / 25) * 25;
    }
    if (const json::Value* v = root.find("siege_behavior"))
        out.siegeBehavior = SDL_clamp(v->asInt(0), 0, 2);
    if (const json::Value* v = root.find("siege_reposition_limit"))
        out.siegeRepositionLimit = SDL_clamp(v->asInt(5), 0, 12);
    if (const json::Value* v = root.find("attacker_limit_auto_chase"))
        out.attackerLimitAutoChase = v->asBool(true);
    if (const json::Value* v = root.find("attacker_auto_chase_limit"))
        out.attackerAutoChaseLimit =
            SDL_clamp(v->asInt(20), 5, 60);
    if (const json::Value* v = root.find("auto_attack_buildings"))
        out.autoAttackBuildings = v->asBool(true);
    if (const json::Value* v = root.find("peasant_auto_repair"))
        out.peasantAutoRepair = v->asBool(false);
    if (const json::Value* v = root.find("peasant_repair_radius"))
        out.peasantRepairRadius = SDL_clamp(v->asInt(10), 3, 30);
    if (const json::Value* v = root.find("peasant_auto_wood"))
        out.peasantAutoWood = v->asBool(false);
    if (const json::Value* v = root.find("peasant_wood_radius"))
        out.peasantWoodRadius = SDL_clamp(v->asInt(10), 3, 30);
    if (const json::Value* v = root.find("command_keys");
        v && v->isArray() && v->items().size() >= 6) {
        for (int i = 0; i < 6; ++i) {
            const std::string name = v->items()[std::size_t(i)].asString();
            if (!name.empty() &&
                SDL_GetScancodeFromName(name.c_str()) != SDL_SCANCODE_UNKNOWN)
                out.commandKeys[std::size_t(i)] = name;
        }
    }
    if (const json::Value* v = root.find("camera_keys");
        v && v->isArray() && v->items().size() >= 4) {
        const std::size_t count =
            std::min<std::size_t>(6, v->items().size());
        for (std::size_t i = 0; i < count; ++i) {
            const std::string name = v->items()[i].asString();
            if (!name.empty() &&
                SDL_GetScancodeFromName(name.c_str()) != SDL_SCANCODE_UNKNOWN)
                out.cameraKeys[i] = name;
        }
    }
    if (const json::Value* v = root.find("mouse_select"))
        if (v->asString() == "LEFT" || v->asString() == "RIGHT" ||
            v->asString() == "MIDDLE")
            out.mouseSelect = v->asString();
    if (const json::Value* v = root.find("mouse_order"))
        if (v->asString() == "LEFT" || v->asString() == "RIGHT" ||
            v->asString() == "MIDDLE")
            out.mouseOrder = v->asString();
    return {};
}

bool saveSettings(const std::string& path, const GameSettings& settings) {
    auto esc = [](const std::string& s) {
        std::string out;
        for (char c : s) {
            if (c == '\\' || c == '"') out.push_back('\\');
            out.push_back(c);
        }
        return out;
    };
    std::string keysArr = "[";
    for (int i = 0; i < 6; ++i) {
        if (i > 0) keysArr += ", ";
        keysArr += "\"" + esc(settings.commandKeys[std::size_t(i)]) + "\"";
    }
    keysArr += "]";
    std::string camArr = "[";
    for (int i = 0; i < 6; ++i) {
        if (i > 0) camArr += ", ";
        camArr += "\"" + esc(settings.cameraKeys[std::size_t(i)]) + "\"";
    }
    camArr += "]";
    const std::string text =
        "{\n \"version\": 2,\n \"music_volume\": " +
        std::to_string(settings.musicVolume) + ",\n \"sound_volume\": " +
        std::to_string(settings.soundVolume) + ",\n \"game_speed\": " +
        std::to_string(settings.gameSpeed) + ",\n \"difficult\": " +
        std::to_string(settings.difficult) + ",\n \"music_mode\": " +
        std::to_string(settings.musicMode) + ",\n \"music_track\": " +
        std::to_string(settings.musicTrack) + ",\n \"music_auto_next\": " +
        (settings.musicAutoNext ? "true" : "false") +
        ",\n \"music_shuffle\": " +
        (settings.musicShuffle ? "true" : "false") +
        ",\n \"music_loop\": " +
        (settings.musicLoop ? "true" : "false") +
        ",\n \"show_unit_stance_badges\": " +
        (settings.showUnitStanceBadges ? "true" : "false") +
        ",\n \"show_unselected_stance_badges\": " +
        (settings.showUnselectedStanceBadges ? "true" : "false") +
        ",\n \"fullscreen\": " +
        (settings.fullscreen ? "true" : "false") +
        ",\n \"resolution\": " + std::to_string(settings.resolution) +
        ",\n \"ui_scale\": " + std::to_string(settings.uiScale) +
        ",\n \"map_zoom\": " + std::to_string(settings.mapZoom) +
        ",\n \"fog_of_war\": " +
        (settings.fogOfWar ? "true" : "false") +
        ",\n \"unit_sprite_offset_y\": " +
        std::to_string(settings.unitSpriteOffsetY) +
        ",\n \"peasant_mine_search\": " +
        std::to_string(settings.peasantMineSearch) +
        ",\n \"peasant_wait_ticks\": " +
        std::to_string(settings.peasantWaitTicks) +
        ",\n \"peasant_pass_waiting\": " +
        (settings.peasantPassWaiting ? "true" : "false") +
        ",\n \"mage_behavior\": " + std::to_string(settings.mageBehavior) +
        ",\n \"group_allow_detour\": " +
        (settings.groupAllowDetour ? "true" : "false") +
        ",\n \"group_max_detour\": " +
        std::to_string(settings.groupMaxDetour) +
        ",\n \"group_wait_ticks\": " +
        std::to_string(settings.groupWaitTicks) +
        ",\n \"siege_behavior\": " +
        std::to_string(settings.siegeBehavior) +
        ",\n \"siege_reposition_limit\": " +
        std::to_string(settings.siegeRepositionLimit) +
        ",\n \"attacker_limit_auto_chase\": " +
        (settings.attackerLimitAutoChase ? "true" : "false") +
        ",\n \"attacker_auto_chase_limit\": " +
        std::to_string(settings.attackerAutoChaseLimit) +
        ",\n \"auto_attack_buildings\": " +
        (settings.autoAttackBuildings ? "true" : "false") +
        ",\n \"peasant_auto_repair\": " +
        (settings.peasantAutoRepair ? "true" : "false") +
        ",\n \"peasant_repair_radius\": " +
        std::to_string(settings.peasantRepairRadius) +
        ",\n \"peasant_auto_wood\": " +
        (settings.peasantAutoWood ? "true" : "false") +
        ",\n \"peasant_wood_radius\": " +
        std::to_string(settings.peasantWoodRadius) +
        ",\n \"command_keys\": " + keysArr +
        ",\n \"camera_keys\": " + camArr +
        ",\n \"mouse_select\": \"" + esc(settings.mouseSelect) + "\"" +
        ",\n \"mouse_order\": \"" + esc(settings.mouseOrder) + "\"" + "\n}\n";
    return writeFileAtomicallyUtf8(path, text);
}

void loadProgress(const std::string& path, CampaignProgress& out) {
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err) || !root.isObject()) return;
    if (const json::Value* v = root.find("human_unlocked"))
        out.humanUnlocked = SDL_clamp(v->asInt(1), 1, 99);
    if (const json::Value* v = root.find("kung_unlocked"))
        out.kungUnlocked = SDL_clamp(v->asInt(1), 1, 99);
    if (const json::Value* v = root.find("last_campaign")) {
        const std::string c = v->asString();
        if (c == "human" || c == "kung") out.lastCampaign = c;
    }
    if (const json::Value* v = root.find("last_level"))
        out.lastLevel = SDL_clamp(v->asInt(1), 1, 99);
}

bool saveProgress(const std::string& path, const CampaignProgress& p) {
    std::FILE* f = openFileUtf8(path, "wb");
    if (!f) return false;
    const std::string camp =
        (p.lastCampaign == "kung") ? "kung" : "human";
    const std::string text =
        "{\n"
        "  \"version\": 1,\n"
        "  \"human_unlocked\": " + std::to_string(p.humanUnlocked) + ",\n"
        "  \"kung_unlocked\": " + std::to_string(p.kungUnlocked) + ",\n"
        "  \"last_campaign\": \"" + camp + "\",\n"
        "  \"last_level\": " + std::to_string(p.lastLevel) + "\n"
        "}\n";
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
    return true;
}

void applyCampaignWin(CampaignProgress& progress, const std::string& campaign,
                      int levelNumber) {
    const int nextNum = std::min(99, std::max(1, levelNumber + 1));
    if (campaign == "kung")
        progress.kungUnlocked = std::max(progress.kungUnlocked, nextNum);
    else
        progress.humanUnlocked = std::max(progress.humanUnlocked, nextNum);
    progress.lastCampaign = campaign;
    progress.lastLevel = nextNum;
}

void applySettings(const GameSettings& settings, MusicPlayer* music,
                   SoundPlayer* sound) {
    if (music) music->setVolume(settings.musicVolume);
    if (music) music->setLoop(!settings.musicAutoNext && settings.musicLoop);
    if (sound) sound->setVolume(settings.soundVolume);
}

void applyDisplaySettings(SDL_Window* win, SDL_Renderer* ren,
                          const GameSettings& settings, bool resizeWindow) {
    if (!win || !ren) return;
    const bool isFs = (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0;
    if (isFs != settings.fullscreen) {
        SDL_SetWindowFullscreen(win, settings.fullscreen);
        SDL_SyncWindow(win);
    }
    if (!settings.fullscreen && resizeWindow) {
        const int idx = std::clamp(settings.resolution, 0, kResCount - 1);
        int curW = 0;
        int curH = 0;
        SDL_GetWindowSize(win, &curW, &curH);
        if (curW != kResW[idx] || curH != kResH[idx]) {
            SDL_SetWindowSize(win, kResW[idx], kResH[idx]);
            SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED,
                                  SDL_WINDOWPOS_CENTERED);
            SDL_SyncWindow(win);
        }
    }
    int physW = 0;
    int physH = 0;
    SDL_GetWindowSizeInPixels(win, &physW, &physH);
    if (physW <= 0 || physH <= 0) return;

    float dpi = SDL_GetWindowDisplayScale(win);
    if (dpi <= 0.1f) dpi = 1.0f;
    const float uiMul = float(std::clamp(settings.uiScale, 50, 200)) / 100.0f;
    const float totalScale = std::max(0.5f, dpi * uiMul);

    kWidth = std::max(640, int(std::lround(float(physW) / totalScale)));
    kHeight = std::max(480, int(std::lround(float(physH) / totalScale)));
    SDL_SetRenderLogicalPresentation(ren, kWidth, kHeight,
                                     SDL_LOGICAL_PRESENTATION_LETTERBOX);
}

void drawSettings(SDL_Renderer* ren, br::FontAtlas& font,
                  const GameSettings& settings, int sel,
                  const std::vector<MusicTrackInfo>& tracks) {
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);

    const int titleScale = 2;
    const std::string title = "НАСТРОЙКИ";
    const int tw = font.textWidth(title, titleScale);
    font.draw(ren, (float(kWidth) - float(tw)) / 2.0f, kHeight * 0.04f,
              titleScale, title, SDL_Color{255, 220, 60, 255});

    const std::vector<SettingsRowRect> rows = settingsLayout();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const SettingsRowRect& r = rows[i];
        if (const char* sec = sectionTitleBefore(int(i))) {
            font.draw(ren, r.row.x + 4.0f, r.row.y - kHeaderH + 4.0f, 1, sec,
                      SDL_Color{200, 170, 70, 255});
            SDL_SetRenderDrawColor(ren, 90, 80, 45, 200);
            SDL_RenderLine(ren, r.row.x, r.row.y - 2.0f,
                           r.row.x + r.row.w, r.row.y - 2.0f);
        }
        const bool cur = int(i) == sel;
        const bool rowDisabled =
            (i == 9 && !settings.showUnitStanceBadges) ||
            (i == 12 && settings.fullscreen);
        if (cur) {
            SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
            SDL_RenderFillRect(ren, &r.row);
        }
        const SDL_Color c =
            cur ? SDL_Color{0, 0, 0, 255}
                : (rowDisabled ? SDL_Color{110, 110, 110, 255}
                               : SDL_Color{230, 230, 230, 255});
        font.draw(ren, r.row.x + 10.0f, r.row.y + 6.0f, 1, kRows[i], c);

        if (i == 0 || i == 1 || i == 2) {
            // Ползунок: 0..100 % для громкости, 25..300 % для скорости.
            const bool isSpeed = (i == 2);
            const int vol = (i == 0) ? settings.musicVolume
                            : (i == 1) ? settings.soundVolume
                                       : settings.gameSpeed;
            const int lo = isSpeed ? 25 : 0;
            const int hi = isSpeed ? 300 : 100;
            const SDL_FRect& sl = r.slider;
            SDL_SetRenderDrawColor(ren, cur ? 30 : 25, cur ? 30 : 28,
                                   cur ? 30 : 38, 255);
            SDL_RenderFillRect(ren, &sl);

            const float frac =
                float(SDL_clamp(vol, lo, hi) - lo) / float(hi - lo);
            const float fillW = sl.w * frac;
            if (fillW > 0.0f) {
                const SDL_FRect fill{sl.x, sl.y, fillW, sl.h};
                SDL_SetRenderDrawColor(ren, cur ? 10 : 220,
                                       cur ? 10 : 185, cur ? 10 : 50, 255);
                SDL_RenderFillRect(ren, &fill);
            }

            SDL_SetRenderDrawColor(ren, cur ? 0 : 255, cur ? 0 : 220,
                                   cur ? 0 : 60, 255);
            SDL_RenderRect(ren, &sl);

            const float knobW = 6.0f;
            const float knobX = SDL_clamp(sl.x + fillW - knobW * 0.5f,
                                          sl.x, sl.x + sl.w - knobW);
            const SDL_FRect knob{knobX, sl.y - 2.0f, knobW, sl.h + 4.0f};
            SDL_SetRenderDrawColor(ren, 255, cur ? 255 : 240,
                                   cur ? 255 : 140, 255);
            SDL_RenderFillRect(ren, &knob);
        }

        // Значение перед кнопками, по правому краю.
        const bool hasStepBtns = (i <= 5 || i >= 8);
        const float rightEdge = hasStepBtns ? (r.minus.x - 12.0f)
                                            : (r.row.x + r.row.w - 12.0f);
        const float maxValW =
            rightEdge -
            ((i <= 2) ? (r.slider.x + r.slider.w + 6.0f)
                      : (r.row.x + 10.0f +
                         float(font.textWidth(kRows[i], 1)) + 16.0f));
        const std::string val =
            font.fitText(rowValue(settings, int(i), tracks), maxValW, 1, 4);
        const int vw = font.textWidth(val, 1);
        font.draw(ren, rightEdge - float(vw), r.row.y + 6.0f, 1, val, c);

        if (!hasStepBtns) continue;

        // Кнопки: для числовых (0..2) — «-» и «+», для выбора (3..5) — стрелки.
        const bool isChoice = (i >= 3);
        for (int b = 0; b < 2; ++b) {
            const SDL_FRect& br = (b == 0) ? r.minus : r.plus;
            SDL_SetRenderDrawColor(ren, cur ? 0 : 70, cur ? 0 : 70,
                                   cur ? 0 : 70, 255);
            SDL_RenderFillRect(ren, &br);
            SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
            SDL_RenderRect(ren, &br);

            if (isChoice) {
                const char* arrow = (b == 0) ? "<" : ">";
                const int aw = font.textWidth(arrow, 1);
                const int ah = FontAtlas::textHeight(1);
                font.draw(ren, br.x + (kBtn - float(aw)) / 2.0f,
                          br.y + (kBtn - float(ah)) / 2.0f, 1, arrow,
                          SDL_Color{255, 220, 60, 255});
            } else {
                const SDL_FRect hbar{br.x + 6.0f, br.y + kBtn / 2.0f - 1.5f,
                                     kBtn - 12.0f, 3.0f};
                SDL_RenderFillRect(ren, &hbar);
                if (b == 1) {
                    const SDL_FRect vbar{br.x + kBtn / 2.0f - 1.5f, br.y + 6.0f,
                                         3.0f, kBtn - 12.0f};
                    SDL_RenderFillRect(ren, &vbar);
                }
            }
        }
    }

    // Кнопка «По умолчанию»: сбрасывает все пункты к базовым значениям.
    const SDL_FRect defaults = settingsDefaultsRect();
    SDL_SetRenderDrawColor(ren, 200, 200, 200, 255);
    SDL_RenderRect(ren, &defaults);
    const std::string defLabel = "По умолчанию";
    const int dlw = font.textWidth(defLabel, 1);
    font.draw(ren, defaults.x + (defaults.w - float(dlw)) / 2.0f,
              defaults.y + 11.0f, 1, defLabel,
              SDL_Color{200, 200, 200, 255});

    // Кнопка «Готово».
    const SDL_FRect done = settingsDoneRect();
    SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
    SDL_RenderRect(ren, &done);
    const std::string label = "Готово";
    const int lw = font.textWidth(label, 1);
    font.draw(ren, done.x + (done.w - float(lw)) / 2.0f, done.y + 11.0f, 1,
              label, SDL_Color{255, 220, 60, 255});

    const std::string hint =
        "стрелки: изменить, Enter: открыть/переключить, Esc: выход";
    font.draw(ren, (float(kWidth) - float(font.textWidth(hint, 1))) / 2.0f,
              done.y + done.h + 12.0f, 1, hint,
              SDL_Color{150, 150, 150, 255});
}

// ---- Подэкран «Поведение крестьян» ----

namespace {

constexpr int kBehaviorRows = 16;
constexpr float kBehaviorColGap = 60.0f;
constexpr float kBehaviorHeaderH = 20.0f;
constexpr float kBehaviorRowStep = 30.0f;

float behaviorColW() {
    return std::max(260.0f,
                    (float(kWidth) - 80.0f - kBehaviorColGap) / 2.0f);
}
float behaviorLeftX() {
    return (float(kWidth) - (2.0f * behaviorColW() + kBehaviorColGap)) /
           2.0f;
}
float behaviorRightX() {
    return behaviorLeftX() + behaviorColW() + kBehaviorColGap;
}
float behaviorY0() { return float(kHeight) * 0.17f; }

const char* behaviorLabel(int row) {
    static const char* const labels[kBehaviorRows] = {
        "Автопоиск рудника", "Ожидание при заторе",
        "Пропускать ожидающих", "Чинить в простое",
        "Радиус починки", "Добывать лес в простое",
        "Радиус добычи леса", "Ограничивать преследование",
        "Предел обхода", "Автоатака зданий", "Маги",
        "Разрешать обход", "Предел обхода группы", "Ожидание при блокировке",
        "Режим катапульты", "Лимит позиции"};
    return (row >= 0 && row < kBehaviorRows) ? labels[row] : "";
}

std::string behaviorValue(const GameSettings& s, int row) {
    if (row == 0) {
        switch (s.peasantMineSearch) {
            case 0: return "Выкл";
            case 2: return "Шире";
            case 3: return "Известные";
            default: return "Рядом";
        }
    }
    if (row == 1) {
        switch (s.peasantWaitTicks) {
            case 30: return "0.6 с";
            case 60: return "1.2 с";
            case 100: return "2.0 с";
            case 200: return "4.0 с";
            default: return "0.3 с";
        }
    }
    if (row == 2) return s.peasantPassWaiting ? "Разрешать" : "Строго";
    if (row == 3) return s.peasantAutoRepair ? "Вкл" : "Выкл";
    if (row == 4) return std::to_string(s.peasantRepairRadius) + " кл.";
    if (row == 5) return s.peasantAutoWood ? "Вкл" : "Выкл";
    if (row == 6) return std::to_string(s.peasantWoodRadius) + " кл.";
    if (row == 7) return s.attackerLimitAutoChase ? "Вкл" : "Выкл";
    if (row == 8) return std::to_string(s.attackerAutoChaseLimit) + " кл.";
    if (row == 9) return s.autoAttackBuildings ? "Вкл" : "Выкл";
    if (row == 10) {
        switch (s.mageBehavior) {
            case 0: return "Только поддержка";
            case 2: return "По ролям";
            default: return "Поддержка → выстрел";
        }
    }
    if (row == 11) return s.groupAllowDetour ? "Вкл" : "Выкл";
    if (row == 12) return std::to_string(s.groupMaxDetour) + " кл.";
    if (row == 13) {
        const int whole = s.groupWaitTicks / 50;
        return std::to_string(whole) +
               ((s.groupWaitTicks % 50) != 0 ? ".5 с" : ".0 с");
    }
    if (row == 14) {
        switch (s.siegeBehavior) {
            case 1: return "По своим";
            case 2: return "Не стрелять";
            default: return "Рядом";
        }
    }
    if (row == 15) return std::to_string(s.siegeRepositionLimit) + " кл.";
    return {};
}

void changeBehaviorValue(GameSettings& s, int row, int delta) {
    if (row == 0) {
        s.peasantMineSearch = SDL_clamp(s.peasantMineSearch + delta, 0, 3);
    } else if (row == 1) {
        static const int waits[5] = {15, 30, 60, 100, 200};
        int idx = 0;
        for (int i = 0; i < 5; ++i)
            if (waits[i] == s.peasantWaitTicks) idx = i;
        idx = SDL_clamp(idx + delta, 0, 4);
        s.peasantWaitTicks = waits[idx];
    } else if (row == 2) {
        s.peasantPassWaiting = !s.peasantPassWaiting;
    } else if (row == 3) {
        s.peasantAutoRepair = !s.peasantAutoRepair;
    } else if (row == 4) {
        s.peasantRepairRadius =
            SDL_clamp(s.peasantRepairRadius + delta, 3, 30);
    } else if (row == 5) {
        s.peasantAutoWood = !s.peasantAutoWood;
    } else if (row == 6) {
        s.peasantWoodRadius =
            SDL_clamp(s.peasantWoodRadius + delta, 3, 30);
    } else if (row == 7) {
        s.attackerLimitAutoChase = !s.attackerLimitAutoChase;
    } else if (row == 8) {
        s.attackerAutoChaseLimit =
            SDL_clamp(s.attackerAutoChaseLimit + delta, 5, 60);
    } else if (row == 9) {
        s.autoAttackBuildings = !s.autoAttackBuildings;
    } else if (row == 10) {
        s.mageBehavior = SDL_clamp(s.mageBehavior + delta, 0, 2);
    } else if (row == 11) {
        s.groupAllowDetour = !s.groupAllowDetour;
    } else if (row == 12) {
        s.groupMaxDetour = SDL_clamp(s.groupMaxDetour + delta, 0, 30);
    } else if (row == 13) {
        s.groupWaitTicks =
            SDL_clamp(s.groupWaitTicks + delta * 25, 100, 250);
    } else if (row == 14) {
        s.siegeBehavior = SDL_clamp(s.siegeBehavior + delta, 0, 2);
    } else if (row == 15) {
        s.siegeRepositionLimit =
            SDL_clamp(s.siegeRepositionLimit + delta, 0, 12);
    }
}

std::vector<SettingsRowRect> behaviorLayout() {
    std::vector<SettingsRowRect> rows;
    const float leftX = behaviorLeftX();
    const float rightX = behaviorRightX();
    const float width = behaviorColW();
    const float y0 = behaviorY0();
    for (int i = 0; i < kBehaviorRows; ++i) {
        const bool right = i >= 7;
        const int idx = right ? (i - 7) : i;
        const float x = right ? rightX : leftX;
        float y = y0 + float(idx) * kBehaviorRowStep;
        if (i == 10) y += kBehaviorHeaderH + 8.0f;
        if (i >= 11) y += kBehaviorHeaderH + 8.0f;
        if (i >= 14) y += kBehaviorHeaderH + 8.0f;
        SettingsRowRect r;
        r.row = SDL_FRect{x, y, width, kRowH};
        const float btnY = y + (kRowH - kBtn) / 2.0f;
        r.minus = SDL_FRect{x + width - 2.0f * kBtn - 8.0f, btnY, kBtn,
                            kBtn};
        r.plus = SDL_FRect{x + width - kBtn - 4.0f, btnY, kBtn, kBtn};
        r.slider = SDL_FRect{};
        rows.push_back(r);
    }
    return rows;
}

SDL_FRect peasantBackRect() {
    return SDL_FRect{float(kWidth) / 2.0f - 80.0f, float(kHeight) * 0.85f,
                     160.0f, 30.0f};
}

void drawPeasantSettings(SDL_Renderer* ren, br::FontAtlas& font,
                         const GameSettings& settings, int sel) {
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    const std::string title = "ПОВЕДЕНИЕ";
    const int tw = font.textWidth(title, 2);
    font.draw(ren, (float(kWidth) - float(tw)) / 2.0f, kHeight * 0.04f, 2,
              title, SDL_Color{255, 220, 60, 255});
    const std::string hintTop =
        "Настройки применяются сразу и сохраняются";
    font.draw(ren, (float(kWidth) - float(font.textWidth(hintTop, 1))) / 2.0f,
              kHeight * 0.10f, 1, hintTop,
              SDL_Color{190, 190, 190, 255});

    const float y0 = behaviorY0();
    const SDL_Color headColor{255, 220, 60, 255};
    font.draw(ren, behaviorLeftX(), y0 - 24.0f, 1, "КРЕСТЬЯНЕ", headColor);
    font.draw(ren, behaviorRightX(), y0 - 24.0f, 1, "АТАКУЮЩИЕ",
              headColor);
    font.draw(ren, behaviorRightX(),
              y0 + 3.0f * kBehaviorRowStep + 2.0f, 1, "МАГИ", headColor);
    font.draw(ren, behaviorRightX(),
              y0 + 4.0f * kBehaviorRowStep + kBehaviorHeaderH + 2.0f, 1,
              "ГРУППЫ ЮНИТОВ", headColor);
    font.draw(ren, behaviorRightX(),
              y0 + 7.0f * kBehaviorRowStep + 2.0f * kBehaviorHeaderH + 2.0f,
              1, "КАТАПУЛЬТЫ", headColor);

    const std::vector<SettingsRowRect> rows = behaviorLayout();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const SettingsRowRect& r = rows[i];
        const bool cur = int(i) == sel;
        if (cur) {
            SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
            SDL_RenderFillRect(ren, &r.row);
        }
        const SDL_Color c = cur ? SDL_Color{0, 0, 0, 255}
                                : SDL_Color{230, 230, 230, 255};
        font.draw(ren, r.row.x + 10.0f, r.row.y + 6.0f, 1,
                  behaviorLabel(int(i)), c);
        const std::string val = behaviorValue(settings, int(i));
        const int vw = font.textWidth(val, 1);
        font.draw(ren, r.minus.x - 12.0f - float(vw), r.row.y + 6.0f, 1, val,
                  c);
        for (int b = 0; b < 2; ++b) {
            const SDL_FRect& br = (b == 0) ? r.minus : r.plus;
            SDL_SetRenderDrawColor(ren, 70, 70, 70, 255);
            SDL_RenderFillRect(ren, &br);
            SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
            SDL_RenderRect(ren, &br);
            const char* arrow = (b == 0) ? "<" : ">";
            const int aw = font.textWidth(arrow, 1);
            const int ah = FontAtlas::textHeight(1);
            font.draw(ren, br.x + (kBtn - float(aw)) / 2.0f,
                      br.y + (kBtn - float(ah)) / 2.0f, 1, arrow,
                      SDL_Color{255, 220, 60, 255});
        }
    }

    const SDL_FRect back = peasantBackRect();
    SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
    SDL_RenderRect(ren, &back);
    const std::string bl = "Назад";
    const int bw = font.textWidth(bl, 1);
    font.draw(ren, back.x + (back.w - float(bw)) / 2.0f, back.y + 11.0f, 1,
              bl, SDL_Color{255, 220, 60, 255});
    const std::string hint = "стрелки: изменить, Esc/Enter: назад";
    font.draw(ren, (float(kWidth) - float(font.textWidth(hint, 1))) / 2.0f,
              back.y + back.h + 12.0f, 1, hint,
              SDL_Color{150, 150, 150, 255});
}

}  // namespace

bool runPeasantSettings(SDL_Renderer* ren, br::FontAtlas& font,
                        GameSettings& settings) {
    int sel = 0;
    bool changed = false;
    bool running = true;
    while (running) {
        const std::vector<SettingsRowRect> rows = behaviorLayout();
        SDL_Event ev;
        while (running && SDL_PollEvent(&ev)) {
            SDL_ConvertEventToRenderCoordinates(ren, &ev);
            if (ev.type == SDL_EVENT_QUIT) return changed;
            if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                for (std::size_t i = 0; i < rows.size(); ++i)
                    if (inside(rows[i].row, ev.motion.x, ev.motion.y))
                        sel = int(i);
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                if (inside(peasantBackRect(), ev.button.x, ev.button.y)) {
                    running = false;
                    continue;
                }
                for (std::size_t i = 0; i < rows.size(); ++i) {
                    if (inside(rows[i].minus, ev.button.x, ev.button.y)) {
                        sel = int(i);
                        changeBehaviorValue(settings, int(i), -1);
                        changed = true;
                    } else if (inside(rows[i].plus, ev.button.x,
                                      ev.button.y)) {
                        sel = int(i);
                        changeBehaviorValue(settings, int(i), +1);
                        changed = true;
                    } else if (inside(rows[i].row, ev.button.x,
                                      ev.button.y)) {
                        sel = int(i);
                    }
                }
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                const SDL_Scancode sc = ev.key.scancode;
                if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_RETURN ||
                    sc == SDL_SCANCODE_BACKSPACE) {
                    running = false;
                } else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                    sel = (sel + kBehaviorRows - 1) % kBehaviorRows;
                } else if (sc == SDL_SCANCODE_DOWN ||
                           sc == SDL_SCANCODE_S) {
                    sel = (sel + 1) % kBehaviorRows;
                } else if (sc == SDL_SCANCODE_LEFT ||
                           sc == SDL_SCANCODE_A) {
                    changeBehaviorValue(settings, sel, -1);
                    changed = true;
                } else if (sc == SDL_SCANCODE_RIGHT ||
                           sc == SDL_SCANCODE_D) {
                    changeBehaviorValue(settings, sel, +1);
                    changed = true;
                }
            }
        }
        drawPeasantSettings(ren, font, settings, sel);
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    return changed;
}

bool runSettings(SDL_Renderer* ren, br::FontAtlas& font, GameSettings& settings,
                 MusicPlayer* music, SoundPlayer* sound,
                 const std::vector<MusicTrackInfo>& tracks, int levelMusicId) {
    int sel = 0;
    int draggingRow = -1;
    bool changed = false;
    bool running = true;

    auto syncPlayback = [&](int changedRow, bool playSample = true) {
        applySettings(settings, music, sound);
        if (changedRow >= 11 && changedRow <= 13)
            applyDisplaySettings(SDL_GetRenderWindow(ren), ren, settings, true);
        if (playSample && changedRow == 1 && sound && sound->ready() &&
            settings.soundVolume > 0) {
            sound->play(0);
        }
        if (!music) return;
        if (settings.musicMode == 2) {
            music->stop();
            return;
        }
        if (tracks.empty()) return;
        // Переключение на «Авто»: играем трек уровня. Раньше здесь
        // запускался трек, выбранный вручную, поэтому смена режима была не
        // слышна — оставалась прежняя мелодия.
        if (changedRow == 4 && settings.musicMode == 0) {
            const int idx = resolveAutoTrackIndex(tracks, levelMusicId);
            if (idx < 0) return;
            settings.musicTrack = idx;
            music->setVolume(settings.musicVolume);
            music->playWav(tracks[std::size_t(idx)].path,
                           !settings.musicAutoNext && settings.musicLoop);
            return;
        }
        // «Вручную»: играем выбранный трек (режим, трек).
        if ((changedRow == 4 || changedRow == 5) && settings.musicMode == 1) {
            const int n = int(tracks.size());
            const int idx = ((settings.musicTrack % n) + n) % n;
            music->setVolume(settings.musicVolume);
            music->playWav(tracks[std::size_t(idx)].path,
                           !settings.musicAutoNext && settings.musicLoop);
        }
    };

    while (running) {
        const std::vector<SettingsRowRect> rows = settingsLayout();
        const SDL_FRect done = settingsDoneRect();

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            SDL_ConvertEventToRenderCoordinates(ren, &ev);
            if (ev.type == SDL_EVENT_QUIT) return changed;

            const bool fine = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
            const int volStep = fine ? 1 : 5;

            if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                if (draggingRow == 0 || draggingRow == 1 || draggingRow == 2) {
                    const int pct = sliderPercentAt(
                        rows[std::size_t(draggingRow)].slider,
                        ev.motion.x, fine);
                    int& target = (draggingRow == 0)
                                      ? settings.musicVolume
                                      : (draggingRow == 1)
                                            ? settings.soundVolume
                                            : settings.gameSpeed;
                    // У скорости своя шкала: 0..100 % ползунка → 25..300 %.
                    const int nextVal = (draggingRow == 2)
                                            ? 25 + pct * 275 / 100
                                            : pct;
                    if (target != nextVal) {
                        target = nextVal;
                        syncPlayback(draggingRow, false);
                        changed = true;
                    }
                    continue;
                }
                for (std::size_t i = 0; i < rows.size(); ++i)
                    if (inside(rows[i].row, ev.motion.x, ev.motion.y))
                        sel = int(i);
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                if (draggingRow == 1 && sound && sound->ready() &&
                    settings.soundVolume > 0) {
                    sound->play(0);
                }
                draggingRow = -1;
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                if (inside(done, ev.button.x, ev.button.y)) {
                    running = false;
                    continue;
                }
                if (inside(settingsDefaultsRect(), ev.button.x, ev.button.y)) {
                    // Сброс всех настроек к базовым: сразу применяем звук,
                    // окно/масштаб и музыку, чтобы экран совпал с файлом.
                    settings = GameSettings{};
                    applySettings(settings, music, sound);
                    applyDisplaySettings(SDL_GetRenderWindow(ren), ren,
                                         settings, true);
                    syncPlayback(4, false);
                    changed = true;
                    continue;
                }
                for (std::size_t i = 0; i < rows.size(); ++i) {
                    if ((i == 0 || i == 1 || i == 2) &&
                        inside(rows[i].slider, ev.button.x, ev.button.y)) {
                        sel = int(i);
                        draggingRow = int(i);
                        const int pct = sliderPercentAt(
                            rows[i].slider, ev.button.x, fine);
                        int& target = (i == 0) ? settings.musicVolume
                                      : (i == 1) ? settings.soundVolume
                                                 : settings.gameSpeed;
                        target = (i == 2) ? 25 + pct * 275 / 100 : pct;
                        syncPlayback(int(i), false);
                        changed = true;
                    } else if ((i <= 5 || i >= 8) &&
                               inside(rows[i].minus, ev.button.x,
                                      ev.button.y)) {
                        sel = int(i);
                        changeValue(settings, int(i), -1, volStep, tracks);
                        syncPlayback(int(i));
                        changed = true;
                    } else if ((i <= 5 || i >= 8) &&
                               inside(rows[i].plus, ev.button.x,
                                      ev.button.y)) {
                        sel = int(i);
                        changeValue(settings, int(i), +1, volStep, tracks);
                        syncPlayback(int(i));
                        changed = true;
                    } else if (inside(rows[i].row, ev.button.x,
                                      ev.button.y)) {
                        sel = int(i);
                        if (i == 5 && !tracks.empty()) {
                            if (runTrackSelect(ren, font, settings, music, tracks))
                                changed = true;
                        } else if (i == 6) {
                            if (runCommandKeys(ren, font, settings))
                                changed = true;
                        } else if (i == 7) {
                            if (runControlKeys(ren, font, settings))
                                changed = true;
                        } else if (i == 8) {
                            settings.showUnitStanceBadges =
                                !settings.showUnitStanceBadges;
                            changed = true;
                        } else if (i == 9 && settings.showUnitStanceBadges) {
                            settings.showUnselectedStanceBadges =
                                !settings.showUnselectedStanceBadges;
                            changed = true;
                        } else if (i >= 10 && i <= 13) {
                            changeValue(settings, int(i), +1, volStep, tracks);
                            syncPlayback(int(i));
                            changed = true;
                        }
                    }
                }
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                const SDL_Scancode sc = ev.key.scancode;
                if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_BACKSPACE ||
                    sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER ||
                    sc == SDL_SCANCODE_SPACE) {
                    if (sel == 5 && !tracks.empty() &&
                        sc != SDL_SCANCODE_ESCAPE &&
                        sc != SDL_SCANCODE_BACKSPACE) {
                        if (runTrackSelect(ren, font, settings, music, tracks))
                            changed = true;
                    } else if (sel == 6 && sc != SDL_SCANCODE_ESCAPE &&
                               sc != SDL_SCANCODE_BACKSPACE) {
                        if (runCommandKeys(ren, font, settings))
                            changed = true;
                    } else if (sel == 7 && sc != SDL_SCANCODE_ESCAPE &&
                               sc != SDL_SCANCODE_BACKSPACE) {
                        if (runControlKeys(ren, font, settings))
                            changed = true;
                    } else if (sel == 8 && sc != SDL_SCANCODE_ESCAPE &&
                               sc != SDL_SCANCODE_BACKSPACE) {
                        settings.showUnitStanceBadges =
                            !settings.showUnitStanceBadges;
                        changed = true;
                    } else if (sel == 9 && settings.showUnitStanceBadges &&
                               sc != SDL_SCANCODE_ESCAPE &&
                               sc != SDL_SCANCODE_BACKSPACE) {
                        settings.showUnselectedStanceBadges =
                            !settings.showUnselectedStanceBadges;
                        changed = true;
                    } else if (sel >= 10 && sel <= 13 &&
                               sc != SDL_SCANCODE_ESCAPE &&
                               sc != SDL_SCANCODE_BACKSPACE) {
                        changeValue(settings, sel, +1, volStep, tracks);
                        syncPlayback(sel);
                        changed = true;
                    } else {
                        running = false;
                    }
                } else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                    sel = (sel + kRowCount - 1) % kRowCount;
                } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                    sel = (sel + 1) % kRowCount;
                } else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_A) {
                    changeValue(settings, sel, -1, volStep, tracks);
                    syncPlayback(sel);
                    changed = true;
                } else if (sc == SDL_SCANCODE_RIGHT || sc == SDL_SCANCODE_D) {
                    changeValue(settings, sel, +1, volStep, tracks);
                    syncPlayback(sel);
                    changed = true;
                }
            }
        }

        drawSettings(ren, font, settings, sel, tracks);
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    return changed;
}

bool runTrackSelect(SDL_Renderer* ren, br::FontAtlas& font,
                    GameSettings& settings, MusicPlayer* music,
                    const std::vector<MusicTrackInfo>& tracks) {
    if (tracks.empty()) return false;

    const int n = int(tracks.size());
    int sel = ((settings.musicTrack % n) + n) % n;
    constexpr int kVisible = 10;
    constexpr float kListW = 540.0f;
    constexpr float kItemH = 26.0f;
    constexpr float kItemGap = 5.0f;

    auto scrollFor = [&](int index) -> int {
        if (n <= kVisible) return 0;
        int s = 0;
        if (index >= kVisible) s = index - kVisible + 1;
        return SDL_clamp(s, 0, n - kVisible);
    };
    int scroll = scrollFor(sel);
    int focusedCb = -1;   // -1 — фокус на списке треков, 0..2 — на галочке
    bool changed = false;
    bool running = true;

    auto syncLoop = [&]() {
        if (music)
            music->setLoop(!settings.musicAutoNext && settings.musicLoop);
    };

    auto toggleCheckbox = [&](int c) {
        if (c == 0) settings.musicAutoNext = !settings.musicAutoNext;
        else if (c == 1) settings.musicShuffle = !settings.musicShuffle;
        else if (c == 2) settings.musicLoop = !settings.musicLoop;
        syncLoop();
        changed = true;
    };

    auto playSelected = [&](int index) {
        settings.musicTrack = index;
        settings.musicMode = 1;
        changed = true;
        if (music) {
            music->setVolume(settings.musicVolume);
            const bool loopSingle =
                !settings.musicAutoNext && settings.musicLoop;
            music->playWav(tracks[std::size_t(index)].path, loopSingle);
        }
    };

    while (running) {
        const float x0 = (float(kWidth) - kListW) / 2.0f;
        const float cbY = float(kHeight) * 0.17f;
        const float cbH = 26.0f;
        const float cbGap = 10.0f;
        const float cbW = (kListW - cbGap * 2.0f) / 3.0f;
        const SDL_FRect cbRects[3] = {
            SDL_FRect{x0, cbY, cbW, cbH},
            SDL_FRect{x0 + cbW + cbGap, cbY, cbW, cbH},
            SDL_FRect{x0 + (cbW + cbGap) * 2.0f, cbY, cbW, cbH},
        };

        const float y0 = cbY + cbH + 14.0f;
        const SDL_FRect backBtn{(float(kWidth) - 160.0f) / 2.0f,
                                float(kHeight) * 0.84f, 160.0f, 30.0f};

        std::vector<SDL_FRect> itemRects;
        for (int i = scroll; i < n && int(itemRects.size()) < kVisible; ++i) {
            const float y = y0 + float(i - scroll) * (kItemH + kItemGap);
            itemRects.push_back(SDL_FRect{x0, y, kListW, kItemH});
        }

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            SDL_ConvertEventToRenderCoordinates(ren, &ev);
            if (ev.type == SDL_EVENT_QUIT) return changed;
            if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
                const int maxScroll = std::max(0, n - kVisible);
                scroll = SDL_clamp(scroll - int(ev.wheel.y), 0, maxScroll);
                const int last = std::min(n - 1, scroll + kVisible - 1);
                sel = std::max(scroll, std::min(sel, last));
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                for (int c = 0; c < 3; ++c) {
                    if (inside(cbRects[c], ev.motion.x, ev.motion.y)) {
                        focusedCb = c;
                        break;
                    }
                }
                for (std::size_t i = 0; i < itemRects.size(); ++i) {
                    if (inside(itemRects[i], ev.motion.x, ev.motion.y)) {
                        focusedCb = -1;
                        sel = scroll + int(i);
                    }
                }
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                if (inside(backBtn, ev.button.x, ev.button.y)) {
                    running = false;
                    continue;
                }
                bool hitCb = false;
                for (int c = 0; c < 3; ++c) {
                    if (!inside(cbRects[c], ev.button.x, ev.button.y)) continue;
                    focusedCb = c;
                    toggleCheckbox(c);
                    hitCb = true;
                    break;
                }
                if (hitCb) continue;
                for (std::size_t i = 0; i < itemRects.size(); ++i) {
                    if (!inside(itemRects[i], ev.button.x, ev.button.y))
                        continue;
                    focusedCb = -1;
                    sel = scroll + int(i);
                    playSelected(sel);
                    break;
                }
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                const SDL_Scancode sc = ev.key.scancode;
                if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_BACKSPACE) {
                    running = false;
                } else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_A) {
                    focusedCb = (focusedCb < 0) ? 2 : (focusedCb + 2) % 3;
                } else if (sc == SDL_SCANCODE_RIGHT || sc == SDL_SCANCODE_D) {
                    focusedCb = (focusedCb < 0) ? 0 : (focusedCb + 1) % 3;
                } else if (sc == SDL_SCANCODE_1) {
                    focusedCb = 0;
                    toggleCheckbox(0);
                } else if (sc == SDL_SCANCODE_2) {
                    focusedCb = 1;
                    toggleCheckbox(1);
                } else if (sc == SDL_SCANCODE_3) {
                    focusedCb = 2;
                    toggleCheckbox(2);
                } else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                    if (focusedCb >= 0) {
                        focusedCb = -1;
                        sel = n - 1;
                        scroll = scrollFor(sel);
                    } else if (sel == 0) {
                        focusedCb = 0;
                    } else {
                        --sel;
                        scroll = scrollFor(sel);
                    }
                } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                    if (focusedCb >= 0) {
                        focusedCb = -1;
                    } else {
                        sel = (sel + 1) % n;
                        scroll = scrollFor(sel);
                    }
                } else if (sc == SDL_SCANCODE_RETURN ||
                           sc == SDL_SCANCODE_KP_ENTER ||
                           sc == SDL_SCANCODE_SPACE) {
                    if (focusedCb >= 0) toggleCheckbox(focusedCb);
                    else playSelected(sel);
                }
            }
        }

        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);

        const std::string title = "ВЫБОР МЕЛОДИИ";
        const int tw = font.textWidth(title, 2);
        font.draw(ren, (float(kWidth) - float(tw)) / 2.0f, float(kHeight) * 0.08f,
                  2, title, SDL_Color{255, 220, 60, 255});

        // Галочки: Автопереход, Случайный трек, Автоповтор.
        const char* cbLabels[3] = {"Автопереход", "Случайный трек", "Автоповтор"};
        const bool cbVals[3] = {settings.musicAutoNext, settings.musicShuffle,
                                settings.musicLoop};
        for (int c = 0; c < 3; ++c) {
            const SDL_FRect& r = cbRects[c];
            const bool cbFocused = (focusedCb == c);
            SDL_SetRenderDrawColor(ren, cbFocused ? 52 : 28,
                                   cbFocused ? 50 : 30, cbFocused ? 36 : 38, 255);
            SDL_RenderFillRect(ren, &r);
            SDL_SetRenderDrawColor(ren, (cbVals[c] || cbFocused) ? 255 : 110,
                                   (cbVals[c] || cbFocused) ? 220 : 110,
                                   cbVals[c] ? 60 : 110, 255);
            SDL_RenderRect(ren, &r);

            const SDL_FRect box{r.x + 6.0f, r.y + 6.0f, 14.0f, 14.0f};
            SDL_RenderRect(ren, &box);
            if (cbVals[c]) {
                const SDL_FRect fill{box.x + 3.0f, box.y + 3.0f, 8.0f, 8.0f};
                SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
                SDL_RenderFillRect(ren, &fill);
            }
            font.draw(ren, box.x + box.w + 6.0f, r.y + 9.0f, 1, cbLabels[c],
                      cbVals[c] ? SDL_Color{255, 235, 130, 255}
                                : SDL_Color{180, 180, 180, 255});
        }

        const int activeIdx = ((settings.musicTrack % n) + n) % n;
        for (std::size_t i = 0; i < itemRects.size(); ++i) {
            const int idx = scroll + int(i);
            const SDL_FRect& r = itemRects[i];
            const bool cur = (focusedCb < 0 && idx == sel);
            const bool isPlaying =
                (settings.musicMode != 2 && idx == activeIdx);
            if (cur) {
                SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
                SDL_RenderFillRect(ren, &r);
            }
            const SDL_Color c = cur ? SDL_Color{0, 0, 0, 255}
                                    : SDL_Color{230, 230, 230, 255};
            const std::string label =
                std::to_string(idx + 1) + ". " +
                tracks[std::size_t(idx)].title;
            font.draw(ren, r.x + 12.0f, r.y + 9.0f, 1, label, c);
            if (isPlaying) {
                const std::string tag = "играет";
                const int tagW = font.textWidth(tag, 1);
                const SDL_Color tc = cur ? SDL_Color{0, 0, 0, 255}
                                         : SDL_Color{140, 235, 140, 255};
                font.draw(ren, r.x + r.w - 12.0f - float(tagW), r.y + 9.0f,
                          1, tag, tc);
            }
        }

        SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
        SDL_RenderRect(ren, &backBtn);
        const std::string doneLbl = "Готово";
        const int dlw = font.textWidth(doneLbl, 1);
        font.draw(ren, backBtn.x + (backBtn.w - float(dlw)) / 2.0f,
                  backBtn.y + 11.0f, 1, doneLbl, SDL_Color{255, 220, 60, 255});

        const std::string hint =
            "стрелки/1-3: выбор и опции, пробел: включить, Esc: назад";
        const int hintW = font.textWidth(hint, 1);
        font.draw(ren, (float(kWidth) - float(hintW)) * 0.5f,
                  float(kHeight) * 0.91f, 1, hint,
                  SDL_Color{150, 150, 150, 255});
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    return changed;
}

bool runCommandKeys(SDL_Renderer* ren, br::FontAtlas& font,
                    GameSettings& settings) {
    static const char* const kSlotNames[6] = {
        "Слот 1", "Слот 2", "Слот 3", "Слот 4", "Слот 5", "Слот 6"};
    const float kListW = std::min(520.0f, float(kWidth) - 24.0f);
    constexpr float kItemH = 30.0f;
    constexpr float kItemGap = 6.0f;

    int sel = 0;
    int capturing = -1;
    bool changed = false;
    bool running = true;

    auto isPureModifier = [](SDL_Scancode sc) {
        return sc == SDL_SCANCODE_LCTRL || sc == SDL_SCANCODE_RCTRL ||
               sc == SDL_SCANCODE_LSHIFT || sc == SDL_SCANCODE_RSHIFT ||
               sc == SDL_SCANCODE_LALT || sc == SDL_SCANCODE_RALT ||
               sc == SDL_SCANCODE_LGUI || sc == SDL_SCANCODE_RGUI;
    };

    while (running) {
        const float x0 = (float(kWidth) - kListW) / 2.0f;
        const float y0 = float(kHeight) * 0.25f;
        SDL_FRect rowRects[6];
        for (int i = 0; i < 6; ++i)
            rowRects[i] = SDL_FRect{x0,
                                    y0 + float(i) * (kItemH + kItemGap),
                                    kListW, kItemH};
        const float btnW = 190.0f;
        const float btnH = 30.0f;
        const float btnGap = 24.0f;
        const float btnsX = (float(kWidth) - (btnW * 2.0f + btnGap)) / 2.0f;
        const float btnsY = float(kHeight) * 0.78f;
        const SDL_FRect resetBtn{btnsX, btnsY, btnW, btnH};
        const SDL_FRect doneBtn{btnsX + btnW + btnGap, btnsY, btnW, btnH};

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            SDL_ConvertEventToRenderCoordinates(ren, &ev);
            if (ev.type == SDL_EVENT_QUIT) return changed;

            if (capturing >= 0) {
                if (ev.type == SDL_EVENT_KEY_DOWN) {
                    const SDL_Scancode sc = ev.key.scancode;
                    if (sc == SDL_SCANCODE_ESCAPE) {
                        capturing = -1;
                    } else if (!isPureModifier(sc)) {
                        const char* rawName = SDL_GetScancodeName(sc);
                        const std::string keyName =
                            (rawName && *rawName) ? std::string(rawName)
                                                  : std::string();
                        if (!keyName.empty()) {
                            const std::string prevKey =
                                settings.commandKeys[std::size_t(capturing)];
                            for (int j = 0; j < 6; ++j) {
                                if (j != capturing &&
                                    settings.commandKeys[std::size_t(j)] ==
                                        keyName) {
                                    settings.commandKeys[std::size_t(j)] =
                                        prevKey;
                                }
                            }
                            settings.commandKeys[std::size_t(capturing)] =
                                keyName;
                            changed = true;
                        }
                        capturing = -1;
                    }
                } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                           ev.button.button == SDL_BUTTON_RIGHT) {
                    capturing = -1;
                }
                continue;
            }
            if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                for (int i = 0; i < 6; ++i)
                    if (inside(rowRects[i], ev.motion.x, ev.motion.y))
                        sel = i;
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                if (inside(doneBtn, ev.button.x, ev.button.y)) {
                    running = false;
                    continue;
                }
                if (inside(resetBtn, ev.button.x, ev.button.y)) {
                    settings.commandKeys = {"R", "T", "Y", "U", "I", "O"};
                    changed = true;
                    continue;
                }
                for (int i = 0; i < 6; ++i) {
                    if (inside(rowRects[i], ev.button.x, ev.button.y)) {
                        sel = i;
                        capturing = i;
                        break;
                    }
                }
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                const SDL_Scancode sc = ev.key.scancode;
                if (sc == SDL_SCANCODE_ESCAPE ||
                    sc == SDL_SCANCODE_BACKSPACE) {
                    running = false;
                } else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                    sel = (sel + 5) % 6;
                } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                    sel = (sel + 1) % 6;
                } else if (sc == SDL_SCANCODE_RETURN ||
                           sc == SDL_SCANCODE_KP_ENTER ||
                           sc == SDL_SCANCODE_SPACE) {
                    capturing = sel;
                }
            }
        }

        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        const std::string title = "КЛАВИШИ ПАНЕЛИ КОМАНД";
        const int tw = font.textWidth(title, 2);
        font.draw(ren, (float(kWidth) - float(tw)) / 2.0f,
                  float(kHeight) * 0.12f, 2, title,
                  SDL_Color{255, 220, 60, 255});
        for (int i = 0; i < 6; ++i) {
            const SDL_FRect& r = rowRects[i];
            const bool cur = (i == sel);
            if (cur) {
                SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
                SDL_RenderFillRect(ren, &r);
            }
            const SDL_Color c = cur ? SDL_Color{0, 0, 0, 255}
                                    : SDL_Color{230, 230, 230, 255};
            const std::string val =
                (capturing == i)
                    ? std::string("< Нажмите клавишу >")
                    : ("[" + settings.commandKeys[std::size_t(i)] + "]");
            const int vw = font.textWidth(val, 1);
            const float maxNameW = std::max(40.0f, r.w - 32.0f - float(vw));
            const std::string lbl =
                font.fitText(kSlotNames[i], maxNameW, 1, 4);
            font.draw(ren, r.x + 12.0f, r.y + 11.0f, 1, lbl, c);
            const SDL_Color vc =
                (capturing == i)
                    ? (cur ? SDL_Color{150, 20, 20, 255}
                           : SDL_Color{255, 130, 110, 255})
                    : c;
            font.draw(ren, r.x + r.w - 12.0f - float(vw), r.y + 11.0f, 1,
                      val, vc);
        }
        SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
        SDL_RenderRect(ren, &resetBtn);
        const std::string resetLbl = "По умолчанию";
        font.draw(ren,
                  resetBtn.x +
                      (resetBtn.w - float(font.textWidth(resetLbl, 1))) / 2.0f,
                  resetBtn.y + 11.0f, 1, resetLbl,
                  SDL_Color{255, 220, 60, 255});
        SDL_RenderRect(ren, &doneBtn);
        const std::string doneLbl = "Готово";
        font.draw(ren,
                  doneBtn.x +
                      (doneBtn.w - float(font.textWidth(doneLbl, 1))) / 2.0f,
                  doneBtn.y + 11.0f, 1, doneLbl,
                  SDL_Color{255, 220, 60, 255});
        const std::string hint =
            "клик/пробел: назначить клавишу, Esc: отмена";
        font.draw(ren,
                  (float(kWidth) - float(font.textWidth(hint, 1))) / 2.0f,
                  float(kHeight) * 0.87f, 1, hint,
                  SDL_Color{150, 150, 150, 255});
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    return changed;
}

bool runControlKeys(SDL_Renderer* ren, br::FontAtlas& font,
                    GameSettings& settings) {
    static const char* const kNames[8] = {
        "Камера вверх", "Камера вниз", "Камера влево",
        "Камера вправо", "Скорость: медленнее", "Скорость: быстрее",
        "Мышь: выбор", "Мышь: приказ"};
    constexpr int kTotalRows = 8;
    const float kListW = std::min(560.0f, float(kWidth) - 24.0f);
    constexpr float kItemH = 26.0f;
    constexpr float kItemGap = 5.0f;

    auto mouseLabel = [](const std::string& s) {
        if (s == "RIGHT") return std::string("ПКМ");
        if (s == "MIDDLE") return std::string("СКМ");
        return std::string("ЛКМ");
    };
    auto mouseName = [](Uint8 b) {
        if (b == SDL_BUTTON_LEFT) return std::string("LEFT");
        if (b == SDL_BUTTON_RIGHT) return std::string("RIGHT");
        if (b == SDL_BUTTON_MIDDLE) return std::string("MIDDLE");
        return std::string();
    };

    int sel = 0;
    int capturing = -1;
    bool changed = false;
    bool running = true;

    auto isPureModifier = [](SDL_Scancode sc) {
        return sc == SDL_SCANCODE_LCTRL || sc == SDL_SCANCODE_RCTRL ||
               sc == SDL_SCANCODE_LSHIFT || sc == SDL_SCANCODE_RSHIFT ||
               sc == SDL_SCANCODE_LALT || sc == SDL_SCANCODE_RALT ||
               sc == SDL_SCANCODE_LGUI || sc == SDL_SCANCODE_RGUI;
    };

    while (running) {
        const float x0 = (float(kWidth) - kListW) / 2.0f;
        const float y0 = float(kHeight) * 0.20f;
        SDL_FRect rowRects[kTotalRows];
        for (int i = 0; i < kTotalRows; ++i)
            rowRects[i] = SDL_FRect{x0,
                                    y0 + float(i) * (kItemH + kItemGap),
                                    kListW, kItemH};
        const float btnW = 190.0f;
        const float btnGap = 24.0f;
        const float btnsX = (float(kWidth) - (btnW * 2.0f + btnGap)) / 2.0f;
        const float btnsY = float(kHeight) * 0.80f;
        const SDL_FRect resetBtn{btnsX, btnsY, btnW, 30.0f};
        const SDL_FRect doneBtn{btnsX + btnW + btnGap, btnsY, btnW, 30.0f};

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            SDL_ConvertEventToRenderCoordinates(ren, &ev);
            if (ev.type == SDL_EVENT_QUIT) return changed;

            if (capturing >= 0) {
                if (ev.type == SDL_EVENT_KEY_DOWN &&
                    ev.key.scancode == SDL_SCANCODE_ESCAPE) {
                    capturing = -1;
                } else if (capturing < 6 && ev.type == SDL_EVENT_KEY_DOWN) {
                    const SDL_Scancode sc = ev.key.scancode;
                    if (!isPureModifier(sc)) {
                        const char* raw = SDL_GetScancodeName(sc);
                        const std::string name =
                            (raw && *raw) ? std::string(raw) : std::string();
                        if (!name.empty()) {
                            const std::string prev =
                                settings.cameraKeys[std::size_t(capturing)];
                            for (int j = 0; j < 6; ++j)
                                if (j != capturing &&
                                    settings.cameraKeys[std::size_t(j)] == name)
                                    settings.cameraKeys[std::size_t(j)] = prev;
                            settings.cameraKeys[std::size_t(capturing)] = name;
                            changed = true;
                        }
                        capturing = -1;
                    }
                } else if (capturing >= 6 &&
                           ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                    const std::string name = mouseName(ev.button.button);
                    if (name.empty()) continue;
                    std::string& target = (capturing == 6)
                                              ? settings.mouseSelect
                                              : settings.mouseOrder;
                    std::string& other = (capturing == 6)
                                             ? settings.mouseOrder
                                             : settings.mouseSelect;
                    if (other == name) other = target;
                    target = name;
                    changed = true;
                    capturing = -1;
                }
                continue;
            }

            if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                for (int i = 0; i < kTotalRows; ++i)
                    if (inside(rowRects[i], ev.motion.x, ev.motion.y))
                        sel = i;
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                if (inside(doneBtn, ev.button.x, ev.button.y)) {
                    running = false;
                    continue;
                }
                if (inside(resetBtn, ev.button.x, ev.button.y)) {
                    settings.cameraKeys = {"W", "S", "A", "D", "PageDown", "PageUp"};
                    settings.mouseSelect = "LEFT";
                    settings.mouseOrder = "RIGHT";
                    changed = true;
                    continue;
                }
                for (int i = 0; i < kTotalRows; ++i) {
                    if (inside(rowRects[i], ev.button.x, ev.button.y)) {
                        sel = i;
                        capturing = i;
                        break;
                    }
                }
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                const SDL_Scancode sc = ev.key.scancode;
                if (sc == SDL_SCANCODE_ESCAPE ||
                    sc == SDL_SCANCODE_BACKSPACE) {
                    running = false;
                } else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                    sel = (sel + kTotalRows - 1) % kTotalRows;
                } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                    sel = (sel + 1) % kTotalRows;
                } else if (sc == SDL_SCANCODE_RETURN ||
                           sc == SDL_SCANCODE_KP_ENTER ||
                           sc == SDL_SCANCODE_SPACE) {
                    capturing = sel;
                }
            }
        }

        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        const std::string title = "КАМЕРА, СКОРОСТЬ И МЫШЬ";
        const int tw = font.textWidth(title, 2);
        font.draw(ren, (float(kWidth) - float(tw)) / 2.0f,
                  float(kHeight) * 0.09f, 2, title,
                  SDL_Color{255, 220, 60, 255});
        for (int i = 0; i < kTotalRows; ++i) {
            const SDL_FRect& r = rowRects[i];
            const bool cur = (i == sel);
            if (cur) {
                SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
                SDL_RenderFillRect(ren, &r);
            }
            const SDL_Color c = cur ? SDL_Color{0, 0, 0, 255}
                                    : SDL_Color{230, 230, 230, 255};
            std::string val;
            if (capturing == i)
                val = "< Нажмите клавишу/кнопку >";
            else if (i < 6)
                val = "[" + settings.cameraKeys[std::size_t(i)] + "]";
            else if (i == 6)
                val = "[" + mouseLabel(settings.mouseSelect) + "]";
            else
                val = "[" + mouseLabel(settings.mouseOrder) + "]";
            const int vw = font.textWidth(val, 1);
            const float maxNameW = std::max(40.0f, r.w - 32.0f - float(vw));
            const std::string lbl =
                font.fitText(kNames[i], maxNameW, 1, 4);
            font.draw(ren, r.x + 12.0f, r.y + 9.0f, 1, lbl, c);
            const SDL_Color vc =
                (capturing == i)
                    ? (cur ? SDL_Color{150, 20, 20, 255}
                           : SDL_Color{255, 130, 110, 255})
                    : c;
            font.draw(ren, r.x + r.w - 12.0f - float(vw), r.y + 9.0f, 1,
                      val, vc);
        }
        SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
        SDL_RenderRect(ren, &resetBtn);
        const std::string resetLbl = "По умолчанию";
        font.draw(ren,
                  resetBtn.x +
                      (resetBtn.w - float(font.textWidth(resetLbl, 1))) / 2.0f,
                  resetBtn.y + 11.0f, 1, resetLbl,
                  SDL_Color{255, 220, 60, 255});
        SDL_RenderRect(ren, &doneBtn);
        const std::string doneLbl = "Готово";
        font.draw(ren,
                  doneBtn.x +
                      (doneBtn.w - float(font.textWidth(doneLbl, 1))) / 2.0f,
                  doneBtn.y + 11.0f, 1, doneLbl,
                  SDL_Color{255, 220, 60, 255});
        const std::string hint =
            "стрелки камеры фиксированы; Esc: отмена";
        font.draw(ren,
                  (float(kWidth) - float(font.textWidth(hint, 1))) / 2.0f,
                  float(kHeight) * 0.88f, 1, hint,
                  SDL_Color{150, 150, 150, 255});
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    return changed;
}

}  // namespace br
