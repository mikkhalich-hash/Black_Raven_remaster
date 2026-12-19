// editor/files — системные диалоги выбора файла и файловые операции редактора.
//
// Зачем. Редактор открывает, сохраняет и создаёт карты .brmap; выбор файла
// идёт через системное окно SDL3, результат приходит в callback из другого
// потока. Логика и интерфейс файловых операций вынесены из main.cpp, чтобы
// не раздувать монолитный редактор.
//
// Зависимости: SDL3 (диалоги), core/content.h (загрузка), core/map.h,
//   render/atlas.h, render/font.h.
// Потокобезопасность: callback диалога и главный поток синхронизируются
// внутренним мьютексом; остальные функции вызываются из главного потока.
#pragma once

#include <SDL3/SDL.h>

#include <functional>
#include <string>
#include <vector>

#include "core/map.h"

namespace br {
class FontAtlas;
class TileAtlas;
struct Content;
}  // namespace br

namespace ed {

// Состояние результата диалога.
enum class DialogState {
    None = 0,   // ещё ничего не пришло или уже забрано
    Chosen,     // пользователь выбрал файл
    Cancelled,  // пользователь отменил выбор
    Error,      // диалог завершился ошибкой
};

// Результат асинхронного диалога.
struct DialogResult {
    DialogState state = DialogState::None;
    std::string path;    // выбранный путь (для Chosen)
    std::string error;   // текст ошибки (для Error)
};

// Доступен ли системный диалог в текущем видеорежиме.
//
// Вход: нет.
// Выход: false для dummy/offscreen (headless-тесты) и при неинициализированном
//   видео; иначе true.
bool dialogsAvailable();

// Показывает системный диалог открытия .brmap.
//
// Вход: window — окно редактора; defaultLocation — папка или файл, с которого
//   начать выбор (пустая строка — по умолчанию ОС).
// Выход: true, если диалог запущен; false, если диалог уже открыт, недоступен
//   или передан пустой window.
// Побочные эффекты: результат придёт в pollDialog().
bool showOpenDialog(SDL_Window* window, const std::string& defaultLocation);

// Показывает системный диалог сохранения .brmap.
//
// Вход/выход: как у showOpenDialog().
bool showSaveDialog(SDL_Window* window, const std::string& defaultLocation);

// Идёт ли сейчас диалог.
bool dialogPending();

// Забирает готовый результат диалога.
//
// Вход: нет.
// Выход: результат; после вызова состояние сбрасывается в None.
DialogResult pollDialog();

// Проверяет, заканчивается ли путь на .brmap (без учёта регистра).
bool hasMapExtension(const std::string& path);

// Добавляет расширение .brmap, если его нет.
std::string ensureMapExtension(const std::string& path);

// Создаёт новую пустую карту 64x64.
//
// Логика:
//   1. Тайлы — трава (номер 1), юнитов нет.
//   2. Секции MISSION/MUSIC/TILESET/LEVEL копируются из текущей карты;
//      в MISSION имя меняется на «Новая миссия».
//   3. Зоны и триггеры (секции 7/8) не копируются.
//
// Вход: source — текущая карта-образец.
// Выход: карта v4, готовая к сохранению в .brmap.
br::MapData makeNewMap(const br::MapData& source);

// Действие, которое ждёт подтверждения несохранённых правок.
enum class PendingAction { None, Open, New, Quit };

// Связка с состоянием редактора, которым управляют файловые операции.
// Указатели и ссылки живут не дольше main(); поля заполняет main().
struct FileOpsHost {
    SDL_Renderer* ren = nullptr;
    SDL_Window* window = nullptr;
    br::Content* content = nullptr;
    br::TileAtlas* atlas = nullptr;
    std::string* mapPath = nullptr;
    std::string* outPath = nullptr;
    std::string* currentFile = nullptr;
    std::string* status = nullptr;
    bool* dirty = nullptr;
    bool* running = nullptr;
    const std::vector<std::string>* mods = nullptr;
    // Пересобрать список кистей/свойства/камеру после замены карты.
    std::function<void()> onMapReplaced;
};

// Файловые операции редактора: открыть, сохранить, сохранить как, новый,
// подтверждение несохранённых правок и асинхронные диалоги.
class FileOps {
public:
    explicit FileOps(FileOpsHost host);

    bool modalOpen() const { return pending_ != PendingAction::None; }

    // Запросы действий (кнопки и горячие клавиши).
    void requestOpen();
    void requestNew();
    void requestQuit();
    void requestSave();
    void requestSaveAs();
    void clickFileButton(int index);
    void clickConfirmButton(int index);

    // Обрабатывает файловые горячие клавиши и модальное окно.
    // Вход: key — SDL_Keycode; ctrl/shift — модификаторы.
    // Выход: true, если событие поглощено файловой логикой.
    bool handleKey(SDL_Keycode key, bool ctrl, bool shift);

    // Забирает результат асинхронного диалога и выполняет действие.
    void poll();

    // Отрисовка файловых кнопок панели и модального подтверждения.
    void drawPanel(SDL_Renderer* ren, br::FontAtlas& font,
                   const std::string& status) const;
    void drawModal(SDL_Renderer* ren, br::FontAtlas& font) const;

    // Попадание точки в кнопки; -1 — мимо, 0..2 — номер кнопки.
    static int hitFileButton(float x, float y);
    static int hitConfirmButton(float x, float y);

private:
    bool openMap(const std::string& path);
    bool saveTo(const std::string& rawPath);
    void performNew();
    void beginOpenDialog();
    void beginSaveDialog();
    void performAction(PendingAction act);

    FileOpsHost host_;
    PendingAction pending_ = PendingAction::None;
    PendingAction afterSave_ = PendingAction::None;
    enum class DialogPurpose { None, Open, SaveAs };
    DialogPurpose purpose_ = DialogPurpose::None;
};

}  // namespace ed
