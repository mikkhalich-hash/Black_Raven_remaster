// core/sim — состояние игры и шаг симуляции.
//
// Это ядро без SDL: его можно гонять без окна, сравнивать прогоны и
// проверять автотестами. Окно и ввод живут в игре и только читают
// состояние, которое считает этот модуль.
//
// Решения, важные для детерминизма:
//   * координаты — целые в 1/256 пикселя (клетка = 16 px = 4096 единиц),
//     никакой плавающей точки в расчётах;
//   * порядок систем фиксирован и не зависит от порядка ввода;
//   * идентификаторы юнитов не переиспользуются: мёртвый юнит оставляет
//     дырку, а не отдаёт id следующему;
//   * ГПСЧ — xorshift32 с зерном от миссии; состояние входит в снапшот.
//
// Движение сделано по авторскому принципу: идти к цели напрямую, а на
// препятствии обходить его по контуру, выбрав сторону по тому, где юнит
// окажется ближе к цели (см. core/path.h).
//
// Зависимости: core/content.h, core/map.h, core/path.h, core/rules.h.
// Потокобезопасность: не потокобезопасно; один поток симуляции.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/content.h"
#include "core/corpses.h"
#include "core/level_file.h"
#include "core/map.h"
#include "core/path.h"
#include "core/rules.h"

namespace br {

// Единицы координат: 1/256 пикселя.
constexpr int kSubPixel = 256;
// Пикселей в клетке — как в оригинале.
constexpr int kCellPixels = 16;
// Единиц в клетке: 16 px × 256.
constexpr int kCellUnits = kCellPixels * kSubPixel;

// Множитель времени стройки относительно build_ticks (согласован с починкой 5 HP/сек).
constexpr int kBuildTimeScale = 4;

// Что делает юнит.
enum class UnitAction : std::uint8_t {
    Idle = 0,      // стоит
    Move = 1,      // идёт по маршруту
    Attack = 2,    // бьёт цель
    Dying = 3,     // проигрывает смерть
    Dead = 4,      // труп, скоро исчезнет
    Raise = 5,     // маг идёт к трупу и оживляет его
    Harvest = 6,   // рабочий добывает лес или работает на шахте
    Build = 7,     // рабочий строит здание
    Repair = 8,    // рабочий чинит повреждённое здание
};

enum class UnitStance : std::uint8_t {
    Normal = 0,
    MoveOnly = 1,
    Hold = 2,
    Guard = 3,   // охранять свою клетку и возвращаться на неё
};

// Изученные улучшения стороны (сколько уровней).
struct SideResearch {
    int blade = 0;     // сила удара воинов и конников
    int shield = 0;    // защита
    int archer = 0;    // сила стрел
    int horse = 0;     // скорость коней
    int cleric = 0;    // сила магии священника
    int wizard = 0;    // сила магии волшебника
    int development = 0; // развитие: продвинутые постройки
};

// Только что построенное здание. Игра забирает запись, пишет тайлы в
// карту и пересобирает блоки зданий для отрисовки.
struct NewBuilding {
    int type = 0;    // id из buildings.json
    int owner = 0;   // сторона
    int cx = 0;      // клетка центра
    int cy = 0;
    int size = 3;
    int stage = -1;  // стадия стройки 0..5; -1 — здание готово
};

// Живой юнит в симуляции.
//
// Карта хранит только расстановку (владелец, тип, клетка, уровень,
// направление). Всё остальное — здесь: позиция в долях пикселя, здоровье,
// цель, таймеры. Это состояние и попадает в снапшот.
// Роль юнита в стратегическом ИИ (08_ИИ §2–4).
enum class AiRole : std::uint8_t {
    Guard = 1,          // охрана: возвращается на (homeX, homeY)
    WaveRecruit = 2,    // новобранец волны: ждёт у точки сбора
    Attacker = 3,       // атакующий: идёт на общую цель
    Lumberjack = 6,     // лесоруб
    Miner = 7,          // рудокоп
    Builder = 8,        // ремонтник
    ClericGuard = 10,   // священник-охранник
    WizardGuard = 11,   // волшебник-охранник
    ClericAttack = 12,
    WizardAttack = 15,
};

// Отложенный приказ рабочего в очереди Ctrl+ПКМ. Старые сейвы хранят
// waypoints парами [x,y] — такие точки читаются как Move.
struct QueuedOrder {
    enum Kind : std::uint8_t {
        Move = 0,
        Repair = 1,
        HarvestMine = 2,
    };
    int x = -1;
    int y = -1;
    std::uint8_t kind = Move;
    int buildingId = -1;
    QueuedOrder() = default;
    QueuedOrder(int px, int py) : x(px), y(py) {}
    QueuedOrder(int px, int py, std::uint8_t k, int bid = -1)
        : x(px), y(py), kind(k), buildingId(bid) {}
};

struct UnitState {
    int id = -1;             // постоянный номер, не переиспользуется
    int type = 0;            // тип из units_sprites.json / units.json
    int owner = 0;           // 0 — люди, 1 — кунги, 2 — пленники
    AiRole aiRole = AiRole::Guard;
    int homeX = -1;          // домашняя клетка охраны
    int homeY = -1;
    int x = 0;               // центр в 1/256 пикселя
    int y = 0;
    int direction = 0;       // 0 — юг, дальше по часовой
    int hp = 0;              // здоровье
    int defense = 0;         // защита 0..4 (DEFENC): шанс смягчить удар
    int mana = 0;            // магия
    UnitAction action = UnitAction::Idle;
    // Был ли реальный сдвиг в этом тике (для анимации: не «идти на месте»).
    bool movedThisTick = false;
    // Сколько тиков подряд юнит не перемещался (для бонуса стоящего
    // стрелка игрока; значение насыщается на kStandingRangeBonusTicks+1).
    int standTicks = 0;
    // Автоподдержка игрока: священник (5) сам лечит, некромант (14) сам
    // поднимает трупы заклинанием 19, пока режим включён.
    bool autoSupport = false;
    UnitStance stance = UnitStance::Normal;
    bool revertMoveOnlyOnArrive = false;
    int timer = 0;           // тиков до следующего события действия
    // Трусливый отход ИИ-мага: пока >0, маг удерживает позицию и не
    // получает новых приказов движения/атаки (лечить и оживлять можно).
    int aiHoldTicks = 0;
    // Временная уступка ИИ-союзника: после отхода на боковую клетку
    // блокер не получает приказов роли, пока проситель проходит.
    int makeWayTicks = 0;
    // Backoff ожидания доступа к зданию: 0 — не ждём, иначе текущая
    // длительность (15 → 30 → 60 → 90). Не сохраняется в сейв: после
    // загрузки ожидание начинается заново.
    int accessRetry = 0;
    int targetId = -1;       // цель атаки, -1 — нет
    // Приоритетная цель групповой атаки: при отсутствии свободного места
    // у неё боец может временно бить другого врага, сохраняя приоритет.
    int groupTargetId = -1;
    // Зарезервированная клетка удара группового бойца (сохраняется и
    // во время ожидания/таймера, пока он ещё претендует на этот слот).
    int groupSlotX = -1;
    int groupSlotY = -1;
    // Сколько тиков подряд приоритетная цель не имеет для бойца
    // достижимого слота удара (перед временным переключением на другую).
    int groupBlockedTicks = 0;
    // Автоцель: выставлена updateCombat, а не ручным приказом. Для неё
    // действует лимит длины обхода до позиции атаки.
    bool autoTarget = false;
    int autoIgnoreTargetId = -1;   // цель, которую не перехватывать после стопа
    int autoIgnoreTicks = 0;
    int autoBlockedRetries = 0;    // временная блокировка позиции атаки
    // «Охранять»: своя клетка, попытки возврата и пауза перед повтором.
    int guardX = -1;
    int guardY = -1;
    int guardReturnTries = 0;
    int guardWaitTicks = 0;

