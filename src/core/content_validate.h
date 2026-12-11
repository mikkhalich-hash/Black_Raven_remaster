// core/content_validate — проверка целостности Content после загрузки.
//
// Зачем: загрузчики JSON/DAT принимают внешние файлы без проверок. Один
// отрицательный id в units.json → base_[std::size_t(u.id)] = огромный
// индекс → UB в render/units.cpp. Дубли id ломают поиск по каталогу.
// Функция ловит такое до первого кадра.
//
// Зависимости: core/content.h.
// Потокобезопасность: не требуется.
#pragma once

#include <string>

#include "core/content.h"

namespace br {

// Проверяет Content. При strict=false печатает предупреждения и возвращает
// true, если нет фатальных ошибок. При strict=true любая ошибка — false.
// В err (если не nullptr) — первая ошибка.
bool validateContent(const Content& content, bool strict,
                     std::string* err = nullptr);

}  // namespace br
