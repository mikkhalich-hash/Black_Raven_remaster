// core/resources — хранение и контроль ресурсов стороны.
//
// В оригинале ресурсов два: деньги (`MONEY`) и лес (`WOOD`). Оба хранятся
// как шесть десятичных разрядов в двоично-десятичном виде, по байту на
// разряд, младший разряд — по адресу `+5`. Максимум — 999 999.
//
// Сложение и вычитание идут по разрядам с переносом (`WLIG.A80`:
// `aMONEY`, `aWOOD`, `dMN_WD`). Вычитание сначала проверяет, хватает ли
// денег и леса (`can_d`), и только потом списывает — иначе возвращает
// номер ресурса, которого не хватило.
//
// В порте разрядность и список ресурсов задаются данными (`resources.json`),
// чтобы моды могли добавить третий ресурс, не трогая код.
//
// Зависимости: core/json.h, <string>, <vector>.
// Потокобезопасность: не потокобезопасно; вызовы из одного потока симуляции.
#pragma once

#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/error.h"
#include "core/expected.h"

namespace br {

// Описание вида ресурса.
struct ResourceKind {
    std::string id;      // машинное имя: money, wood
    std::string name;    // подпись по-русски
    std::string role;    // роль: money, wood (пусто — своя)
    int max = 999999;    // предел накопления
    int start = 0;       // сколько выдаётся в начале миссии
};

// Все виды ресурсов.
struct ResourceData {
    std::vector<ResourceKind> kinds;

    // Разрядов в подписи значения (resources.json: digits).
    int digits = 6;

    // Номера ресурсов с ролями money/wood (-1 — нет). Код берёт «деньги» и
    // «лес» по роли, а не по индексу 0/1.
    int moneyIndex = -1;
    int woodIndex = -1;

    // Номер ресурса по роли (money, wood, …); -1 — нет.
    int indexOfRole(const std::string& role) const;

    // Параметры добычи (блок "harvest" в resources.json).
    // В оригинале темп задаётся таймерами `TIC` в wlik.asm; точные числа
    // не восстановлены, поэтому вынесены в данные и настраиваются модом.
    int woodPerTrip = 100;  // сколько леса приносит одна ходка
    int chopTicks = 60;     // сколько ударов по лесу (BrWOOD)
    int moneyPerTrip = 100;  // сколько денег даёт одна ходка с шахты
    int mineTicks = 15;      // сколько тиков рабочий находится в шахте
    int mineStockTrips = 100; // запас шахты в ходках (datMIN: 100 в сотнях)
};

// Ошибка при списании: какого ресурса не хватило.
enum class SpendResult {
    Ok = 0,
    NotEnough = 1,     // не хватает; index — номер ресурса
    BadKind = 2,       // неизвестный номер ресурса
};

// Хранилище ресурсов по сторонам.
//
// Логика: две стороны (0 — люди, 1 — кунги), у каждой свой набор значений
// по числу видов ресурсов. Значения меняются только через методы, чтобы
// проверка «хватает ли» и списание шли вместе.
class ResourcePool {
public:
    // Готовит пустое хранилище под данные.
    //
    // Вход: data — виды ресурсов; sides — число сторон.
    // Выход: нет. Побочные эффекты: заполняет значения стартовыми.
    explicit ResourcePool(const ResourceData& data, int sides = 2);

    // Сколько ресурса у стороны.
    int amount(int side, int kind) const;

    // Стартовое значение из данных.
    void resetToStart();

    // Добавляет ресурс с учётом предела (отрицательное значение — списание).
    //
    // Вход: side — сторона; kind — вид; amount — сколько добавить.
    // Выход: сколько реально добавлено (может быть меньше из-за предела).
    int add(int side, int kind, int amount);

    // Хватает ли на набор затрат.
    //
    // Вход: side; costs — пары (вид, количество).
    // Выход: Ok, если хватает; иначе NotEnough с номером первого
    //        недостающего вида (в terms[0] — индекс вида).
    SpendResult canAfford(int side, std::span<const std::pair<int, int>> costs,
                          int* missingKind = nullptr) const;

    // Списывает набор затрат, если хватает.
    //
    // Логика: сначала полная проверка всех видов, потом списание — как
    // `dMN_WD` в оригинале. Частичного списания не бывает.
    //
    // Вход: side; costs — пары (вид, количество).
    // Выход: Ok при успехе; иначе NotEnough и ничего не меняется.
    SpendResult spend(int side, std::span<const std::pair<int, int>> costs,
                      int* missingKind = nullptr);

    // Число видов ресурсов.
    int kindCount() const { return int(data_.kinds.size()); }

    // Номер вида по роли (money, wood); -1 — нет.
    int kindOfRole(const std::string& role) const {
        return data_.indexOfRole(role);
    }

    // Разрядов в подписи значения (из resources.json: digits).
    int digits() const { return data_.digits; }

    // Число сторон.
    int sideCount() const { return sides_; }

    // Описание вида по номеру; nullptr, если номера нет.
    const ResourceKind* kind(int index) const;

    // Подпись значения: шесть разрядов с ведущими нулями, как на панели.
    //
    // Вход: value — значение; width — сколько разрядов (по умолчанию 6).
    // Выход: строка вида "000150".
    static std::string format(int value, int width = 6);

private:
    // Проверяет границы и возвращает ссылку на значение.
    int& at(int side, int kind);
    const int& at(int side, int kind) const;

    ResourceData data_;
    int sides_ = 2;
    std::vector<int> values_;   // side * kinds + kind
};

// Читает resources.json.
//
// Логика:
//   1. Разбирается список видов: id, name, max, start.
//   2. Проверяется, что id не пуст, max больше нуля и виды не повторяются.
//
// Вход: path — путь к файлу; out — куда записать.
// Выход: пустая строка при успехе; иначе текст ошибки.
// Побочные эффекты: заполняет out.
[[nodiscard]] tl::expected<ResourceData, LoadError> loadResources(
    const std::string& path);
std::string loadResources(const std::string& path, ResourceData& out);

}  // namespace br