    // Фаза атаки: 0 — не бьёт, 1 — замах (timer = strike_ticks),
    // 2 — восстановление (timer = after_strike_ticks).
    int attackPhase = 0;
    int attackTicksLeft = 0;

    // Ответный удар: кого бить в ответ, если сам никого не выбрал.
    // В оригинале (WLIH.A80, IMPACT -> _ANSW) потерпевший отвечает сразу.
    int retaliateId = -1;

    // Оживление: какому трупу вернуть жизнь (id юнита-трупа).
    int raiseTargetId = -1;

    // Оглядывание: стоящий юнит медленно поворачивается в случайную
    // сторону. idleTargetDir — желаемое направление (-1 — не оглядывается),
    // idlePause — сколько тиков стоять, idleStep — до следующего шага.
    int idleStepsLeft = 0;   // сколько шагов поворота осталось в серии
    int idlePause = 0;
    int idleStep = 0;
    int idleStepDelay = 0;   // сколько тиков ждать до следующего шага

    // Труп: текущая фаза разложения и сколько тиков ей осталось.
    // Вид берётся из таблицы (KilNxt), фазы сменяются по TimTro.
    int corpseView = -1;
    int corpseTicks = 0;
    int level = 0;           // уровень технологии из карты
    bool alive = true;

    // Магия: бессмертие («хрустальная сфера»), аура («огненный пояс»)
    // и признак призванного существа (у него мана — это TTL).
    int invulnTicks = 0;
    int auraTicks = 0;
    int auraOwner = -1;
    bool summoned = false;
    // Ручной дальний каст: пока цель вне радиуса, маг идёт к ней, а при
    // входе в радиус применяет заклинание и снимает приказ. targetId — цель
    // для unit-заклинаний, X/Y — клетка цели (для unit-цели обновляется
    // вслед за ней), -1 — отложенного приказа нет.
    int pendingSpellId = -1;
    int pendingSpellTargetId = -1;
    int pendingSpellX = -1;
    int pendingSpellY = -1;

    // Приказ движения: цель в клетках, -1 — приказа нет.
    int targetX = -1;
    int targetY = -1;
    // Групповой приказ игрока: юнит входит в группу, получившую один
    // приказ (выделение > 1). groupMove — признак участия в группе,
    // squadId — номер группы (общий для всех выбранных в этом приказе).
    // Поля сохраняются после прибытия, пока не выдан одиночный приказ.
    bool groupMove = false;
    int squadId = -1;
    // Ожидание группового приказа из-за стоящего союзника из своей
    // группы. groupOrderWait — оставшийся бюджет ожидания (тики) на
    // текущий приказ, groupOrderWaiting — юнит сейчас ждёт. По истечении
    // бюджета приказ снимается. groupOrderWaitX/Y — точка, куда юнит шёл.
    int groupOrderWait = 0;
    int groupOrderWaitX = -1;
    int groupOrderWaitY = -1;
    bool groupOrderWaiting = false;
    // Приказ атаковать здание (AI и игрок): id здания или -1.
    int targetBuildingId = -1;
    // Приказ катапульте бить по площади в клетку; -1 — нет цели.
    int attackCellX = -1;
    int attackCellY = -1;
    // Ручной приказ «Атака» по катапульте: игнорирует режим безопасности.
    bool siegeForced = false;
    // Прямой приказ игрока идти, отложенный до завершения текущего удара:
    // путь и targetX/Y уже подготовлены moveOrderInternal, action остаётся
    // Attack, пока замах/выстрел не завершится.
    bool queuedMove = false;

    // Маршрут: упакованные клетки от текущей до цели. Считается один раз
    // при приказе и запоминается — у нас памяти хватает, в отличие от
    // оригинала (там хранился только байт направления обхода).
    std::vector<int> path;
    int pathIndex = 0;       // на какую клетку маршрута идём сейчас
    std::vector<QueuedOrder> waypoints;  // очередь приказов (Move/Repair/HarvestMine)

    int stuckTicks = 0;      // тиков без продвижения, защита от залипания

    // Добыча (действие Harvest): фаза 0 — идти к источнику, 1 — работать,
    // 2 — нести груз к зданию.
    int harvestPhase = 0;
    int harvestX = -1;       // клетка источника (лес или шахта)
    int harvestY = -1;
    int harvestOriginX = -1; // исходный район рубки, указанный игроком
    int harvestOriginY = -1;
    int mineEnterX = -1;     // клетка, с которой рабочий вошёл в шахту
    int mineEnterY = -1;
    bool harvestMine = false;   // true — шахта (деньги), false — лес
    bool harvestManual = false; // ручной приказ игрока (сильнее паники)
    int hitRecentlyTicks = 0;   // тиков после прямого попадания (паника рабочего)
    // Запомненный рудник-источник золота: переживает stopHarvestLoop
    // (панику/остановку), чтобы «отнести золото» вернуло рабочего туда же.
    int cargoMineX = -1;
    int cargoMineY = -1;
    int harvestTimer = 0;       // сколько тиков ещё работать
    int carryKind = -1;         // вид груза (номер ресурса) или -1
    int carryAmount = 0;        // сколько несёт
    int baseType = -1;          // тип до превращения в «с грузом»
    bool inside = false;        // рабочий внутри шахты: спрайт не рисуется

