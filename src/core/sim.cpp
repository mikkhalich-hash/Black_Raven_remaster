// core/sim — состояние игры и шаг симуляции: реализация.
//
// Подробное описание — в core/sim.h.
//
// Зависимости: core/content.h, core/map.h, core/path.h, core/rules.h.
#include "core/sim.h"

#include "core/group.h"
#include "core/sim_internal.h"
#include "core/sim_ai.h"

#include <cstdio>
#include <cstdlib>

namespace br {

namespace {

// Хеш строки — зерно ГПСЧ по умолчанию. Одинаковое имя миссии даёт
// одинаковый прогон, разные миссии — разные.
std::uint32_t hashText(const std::string& text) {
    std::uint32_t h = 2166136261u;   // FNV-1a
    for (char c : text) {
        h ^= std::uint8_t(c);
        h *= 16777619u;
    }
    return h ? h : 1u;
}

// Ищет здание по номеру тайла центра.
const BuildingInfo* buildingByTile(const Rules& rules, int tile) {
    for (const BuildingInfo& b : rules.buildings)
        if (b.tile == tile) return &b;
    return nullptr;
}

// Ищет ближайшую свободную клетку вокруг заданной.
//
// Логика: обход кольцами до радиуса 6. Возвращает true, если нашлась.
bool findFreeNear(const PathGrid& grid, int x, int y, int& outX, int& outY) {
    for (int r = 1; r <= 6; ++r) {
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (std::abs(dx) != r && std::abs(dy) != r) continue;
                const int nx = x + dx;
                const int ny = y + dy;
                if (!grid.free(nx, ny)) continue;
                outX = nx;
                outY = ny;
                return true;
            }
        }
    }
    return false;
}

// Экранирует строку для вывода в JSON.
//
// Нужно для снапшота: имена зон и текст триггеров приходят из данных уровня
// и могут содержать кавычки, обратную косую черту и управляющие символы,
// иначе дамп перестаёт быть корректным JSON.
std::string jsonEscape(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 2);
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(
                        buf, sizeof buf, "\\u%04x",
                        unsigned(static_cast<unsigned char>(c)));
                    out += buf;
                } else {
                    out.push_back(c);
                }
        }
    }
    return out;
}

}  // namespace

std::uint32_t nextRandom(SimState& state) {
    // xorshift32: три сдвига и три исключающих или. Ноль недопустим,
    // поэтому состояние при инициализации не может быть нулём.
    std::uint32_t x = state.rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state.rng = x ? x : 1u;
    return state.rng;
}

int randomBelow(SimState& state, int bound) {
    if (bound <= 0) return 0;
    return int(nextRandom(state) % std::uint32_t(bound));
}

