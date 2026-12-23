// core/units — чтение каталога юнитов и вычисление номера кадра.
//
// Подробное описание формата и полей — в core/units.h и в
// port/assets/data/units_sprites.json.
//
// Зависимости: core/json.h, <cstdio>.
// Потокобезопасность: только чтение после загрузки.
#include "core/units.h"

#include "core/color.h"
#include "core/json.h"
#include "core/load_util.h"
#include "core/unit_limits.h"

namespace br {

namespace {

// Читает целое поле объекта; при отсутствии возвращает значение по умолчанию.
int fieldInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

// Читает строковое поле объекта.
std::string fieldStr(const json::Value& obj, const char* key) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

// Читает число с плавающей точкой; при отсутствии возвращает fallback.
double fieldNum(const json::Value& obj, const char* key, double fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asNumber(fallback) : fallback;
}

// Читает логическое поле объекта.
bool fieldBool(const json::Value& obj, const char* key, bool fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asBool(fallback) : fallback;
}

}  // namespace

const UnitSprite* UnitCatalog::byId(int id) const {
    if (id >= 0 && std::size_t(id) < indexById.size()) {
        const int idx = indexById[std::size_t(id)];
        if (idx >= 0 && std::size_t(idx) < units.size() &&
            units[std::size_t(idx)].id == id)
            return &units[std::size_t(idx)];
    }
    for (const UnitSprite& u : units) {
        if (u.id == id) return &u;
    }
    return nullptr;
}

tl::expected<UnitCatalog, LoadError> loadUnitCatalog(
    const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;
    UnitCatalog out;

    auto bad = [&](std::string msg) {
        const std::string prefix = path + ": ";
        if (msg.compare(0, prefix.size(), prefix) == 0)
            msg = msg.substr(prefix.size());
        std::string field = "units";
        const std::size_t idPos = msg.find("id=");
        if (idPos != std::string::npos) {
            std::size_t p = idPos + 3;
            const std::size_t b = p;
            while (p < msg.size() && msg[p] >= '0' && msg[p] <= '9') ++p;
            if (p > b) field = msg.substr(b, p - b);
        }
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        std::move(field), std::move(msg)});
    };

    if (!root.isObject()) return bad(path + ": ожидался объект верхнего уровня");

    out.tickHz = fieldInt(root, "tick_hz", 50);
    if (out.tickHz <= 0) out.tickHz = 50;

    // Палитры сторон: если заданы в данных, читаем; иначе остаются значения
    // по умолчанию из структуры.
    if (const json::Value* pal = root.find("palettes")) {
        const char* keys[4] = {"humans", "kungi", "prisoners", "allies"};
        for (int i = 0; i < 4; ++i) {
            const json::Value* side = pal->find(keys[i]);
            if (!side) continue;
            if (const json::Value* ink = side->find("ink"))
                out.palettes[i].ink = parseColor(ink->asString(), out.palettes[i].ink);
            if (const json::Value* paper = side->find("paper"))
                out.palettes[i].paper = parseColor(paper->asString(), out.palettes[i].paper);
            // Оттенок для цветных PNG: [r,g,b].
            if (const json::Value* tint = side->find("tint")) {
                if (tint->isArray() && tint->items().size() >= 3) {
                    // Компоненты проверяем до сдвига: значение вне 0..255
                    // иначе залезло бы в соседний канал (300 << 16).
                    int r = 255;
                    int g = 255;
                    int b = 255;
                    if (json::intInRange(tint->items()[0], 0, 255, r) &&
                        json::intInRange(tint->items()[1], 0, 255, g) &&
                        json::intInRange(tint->items()[2], 0, 255, b)) {
                        out.palettes[i].tint =
                            (std::uint32_t(r) << 16) |
                            (std::uint32_t(g) << 8) | std::uint32_t(b);
                    }
                }
            }
        }
    }

    const json::Value* units = root.find("units");
    if (!units || !units->isArray()) return bad(path + ": нет массива units");
    if (units->items().empty()) return bad(path + ": пустой массив units");

    out.units.clear();
    out.units.reserve(units->items().size());

    for (const json::Value& item : units->items()) {
        if (!item.isObject()) return bad(path + ": элемент units не объект");

        UnitSprite u;
        u.id = fieldInt(item, "id", -1);
        u.name = fieldStr(item, "name");
        u.role = fieldStr(item, "role");
        u.sheet = fieldStr(item, "sheet");
        u.png = fieldStr(item, "png");

        u.offset = fieldInt(item, "offset", 0);
        u.cols = fieldInt(item, "cols", 2);
        u.rows = fieldInt(item, "rows", 16);
        u.width = fieldInt(item, "width", u.cols * 8);
        u.height = fieldInt(item, "height", u.rows);
        u.frameBytes = fieldInt(item, "frame_bytes", u.cols * u.rows * 2);

        u.frames = fieldInt(item, "frames", 0);
        u.directions = fieldInt(item, "directions", 8);
        u.steps = fieldInt(item, "steps", 2);
        u.attackFrames = fieldInt(item, "attack_frames", 0);
        u.stepTicks = fieldInt(item, "step_ticks", 6);
        u.attackTicks = fieldInt(item, "attack_ticks", 10);
        u.animFps = fieldNum(item, "anim_fps", 50.0 / (u.stepTicks > 0 ? u.stepTicks : 6));

        u.moveSpeed = fieldInt(item, "move_speed", 2);
        u.moveDiag = fieldInt(item, "move_diag", u.moveSpeed);
        u.moveTicksPerPixel = fieldInt(item, "move_ticks_per_px",
                                       u.moveSpeed > 0 ? 16 / u.moveSpeed : 8);

        // Рабочие: в кого превращается юнит, несущий груз.
        u.carryWood = fieldInt(item, "carry_wood", -1);
        u.carryMoney = fieldInt(item, "carry_money", -1);

        // Конница: таблица скорости по уровням технологии.
        if (const json::Value* tech = item.find("speed_by_tech")) {
            if (tech->isArray()) {
                for (const json::Value& lvl : tech->items()) {
                    const int level = fieldInt(lvl, "level", -1);
                    if (level < 0 || level > 3) continue;
                    u.techSpeedH[level] = fieldInt(lvl, "speed", 2);
                    u.techSpeedD[level] = fieldInt(lvl, "diag", 2);
                    u.techSpeed = true;
                }
            }
        }

        // Крупный спрайт: 24 px по ширине (3 байтовые колонки) или выше
        // 16 px. Раньше смотрели только rows > 16, и существа 3×2
        // (костолом, демон, стеногрыз) ошибочно считались мелкими.
        u.big = fieldBool(item, "big", u.cols > 2 || u.rows > 16);

        // Проверки: без них ошибка в данных проявится мусором на экране.
        if (u.id < 0 || u.id >= kMaxUnitTypes)
            return bad(path + ": у юнита нет корректного id (0.." +
                   std::to_string(kMaxUnitTypeId) + ")");
        if (u.name.empty()) return bad(path + ": у юнита без названия id=" +
                                     std::to_string(u.id));
        if (u.sheet.empty() && u.png.empty())
            return bad(path + ": у юнита id=" + std::to_string(u.id) +
                   " не указан ни лист, ни png");
        if (u.cols <= 0 || u.rows <= 0) return bad(path + ": у юнита id=" +
                                              std::to_string(u.id) + " неверные размеры");
        if (u.frameBytes != u.cols * u.rows * 2)
            return bad(path + ": у юнита id=" + std::to_string(u.id) +
                   " frame_bytes не совпал с cols*rows*2");
        if (u.frames <= 0) return bad(path + ": у юнита id=" + std::to_string(u.id) +
                                     " нет кадров");
        if (u.directions <= 0 || u.steps <= 0)
            return bad(path + ": у юнита id=" + std::to_string(u.id) +
                   " неверные directions или steps");
        if (u.stepTicks <= 0) u.stepTicks = 1;
        // Скорость перемещения по оригиналу — 1..4; вне диапазона чиним,
        // а не падаем: данные править будет человек.
        if (u.moveSpeed < 1) u.moveSpeed = 1;
        if (u.moveSpeed > 4) u.moveSpeed = 4;
        if (u.moveDiag < 1) u.moveDiag = u.moveSpeed;
        if (u.moveDiag > 4) u.moveDiag = 4;
        if (u.moveTicksPerPixel <= 0) u.moveTicksPerPixel = 16 / u.moveSpeed;

        out.units.push_back(std::move(u));
    }
    out.indexById.assign(kMaxUnitTypes, -1);
    for (std::size_t i = 0; i < out.units.size(); ++i) {
        const int id = out.units[i].id;
        if (id >= 0 && id < kMaxUnitTypes)
            out.indexById[std::size_t(id)] = int(i);
    }
    return out;
}


int unitFrameIndex(const UnitSprite& u, int direction, int step, bool attacking) {
    const int dirs = u.directions > 0 ? u.directions : 8;
    const int steps = u.steps > 0 ? u.steps : 1;
    if (direction < 0) direction = 0;

    const int total = u.frames;
    if (attacking && u.attackFrames > 0) {
        int f = dirs * steps + (direction % dirs);
        if (f >= total) f = total - 1;
        return f;
    }
    int f = (direction % dirs) * steps + (step % steps);
    if (f >= total) f = f % total;
    return f;
}

int unitSpriteDirection(int direction) {
    constexpr int kDirs = 8;
    return ((direction % kDirs) + kDirs) % kDirs;
}

}  // namespace br