    // Постройка: тип здания и сколько тиков осталось строить (-1 — не строит).
    int buildType = -1;
    int buildTicksLeft = 0;
    int buildId = -1;   // id строящегося здания (-1 — ещё нет)
    // Центр площадки стройки. targetX/Y могут указывать на клетку подхода
    // (периметр), поэтому центр храним отдельно и не путаем с целью движения.
    int buildSiteX = -1;
    int buildSiteY = -1;
    // Приказ на постройку принят, но стоимость ещё не списана: она
    // списывается один раз при закладке площадки в updateBuild. Старые
    // сейвы без этого поля читаются как false (оплачено при orderBuild).
    bool buildCostPending = false;
    int repairBuildingId = -1;  // id ремонтируемого здания

    // Отложенный на время стройки груз: если рабочий шёл с брёвнами/мешком,
    // на стройке он кладёт груз, а после окончания относит в ближайшее здание.
    int stashedCarryType = -1;
    int stashedCarryKind = -1;
    int stashedCarryAmount = 0;
    int stashedHarvestX = -1;
    int stashedHarvestY = -1;
    int stashedHarvestOriginX = -1;
    int stashedHarvestOriginY = -1;
    bool stashedHarvestMine = false;
};

// Несёт ли рабочий груз (брёвна или золото) в руках или в виде типа юнита.
inline bool isCarryingCargo(const UnitState& u) {
    return (u.carryKind >= 0 && u.carryAmount > 0) ||
           u.type == 1 || u.type == 2 || u.type == 10 || u.type == 11;
}

// Здание в симуляции.
//
// На карте здание — это клетки (центр 78..112 и кайма 120..127). При
// загрузке они собираются в записи: владелец берётся из buildings.json,
// здоровье — оттуда же.
struct BuildingState {
    int id = -1;
    int type = 0;            // id из buildings.json
    int owner = 0;           // 0 — люди, 1 — кунги, 2 — нейтральный
    int cx = 0;              // клетка центра
    int cy = 0;
    int size = 3;            // 3 или 2
    int hp = 0;
    int buildProgress = 0;   // 0 — готово, иначе тиков до готовности
    int stock = 0;           // для шахты: сколько ходок золота осталось

    // Производство: какой юнит готовится и сколько тиков осталось.
    int produceType = -1;
    int produceTicksLeft = 0;
    // Очередь найма: типы юнитов ПОСЛЕ текущего (до 99 заказов суммарно).
    // Ресурсы списываются при запуске каждого юнита, а не при постановке.
    std::vector<int> queue;
    bool alive = true;
    bool canceled = false;   // стройка отменена (убрать без руин)
    int rallyX = -1;         // точка сбора
    int rallyY = -1;
    std::vector<std::pair<int, int>> rallyWaypoints;
};

// Срубленное дерево: игра заменит тайл на пень и откроет проход.
struct FelledTree {
    int x = 0;
    int y = 0;
};

// Построенная дорога: тайл 7 для людей, 8 для кунгов.
struct BuiltTile {
    int x = 0;
    int y = 0;
    int tile = 7;
    bool block = false;   // true для частокола
};

// Разрушенная секция частокола/стены: игра возвращает проходимый грунт.
struct RazedWall {
    int x = 0;
    int y = 0;
};

// Всё состояние игры.
// Летящий снаряд: только для показа, на игру не влияет.
struct ShotEffect {
    int sprite = -1;      // номер спрайта в EffectsData
    int frame = 0;        // кадр анимации
    int x0 = 0, y0 = 0;   // откуда (субпиксели)
    int x1 = 0, y1 = 0;   // куда
    int ticks = 0;        // прошло тиков
    int duration = 8;     // сколько тиков летит
    int impactSprite = -1;  // вспышка на месте попадания
    bool isImpact = false;  // это уже вспышка (не порождает новую)

    // Направление полёта 0..7 и признак «кадр выбирается по направлению»
    // (стрелы — 4, камень катапульты — 8). У остальных кадр идёт по времени.
    int direction = 0;
    bool directional = false;

    // Отложенный урон одиночному юниту (стрелы, магия, плевок).
    bool impactUnit = false;
    int targetUnitId = -1;
    bool impactSpell = false;
    int impactSound = -1;

    // Отложенный урон капли огненного дождя при приземлении.
    bool impactRain = false;

    // Отложенный урон катапульты: применяется при прилёте, а не выстреле.
    bool impactArea = false;
    int impactForce = 0;
    int impactOwner = 0;
    int impactBy = -1;
    // Отложенный урон по зданию (катапульта).
    bool impactBuilding = false;
    int impactBuildingId = -1;
    int impactBuildingDamage = 0;
};

// Действующее длительное поле заклинания (смерч).
struct SpellField {
    int x = 0;              // клетка центра (для тумана и старых сейвов)
    int y = 0;
    int radius = 0;
    int damage = 0;
    int damageRandom = 0;
    int period = 1;         // раз в сколько тиков наносит урон
    int ticks = 0;          // сколько всего тиков действует
    int owner = 0;          // чьё заклинание (не бьёт своих)
    int spell = 0;          // номер заклинания (для эффекта)
    int drops = 4;          // число капель дождя
    // Устаревшие поля старого клеточного дрейфа (до 2026-12-31):
    // сохраняются в сейве, но новый код движения их не использует.
    int vx = 0;
    int vy = 0;
    // Оригинальный пиксельный дрейф смерча: абсолютный центр в 1/256 px,
    // скорость в 1/256 px за шаг фазы (в оригинале ±2 px раз в 3 тика).
    // px/py = -1 — поле из старого сейва: центр берётся из x/y, дрейф 0.
    int px = -1;
    int py = -1;
    int pvx = 0;
    int pvy = 0;
    int phase = 0;          // 0 — такт урона и дрейфа (раз в period тиков)
};

// Стратегическое состояние одной стороны, ведомой ИИ (P5: ai[2]).
//
// В оригинале pntX/pntY, pntNUM, pntDEL, pntUNI, pntTAR, pntEN — шесть байт
// на сторону. В ремастере раньше все поля лежали в SimState одним набором,
// поэтому две стороны AI конфликтовали. Теперь у каждой стороны свой набор;
// кампания по-прежнему ведёт только одну сторону, но архитектура готова к
// двум.
struct AiMineMark {
    int cx = -1;             // центр рудника (клетка)
    int cy = -1;
    int workers = 0;         // сколько AI-рабочих им пользуется
    int lastUsedTick = 0;    // когда видели добычу
    int priority = 0;        // приоритет охраны
};

struct AiState {
    int waveTimer = 0;       // тиков до следующей волны (pntDEL)
    int waveSize = 0;        // размер последней волны (отладка)
    int waveRemaining = 0;   // сколько бойцов осталось собрать (pntNUM)
    int waveUnitType = -1;   // тип однородной волны (pntUNI), -1 — смешанная
    // Последний слот волны уже заказан обычным производством: завершать
    // волну (поднимать WaveRecruit) можно только после появления его бойца.
    bool waveAwaitingPromotion = false;
    int rallyX = -1;         // точка сбора (pntX/pntY)
    int rallyY = -1;
    int targetUnitId = -1;   // общая цель-юнит (pntTAR, 0..47)
    int targetBuildingId = -1;  // общая цель-здание (pntTAR, 0x80|B_IX)
    int alert = 0;           // 1 — враг обнаружен, можно наступать
    int upgradeCounter = 0;  // TIC_UP для UP_TIM

