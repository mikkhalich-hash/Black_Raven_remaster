// core/corpses — трупы и фазы гниения.
//
// В оригинале труп не исчезает сразу: он проходит несколько фаз разложения
// (WLIH.A80: KilNxt, NxtTro, TimTro). Тип юнита определяет вид трупа,
// вид задаёт цепочку фаз и время каждой фазы. Последняя фаза исчезает.
//
// Цепочки (по данным игры):
//   3 -> 2 -> 1 -> 0          пехота людей (все, кроме катапульты)
//   7 -> 6 -> 5 -> 4          пехота кунгов
//   10 -> 8, 11 -> 12, 13/14/15 -> 12, 16/17 — одна фаза
//   катапульта (тип 7 и 16)   отдельный спрайт, фаза 80 тиков
//
// Спрайты лежат в wmisc.dat с начала файла: вид * 64 байта, кадр 16x16.
// Крупный труп катапульты — отдельный спрайт 24x24 из wscreat1.dat (+8608),
// он задаётся блоком "big" и рисуется поверх клетки.
//
// Зависимости: core/json.h.
// Потокобезопасность: только чтение после загрузки.
#pragma once

#include <string>
#include <vector>

#include "core/error.h"
#include "core/expected.h"

namespace br {

// Одна фаза разложения.
struct CorpseView {
    int ticks = 0;     // сколько тиков длится фаза
    int next = -1;     // следующая фаза; -1 — труп исчезает
};

// Таблица трупов.
struct CorpseTable {
    // Геометрия спрайтов в файле.
    std::string file;        // wmisc.dat
    std::string png;         // цветной PNG-атлас (пусто — из .dat)
    int offset = 0;          // смещение первого вида
    int width = 16;          // ширина кадра
    int height = 16;         // высота кадра
    int frameBytes = 64;     // байт на кадр

    // Крупный труп (катапульта), отдельный спрайт 24x24.
    // bigView — номер вида, который рисуется крупно; -1 — нет.
    std::string bigPng;
    std::string bigFile;
    int bigOffset = 0;
    int bigWidth = 24;
    int bigHeight = 24;
    int bigFrameBytes = 144;
    int bigView = -1;

    std::vector<CorpseView> views;     // фазы по видам
    std::vector<int> typeToView;       // тип юнита -> вид
};

// Читает corpses.json, возвращая типизированный результат.
//
// Ошибки: NotFound/ParseError — см. loadJsonFile; InvalidData —
// геометрия/смещение спрайта, отсутствие источника спрайтов, нулевое
// время фазы, пустые views, крупный труп без вида/файла, битые ссылки
// next/type_to_view, пустое или короткое (<27) соответствие типов.
// field — sprite/big/views/type_to_view или пусто.
[[nodiscard]] tl::expected<CorpseTable, LoadError> loadCorpses(
    const std::string& path);

// Устаревшая обёртка. Удалить, когда grep покажет ноль вызовов старой формы.
std::string loadCorpses(const std::string& path, CorpseTable& out);

// Вид трупа для типа юнита.
//
// Вход: table; type — тип юнита.
// Выход: номер вида; -1, если тип неизвестен.
int corpseViewForType(const CorpseTable& table, int type);

// Время фазы в тиках.
//
// Вход: table; view — номер вида.
// Выход: тиков до следующей фазы; 0, если вида нет.
int corpsePhaseTicks(const CorpseTable& table, int view);

// Следующая фаза.
//
// Вход: table; view — текущий вид.
// Выход: следующий вид или -1, если труп должен исчезнуть.
int corpseNextView(const CorpseTable& table, int view);

}  // namespace br