SimState initSim(const Content& content, std::uint32_t seed) {
    SimState sim;
    const MapData& map = content.map;

    // Зерно: заданное или из имени миссии.
    if (seed != 0) {
        sim.rng = seed;
    } else {
        const std::string name = jsonString(map.missionJson, "name");
        sim.rng = hashText(name.empty() ? std::string("mission") : name);
    }

    // Сетка проходимости: по ней ходят юниты.
    sim.grid = makePathGrid(map, content.terrain);
    sim.corpses = content.corpses;

    // Зоны и триггеры миссии: карта только читается, а флаг срабатывания
    // меняется в процессе игры, поэтому берём копию.
    sim.zones = map.zones;
    sim.triggers = map.triggers;
    sim.outcome = MissionOutcome::None;

    // ИИ включается только для кампании (JSON-уровни). Обычные .brmap
    // остаются «спокойными»: так работают тесты, редактор и отладка.
    sim.aiEnabled = content.levelFile.fromJson ? 1 : 0;
    sim.aiDifficult = content.levelFile.difficult > 0 ? 1 : 0;
    sim.aiLevTyp = content.limits.valid ? content.limits.levTyp : 0;
    // Глобальная агрессия ИИ: норма — 100%, сложная — 125%. Значения
    // уровня (levMAX/levDEL/lev1ST) при этом не меняются.
    for (int s = 0; s < 2; ++s)
        sim.ai[s].aggressionPercent = sim.aiDifficult ? 125 : 100;
    sim.playerSide = content.mission.human;
    int firstWave = (content.limits.valid && content.limits.lev1st > 0)
                        ? content.limits.lev1st
                        : 0;
    // UP_DIF (Глава 08 §7): на высокой сложности задержка первой волны.
    if (sim.aiDifficult) firstWave = (firstWave >> 1) + (firstWave >> 2);
    // P5: таймер волны — у каждой AI-стороны свой. В кампании AI одна,
    // в демо-битве (playerSide < 0) — обе.
    for (int s = 0; s < 2; ++s)
        if (s != sim.playerSide) sim.ai[s].waveTimer = firstWave * 8;
    sim.endCondition = sim.aiEnabled ? content.levelFile.end
                                     : EndCondition::Standard;
    // Сколько врагов было на старте: нужно, чтобы «стандартная» победа не
    // срабатывала мгновенно на картах без противника.
    for (const UnitRecord& rec : content.map.units)
        if (int(rec.owner) != sim.playerSide && int(rec.owner) != 2)
            ++sim.enemiesAtStart;
    for (const BuildingBlock& blk : content.buildings) {
        const int tile = content.map.tile(std::uint16_t(blk.cx),
                                          std::uint16_t(blk.cy));
        if (const BuildingInfo* info = buildingByTile(content.rules, tile))
            if (info->owner != sim.playerSide && info->key != "mine")
                ++sim.enemiesAtStart;
    }

    // Точка сбора ИИ определяется ниже, после заполнения sim.buildings.

    // Стартовые уровни исследований из секции LEVEL (hARC, hBLADE, ...):
    // в оригинале это состояние на начало миссии, а не предел.
    // Техпрофиль ИИ берётся из k*-блока (sides[1]) — см. limitsIndexForSide.
    if (content.limits.valid) {
        for (int i = 0; i < 2; ++i) {
            const SideLimits& s = content.limits.sides[i];
            const SideLimits& profile =
                content.limits.sides[limitsIndexForSide(i, sim.playerSide)];
            // Оригинальный cARC: блок h* принадлежит игроку независимо от
            // MASTER, k* — компьютеру. Для остальных веток/profile решает
            // limitsIndexForSide; их отдельный аудит в этап 4 не входит.
            sim.research[i].archer = i == sim.playerSide
                                         ? content.limits.sides[0].archer
                                         : profile.archer;
            sim.research[i].blade = profile.blade;
            sim.research[i].shield = profile.shield;
            sim.research[i].horse = profile.horse;
            // hmaxC/hmaxW — предел ветки. Обычно игрок начинает без
            // заклинаний и покупает их в церкви/башне; миссия может явно
            // выдать стартовые уровни через start.known_spells (0..3).
            // AI исследование не покупает, поэтому его research остаётся
            // равным k*-пределу (как доступный уровень его магии для
            // orderSpell).
            if (i == sim.playerSide) {
                sim.research[i].cleric = std::min(
                    profile.maxCleric,
                    std::max(0, content.levelFile.knownCleric));
                sim.research[i].wizard = std::min(
                    profile.maxWizard,
                    std::max(0, content.levelFile.knownWizard));
            } else {
                sim.research[i].cleric = profile.maxCleric;
                sim.research[i].wizard = profile.maxWizard;
            }
            // В оригинале ветки «Развитие» не было: доступ к продвинутым
            // зданиям задавался hmaxB2/kmaxB2. Чтобы не ломать экономику
            // 32 оригинальных миссий лишними 3500 золота, стартовый уровень
            // development выводится из maxB2 (0->0, 1->1, 2->2, 3..4->3).
            // [ОТСТУПЛЕНИЕ ОТ ОРИГИНАЛА / АРХИТЕКТУРНАЯ ПРЕДПОСЫЛКА]
            // В оригинале ветки development не было: доступ к продвинутым
            // постройкам задавался hmaxB2/kmaxB2 (0..4) и наличием лесопилки.
            // В PC-ремастере ветка development (уровни 1..3) требует
            // 500 + 1000 + 2000 = 3500 золота и 540 тиков. Чтобы не ломать
            // экономику 32 оригинальных миссий, стартовый уровень выводится
            // из maxB2: 0->0, 1->1, 2->2, 3..4->3.
            // Для кастомных карт без LEVEL ветку можно изучать с нуля.
            // При появлении явного поля development в JSON уровня приоритет
            // следует отдавать ему, оставляя формулу ниже как fallback.
            // maxB2 — лимит строительства, он берётся из блока
            // стороны-владельца (sides[i]), а не из техпрофиля.
            sim.research[i].development = (s.maxB2 >= 3) ? 3 : s.maxB2;
        }
    }

    // Ресурсы сторон: по одному набору на сторону.
    sim.pools.clear();
    const int sides = 2;
    for (int i = 0; i < sides; ++i) sim.pools.emplace_back(content.resources, sides);

    // Стартовые ресурсы: JSON-уровень либо MISSION.start из .brmap.
    int startMoney = content.levelFile.valid ? content.levelFile.startMoney : 0;
    int startWood = content.levelFile.valid ? content.levelFile.startWood : 0;
    if (!content.levelFile.fromJson && !map.missionJson.empty()) {
        // В .brmap BCD-массив start.money / start.wood.
        auto parseBcdArray = [](const std::string& text, const char* key) {
            const std::size_t pos =
                text.find(std::string("\"") + key + "\"");
            if (pos == std::string::npos) return 0;
            const std::size_t br = text.find('[', pos);
            const std::size_t end = text.find(']', br);
            if (br == std::string::npos || end == std::string::npos) return 0;
            int val = 0;
            for (std::size_t i = br + 1; i < end; ++i) {
                const char c = text[i];
                if (c >= '0' && c <= '9') val = val * 10 + (c - '0');
            }
            return val;
        };
        startMoney = parseBcdArray(map.missionJson, "money");
        startWood = parseBcdArray(map.missionJson, "wood");
    }
    const int playerSide = sim.playerSide;
    if (playerSide >= 0 && playerSide < sides) {
        if (const int money = content.resources.indexOfRole("money");
            money >= 0 && startMoney > 0)
            sim.pools[std::size_t(playerSide)].add(playerSide, money,
                                                   startMoney);
        if (const int wood = content.resources.indexOfRole("wood");
            wood >= 0 && startWood > 0)
            sim.pools[std::size_t(playerSide)].add(playerSide, wood,
                                                   startWood);
    }

    // Юниты из карты.
    sim.units.reserve(map.units.size());
    for (const UnitRecord& rec : map.units) {
        UnitState u;
        u.id = sim.nextUnitId++;
        u.type = rec.type;
        u.owner = rec.owner;
        u.x = cellCenter(rec.x);
        u.y = cellCenter(rec.y);
        // Направление: из карты, а если там 0 (значение по умолчанию) —
        // случайное. В оригинале NEWHER (WLIE.A80) всегда выдаёт
        // RND & 7: новые юниты смотрят в разные стороны.
        u.direction = (rec.direction & 7);
        if (u.direction == 0) u.direction = randomBelow(sim, 8);

        // Если юнит стоит в непроходимой клетке (например, внутри здания),
        // выталкиваем его на ближайшую свободную: иначе он не виден и не
        // может выйти.
        if (!sim.grid.free(rec.x, rec.y)) {
            int nx = 0;
            int ny = 0;
            if (findFreeNear(sim.grid, rec.x, rec.y, nx, ny)) {
                u.x = cellCenter(nx);
                u.y = cellCenter(ny);
                sim.events.push_back("юнит " + std::to_string(u.id) +
                                     " перенесён из (" + std::to_string(rec.x) +
                                     "," + std::to_string(rec.y) + ") в (" +
                                     std::to_string(nx) + "," + std::to_string(ny) +
                                     ")");
            }
        }
        u.level = rec.level;

        if (const UnitStats* st = content.rules.unit(rec.type)) {
            u.hp = st->health;
            u.mana = st->mana;
            u.defense = st->defense;
        } else {
            // Тип без правил — юнит всё равно нужен на карте, иначе
            // расстановка разъедется. Здоровье ставим минимальное.
            u.hp = 1;
        }

        // Роли ИИ: рабочие — добытчики, военные — охрана у домашней точки.
        if (u.owner != sim.playerSide) {
            u.homeX = u.x / kCellUnits;
            u.homeY = u.y / kCellUnits;
            const UnitSprite* sp = content.catalog.byId(rec.type);
            const std::string role = sp ? sp->role : std::string();
            if (role == "worker") {
                // P4.2: стартовый тип задаёт профессию, как NEWenm:
                // 0/9 — ремонтник, 1/10 — лесоруб, 2/11 — рудокоп.
                // NEWenm сбрасывает «грузовой» тип 1/2/10/11 на пустой
                // 0/9: иначе рабочий стартует со спрайтом несущего, а
                // isCarryingCargo() считает его гружёным при carryAmount==0.
                const int baseType = (rec.type >= 9) ? rec.type - 9 : rec.type;
                const int emptyType = (rec.type >= 9) ? 9 : 0;
                if (baseType == 1) {
                    u.aiRole = AiRole::Lumberjack;
                    u.type = emptyType;
                } else if (baseType == 2) {
                    u.aiRole = AiRole::Miner;
                    u.type = emptyType;
                } else {
                    u.aiRole = AiRole::Builder;
                }
            } else if (role == "priest") {
                u.aiRole = AiRole::ClericGuard;
            } else if (role == "wizard") {
                u.aiRole = AiRole::WizardGuard;
            } else {
                u.aiRole = AiRole::Guard;
            }
        }
        sim.units.push_back(u);
    }

    // Здания из клеток карты. Блоки уже собраны при загрузке содержания
    // (content.buildings), повторно карту не сканируем.
    const std::vector<BuildingBlock>& blocks = content.buildings;
    sim.buildings.reserve(blocks.size());
    for (const BuildingBlock& blk : blocks) {
        const int tile = map.tile(std::uint16_t(blk.cx), std::uint16_t(blk.cy));
        const BuildingInfo* info = buildingByTile(content.rules, tile);

        BuildingState b;
        b.id = sim.nextBuildingId++;
        b.cx = blk.cx;
        b.cy = blk.cy;
        b.size = blk.size;
        b.type = info ? info->id : -1;
        b.owner = info ? info->owner : 2;
        b.hp = info ? info->health : 0;
        b.buildProgress = 0;
        // Шахты получают запас золота: из JSON-уровня (datMIN конкретной
        // шахты), иначе общий запас из resources.json.
        if (info && info->key == "mine") {
            b.stock = content.resources.mineStockTrips;
            for (const MineStock& ms : map.mineStocks) {
                if (ms.x == blk.cx && ms.y == blk.cy) {
                    b.stock = ms.trips;
                    break;
                }
            }
        }
        sim.buildings.push_back(b);
    }

    // Точка сбора ИИ: pntX/pntY из LEVEL, иначе центр главного здания.
    // Важно: sim.buildings уже заполнен выше. P5: у каждой AI-стороны своя.
    for (int s = 0; s < 2; ++s) {
        if (s == sim.playerSide) continue;
        if (content.limits.valid && content.limits.pntX >= 0 &&
            content.limits.pntY >= 0) {
            sim.ai[s].rallyX = content.limits.pntX;
            sim.ai[s].rallyY = content.limits.pntY;
            continue;
        }
        for (const BuildingState& b : sim.buildings) {
            if (!b.alive || b.owner != s) continue;
            const BuildingInfo* info = content.rules.building(b.type);
            if (info && (info->key == "main" || info->key == "main_kungi")) {
                sim.ai[s].rallyX = b.cx;
                sim.ai[s].rallyY = b.cy;
                break;
            }
        }
    }

    sim.valid = true;
    sim.rebuildOccupancy();
    return sim;
}