    // Баланс ИИ (AI_DIFFICULTY_PLAN.md). Все значения — проценты, 100 —
    // поведение без множителя; старые сейвы получают 100.
    int harvestPercent = 100;    // сколько ресурсов зачисляется за ходку
    int aggressionPercent = 100; // темп/размер волн и радиусы реакции

    // Диагностика платной экономики: сколько тиков ИИ не мог купить юнита
    // и когда/что покупал последний раз. В сейв пишется для отладки.
    int starvedTicks = 0;
    int lastPurchaseTick = -1;
    int lastPurchaseType = -1;

    // Runtime-пометки рудников, которые реально использует ИИ. Не входят
    // в сейв: после загрузки восстанавливаются сканированием рабочих.
    std::vector<AiMineMark> mineMarks;
};

struct SimState {
    std::vector<UnitState> units;       // по порядку создания, id внутри
    std::vector<BuildingState> buildings;
    std::vector<ResourcePool> pools;    // [сторона] ресурсы
    PathGrid grid;                      // проходимость карты
    CorpseTable corpses;                // фазы гниения трупов
    SideResearch research[2];           // изученные улучшения сторон
    int tick = 0;                       // номер тика с начала миссии
    std::uint32_t rng = 1;              // состояние ГПСЧ (xorshift32)
    int nextUnitId = 0;
    int nextBuildingId = 0;
    // События за последний тик: «юнит N погиб». Очищается в начале шага;
    // игра печатает их в консоль.
    std::vector<std::string> events;
    // Индикаторы WBAR: [0] тревога, [1] стройка, [2] разрушение,
    // [3] бой, [4] найм/исследование, [5] пожар. Значение — тики свечения.
    int led[6] = {0, 0, 0, 0, 0, 0};
    // Координаты последнего события для каждого индикатора (в клетках).
    int ledX[6] = {-1, -1, -1, -1, -1, -1};
    int ledY[6] = {-1, -1, -1, -1, -1, -1};
    // Звуки за последний тик (id эффекта из sounds.json).
    std::vector<int> soundEvents;

    // Копии зон и триггеров миссии: карта только читается, а флаг
    // срабатывания меняется в процессе игры.
    std::vector<Zone> zones;
    std::vector<Trigger> triggers;

    // Итог миссии: пока None, игра идёт.
    MissionOutcome outcome = MissionOutcome::None;

    // Построенные в игре здания: игра пишет их тайлы в карту.
    std::vector<NewBuilding> newBuildings;

    // Срубленные деревья: игра ставит пень и убирает блокировку.
    std::vector<FelledTree> felledTrees;

    // Построенные дороги: игра записывает тайл в карту.
    std::vector<BuiltTile> builtTiles;

    // Разрушенные секции частокола и накопленные попадания по клеткам.
    std::vector<RazedWall> razedWalls;
    std::vector<std::pair<int, int>> wallHits;   // клетка -> попадания

    // Накопленный дробный вклад помощников стройки (buildingId -> промилле,
    // 1000 = 1 тик buildProgress). Целочисленно для детерминизма.
    std::vector<std::pair<int, int>> buildHelperFrac;

    // [ОТСТУПЛЕНИЕ ОТ ОРИГИНАЛА / АРХИТЕКТУРНАЯ ПРЕДПОСЫЛКА] В оригинале
    // все снаряды и длительные эффекты делили общий пул BULL[24]. В порте
    // лимит 24 сознательно не воспроизводится: effects и spellFields не
    // ограничены по числу активных записей.
    // Летящие снаряды (визуальные, на игру не влияют).
    std::vector<ShotEffect> effects;

    // Длительные поля заклинаний (смерч).
    std::vector<SpellField> spellFields;
    int revealX = -1;
    int revealY = -1;
    int revealRadius = 0;
    int revealTicks = 0;

    // Разрушенные здания: игра убирает их тайлы с карты. Список живёт до
    // применения (applyDestroyedBuildings), чтобы рендер не рисовал руины
    // как целые дома.
    std::vector<BuildingState> razedBuildings;

    // Исследования: сколько тиков осталось у ветки (2 стороны x 6 ветвей).
    // Индекс — side * 7 + номер ветки; 0 — ничего не изучается.
    std::vector<int> researchTicks;

    // Искусственный интеллект (только в кампании; в тестах выключен).
    // playerSide — сторона игрока; остальные стороны ведёт ИИ.
    // aiEnabled == 0 сохраняет прежнее поведение «все стоят».
    int aiEnabled = 0;
    int aiDifficult = 0;         // DIFFIC: 0 — норма, 1 — сложно
    int aiLevTyp = 0;            // levTYP: 1 — HELPme поднимает охрану в атаку
    int playerSide = 0;
    bool godMode = false;        // отладка: неуязвимость игрока
    // Оглядывание Idle-юнитов; в фоновой битве меню выключено.
    bool idleLookEnabled = true;

    // Поведение крестьян (из настроек). Значения по умолчанию сохраняют
    // прежнюю политику: автопоиск рядом (20/40), ожидание 15 тиков, строгая
    // очередь. GameSession обновляет поля из GameSettings перед stepSim.
    int peasantMineSearch = 1;   // 0 off, 1 near(20/40), 2 wide(40/60), 3 known(60/80)
    // Поведение AI-магов: 0 — только поддержка, 1 — поддержка, иначе
    // обычный выстрел, 2 — стражи поддерживают, атакующие стреляют.
    int mageBehavior = 1;
    int peasantWaitTicks = 15;   // база ожидания при заторе
    bool peasantPassWaiting = false;  // пропускать ожидающих союзников
    // Автоповедение простаивающих крестьян игрока (из GameSettings).
    bool peasantAutoRepair = false;
    int peasantRepairRadius = 10;
    bool peasantAutoWood = false;
    int peasantWoodRadius = 10;
    // Авто-преследование боевых юнитов игрока.
    bool attackerLimitAutoChase = true;
    int attackerAutoChaseLimit = 20;
    // Автоатака зданий боевыми юнитами игрока (из GameSettings).
    bool autoAttackBuildings = true;
    // Групповые приказы игрока (из GameSettings): разрешён ли обход
    // стоящих союзников своей группы, его предельная длина в клетках и
    // сколько тиков ждать освобождения прохода до снятия приказа.
    bool groupAllowDetour = true;
    int groupMaxDetour = 12;
    int groupWaitTicks = 150;
    // Настройки осады из GameSettings.
    int siegeBehavior = 0;
    int siegeRepositionLimit = 5;

