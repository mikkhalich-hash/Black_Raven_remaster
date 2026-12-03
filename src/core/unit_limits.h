// core/unit_limits — общий предел номеров типов юнитов.
//
// В оригинале 27 типов (0..26). Тип 27 — добавленный вручную «рыцарь (свой)».
// Запас до 64 оставлен для модов: жёсткая граница 27 не должна блокировать
// загрузку unit_menu.json/units_sprites.json с новыми типами.
#pragma once

namespace br {

// Число допустимых типов; корректные id — 0..kMaxUnitTypes-1.
inline constexpr int kMaxUnitTypes = 64;

// Наибольший допустимый id типа.
inline constexpr int kMaxUnitTypeId = kMaxUnitTypes - 1;

}  // namespace br