// Полностью останавливает юнита: снимает движение, цель, добычу и ответ.
//
// Вход: state; unitId. Выход: нет.
void orderStop(SimState& state, int unitId) {
    UnitState* u = state.findUnit(unitId);
    if (!u) return;
    cancelPendingSpell(*u);
    if (u->buildType >= 0)
        handoffPrimaryBuilder(
            state, u->id, u->buildId,
            (u->buildSiteX >= 0) ? u->buildSiteX : u->targetX,
            (u->buildSiteY >= 0) ? u->buildSiteY : u->targetY);
    if (u->harvestX >= 0) cancelHarvest(state, unitId);
    if (u->stashedCarryType >= 0) {
        u->type = (u->baseType >= 0) ? u->baseType
                                   : ((u->stashedCarryType >= 9) ? 9 : 0);
        u->baseType = -1;
        u->stashedCarryType = -1;
        u->stashedCarryKind = -1;
        u->stashedCarryAmount = 0;
        u->stashedHarvestX = -1;
        u->stashedHarvestY = -1;
        u->stashedHarvestOriginX = -1;
        u->stashedHarvestOriginY = -1;
        u->stashedHarvestMine = false;
    }
    u->path.clear();
    u->pathIndex = 0;
    u->waypoints.clear();
    u->targetX = -1;
    u->targetY = -1;
    u->groupMove = false;
    u->squadId = -1;
    u->groupOrderWait = 0;
    u->groupOrderWaitX = -1;
    u->groupOrderWaitY = -1;
    u->groupOrderWaiting = false;
    u->queuedMove = false;
    u->targetId = -1;
    u->groupTargetId = -1;
    u->groupSlotX = -1;
    u->groupSlotY = -1;
    u->targetBuildingId = -1;
    u->attackCellX = -1;
    u->attackCellY = -1;
    u->repairBuildingId = -1;
    u->retaliateId = -1;
    u->autoTarget = false;
    u->autoIgnoreTargetId = -1;
    u->autoIgnoreTicks = 0;
    u->autoBlockedRetries = 0;
    u->guardX = -1;
    u->guardY = -1;
    u->guardReturnTries = 0;
    u->guardWaitTicks = 0;
    if (u->stance == UnitStance::Guard) u->stance = UnitStance::Normal;
    u->attackPhase = 0;
    u->attackTicksLeft = 0;
    u->stuckTicks = 0;
    u->stance = UnitStance::Normal;
    u->revertMoveOnlyOnArrive = false;
    settleToCellCenter(state, *u);
    if (u->action != UnitAction::Dead) u->action = UnitAction::Idle;
}