    // Стратегическое состояние каждой стороны (P5). Для кампании активно
    // только ai[aiSide()], но демо-битва и будущий «ИИ против ИИ» используют
    // оба элемента независимо.
    AiState ai[2];

    // Сторона, которой управляет ИИ (в кампании — противоположная игроку).
    int aiSide() const { return playerSide == 0 ? 1 : 0; }
    AiState& aiAt(int side) { return ai[side & 1]; }
    const AiState& aiAt(int side) const { return ai[side & 1]; }

    // Служебные флаги скриптовых миссий (WaveActivation/TimedAssault/BossPatch).
    bool waveActivated = false;
    int waveActivationOffset = 0;   // смещение слота (0, 16, 32, 48) для миссии 113
    // Поэтапный штурм миссии 208 (осознанное отступление от оригинала):
    // первая партия в 03:00, далее по 5 юнитов каждые 15 секунд.
    static constexpr int kTimedAssaultStartTick = 9000;
    static constexpr int kTimedAssaultIntervalTicks = 750;
    static constexpr int kTimedAssaultBatchSize = 5;
    bool timedAssault = false;
    bool bossPatched = false;
    bool caveHeroSeen = false;

    // Условие конца миссии из JSON-уровня и число врагов на старте.
    // Для обычных .brmap условия задаются триггерами, как раньше.
    EndCondition endCondition = EndCondition::Standard;
    int enemiesAtStart = 0;

    bool valid = false;                 // удалось ли собрать состояние

    // Перестраивает пространственный индекс живых видимых юнитов по клеткам.
    // Вызывается в начале stepSim и при необходимости вручную в тестах.
    void rebuildOccupancy() const {
        if (grid.width <= 0 || grid.height <= 0) {
            cellHead_.clear();
            unitNextInCell_.clear();
            occupancyBuilt_ = true;
            return;
        }
        const std::size_t totalCells =
            std::size_t(grid.width) * std::size_t(grid.height);
        cellHead_.assign(totalCells, -1);
        unitNextInCell_.assign(units.size(), -1);
        for (int i = int(units.size()) - 1; i >= 0; --i) {
            const UnitState& u = units[std::size_t(i)];
            if (!u.alive || u.inside) continue;
            const int cx = u.x / kCellUnits;
            const int cy = u.y / kCellUnits;
            if (cx < 0 || cy < 0 || cx >= grid.width || cy >= grid.height)
                continue;
            const std::size_t cell =
                std::size_t(cy) * std::size_t(grid.width) + std::size_t(cx);
            unitNextInCell_[std::size_t(i)] = cellHead_[cell];
            cellHead_[cell] = i;
        }
        occupancyBuilt_ = true;
    }

    // Возвращает индекс первого живого юнита в клетке (cx, cy) или -1.
    // Дальше по цепочке можно идти через nextUnitInCell(idx).
    int firstUnitAtCell(int cx, int cy) const {
        if (cx < 0 || cy < 0 || cx >= grid.width || cy >= grid.height)
            return -1;
        const std::size_t totalCells =
            std::size_t(grid.width) * std::size_t(grid.height);
        if (!occupancyBuilt_ || unitNextInCell_.size() != units.size() ||
            cellHead_.size() != totalCells)
            rebuildOccupancy();
        return cellHead_[std::size_t(cy) * std::size_t(grid.width) +
                         std::size_t(cx)];
    }

    int nextUnitInCell(int unitIndex) const {
        if (unitIndex < 0 || std::size_t(unitIndex) >= unitNextInCell_.size())
            return -1;
        return unitNextInCell_[std::size_t(unitIndex)];
    }

    const UnitState* findUnit(int id) const {
        // Отрицательные и ещё не выданные id отсекаем без перестройки.
        if (id < 0 || id >= nextUnitId) return nullptr;
        if (std::size_t(id) < unitIndexById_.size()) {
            const int idx = unitIndexById_[std::size_t(id)];
            if (idx >= 0 && std::size_t(idx) < units.size() &&
                units[std::size_t(idx)].id == id)
                return &units[std::size_t(idx)];
        }
        rebuildUnitIndex();
        if (std::size_t(id) < unitIndexById_.size()) {
            const int idx = unitIndexById_[std::size_t(id)];
            if (idx >= 0 && std::size_t(idx) < units.size() &&
                units[std::size_t(idx)].id == id)
                return &units[std::size_t(idx)];
        }
        return nullptr;
    }

    UnitState* findUnit(int id) {
        return const_cast<UnitState*>(
            static_cast<const SimState*>(this)->findUnit(id));
    }

    const BuildingState* findBuilding(int id) const {
        if (id < 0 || id >= nextBuildingId) return nullptr;
        if (std::size_t(id) < buildingIndexById_.size()) {
            const int idx = buildingIndexById_[std::size_t(id)];
            if (idx >= 0 && std::size_t(idx) < buildings.size() &&
                buildings[std::size_t(idx)].id == id)
                return &buildings[std::size_t(idx)];
        }
        rebuildBuildingIndex();
        if (std::size_t(id) < buildingIndexById_.size()) {
            const int idx = buildingIndexById_[std::size_t(id)];
            if (idx >= 0 && std::size_t(idx) < buildings.size() &&
                buildings[std::size_t(idx)].id == id)
                return &buildings[std::size_t(idx)];
        }
        return nullptr;
    }

    BuildingState* findBuilding(int id) {
        return const_cast<BuildingState*>(
            static_cast<const SimState*>(this)->findBuilding(id));
    }

private:
    mutable std::vector<int> unitIndexById_;
    mutable std::vector<int> buildingIndexById_;
    mutable std::vector<int> cellHead_;
    mutable std::vector<int> unitNextInCell_;
    mutable bool occupancyBuilt_ = false;
    // Переиспользуемый буфер сетки для moveOrderInternal.
    mutable PathGrid moveScratchGrid_;
    friend bool moveOrderInternal(SimState& state, int unitId, int x, int y,
                                  bool keepHarvest, bool clearWaypoints,
                                  const std::vector<int>* passableIds,
                                  bool keepGroupMembership, bool playerOrder,
                                  bool releaseBuildOrder);

