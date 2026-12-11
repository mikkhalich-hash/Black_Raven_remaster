// core/resources — хранение и контроль ресурсов: реализация.
//
// Подробное описание — в core/resources.h. Источник правил: WLIG.A80
// (aMONEY, aWOOD, dMN_WD, can_d), значения по умолчанию — W~VAR.A80
// (MONEY1 = 0, WOOD1 = 150).
//
// Зависимости: core/json.h, <algorithm>.
#include "core/resources.h"

#include <algorithm>

#include "core/json.h"
#include "core/load_util.h"

namespace br {

namespace {

// Читает целое поле объекта.
int fieldInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

// Читает строковое поле объекта.
std::string fieldStr(const json::Value& obj, const char* key) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

}  // namespace

// Номер ресурса по роли. Описание — в resources.h.
int ResourceData::indexOfRole(const std::string& role) const {
    if (role.empty()) return -1;
    for (std::size_t i = 0; i < kinds.size(); ++i)
        if (kinds[i].role == role) return int(i);
    return -1;
}

ResourcePool::ResourcePool(const ResourceData& data, int sides)
    : data_(data), sides_(sides < 1 ? 1 : sides) {
    values_.assign(std::size_t(sides_) * data_.kinds.size(), 0);
    resetToStart();
}

int& ResourcePool::at(int side, int kind) {
    return values_[std::size_t(side) * data_.kinds.size() + std::size_t(kind)];
}

const int& ResourcePool::at(int side, int kind) const {
    return values_[std::size_t(side) * data_.kinds.size() + std::size_t(kind)];
}

void ResourcePool::resetToStart() {
    for (int s = 0; s < sides_; ++s)
        for (std::size_t k = 0; k < data_.kinds.size(); ++k)
            values_[std::size_t(s) * data_.kinds.size() + k] = data_.kinds[k].start;
}

int ResourcePool::amount(int side, int kind) const {
    if (side < 0 || side >= sides_) return 0;
    if (kind < 0 || std::size_t(kind) >= data_.kinds.size()) return 0;
    return at(side, kind);
}

int ResourcePool::add(int side, int kind, int amount) {
    if (side < 0 || side >= sides_) return 0;
    if (kind < 0 || std::size_t(kind) >= data_.kinds.size()) return 0;
    if (amount == 0) return 0;

    // Отрицательное значение — списание (не ниже нуля). Сумму считаем в
    // long long: before + amount может переполнить int.
    const int max = data_.kinds[std::size_t(kind)].max;
    const int before = at(side, kind);
    const long long requested = static_cast<long long>(before) + amount;
    const int after = int(std::clamp<long long>(requested, 0, max));
    at(side, kind) = after;
    return after - before;
}

SpendResult ResourcePool::canAfford(int side,
                                    std::span<const std::pair<int, int>> costs,
                                    int* missingKind) const {
    if (side < 0 || side >= sides_) return SpendResult::BadKind;
    for (const auto& c : costs) {
        if (c.first < 0 || std::size_t(c.first) >= data_.kinds.size())
            return SpendResult::BadKind;
        if (c.second < 0) return SpendResult::BadKind;
        if (at(side, c.first) < c.second) {
            if (missingKind) *missingKind = c.first;
            return SpendResult::NotEnough;
        }
    }
    return SpendResult::Ok;
}

SpendResult ResourcePool::spend(int side,
                                std::span<const std::pair<int, int>> costs,
                                int* missingKind) {
    const SpendResult check = canAfford(side, costs, missingKind);
    if (check != SpendResult::Ok) return check;

    for (const auto& c : costs) at(side, c.first) -= c.second;
    return SpendResult::Ok;
}

const ResourceKind* ResourcePool::kind(int index) const {
    if (index < 0 || std::size_t(index) >= data_.kinds.size()) return nullptr;
    return &data_.kinds[std::size_t(index)];
}

std::string ResourcePool::format(int value, int width) {
    std::string digits;
    int v = value < 0 ? 0 : value;
    do {
        digits.push_back(char('0' + v % 10));
        v /= 10;
    } while (v > 0);
    std::reverse(digits.begin(), digits.end());
    while (int(digits.size()) < width) digits.insert(digits.begin(), '0');
    return digits;
}

tl::expected<ResourceData, LoadError> loadResources(const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;

    auto bad = [&](std::string field, std::string msg) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        std::move(field), std::move(msg)});
    };

    const json::Value* list = root.find("resources");
    if (!list || !list->isArray()) return bad("resources", "нет массива resources");

    ResourceData out;
    out.digits = fieldInt(root, "digits", 6);
    if (out.digits < 1 || out.digits > 9) return bad("digits", "digits вне 1..9");
    out.kinds.clear();
    for (const json::Value& item : list->items()) {
        if (!item.isObject()) return bad("resources", "элемент resources не объект");

        ResourceKind k;
        k.id = fieldStr(item, "id");
        k.name = fieldStr(item, "name");
        k.role = fieldStr(item, "role");
        k.max = fieldInt(item, "max", 999999);
        k.start = fieldInt(item, "start", 0);

        if (k.id.empty()) return bad("resources", "у ресурса пустой id");
        if (k.max <= 0) return bad(k.id, "у ресурса " + k.id + " max <= 0");
        if (k.start < 0 || k.start > k.max)
            return bad(k.id, "у ресурса " + k.id + " start вне 0..max");
        if (!k.role.empty()) {
            for (const ResourceKind& other : out.kinds)
                if (!other.role.empty() && other.role == k.role)
                    return bad(k.id, "роль " + k.role + " повторяется");
        }
        for (const ResourceKind& other : out.kinds)
            if (other.id == k.id)
                return bad(k.id, "ресурс " + k.id + " повторяется");

        out.kinds.push_back(std::move(k));
    }

    if (out.kinds.empty()) return bad("resources", "пустой список ресурсов");

    // Номера «денег» и «леса» по роли — код больше не полагается на 0/1.
    out.moneyIndex = out.indexOfRole("money");
    out.woodIndex = out.indexOfRole("wood");

    // Параметры добычи: необязательный блок harvest.
    if (const json::Value* h = root.find("harvest")) {
        out.woodPerTrip = fieldInt(*h, "wood_per_trip", out.woodPerTrip);
        out.chopTicks = fieldInt(*h, "chop_ticks", out.chopTicks);
        out.moneyPerTrip = fieldInt(*h, "money_per_trip", out.moneyPerTrip);
        out.mineTicks = fieldInt(*h, "mine_ticks", out.mineTicks);
        out.mineStockTrips =
            fieldInt(*h, "mine_stock_trips", out.mineStockTrips);
        if (out.woodPerTrip < 0 || out.chopTicks < 1 || out.moneyPerTrip < 0 ||
            out.mineTicks < 1 || out.mineStockTrips < 1)
            return bad("harvest", "некорректные параметры harvest");
    }
    return out;
}

std::string loadResources(const std::string& path, ResourceData& out) {
    auto result = loadResources(path);
    if (!result) {
        const LoadError& e = result.error();
        std::string text =
            e.path.empty() ? e.message : e.path + ": " + e.message;
        if (!e.field.empty()) text += " (" + e.field + ")";
        return text;
    }
    out = std::move(*result);
    return {};
}

}  // namespace br