void applyHoldStance(UnitState& u) {
    cancelPendingSpell(u);
    u.path.clear();
    u.pathIndex = 0;
    u.waypoints.clear();
    u.targetX = -1;
    u.targetY = -1;
    u.groupMove = false;
    u.squadId = -1;
    u.groupOrderWait = 0;
    u.groupOrderWaitX = -1;
    u.groupOrderWaitY = -1;
    u.groupOrderWaiting = false;
    u.queuedMove = false;
    u.targetId = -1;
    u.groupTargetId = -1;
    u.groupSlotX = -1;
    u.groupSlotY = -1;
    u.targetBuildingId = -1;
    u.attackCellX = -1;
    u.attackCellY = -1;
    u.retaliateId = -1;
    u.autoTarget = false;
    u.autoIgnoreTargetId = -1;
    u.autoIgnoreTicks = 0;
    u.autoBlockedRetries = 0;
    u.attackPhase = 0;
    u.attackTicksLeft = 0;
    u.stuckTicks = 0;
    u.siegeForced = false;
    u.revertMoveOnlyOnArrive = false;
    u.stance = UnitStance::Hold;
    if (u.action != UnitAction::Dead) u.action = UnitAction::Idle;
}

bool toggleAutoSupport(SimState& state, int unitId, int spellId) {
    UnitState* u = state.findUnit(unitId);
    if (!u || !u->alive || u->owner != state.playerSide) return false;
    const bool match = (spellId == 16 && u->type == 5) ||
                       (spellId == 19 && u->type == 14);
    if (!match) return false;
    u->autoSupport = !u->autoSupport;
    return true;
}

