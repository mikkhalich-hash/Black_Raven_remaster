// editor/files — системные диалоги выбора файла и файловые операции.
//
// Подробное описание — в editor/files.h.
#include "editor/files.h"

#include <cstring>
#include <cstdio>
#include <mutex>
#include <utility>

#include "core/content.h"
#include "core/error.h"
#include "core/json.h"
#include "data/game_content.h"
#include "render/atlas.h"
#include "render/font.h"

namespace ed {

namespace {

std::mutex gDialogMutex;
bool gDialogBusy = false;
DialogResult gDialogResult;
std::string gDialogLocation;

// Фильтры должны жить до вызова callback, поэтому лежат статически.
const SDL_DialogFileFilter kMapFilters[] = {
    {"Карты «Чёрный Ворон» (*.brmap)", "brmap"},
    {"Все файлы (*.*)", "*"},
};

void SDLCALL dialogCallback(void*, const char* const* filelist, int) {
    std::lock_guard<std::mutex> lock(gDialogMutex);
    if (filelist == nullptr) {
        gDialogResult.state = DialogState::Error;
        const char* err = SDL_GetError();
        gDialogResult.error = (err && *err) ? err : "ошибка диалога";
    } else if (filelist[0] == nullptr || filelist[0][0] == '\0') {
        gDialogResult.state = DialogState::Cancelled;
    } else {
        gDialogResult.state = DialogState::Chosen;
        gDialogResult.path = filelist[0];
    }
    gDialogBusy = false;
}

bool showDialog(bool save, SDL_Window* window,
                const std::string& defaultLocation) {
    if (!window || !dialogsAvailable()) return false;
    {
        std::lock_guard<std::mutex> lock(gDialogMutex);
        if (gDialogBusy) return false;
        gDialogBusy = true;
        gDialogResult = DialogResult{};
        gDialogLocation = defaultLocation;
    }
    const char* loc = gDialogLocation.empty() ? nullptr : gDialogLocation.c_str();
    constexpr int kFilters = int(sizeof(kMapFilters) / sizeof(kMapFilters[0]));
    if (save)
        SDL_ShowSaveFileDialog(dialogCallback, nullptr, window, kMapFilters,
                               kFilters, loc);
    else
        SDL_ShowOpenFileDialog(dialogCallback, nullptr, window, kMapFilters,
                               kFilters, loc, false);
    return true;
}

std::string lowerCase(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return text;
}

// Ставит строковое поле "name" в JSON-объект секции MISSION.
std::string missionWithNewName(const std::string& source) {
    br::json::Value obj;
    std::string err;
    if (!br::json::parse(source, obj, err) || !obj.isObject())
        return "{\"name\":\"Новая миссия\",\"human\":0}";
    const std::string name = "Новая миссия";
    for (auto& kv : obj.obj) {
        if (kv.first == "name") {
            kv.second.type = br::json::Value::Type::String;
            kv.second.str = name;
            return br::json::dump(obj);
        }
    }
    br::json::Value value;
    value.type = br::json::Value::Type::String;
    value.str = name;
    obj.obj.emplace_back("name", std::move(value));
    return br::json::dump(obj);
}

// Прямоугольники файловых кнопок на панели: открыть, сохранить как, новый.
void fileButtonRects(SDL_FRect out[3]) {
    constexpr int kWidth = 1280;
    constexpr int kPanel = 260;
    const float x = float(kWidth - kPanel + 10);
    const float w = float(kPanel - 20);
    for (int i = 0; i < 3; ++i) {
        out[i] = SDL_FRect{x, 574.0f + i * 28.0f, w, 24.0f};
    }
}

// Центрированное окно подтверждения несохранённых правок.
SDL_FRect confirmDialogRect() {
    constexpr int kWidth = 1280;
    constexpr int kHeight = 720;
    constexpr int kPanel = 260;
    const float w = 520.0f;
    const float h = 170.0f;
    return SDL_FRect{(float(kWidth - kPanel) - w) / 2.0f,
                     (float(kHeight) - h) / 2.0f, w, h};
}

// Кнопки окна подтверждения: «Сохранить», «Не сохранять», «Отмена».
void confirmButtonRects(SDL_FRect out[3]) {
    const SDL_FRect box = confirmDialogRect();
    const float w = 150.0f;
    const float gap = 15.0f;
    float x = box.x + (box.w - (w * 3.0f + gap * 2.0f)) / 2.0f;
    for (int i = 0; i < 3; ++i) {
        out[i] = SDL_FRect{x + float(i) * (w + gap), box.y + box.h - 50.0f, w,
                           32.0f};
    }
}

// Рисует кнопку панели/диалога с подписью по центру.
void drawButton(SDL_Renderer* ren, const SDL_FRect& r, const std::string& text,
                br::FontAtlas& font) {
    SDL_SetRenderDrawColor(ren, 44, 47, 60, 255);
    SDL_RenderFillRect(ren, &r);
    SDL_SetRenderDrawColor(ren, 90, 96, 120, 255);
    SDL_RenderRect(ren, &r);
    if (!font.valid()) return;
    const int tw = font.textWidth(text, 1);
    font.draw(ren, r.x + (r.w - float(tw)) / 2.0f, r.y + (r.h - 8.0f) / 2.0f,
              1, text, SDL_Color{230, 232, 240, 255});
}

// Имя файла без каталога для строки панели: в шрифте игры нет обратной
// косой черты, а полный путь в узкую панель не помещается.
std::string fileDisplayName(const std::string& path) {
    if (path.empty()) return "новая карта";
    const std::size_t pos = path.find_last_of("/\\");
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

// Заменяет разделители пути: в шрифте игры нет '\' и длинный путь
// обрезается, поэтому в строке состояния они читаются плохо.
std::string statusDisplayText(std::string text) {
    for (char& c : text)
        if (c == '/' || c == '\\') c = '-';
    return text;
}

// Модальное окно подтверждения несохранённых изменений.
void drawConfirmModal(SDL_Renderer* ren, br::FontAtlas& font,
                      PendingAction pending) {
    if (pending == PendingAction::None || !font.valid()) return;
    const SDL_FRect box = confirmDialogRect();
    SDL_SetRenderDrawColor(ren, 18, 20, 28, 255);
    SDL_RenderFillRect(ren, &box);
    SDL_SetRenderDrawColor(ren, 220, 190, 80, 255);
    SDL_RenderRect(ren, &box);
    font.draw(ren, box.x + 20.0f, box.y + 18.0f, 2, "Несохранённые изменения",
              SDL_Color{255, 220, 60, 255});
    std::string question = "Что сделать с текущей картой?";
    if (pending == PendingAction::Open)
        question = "Сохранить изменения перед открытием другой карты?";
    else if (pending == PendingAction::New)
        question = "Сохранить изменения перед созданием новой карты?";
    else if (pending == PendingAction::Quit)
        question = "Сохранить изменения перед выходом из редактора?";
    font.draw(ren, box.x + 20.0f, box.y + 60.0f, 1,
              font.fitText(question, box.w - 40.0f, 1),
              SDL_Color{230, 232, 240, 255});
    SDL_FRect buttons[3];
    confirmButtonRects(buttons);
    const char* labels[3] = {"Сохранить", "Не сохранять", "Отмена"};
    for (int i = 0; i < 3; ++i) drawButton(ren, buttons[i], labels[i], font);
}

}  // namespace

bool dialogsAvailable() {
    const char* driver = SDL_GetCurrentVideoDriver();
    if (!driver) return false;
    if (std::strcmp(driver, "dummy") == 0) return false;
    if (std::strcmp(driver, "offscreen") == 0) return false;
    return true;
}

bool showOpenDialog(SDL_Window* window, const std::string& defaultLocation) {
    return showDialog(false, window, defaultLocation);
}

bool showSaveDialog(SDL_Window* window, const std::string& defaultLocation) {
    return showDialog(true, window, defaultLocation);
}

bool dialogPending() {
    std::lock_guard<std::mutex> lock(gDialogMutex);
    return gDialogBusy;
}

DialogResult pollDialog() {
    std::lock_guard<std::mutex> lock(gDialogMutex);
    DialogResult result = gDialogResult;
    if (result.state != DialogState::None) gDialogResult = DialogResult{};
    return result;
}

bool hasMapExtension(const std::string& path) {
    constexpr const char* kExt = ".brmap";
    const std::size_t n = std::strlen(kExt);
    if (path.size() < n) return false;
    return lowerCase(path.substr(path.size() - n)) == kExt;
}

std::string ensureMapExtension(const std::string& path) {
    return hasMapExtension(path) ? path : path + ".brmap";
}

br::MapData makeNewMap(const br::MapData& source) {
    br::MapData out;
    out.version = 4;
    out.width = 64;
    out.height = 64;
    out.tileSize = 16;
    out.players = (source.players >= 2 && source.players <= 4) ? source.players : 2;
    out.tiles.assign(std::size_t(out.width) * out.height, 1);
    br::setMapSection(out, 3, missionWithNewName(source.missionJson));
    br::setMapSection(out, 4, source.musicJson);
    br::setMapSection(out, 5, source.tilesetJson);
    br::setMapSection(out, 6, source.levelJson);
    return out;
}

int FileOps::hitFileButton(float x, float y) {
    SDL_FRect buttons[3];
    fileButtonRects(buttons);
    for (int i = 0; i < 3; ++i) {
        if (x >= buttons[i].x && x < buttons[i].x + buttons[i].w &&
            y >= buttons[i].y && y < buttons[i].y + buttons[i].h)
            return i;
    }
    return -1;
}

int FileOps::hitConfirmButton(float x, float y) {
    SDL_FRect buttons[3];
    confirmButtonRects(buttons);
    for (int i = 0; i < 3; ++i) {
        if (x >= buttons[i].x && x < buttons[i].x + buttons[i].w &&
            y >= buttons[i].y && y < buttons[i].y + buttons[i].h)
            return i;
    }
    return -1;
}

FileOps::FileOps(FileOpsHost host) : host_(std::move(host)) {}

void FileOps::drawPanel(SDL_Renderer* ren, br::FontAtlas& font,
                        const std::string& status) const {
    if (!font.valid()) return;
    constexpr int kWidth = 1280;
    constexpr int kPanel = 260;
    SDL_FRect buttons[3];
    fileButtonRects(buttons);
    const char* labels[3] = {"Открыть…", "Сохранить как…", "Новый"};
    for (int i = 0; i < 3; ++i) drawButton(ren, buttons[i], labels[i], font);
    const float x = float(kWidth - kPanel + 10);
    const float maxW = float(kPanel - 20);
    const std::string fileLine =
        "Файл: " + fileDisplayName(host_.currentFile ? *host_.currentFile
                                                    : std::string());
    font.draw(ren, x, 662.0f, 1, font.fitText(fileLine, maxW, 1),
              SDL_Color{210, 215, 230, 255});
    font.draw(ren, x, 680.0f, 1,
              font.fitText(statusDisplayText(status), maxW, 1),
              SDL_Color{170, 220, 170, 255});
}

void FileOps::drawModal(SDL_Renderer* ren, br::FontAtlas& font) const {
    drawConfirmModal(ren, font, pending_);
}

bool FileOps::openMap(const std::string& path) {
    if (br::data::isLevelJson(path)) {
        *host_.status = "ошибка: редактор работает только с .brmap";
        std::printf("%s\n", host_.status->c_str());
        return false;
    }
    br::Content next;
    const std::string err = br::data::loadGameContent(
        "assets/manifest.json", path, next, *host_.mods);
    if (!err.empty()) {
        *host_.status = "ошибка: " + err;
        std::printf("ошибка открытия: %s\n", err.c_str());
        return false;
    }
    br::TileAtlas nextAtlas;
    if (!nextAtlas.build(host_.ren, next.tilesetPath, next.tileRects)) {
        *host_.status = "ошибка: не удалось собрать атлас тайлов";
        std::printf("%s\n", host_.status->c_str());
        return false;
    }
    for (const br::LoadError& w : next.warnings)
        std::printf("внимание: %s\n", br::formatError(w).c_str());
    *host_.content = std::move(next);
    *host_.atlas = std::move(nextAtlas);
    *host_.mapPath = host_.content->mapPath;
    *host_.outPath = *host_.mapPath;
    *host_.currentFile = *host_.mapPath;
    if (host_.onMapReplaced) host_.onMapReplaced();
    *host_.status = "открыто: " + *host_.mapPath;
    std::printf("открыто: %s\n", host_.mapPath->c_str());
    return true;
}

bool FileOps::saveTo(const std::string& rawPath) {
    const std::string target = ensureMapExtension(rawPath);
    const std::string err = br::saveMap(host_.content->map, target);
    if (!err.empty()) {
        *host_.status = "ошибка: " + err;
        std::printf("ошибка сохранения: %s\n", err.c_str());
        return false;
    }
    *host_.outPath = target;
    *host_.mapPath = target;
    host_.content->mapPath = target;
    *host_.currentFile = target;
    *host_.dirty = false;
    *host_.status = "сохранено: " + target;
    std::printf("сохранено: %s\n", target.c_str());
    return true;
}

void FileOps::performNew() {
    host_.content->map = makeNewMap(host_.content->map);
    host_.content->mapPath.clear();
    host_.mapPath->clear();
    host_.outPath->clear();
    host_.currentFile->clear();
    if (host_.onMapReplaced) host_.onMapReplaced();
    *host_.dirty = true;
    *host_.status = "новая карта — сохраните как .brmap";
    std::printf("создана новая карта\n");
}

void FileOps::beginOpenDialog() {
    if (ed::dialogPending()) {
        *host_.status = "диалог выбора файла уже открыт";
        afterSave_ = PendingAction::None;
        return;
    }
    purpose_ = DialogPurpose::Open;
    const std::string where =
        host_.outPath->empty() ? "assets/data/maps" : *host_.outPath;
    if (!ed::showOpenDialog(host_.window, where)) {
        purpose_ = DialogPurpose::None;
        afterSave_ = PendingAction::None;
        *host_.status = ed::dialogsAvailable()
                            ? "диалог выбора файла уже открыт"
                            : "диалог выбора файла недоступен";
    }
}

void FileOps::beginSaveDialog() {
    if (ed::dialogPending()) {
        *host_.status = "диалог сохранения уже открыт";
        afterSave_ = PendingAction::None;
        return;
    }
    purpose_ = DialogPurpose::SaveAs;
    const std::string where =
        host_.outPath->empty() ? "assets/data/maps/new_map.brmap"
                               : *host_.outPath;
    if (!ed::showSaveDialog(host_.window, where)) {
        purpose_ = DialogPurpose::None;
        afterSave_ = PendingAction::None;
        *host_.status = ed::dialogsAvailable()
                            ? "диалог сохранения уже открыт"
                            : "диалог выбора файла недоступен";
    }
}

void FileOps::performAction(PendingAction act) {
    if (act == PendingAction::Open) beginOpenDialog();
    else if (act == PendingAction::New) performNew();
    else if (act == PendingAction::Quit) *host_.running = false;
}

void FileOps::requestOpen() {
    if (ed::dialogPending()) return;
    if (*host_.dirty) pending_ = PendingAction::Open;
    else beginOpenDialog();
}

void FileOps::requestNew() {
    if (ed::dialogPending()) return;
    if (*host_.dirty) pending_ = PendingAction::New;
    else performNew();
}

void FileOps::requestQuit() {
    if (ed::dialogPending()) return;
    if (*host_.dirty) pending_ = PendingAction::Quit;
    else *host_.running = false;
}

void FileOps::requestSave() {
    if (ed::dialogPending()) return;
    afterSave_ = PendingAction::None;
    if (host_.outPath->empty()) beginSaveDialog();
    else saveTo(*host_.outPath);
}

void FileOps::requestSaveAs() {
    if (ed::dialogPending()) return;
    afterSave_ = PendingAction::None;
    beginSaveDialog();
}

void FileOps::clickFileButton(int index) {
    if (index == 0) requestOpen();
    else if (index == 1) requestSaveAs();
    else if (index == 2) requestNew();
}

void FileOps::clickConfirmButton(int index) {
    if (pending_ == PendingAction::None) return;
    const PendingAction act = pending_;
    if (index == 0) {
        pending_ = PendingAction::None;
        if (host_.outPath->empty()) {
            afterSave_ = act;
            beginSaveDialog();
        } else if (saveTo(*host_.outPath)) {
            performAction(act);
        }
    } else if (index == 1) {
        pending_ = PendingAction::None;
        performAction(act);
    } else if (index == 2) {
        pending_ = PendingAction::None;
    }
}

bool FileOps::handleKey(SDL_Keycode key, bool ctrl, bool shift) {
    if (pending_ != PendingAction::None) {
        if (key == SDLK_ESCAPE) pending_ = PendingAction::None;
        return true;
    }
    if (ed::dialogPending()) return true;
    if (key == SDLK_ESCAPE) {
        requestQuit();
        return true;
    }
    if (ctrl && shift && key == SDLK_S) {
        requestSaveAs();
        return true;
    }
    if (ctrl && key == SDLK_O) {
        requestOpen();
        return true;
    }
    if (ctrl && key == SDLK_N) {
        requestNew();
        return true;
    }
    if (ctrl && key == SDLK_S) {
        requestSave();
        return true;
    }
    return false;
}

void FileOps::poll() {
    const DialogResult result = ed::pollDialog();
    if (result.state == DialogState::None) return;
    const DialogPurpose purpose = purpose_;
    purpose_ = DialogPurpose::None;
    if (result.state == DialogState::Chosen) {
        if (purpose == DialogPurpose::Open) {
            openMap(result.path);
        } else if (purpose == DialogPurpose::SaveAs) {
            if (saveTo(result.path)) {
                if (afterSave_ != PendingAction::None) {
                    const PendingAction act = afterSave_;
                    afterSave_ = PendingAction::None;
                    performAction(act);
                }
            } else {
                afterSave_ = PendingAction::None;
            }
        }
    } else if (result.state == DialogState::Cancelled) {
        *host_.status = "выбор файла отменён";
        afterSave_ = PendingAction::None;
    } else {
        *host_.status = "ошибка диалога: " + result.error;
        std::printf("%s\n", host_.status->c_str());
        afterSave_ = PendingAction::None;
    }
}

}  // namespace ed
