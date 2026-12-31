#include "game/build_info.h"

#include <cstdio>

namespace br {

std::string formatBuildDate(const char* compilerDate) {
    if (!compilerDate) return "дата неизвестна";
    char month[4] = {};
    int day = 0;
    int year = 0;
    if (std::sscanf(compilerDate, "%3s %d %d", month, &day, &year) != 3)
        return "дата неизвестна";
    static const char* const months[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int monthIndex = -1;
    for (int i = 0; i < 12; ++i) {
        if (month[0] == months[i][0] && month[1] == months[i][1] &&
            month[2] == months[i][2]) {
            monthIndex = i + 1;
            break;
        }
    }
    if (monthIndex < 1 || day < 1 || day > 31 || year < 1970)
        return "дата неизвестна";
    char out[16] = {};
    std::snprintf(out, sizeof out, "%02d.%02d.%04d", day, monthIndex,
                  year);
    return out;
}

std::string mainMenuBuildLabel() {
    return std::string("Релизная версия · сборка ") +
           formatBuildDate(__DATE__);
}

}  // namespace br