bool setBuildingRallyPoint(SimState& state, const Content& content,
                           int buildingId, int x, int y, bool append) {
    BuildingState* b = state.findBuilding(buildingId);
    if (!b || !b->alive || b->buildProgress > 0) return false;
    const BuildingInfo* bi = content.rules.building(b->type);
    if (!bi || bi->produces.empty()) return false;
    if (x < 0 || y < 0 || x >= int(content.map.width) ||
        y >= int(content.map.height))
        return false;
    if (!append) {
        b->rallyX = x;
        b->rallyY = y;
        b->rallyWaypoints.clear();
        return true;
    }
    if (b->rallyX < 0 || b->rallyY < 0) {
        b->rallyX = x;
        b->rallyY = y;
        b->rallyWaypoints.clear();
    } else if (b->rallyWaypoints.size() < 32) {
        b->rallyWaypoints.emplace_back(x, y);
    }
    return true;
}

// Повреждённые здания горят: в оригинале (WLIH.A80, HomBrk, Глава 04 §9)
// урон от пожара получают только здания игрока и только при DIFFIC == 1.
void updateBurningBuildings(SimState& state, const Content& content) {
    if (!state.aiDifficult) return;
    if ((state.tick % 8) != 0) return;
    for (BuildingState& b : state.buildings) {
        if (!b.alive) continue;
        if (state.godMode && b.owner == state.playerSide) continue;
        if (b.owner != state.playerSide) continue;
        const BuildingInfo* info = content.rules.building(b.type);
        if (!info || info->health <= 0) continue;
        if (info->key == "mine") continue;   // шахты не горят
        if (b.buildProgress > 0) continue;
        if (b.hp * 4 >= info->health * 3) continue;   // >= 75%
        state.led[5] = 100;
        state.ledX[5] = b.cx;
        state.ledY[5] = b.cy;
        --b.hp;
        if (b.hp <= 0) {
            b.hp = 0;
            b.alive = false;
            state.led[2] = 100;
            state.razedBuildings.push_back(b);
            spawnBuildingExplosion(state, content, b);
            for (UnitState& other : state.units)
                if (other.targetBuildingId == b.id) {
                    other.targetBuildingId = -1;
                    if (other.action == UnitAction::Attack)
                        other.action = UnitAction::Idle;
                    other.attackPhase = 0;
                    other.attackTicksLeft = 0;
                }
            state.events.push_back("здание сгорело");
        }
    }
}

