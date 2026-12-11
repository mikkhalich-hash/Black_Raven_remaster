// core/content_validate — реализация. Описание — в core/content_validate.h.
#include "core/content_validate.h"

#include <cstdio>
#include <unordered_set>

namespace br {

bool validateContent(const Content& content, bool strict, std::string* err) {
    bool ok = true;
    // Фатальные: ломают игру даже в нестрогом режиме (UB в рендере,
    // неоднозначный поиск по каталогу).
    auto reportFatal = [&](bool cond, const std::string& msg) {
        if (cond) return;
        ok = false;
        if (err && err->empty()) *err = msg;
        std::printf("контент: ошибка: %s\n", msg.c_str());
    };
    // Предупреждения: печатаются всегда; в strict-режиме тоже сбрасывают ok.
    auto reportWarn = [&](bool cond, const std::string& msg) {
        if (cond) return;
        std::printf("контент: предупреждение: %s\n", msg.c_str());
        if (strict) {
            ok = false;
            if (err && err->empty()) *err = msg;
        }
    };
    // Псевдоним для существующих вызовов «report(...)»: диапазоны — это
    // предупреждения, а не фатальные ошибки.
    auto& report = reportWarn;

    // --- Книга заклинаний ---------------------------------------------
    const SpellBook& book = content.spells;
    report(book.maxMana > 0, "maxMana <= 0");
    report(!book.spells.empty(), "книга заклинаний пуста");

    std::unordered_set<int> spellIds;
    for (const SpellDef& s : book.spells) {
        char buf[192];
        std::snprintf(buf, sizeof buf, "spell id %d вне диапазона [0..255]",
                      s.id);
        reportFatal(s.id >= 0 && s.id <= 255, buf);
        if (s.id < 0 || s.id > 255) continue;

        std::snprintf(buf, sizeof buf, "дублирующийся spell id %d", s.id);
        reportFatal(spellIds.insert(s.id).second, buf);

        std::snprintf(buf, sizeof buf,
                      "spell %d: mana %d вне 0..maxMana (%d)", s.id, s.mana,
                      book.maxMana);
        report(s.mana >= 0 && s.mana <= book.maxMana, buf);
    }

    // --- Каталог юнитов ------------------------------------------------
    const UnitCatalog& catalog = content.catalog;
    report(!catalog.units.empty(), "каталог юнитов пуст");

    // Общая с render/units.h константа (см. core/units.h).
    constexpr int kCell = kUnitCellPx;
    std::unordered_set<int> unitIds;
    for (const UnitSprite& u : catalog.units) {
        char buf[192];
        std::snprintf(buf, sizeof buf, "unit id %d < 0", u.id);
        // Именно этот случай роняет render/units.cpp.
        reportFatal(u.id >= 0, buf);
        if (u.id < 0) continue;

        std::snprintf(buf, sizeof buf, "дублирующийся unit id %d", u.id);
        reportFatal(unitIds.insert(u.id).second, buf);

        std::snprintf(buf, sizeof buf, "unit %d: %dx%d больше ячейки %dx%d",
                      u.id, u.width, u.height, kCell, kCell);
        report(u.width > 0 && u.height > 0 && u.width <= kCell &&
                   u.height <= kCell,
               buf);

        std::snprintf(buf, sizeof buf, "unit %d: frames <= 0", u.id);
        report(u.frames > 0, buf);

        std::snprintf(buf, sizeof buf, "unit %d: offset < 0", u.id);
        report(u.offset >= 0, buf);
    }

    return ok;
}

}  // namespace br
