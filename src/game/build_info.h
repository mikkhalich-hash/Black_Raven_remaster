// game/build_info — подпись версии и даты сборки для интерфейса.
#pragma once

#include <string>

namespace br {

// Преобразует дату компилятора __DATE__ ("Mmm dd yyyy") в "ДД.ММ.ГГГГ".
// При некорректной строке возвращает "дата неизвестна".
std::string formatBuildDate(const char* compilerDate);

// Строка главного меню: "Релизная версия · сборка ДД.ММ.ГГГГ".
std::string mainMenuBuildLabel();

}  // namespace br