void stepSim(SimState& state, const Content& content,
             const FogState* playerFog) {
    for (int i = 0; i < 6; ++i)
        if (state.led[i] > 0) --state.led[i];
    state.events.clear();
    state.soundEvents.clear();
    state.rebuildOccupancy();
    // 1. Таймеры действий.
    for (UnitState& u : state.units) {
        if (!u.alive) continue;
        if (u.timer > 0) --u.timer;
        if (u.aiHoldTicks > 0) --u.aiHoldTicks;
        if (u.makeWayTicks > 0) --u.makeWayTicks;
        if (u.hitRecentlyTicks > 0) --u.hitRecentlyTicks;
        if (u.autoIgnoreTicks > 0) --u.autoIgnoreTicks;
        if (u.autoIgnoreTicks <= 0) u.autoIgnoreTargetId = -1;
    }

    // Щиты: hitUnit берёт defense из UnitState, поэтому обновляем
    // эффективную защиту из исследований до расчёта любого урона.
    for (UnitState& u : state.units) {
        if (u.alive) u.defense = effectiveDefense(state, content, u);
    }

    // 1.5. Оглядывание: стоящий юнит медленно поворачивается.
    updateIdleLook(state);

    // 2–3. Приказы и движение по запомненному маршруту.
    updateMovement(state, content);
    for (UnitState& u : state.units) {
        if (!u.alive) {
            u.standTicks = 0;
        } else if (u.movedThisTick) {
            u.standTicks = 0;
        } else if (u.standTicks <= kStandingRangeBonusTicks) {
            ++u.standTicks;
        }
    }
    state.rebuildOccupancy();

    // 3.4. Ручные дальние заклинания: подход к цели и каст в радиусе.
    updateManualSpells(state, content);

    // 3.5. Магия: оживление трупов.
    updateRaise(state, content);

    // 4. Бой.
    updateCombat(state, content);
    // 4.1. «Охранять»: после боя вернуться на свою клетку.
    updateGuardReturn(state);

    // 4.2. Удары по зданиям: подход и разрушение (ИИ и игрок).
    updateBuildingAttacks(state, content);
    // 4.3. Повреждённые здания горят.
    updateBurningBuildings(state, content);

    // 4.5. Магия: площадные поля, ауры, бессмертие, TTL призывов.
    updateSpells(state, content);
    // 5. Экономика: добыча рабочими и стройка.
    updateHarvest(state, content, playerFog);
    updateBuild(state, content);
    updatePlayerWorkerAuto(state, content, playerFog);
    updateRepair(state, content);
    updateProduce(state, content);
    updateResearch(state);

    // 6. Уборка: труп гниёт по фазам, последняя исчезает.
    updateCorpses(state);

    // 6.5. Визуальные снаряды: тикают и исчезают, когда долетели.
    updateEffects(state, content);

    // 6.6. ИИ кампании: рабочие, найм, волны (выключен в тестах).
    updateAI(state, content);

    // 6.7. В покое один юнит на клетку: разводим совпавшие остановки.
    resolveRestingOverlaps(state);

    // 7. Триггеры миссии: победа, поражение, сообщения.
    checkTriggers(state);
    // 7.5. Условие конца JSON-уровня (7 изб, выход из пещеры, враг).
    checkLevelEnd(state, content);

    // 8. Тик и ГПСЧ.
    ++state.tick;
    nextRandom(state);
}

