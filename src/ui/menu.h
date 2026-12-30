// ui/menu — экраны меню в стиле оригинала (главное меню и пауза).
//
// Оформление: чёрный фон, жёлтый заголовок, пункты — строками; выбранный
// пункт инвертируется (жёлтый фон, чёрный текст) — как в ZX-игре.
//
// Управление: вверх/вниз (стрелки или W/S), Enter/пробел, Esc; мышь —
// наведение и клик по пункту.
//
// Зависимости: SDL3, render/font.h.
#pragma once

#include <SDL3/SDL.h>

#include <functional>
#include <string>
#include <vector>

#include "render/font.h"

namespace br {

// Пункт меню.
struct MenuItem {
    std::string label;
    bool enabled = true;
    bool deletable = false;   // показать квадратный крестик справа
};

// Прямоугольники пунктов при текущем числе пунктов (для мыши и отрисовки).
//
// Вход: count — число пунктов.
// Выход: прямоугольники в экранных координатах.
std::vector<SDL_FRect> menuRects(std::size_t count);

// Показывает стартовую заставку на durationMs мс или до нажатия.
void showSplashScreen(SDL_Renderer* ren, const std::string& imagePath,
                      int durationMs = 2500);

// Рисует меню. Возвращает прямоугольники пунктов.
//
// Вход: ren; font; title; subtitle; items; selected — номер выбранного;
//   overlay — затемнить фон вместо заливки (для паузы);
//   retroWindow — классическое синее окно с тенью и цифрами.
std::vector<SDL_FRect> drawMenu(SDL_Renderer* ren, br::FontAtlas& font,
                                const std::string& title,
                                const std::string& subtitle,
                                const std::vector<MenuItem>& items, int selected,
                                bool overlay = false,
                                bool retroWindow = false);

// Запускает цикл меню (главное меню).
//
// Вход: ren; font; title; subtitle; items; allowEsc — выход по Esc.
//   renderBackground — необязательная отрисовка живого фона;
//   deleteRequest — если задан, клик по X/Delete возвращает -2 и номер
//   строки в *deleteRequest, не закрывая меню.
// Выход: номер выбранного пункта; -1 — Esc или закрытие окна;
//   -2 — запрос удаления строки.
int runMenu(SDL_Renderer* ren, br::FontAtlas& font, const std::string& title,
            const std::string& subtitle, const std::vector<MenuItem>& items,
            bool allowEsc,
            const std::function<void()>& renderBackground = nullptr,
            int* deleteRequest = nullptr);

// Экран титров: читает UTF-8-текст из creditsPath и показывает его с
// прокруткой. Возврат — Esc, Enter/KP_Enter или ЛКМ; прокрутка — стрелки,
// W/S, PageUp/PageDown, Home/End и колесо мыши.
//
// Вход: ren; font; creditsPath — путь к текстовому файлу титров.
void runCredits(SDL_Renderer* ren, br::FontAtlas& font,
                const std::string& creditsPath);

// Вид строки титров после разбора разметки assets/data/credits.txt.
enum class CreditLineKind {
    Gap,
    Title,
    Subtitle,
    Section,
    Role,
    Name,
    Body,
};

// Одна строка готового макета титров. Абзацы уже перенесены по ширине.
struct CreditLine {
    CreditLineKind kind = CreditLineKind::Body;
    std::string text;
};

// Разбирает разметку титров и переносит абзацы по ширине maxWidth.
//
// Разметка в начале строки (после необязательных пробелов):
//   «! » — название, «. » — подзаголовок, «# » — раздел,
//   «> » — роль, «@ » — имя. Строки без маркера — абзацы:
//   подряд идущие строки склеиваются в один абзац до пустой строки.
//
// Вход: raw — строки файла; font — шрифт WFONT; maxWidth — ширина
// колонки в логических пикселях для абзацев (масштаб 2).
// Выход: строки макета без служебных маркеров; соседние пустые
// строки и пустые края сворачиваются в один Gap / отбрасываются.
std::vector<CreditLine> layoutCredits(const std::vector<std::string>& raw,
                                      const br::FontAtlas& font,
                                      float maxWidth);

// Что выбрал игрок в паузе.
enum class PauseResult {
    None = 0,
    Resume,     // продолжить
    Restart,    // начать с начала
    SaveGame,   // сохранить игру
    LoadGame,   // загрузить игру
    Briefing,   // показать окно задания
    Music,      // выбор мелодии в плеере
    Settings,   // открыть настройки
    PeasantSettings,  // отдельно: поведение крестьян
    MainMenu,   // выйти в главное меню
    Quit,       // выйти из игры
};

// Меню паузы: состояние, ввод (клавиши и мышь) и отрисовка.
class PauseMenu {
public:
    // Открывает меню (сброс выбора).
    void open(bool canLoad = true) {
        visible_ = true;
        confirmRestart_ = false;
        canLoad_ = canLoad;
        sel_ = 0;
    }
    // Закрывает меню.
    void close() {
        visible_ = false;
        confirmRestart_ = false;
    }
    // Открыто ли меню.
    bool visible() const { return visible_; }

    // Обрабатывает событие.
    //
    // Вход: ev.
    // Выход: выбранное действие (None — пока ничего).
    PauseResult handleEvent(const SDL_Event& ev);

    // Рисует меню поверх игры.
    //
    // Вход: ren; font; mission — название миссии для подзаголовка.
    void draw(SDL_Renderer* ren, br::FontAtlas& font, const std::string& mission);

private:
    bool visible_ = false;
    bool confirmRestart_ = false;
    bool canLoad_ = true;
    int sel_ = 0;
    std::vector<SDL_FRect> rects_;   // из последней отрисовки (для мыши)
};


// Что выбрал игрок в конце миссии.
enum class EndResult {
    None = 0,
    NextMission, // следующая миссия кампании
    Restart,     // начать заново
    MainMenu,    // выйти в главное меню
    Quit,        // выйти из игры
};

// Экран конца миссии: победа/поражение и выбор.
class EndMenu {
public:
    // Открывает экран. Вход: win — миссия выиграна.
    void open(bool win, bool hasNext = false) {
        visible_ = true;
        win_ = win;
        hasNext_ = win && hasNext;
        sel_ = 0;
        rects_.clear();
    }
    void close() { visible_ = false; }
    bool visible() const { return visible_; }

    // Обрабатывает событие. Выход: выбранное действие.
    EndResult handleEvent(const SDL_Event& ev);

    // Рисует экран поверх игры.
    void draw(SDL_Renderer* ren, br::FontAtlas& font, const std::string& mission);

private:
    bool visible_ = false;
    bool win_ = false;
    bool hasNext_ = false;
    int sel_ = 0;
    std::vector<SDL_FRect> rects_;
};

}  // namespace br
