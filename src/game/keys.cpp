// game/keys — настройка клавиш из файла: реализация.
//
// Подробное описание — в game/keys.h.
//
// Зависимости: SDL3, core/json.h.
#include "game/keys.h"

#include <SDL3/SDL.h>

#include "core/json.h"

namespace br {

namespace {

// Привязывает список имён клавиш к команде.
//
// Логика: каждое имя переводится в скан-код; неизвестное имя попадает в
// предупреждения. Если список пуст, у команды остаётся прежнее значение.
//
// Вход: obj — объект JSON; key — имя поля; out — команда; warnings.
void bindList(const json::Value& obj, const char* key, KeyBinding& out,
              std::vector<std::string>* warnings) {
    const json::Value* list = obj.find(key);
    if (!list) return;
    if (!list->isArray()) {
        if (warnings) warnings->push_back(std::string(key) + ": ожидался массив");
        return;
    }
    KeyBinding binding;
    for (const json::Value& item : list->items()) {
        const std::string name = item.asString();
        const SDL_Scancode sc = SDL_GetScancodeFromName(name.c_str());
        if (sc == SDL_SCANCODE_UNKNOWN) {
            if (warnings)
                warnings->push_back(std::string(key) + ": неизвестная клавиша " + name);
            continue;
        }
        binding.keys.push_back(sc);
    }
    if (!binding.keys.empty()) out = std::move(binding);
}

// Привязывает список имён к команде по имени поля.
void bindInto(const json::Value& obj, const char* key, KeyBinding& out,
              std::vector<std::string>* warnings) {
    bindList(obj, key, out, warnings);
}

// Разбирает массив имён клавиш в девять групп.
//
// Вход: obj; key — имя поля; out[9] — группы; warnings.
void bindGroupSlots(const json::Value& obj, const char* key, KeyBinding out[10],
                    std::vector<std::string>* warnings) {
    const json::Value* list = obj.find(key);
    if (!list || !list->isArray()) return;
    KeyBinding tmp[10];
    int n = 0;
    for (const json::Value& item : list->items()) {
        if (n >= 10) break;
        const std::string name = item.asString();
        const SDL_Scancode sc = SDL_GetScancodeFromName(name.c_str());
        if (sc == SDL_SCANCODE_UNKNOWN) {
            if (warnings)
                warnings->push_back(std::string(key) + ": неизвестная клавиша " + name);
            continue;
        }
        tmp[n].keys = {sc};
        ++n;
    }
    for (int i = 0; i < n; ++i) out[i] = tmp[i];
}

void bindCommandSlots(const json::Value& obj, const char* key,
                      KeyBinding out[6], std::vector<std::string>* warnings) {
    const json::Value* list = obj.find(key);
    if (!list || !list->isArray()) return;
    KeyBinding tmp[6];
    int n = 0;
    for (const json::Value& item : list->items()) {
        if (n >= 6) break;
        const std::string name = item.asString();
        const SDL_Scancode sc = SDL_GetScancodeFromName(name.c_str());
        if (sc == SDL_SCANCODE_UNKNOWN) {
            if (warnings)
                warnings->push_back(std::string(key) + ": неизвестная клавиша " + name);
            continue;
        }
        tmp[n].keys = {sc};
        ++n;
    }
    for (int i = 0; i < n; ++i) out[i] = tmp[i];
}

// Модификатор группы по имени: CTRL, SHIFT, ALT, NONE.
SDL_Keymod parseModifier(const std::string& s) {
    if (s == "CTRL" || s == "CTRL+") return SDL_KMOD_CTRL;
    if (s == "SHIFT") return SDL_KMOD_SHIFT;
    if (s == "ALT") return SDL_KMOD_ALT;
    return SDL_KMOD_NONE;
}

// Кнопка мыши по имени: LEFT, RIGHT, MIDDLE. 0 — неизвестно.
Uint8 parseMouseButton(const std::string& s) {
    if (s == "LEFT") return SDL_BUTTON_LEFT;
    if (s == "RIGHT") return SDL_BUTTON_RIGHT;
    if (s == "MIDDLE") return SDL_BUTTON_MIDDLE;
    return 0;
}

}  // namespace

bool KeyBinding::anyDown(const bool* state) const {
    if (!state) return false;
    for (int sc : keys)
        if (sc >= 0 && sc < SDL_SCANCODE_COUNT && state[sc])
            return true;
    return false;
}

bool KeyBinding::matches(int scancode) const {
    for (int sc : keys)
        if (sc == scancode) return true;
    return false;
}

// Значения по умолчанию. Описание — в keys.h.
KeyConfig defaultKeys() {
    KeyConfig k;
    k.camUp.keys = {SDL_SCANCODE_UP, SDL_SCANCODE_W};
    k.camDown.keys = {SDL_SCANCODE_DOWN, SDL_SCANCODE_S};
    k.camLeft.keys = {SDL_SCANCODE_LEFT, SDL_SCANCODE_A};
    k.camRight.keys = {SDL_SCANCODE_RIGHT, SDL_SCANCODE_D};
    k.speedDown.keys = {SDL_SCANCODE_PAGEDOWN};
    k.speedUp.keys = {SDL_SCANCODE_PAGEUP};
    k.quit.keys = {SDL_SCANCODE_ESCAPE};
    k.stop.keys = {SDL_SCANCODE_X};
    k.harvestWood.keys = {SDL_SCANCODE_H};
    k.harvestMine.keys = {SDL_SCANCODE_G};
    k.zoomIn.keys = {SDL_SCANCODE_EQUALS, SDL_SCANCODE_KP_PLUS};
    k.zoomOut.keys = {SDL_SCANCODE_MINUS, SDL_SCANCODE_KP_MINUS};
    k.nextTrack.keys = {SDL_SCANCODE_M};
    k.musicStop.keys = {SDL_SCANCODE_N};
    k.build.keys = {SDL_SCANCODE_B};
    k.research.keys = {};   // R освобождён под 1-й слот панели команд
    const SDL_Scancode cmdKeys[6] = {
        SDL_SCANCODE_R, SDL_SCANCODE_T, SDL_SCANCODE_Y,
        SDL_SCANCODE_U, SDL_SCANCODE_I, SDL_SCANCODE_O};
    for (int i = 0; i < 6; ++i) k.commandSlots[i].keys = {cmdKeys[i]};
    k.researchScreen.keys = {SDL_SCANCODE_TAB};
    k.debugMenu.keys = {SDL_SCANCODE_GRAVE};
    k.help.keys = {SDL_SCANCODE_F1};
    k.briefing.keys = {SDL_SCANCODE_F2};
    k.saveGame.keys = {SDL_SCANCODE_F5};
    k.loadGame.keys = {SDL_SCANCODE_F6};
    for (int i = 0; i < 9; ++i)
        k.groupSlots[i].keys = {SDL_Scancode(SDL_SCANCODE_1 + i)};
    k.groupSlots[9].keys = {SDL_SCANCODE_0};
    k.groupModifier = SDL_KMOD_CTRL;
    k.mouseSelect = SDL_BUTTON_LEFT;
    k.mouseOrder = SDL_BUTTON_RIGHT;
    return k;
}

// Загрузка настроек. Описание — в keys.h.
std::string loadKeys(const std::string& path, KeyConfig& out,
                     std::vector<std::string>* warnings) {
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return err;
    if (!root.isObject()) return path + ": ожидался объект верхнего уровня";

    const json::Value* bindings = root.find("bindings");
    if (!bindings || !bindings->isObject())
        return path + ": нет объекта bindings";

    KeyConfig k = out;   // незаданные команды остаются прежними
    bindInto(*bindings, "camera_up", k.camUp, warnings);
    bindInto(*bindings, "camera_down", k.camDown, warnings);
    bindInto(*bindings, "camera_left", k.camLeft, warnings);
    bindInto(*bindings, "camera_right", k.camRight, warnings);
    bindInto(*bindings, "speed_down", k.speedDown, warnings);
    bindInto(*bindings, "speed_up", k.speedUp, warnings);
    bindInto(*bindings, "quit", k.quit, warnings);
    bindInto(*bindings, "stop", k.stop, warnings);
    bindInto(*bindings, "harvest_wood", k.harvestWood, warnings);
    bindInto(*bindings, "harvest_mine", k.harvestMine, warnings);
    bindInto(*bindings, "zoom_in", k.zoomIn, warnings);
    bindInto(*bindings, "zoom_out", k.zoomOut, warnings);
    bindInto(*bindings, "next_track", k.nextTrack, warnings);
    bindInto(*bindings, "music_stop", k.musicStop, warnings);
    bindInto(*bindings, "build", k.build, warnings);
    bindInto(*bindings, "research", k.research, warnings);
    bindInto(*bindings, "research_screen", k.researchScreen, warnings);
    bindInto(*bindings, "debug_menu", k.debugMenu, warnings);
    bindInto(*bindings, "help", k.help, warnings);
    bindInto(*bindings, "briefing", k.briefing, warnings);
    bindInto(*bindings, "save_game", k.saveGame, warnings);
    bindInto(*bindings, "load_game", k.loadGame, warnings);
    bindGroupSlots(*bindings, "group_slots", k.groupSlots, warnings);
    bindCommandSlots(*bindings, "command_slots", k.commandSlots, warnings);
    if (const json::Value* m = bindings->find("group_modifier"))
        k.groupModifier = std::uint16_t(parseModifier(m->asString()));
    if (const json::Value* b = bindings->find("mouse_select")) {
        const Uint8 v = parseMouseButton(b->asString());
        if (v) k.mouseSelect = v;
    }
    if (const json::Value* b = bindings->find("mouse_order")) {
        const Uint8 v = parseMouseButton(b->asString());
        if (v) k.mouseOrder = v;
    }
    out = std::move(k);
    return {};
}

void applyCustomCommandKeys(KeyConfig& cfg,
                            const std::array<std::string, 6>& keyNames) {
    for (int i = 0; i < 6; ++i) {
        const SDL_Scancode sc =
            SDL_GetScancodeFromName(keyNames[std::size_t(i)].c_str());
        if (sc != SDL_SCANCODE_UNKNOWN)
            cfg.commandSlots[i].keys = {sc};
    }
}

void applyCustomControlKeys(KeyConfig& cfg,
                            const std::array<std::string, 6>& cameraKeys,
                            const std::string& mouseSelect,
                            const std::string& mouseOrder) {
    static const SDL_Scancode kArrow[4] = {
        SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT,
        SDL_SCANCODE_RIGHT};
    KeyBinding* binds[6] = {&cfg.camUp, &cfg.camDown, &cfg.camLeft,
                            &cfg.camRight, &cfg.speedDown, &cfg.speedUp};
    for (int i = 0; i < 6; ++i) {
        const SDL_Scancode sc =
            SDL_GetScancodeFromName(cameraKeys[std::size_t(i)].c_str());
        binds[i]->keys.clear();
        if (sc != SDL_SCANCODE_UNKNOWN) binds[i]->keys.push_back(sc);
        if (i < 4) binds[i]->keys.push_back(kArrow[i]);
    }
    const Uint8 left = parseMouseButton(mouseSelect);
    const Uint8 right = parseMouseButton(mouseOrder);
    if (left) cfg.mouseSelect = left;
    if (right) cfg.mouseOrder = right;
}

bool DebugMenuGesture::press(std::uint64_t nowMs) {
    if (presses > 0 &&
        (nowMs < lastMs || nowMs - lastMs > 2000))
        presses = 0;
    lastMs = nowMs;
    ++presses;
    if (presses < 5) return false;
    reset();
    return true;
}

void DebugMenuGesture::reset() {
    presses = 0;
    lastMs = 0;
}

}  // namespace br