std::string dumpSim(const SimState& state) {    std::string out;
    out.reserve(8192);
    out += "{\n";
    out += "  \"tick\": " + std::to_string(state.tick) + ",\n";
    out += "  \"rng\": " + std::to_string(state.rng) + ",\n";

    out += "  \"units\": [\n";
    for (std::size_t i = 0; i < state.units.size(); ++i) {
        const UnitState& u = state.units[i];
        out += "    {\"id\": " + std::to_string(u.id) +
               ", \"type\": " + std::to_string(u.type) +
               ", \"owner\": " + std::to_string(u.owner) +
               ", \"x\": " + std::to_string(u.x) +
               ", \"y\": " + std::to_string(u.y) +
               ", \"dir\": " + std::to_string(u.direction) +
               ", \"hp\": " + std::to_string(u.hp) +
               ", \"mana\": " + std::to_string(u.mana) +
               ", \"action\": " + std::to_string(int(u.action)) +
               ", \"timer\": " + std::to_string(u.timer) +
               ", \"tx\": " + std::to_string(u.targetX) +
               ", \"ty\": " + std::to_string(u.targetY) +
               ", \"path\": " + std::to_string(u.path.size()) +
               ", \"pathIndex\": " + std::to_string(u.pathIndex) +
               ", \"phase\": " + std::to_string(u.attackPhase) +
               ", \"tgt\": " + std::to_string(u.targetId) +
               ", \"alive\": " + (u.alive ? "true" : "false") + "}";
        if (i + 1 < state.units.size()) out += ",";
        out += "\n";
    }
    out += "  ],\n";

    out += "  \"buildings\": [\n";
    for (std::size_t i = 0; i < state.buildings.size(); ++i) {
        const BuildingState& b = state.buildings[i];
        out += "    {\"id\": " + std::to_string(b.id) +
               ", \"type\": " + std::to_string(b.type) +
               ", \"owner\": " + std::to_string(b.owner) +
               ", \"cx\": " + std::to_string(b.cx) +
               ", \"cy\": " + std::to_string(b.cy) +
               ", \"size\": " + std::to_string(b.size) +
               ", \"hp\": " + std::to_string(b.hp) +
               ", \"progress\": " + std::to_string(b.buildProgress) +
               ", \"alive\": " + (b.alive ? "true" : "false") + "}";
        if (i + 1 < state.buildings.size()) out += ",";
        out += "\n";
    }
    out += "  ],\n";

    // Ресурсы сторон: без них снапшот не ловил ошибки сериализации пулов
    // (см. отчёт, дефект 1 — «ресурсы совпали» проверялись отдельной
    // строкой теста).
    out += "  \"pools\": [\n";
    for (std::size_t s = 0; s < state.pools.size(); ++s) {
        const ResourcePool& pool = state.pools[s];
        out += "    [";
        for (int k = 0; k < pool.kindCount(); ++k) {
            if (k > 0) out += ", ";
            out += std::to_string(pool.amount(int(s), k));
        }
        out += "]";
        if (s + 1 < state.pools.size()) out += ",";
        out += "\n";
    }
    out += "  ],\n";

    // Изученные улучшения сторон.
    out += "  \"research\": [\n";
    for (int i = 0; i < 2; ++i) {
        const SideResearch& r = state.research[i];
        out += "    [" + std::to_string(r.archer) + ", " +
               std::to_string(r.blade) + ", " + std::to_string(r.shield) +
               ", " + std::to_string(r.horse) + ", " +
               std::to_string(r.cleric) + ", " + std::to_string(r.wizard) +
               ", " + std::to_string(r.development) + "]";
        if (i + 1 < 2) out += ",";
        out += "\n";
    }
    out += "  ],\n";

    out += "  \"researchTicks\": [";
    for (std::size_t i = 0; i < state.researchTicks.size(); ++i) {
        if (i > 0) out += ", ";
        out += std::to_string(state.researchTicks[i]);
    }
    out += "],\n";

    // Зоны и триггеры миссии вместе с флагом срабатывания: иначе сравнение
    // снапшотов не замечало, что определения не попали в сейв.
    out += "  \"zones\": [\n";
    for (std::size_t i = 0; i < state.zones.size(); ++i) {
        const Zone& z = state.zones[i];
        out += "    {\"id\": " + std::to_string(z.id) + ", \"name\": \"" +
               jsonEscape(z.name) + "\", \"x\": " + std::to_string(z.x) +
               ", \"y\": " + std::to_string(z.y) +
               ", \"w\": " + std::to_string(z.w) +
               ", \"h\": " + std::to_string(z.h) +
               ", \"side\": " + std::to_string(z.side) + "}";
        if (i + 1 < state.zones.size()) out += ",";
        out += "\n";
    }
    out += "  ],\n";

    out += "  \"triggers\": [\n";
    for (std::size_t i = 0; i < state.triggers.size(); ++i) {
        const Trigger& t = state.triggers[i];
        out += "    {\"id\": " + std::to_string(t.id) + ", \"name\": \"" +
               jsonEscape(t.name) + "\", \"when\": " +
               std::to_string(int(t.when)) +
               ", \"zone\": " + std::to_string(t.zone) +
               ", \"side\": " + std::to_string(t.side) +
               ", \"count\": " + std::to_string(t.count) +
               ", \"ticks\": " + std::to_string(t.ticks) +
               ", \"then\": " + std::to_string(int(t.then)) +
               ", \"text\": \"" + jsonEscape(t.text) + "\", \"fired\": " +
               (t.fired ? "true" : "false") + "}";
        if (i + 1 < state.triggers.size()) out += ",";
        out += "\n";
    }
    out += "  ]\n}";
    return out;
}

}  // namespace br