    void rebuildUnitIndex() const {
        int maxId = -1;
        for (const UnitState& u : units)
            if (u.id > maxId) maxId = u.id;
        unitIndexById_.assign(std::size_t(maxId + 1), -1);
        for (std::size_t i = 0; i < units.size(); ++i)
            if (units[i].id >= 0)
                unitIndexById_[std::size_t(units[i].id)] = int(i);
    }

    void rebuildBuildingIndex() const {
        int maxId = -1;
        for (const BuildingState& b : buildings)
            if (b.id > maxId) maxId = b.id;
        buildingIndexById_.assign(std::size_t(maxId + 1), -1);
        for (std::size_t i = 0; i < buildings.size(); ++i)
            if (buildings[i].id >= 0)
                buildingIndexById_[std::size_t(buildings[i].id)] = int(i);
    }
};

// Готовит состояние из загруженного содержания.
//
// Логика:
//   1. Юниты берутся из секции `UNITS` карты: тип, сторона, клетка,
//      уровень, направление. Позиция ставится в центр клетки.
//   2. Здания собираются из клеток через `collectBuildings`, владелец и
//      прочность — из `buildings.json` по номеру тайла центра.
//   3. Ресурсы сторон создаются по `resources.json`.
//   4. Строится сетка проходимости.
//   5. ГПСЧ получает зерно: если seed не ноль — он, иначе хеш имени миссии.
//
// Вход: content — загруженные данные; seed — зерно (0 — взять из миссии).
// Выход: готовое состояние.
SimState initSim(const Content& content, std::uint32_t seed = 0);

// Отдаёт приказ идти в клетку.
//
// Логика: цель запоминается в клетках, действие переключается на Move,
// память обхода сбрасывается. Если цель недостижима или занята — приказ
// всё равно ставится: юнит подойдёт как можно ближе (обход упрётся и
// движение остановится).
//
// Вход: state — состояние; unitId — номер юнита; x,y — клетка цели;
//   playerOrder — прямой приказ игрока: снимает цель атаки, а если юнит
//   в замахе (attackPhase == 1), откладывает движение до конца удара.
// Выход: true, если юнит найден и жив.
bool orderMove(SimState& state, int unitId, int x, int y,
               bool playerOrder = false, const Content* content = nullptr);

// Отдаёт приказ атаковать цель.
//
// Логика: цель запоминается, действие переключается на Attack. Если цель
// вне дистанции, юнит идёт к ней: маршрут строится до соседней с целью
// клетки. Дистанция ближнего боя — 1 клетка (включая диагональ), у
// стрелков и осадных — из данных (attack_type).
//
// Вход: state; attackerId; targetId; force — разрешить свою цель;
// automatic — цель выбрана автосканом (для неё действует лимит обхода);
// keepGroup — не снимать признак группового приказа (групповая атака/ответ).
// Выход: true, если оба юнита найдены и живы.
bool orderAttack(SimState& state, int attackerId, int targetId,
                 bool force = false, bool automatic = false,
                 bool keepGroup = false);

// Приказ атаковать здание (дом, казарму, шахту).
//
// Логика: юнит идёт к ближайшей клетке у блока здания, затем бьёт его
// каждые attack_ticks. Урон по зданию — (FORCE + (R & 7)) >> 3, как в
// оригинале (Глава 05). По уничтожении здание попадает в razedBuildings,
// и игра убирает его тайлы с карты.
bool orderAttackBuilding(SimState& state, int attackerId, int buildingId,
                         bool keepGroup = false);

// Приказ оживить труп (WLIH.A80, ZZ19).
//
// Логика: маг должен уметь оживлять (raise_dead в данных), иметь ману
// на заклинание, а цель — быть трупом с видом < 8 (люди и кунги).
//
// Вход: state; content; casterId — маг; corpseId — труп.
// Выход: true, если приказ принят. Юнит, не умеющий оживлять (raise_dead),
// приказ не получает.
bool orderRaise(SimState& state, const Content& content, int casterId,
                int corpseId);

// Приказ магу применить заклинание.
//
// Логика: проверяются роль мага, наличие заклинания в книге, мана, дальность
// и тип цели. Призывы и мгновенные эффекты (лечение, аура, сфера, зрение)
// срабатывают сразу; дождь и смерч создают площадное поле, которое тикает
// в updateSpells.
//
// Вход: state; content; casterId; spellId — 10..21; targetUnitId — цель для
//   unit-заклинаний (-1, если нет); tx,ty — точка для point-заклинаний.
// Выход: true, если заклинание применено.
bool orderSpell(SimState& state, const Content& content, int casterId,
                int spellId, int targetUnitId, int tx, int ty,
                std::string* reason = nullptr);

// Ручной приказ дальнего заклинания.
//
// Если цель уже в радиусе, заклинание применяется сразу (как orderSpell).
// Если цель дальше, приказ запоминается в UnitState::pendingSpell*, маг
// идёт к клетке цели и применяет заклинание при входе в радиус. Мана
// списывается только в момент фактического каста. «Смерч» (14) перед
// созданием ждёт такт (state.tick & 7) == 0, как в оригинале; этим же
// путём пользуется ИИ.
//
// Вход: state; content; casterId; spellId; targetUnitId — id цели-юнита
//   или -1; tx,ty — клетка для точечных заклинаний.
// Выход: true, если каст выполнен или приказ подхода принят.
bool orderSpellManual(SimState& state, const Content& content, int casterId,
                      int spellId, int targetUnitId, int tx, int ty,
                      std::string* reason = nullptr);

// Снимает только отложенный ручной каст (не трогая движение и действие).
void cancelPendingSpell(UnitState& u);

// Лесная клетка? По terrain.json лес — тайлы 61..63 (непроходимые).
//
// Вход: map; x, y.
// Выход: true, если в клетке лес.
bool isForestTile(const Content& content, const MapData& map, int x, int y);

// Центр шахты? Тайл 78 (buildings.json, ключ mine).
//
// Вход: map; x, y.
// Выход: true, если в клетке центр рудника.
bool isMineTile(const Content& content, const MapData& map, int x, int y);

struct FogState;

// Есть ли на карте хотя бы один разведанный источник (лес или шахта).
bool hasKnownHarvestSource(const SimState& state, const Content& content,
                           bool mine, const FogState* fog = nullptr);

// Приказ рабочему добывать ресурс.
//
// Логика: ищется ближайший источник — лес (лесные клетки) или шахта
// (здание с ключом mine) — и рабочий начинает цикл: дойти, поработать,
// отнести груз на своё здание, вернуться.
//
// Вход: state; content — данные (темп добычи, типы юнитов); unitId;
//       mine — true для шахты (деньги), false для леса.
// Выход: true, если приказ принят (юнит — рабочий и источник найден).
bool orderHarvest(SimState& state, const Content& content, int unitId, bool mine,
                  const FogState* fog = nullptr, bool manual = false);

// Приказ добывать конкретную клетку: клик по лесу или по шахте.
//
// Логика: проверяется, что в клетке лес (61..63) или центр шахты (78);
// рабочий получает цикл добычи именно на эту клетку.
//
// Вход: state; content; unitId; cellX/cellY; mine — шахта или лес.
// Выход: true, если приказ принят (юнит рабочий и клетка подходит).
bool orderHarvestAt(SimState& state, const Content& content, int unitId,
                    int cellX, int cellY, bool mine,
                    const FogState* fog = nullptr, bool manual = false);

// Групповой приказ рабочим рубить лес в районе (cellX, cellY): распределяет
// крестьян по разным доступным деревьям вокруг точки клика.
int orderGroupHarvestAt(SimState& state, const Content& content,
                        const std::vector<int>& ids, int cellX, int cellY,
                        const FogState* fog = nullptr);

// Групповой приказ добывать: лес ищется от первого рабочего и распределяется.
int orderGroupHarvest(SimState& state, const Content& content,
                      const std::vector<int>& ids, bool mine,
                      const FogState* fog = nullptr);

// Прекращает добычу и возвращает обычный вид (снимает «с грузом»).
void cancelHarvest(SimState& state, int unitId);

// Останавливает цикл добычи, но сохраняет груз в руках рабочего (при движении).
void stopHarvestLoop(SimState& state, int unitId);

// Отправляет рабочего с грузом сдать его на ближайший принимающий склад.
bool orderDeliverCargo(SimState& state, const Content& content, int unitId);

// Принимает ли здание с данным описанием указанный ресурс.
inline bool buildingAcceptsResource(const BuildingInfo& info, bool isGold) {
    const bool isMain = (info.key == "main" || info.key == "main_kungi");
    const bool isFort = (info.key == "fort" || info.key == "fort_kungi");
    const bool isSawmill =
        (info.key == "sawmill" || info.key == "sawmill_kungi");
    return isGold ? (isMain || isFort) : (isMain || isSawmill);
}

// Сбрасывает груз из рук рабочего и возвращает обычный вид.
void dropCargo(SimState& state, int unitId);

// Приказ построить здание.
//
// Логика:
//   1. Проверяется, что юнит — рабочий, а площадь под здание свободна и
//      проходима.
//   2. Стоимость не списывается и не резервируется: проверка и списание
//      выполняются один раз при закладке стройматериалов в updateBuild.
//      Если к приходу ресурсов не хватает, рабочий останавливается без
//      создания площадки и без возврата.
//   3. Рабочий идёт к центру площадки и строит build_ticks тиков.
//
// Вход: state; content; unitId; buildType — id из buildings.json;
//   cx/cy — клетка центра.
// Выход: true, если приказ принят.
// Запуск исследования ветки.
//
// Логика:
//   1. Проверяются сторона, номер ветки и текущий уровень (не максимум).
//   2. Цена и время берутся из tech.json (cost и time уровня).
//   3. Деньги списываются сразу, ветка получает таймер.
//
// Вход: state; content; side; branch — номер ветки 0..5 (archer, blade,
//   shield, horse, cleric, wizard); reason — причина отказа.
// Выход: true, если исследование начато.
bool requestResearch(SimState& state, const Content& content, int side,
                     int branch, std::string* reason = nullptr);

// Отменяет текущее исследование ветки и возвращает потраченное золото.
bool cancelResearch(SimState& state, const Content& content, int side,
                    int branch);

// Сколько уровней изучено в ветке (0..max).
int researchLevel(const SimState& state, int side, int branch);

// Приказ зданию готовить юнита.
//
// Логика: здание должно быть достроено и принадлежать стороне; время берётся
// из units.json (hire_ticks, таблица hcTIME в WLIG/WLib4: 100..200 тиков).
// По истечении времени юнит появляется на свободной клетке рядом.
//
// Вход: state; content; buildingId; unitType — id из units.json; reason —
//   причина отказа (может быть nullptr).
// Выход: true, если приказ принят.
// Вход: state; content; buildingId; unitType — id из units.json; reason —
//   причина отказа (может быть nullptr); checkFood — проверять ли лимит еды
//   (ИИ по умолчанию его не проверяет, как в оригинале — OPT №33).
// Выход: true, если приказ принят.
bool orderProduce(SimState& state, const Content& content, int buildingId,
                  int unitType, std::string* reason = nullptr,
                  bool checkFood = true);

// Проверяет, можно ли добавить ещё одного юнита unitType в очередь здания
// (с учётом уже стоящих в очереди заказов, ресурсов, еды и лимита слотов).
bool canQueueProduce(const SimState& state, const Content& content,
                     int buildingId, int unitType,
                     std::string* reason = nullptr, bool checkFood = true);

// Есть ли у стороны готовое (достроенное) здание с указанным ключом.
bool hasReadyBuildingKey(const SimState& state, const Content& content,
                         int side, const std::string& key);

// Пустая строка, если все требуемые здания построены; иначе «нужно: <Имя>».
std::string missingUnitRequirement(const SimState& state,
                                   const Content& content, int side,
                                   int unitType);

// Отменяет последний заказ найма: сначала из очереди, затем текущий.
//
// Логика: если очередь не пуста — убирается последний заказ; если пуста,
// отменяется текущее производство (полная стоимость возвращается —
// осознанное отступление от оригинала). Ожидающие заказы не оплачены.
// Глубина очереди на одну кнопку — до 9.
//
// Вход: state; content; buildingId; reason — причина отказа.
// Выход: true, если заказ отменён.
bool cancelProduceOrder(SimState& state, const Content& content, int buildingId,
                        std::string* reason = nullptr);

// Перемещает ожидающий заказ queue[index] в начало/конец очереди.
// Текущий produceType не затрагивается; деньги не списываются и не
// возвращаются. Индекс относится только к ожидающей очереди (0 — следующий
// после текущего производства).
bool moveQueuedProduceToFront(SimState& state, int buildingId, int index,
                              std::string* reason = nullptr);
bool moveQueuedProduceToEnd(SimState& state, int buildingId, int index,
                            std::string* reason = nullptr);

// Удаляет ожидающий заказ queue[index] (неоплаченный; без возврата денег —
// оплата происходит только при запуске). Текущий produceType не меняет.
bool removeQueuedProduceAt(SimState& state, int buildingId, int index,
                           std::string* reason = nullptr);

// Задаёт точку сбора здания. append добавляет точку в цепочку.
bool setBuildingRallyPoint(SimState& state, const Content& content,
                           int buildingId, int x, int y, bool append);

// Отменяет строящееся здание (кнопка «Отмена» в меню недостроенного здания).
// На стадии досок возвращается 100% затрат, на стадии каркаса — 80%.
// Рабочие освобождаются, а площадка попадает в razedBuildings.
bool cancelBuildingConstruction(SimState& state, const Content& content,
                                int buildingId);

// Можно ли ставить здание в этой клетке (без оплаты).
//
// Логика: проверяются те же условия, что и в orderBuild (площадка, грунт,
// дорога своего цвета по периметру, лимиты), но без списания ресурсов.
// side — сторона строителя (0 — люди, 1 — кунги; -1 — пропустить проверку
// дороги и лимитов для совместимости со старыми тестами).
//
// Логика: проверяются те же условия, что и в orderBuild, но без списания
// ресурсов и без приказа — нужно для подсветки места под курсором.
//
// Вход: state; content; buildType — id из buildings.json; cx/cy — центр.
// Выход: true, если площадка свободна и проходима.
bool canPlaceBuilding(const SimState& state, const Content& content,
                      int buildType, int cx, int cy, int side = -1);

// Постройка дороги (тайл 7 для людей, 8 для кунгов) в клетке (cx, cy).
bool canPlacePath(const SimState& state, const Content& content, int side,
                  int cx, int cy);
bool orderBuildPath(SimState& state, const Content& content, int side,
                    int cx, int cy, std::string* reason = nullptr);

// Частокол: тайл 66, 100 золота и 75 леса.
bool canPlaceWall(const SimState& state, const Content& content, int side,
                  int cx, int cy);
bool orderBuildWall(SimState& state, const Content& content, int side,
                    int cx, int cy, std::string* reason = nullptr);

// Приказ катапульте (7, 16) вести огонь по площади в клетку.
bool orderAttackArea(SimState& state, const Content& content, int attackerId,
                     int cx, int cy, bool force = false);

bool orderBuild(SimState& state, const Content& content, int unitId,
                int buildType, int cx, int cy, std::string* reason = nullptr);

// Приказ рабочему чинить повреждённое здание своей стороны.
bool orderRepair(SimState& state, const Content& content, int unitId,
                 int buildingId, std::string* reason = nullptr);

// Ctrl+ПКМ: поставить ремонт/добычу в очередь рабочего. Если рабочий
// свободен, приказ выполняется сразу; иначе копится в waypoints и
// выполняется по мере завершения предыдущих.
bool queueRepairOrder(SimState& state, const Content& content, int unitId,
                      int buildingId);
bool queueHarvestMineOrder(SimState& state, const Content& content,
                           int unitId, int cellX, int cellY,
                           const FogState* fog = nullptr);
bool queueMoveOrder(SimState& state, int unitId, int x, int y);

// Полная остановка: снимает движение, цель, добычу и ответный удар.
//
// Вход: state; unitId. Побочные эффекты: юнит переходит в Idle.
void orderStop(SimState& state, int unitId);

// Переход в стойку «Держать»: снимает старые приказы, включая отложенный
// ход, путевые точки, групповое ожидание и ответный удар, и ставит Hold.
// Не отменяет добычу/стройку/ремонт и не двигает юнита.
void applyHoldStance(UnitState& u);

// Переключает автоподдержку юнита игрока: spellId 16 — священник (5),
// 19 — некромант (14). Возвращает true, если режим был переключён.
bool toggleAutoSupport(SimState& state, int unitId, int spellId);

// Сила удара/снаряда и защита с учётом исследований стороны.
//
// Логика: ветки «Клинок», «Лучники» и «Щиты» меняют параметры юнита.
// Вход: state; content; u — юнит. Выход: значение с бонусами.
int effectiveForce(const SimState& state, const Content& content, const UnitState& u);
int effectiveShot(const SimState& state, const Content& content, const UnitState& u);
int effectiveDefense(const SimState& state, const Content& content, const UnitState& u);

// Активен ли босс-патч миссии 114 для этого типа: имя, портрет и урон 200
// применяются к варлоку (тип 15), пока босс-патч включён.
bool isTalabrukBoss(const SimState& state, int unitType);

// Скорость с учётом исследований («Кони»): у конников растёт по уровням.
int effectiveSpeed(const SimState& state, const Content& content, const UnitState& u);
int effectiveDiagSpeed(const SimState& state, const Content& content,
                       const UnitState& u);

// Отменяет начатое оживление (игрок отдал другой приказ).
void cancelRaise(SimState& state, int unitId);

// Дистанция атаки в клетках для типа.
//
// Лук — 6, осадные — 8, магия — 5, ближний бой — 1.
int attackRangeCells(const Content& content, int type);

// Проверяет триггеры миссии и, если условие выполнено, применяет
// следствие: победа, поражение или сообщение.
//
// Логика:
//   1. Если миссия уже завершена — ничего не делает.
//   2. Для каждого несработавшего триггера проверяется условие:
//        Time         — тик симуляции дошёл до ticks;
//        ZoneEntered  — в зоне есть хотя бы один юнит нужной стороны;
//        UnitsInZone  — в зоне не меньше count юнитов нужной стороны.
//   3. Сработавший триггер помечается и применяется один раз.
//
// Вход: state — состояние (меняется: триггеры, исход, события).
void checkTriggers(SimState& state);

// Один шаг симуляции — 1/50 секунды.
//
// Логика (порядок систем фиксирован):
//   1. Таймеры действий.
//   2. Приказы (сейчас: цель движения уже стоит в юните).
//   3. Движение к цели с обходом препятствий.
//   4. Магия: оживление трупов.
//   5. Бой: замах, удар, восстановление, смерть.
//   6. Экономика (пока нет).
//   7. Уборка мёртвых и гниение трупов.
//   8. Триггеры миссии.
//   9. Тик увеличивается, ГПСЧ прокручивается.
//
// Вход: state — состояние (меняется); content — данные (скорости юнитов).
void stepSim(SimState& state, const Content& content,
             const FogState* playerFog = nullptr);

// Снапшот состояния в JSON — для сравнения прогонов и отладки.
//
// Логика: пишется tik, состояние ГПСЧ и все сущности в порядке списков.
// Формат стабилен: одинаковое состояние даёт одинаковый текст.
//
// Вход: state — состояние.
// Выход: текст JSON.
std::string dumpSim(const SimState& state);

// Прокрутка ГПСЧ (xorshift32).
//
// Вход: state — состояние симуляции (меняется).
// Выход: следующее 32-битное число.
std::uint32_t nextRandom(SimState& state);

// Случайное число в диапазоне [0, bound).
int randomBelow(SimState& state, int bound);

}  // namespace br
