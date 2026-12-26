// resedit/main — отдельный редактор ресурсов braresedit.
//
// Первый рабочий раздел — тайлы: атласы tile_rects.json, пиксельная правка,
// свойства прямоугольника, пользовательские палитры JSON/GPL и перекраска.
// Интерфейс повторяет компактную ImGui-оболочку braeditor.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#define IMGUI_DEFINE_MATH_OPERATORS
#include "core/file_io.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "resedit/palette.h"
#include "resedit/resedit_tests.h"
#include "resedit/effects_document.h"
#include "resedit/corpse_images_document.h"
#include "resedit/json_text_document.h"
#include "resedit/spellbook_document.h"
#include "resedit/tile_document.h"
#include "resedit/tile_metadata_document.h"
#include "resedit/unit_rules_document.h"
#include "resedit/unit_sprite_document.h"

using namespace re;

namespace {

constexpr int kWindowW = 1280;
constexpr int kWindowH = 720;
constexpr float kLeftW = 162.0f;
constexpr float kRightW = 330.0f;
constexpr float kToolbarH = 38.0f;
constexpr float kStatusH = 24.0f;

const ImVec4 kAccent(0.96f, 0.82f, 0.26f, 1.0f);
const ImVec4 kMuted(0.62f, 0.67f, 0.75f, 1.0f);
const ImVec4 kError(1.0f, 0.44f, 0.38f, 1.0f);
const ImVec4 kGood(0.44f, 0.82f, 0.55f, 1.0f);
const ImVec4 kActive(0.25f, 0.30f, 0.40f, 1.0f);

// Подсказка для последнего нарисованного элемента. Показывается после
// короткой задержки, в том числе для отключённых контролов.
void tooltip(const char* text) {
    if (ImGui::IsItemActive() ||
        !ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal |
                              ImGuiHoveredFlags_AllowWhenDisabled))
        return;
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

constexpr ImGuiWindowFlags kFixedWindow =
    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoBringToFrontOnFocus;

enum class Tool { Pencil = 0, Eraser, Fill, Pick, Select };
enum class RightTab { Properties = 0, Palette, Check };

struct AppState {
    TileDocument doc;
    TileMetadataDocument metadata;
    UnitSpriteDocument sprites;
    UnitRulesDocument rules;
    SpellBookDocument spellbook;
    EffectDocument effects;
    JsonTextDocument jsonText;
    CorpseImagesDocument corpseImages;
    std::vector<SDL_Texture*> textures;
    std::vector<SDL_Texture*> spriteTextures;
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    bool running = true;

    int section = 0;  // 0 — тайлы, 1 — спрайты юнитов, 2 — юниты
    int setIndex = 0;
    int tileIndex = -1;
    int spriteIndex = 0;
    int spriteFrame = 0;
    int spriteDirection = 0;
    bool spritePlay = false;
    int zoomPreset = 0;  // 0 — вписать, 1 — 100%, 2 — 200%, 3 — 400%
    UnitSpriteMeta spriteMetaDraft;
    int spriteMetaDraftUnit = -1;
    int ruleIndex = 0;
    UnitRuleData ruleDraft;
    int ruleDraftIndex = -1;
    int spellIndex = 0;
    br::SpellDef spellDraft;
    int spellDraftIndex = -1;
    int effectSpriteIndex = 0;
    int effectProjectileIndex = 0;
    bool corpseImageOpen = false;
    int corpseImageIndex = 0;
    br::EffectSprite effectSpriteDraft;
    br::EffectProjectile effectProjectileDraft;
    int effectSpriteDraftIndex = -1;
    int effectProjectileDraftIndex = -1;
    char effectPngPath[256] = {};
    char effectProjectileName[160] = {};
    char ruleRequires[512] = {};
    char ruleImpact[256] = {};
    Tool tool = Tool::Pencil;
    int brushSize = 1;
    float color[4] = {85.0f / 255.0f, 170.0f / 255.0f, 0.0f, 1.0f};
    RightTab rightTab = RightTab::Properties;

    int rectDraft[4] = {0, 0, 0, 0};
    int rectDraftSet = -1;
    int rectDraftTile = -1;
    int animationFrameInput = 385;
    int hoverTile = -1;
    int hoverPixelX = -1;
    int hoverPixelY = -1;

    bool dragging = false;
    int dragSection = 0;
    int dragSet = -1;
    int dragTile = -1;
    int dragUnit = -1;
    int lastPaintX = -1;
    int lastPaintY = -1;
    bool tileSelecting = false;
    bool hasTileSel = false;
    int tileSelSet = -1;
    int tileSelTile = -1;
    int tileSelX0 = 0;
    int tileSelY0 = 0;
    int tileSelX1 = 0;
    int tileSelY1 = 0;
    std::vector<Color> clipboard;
    int clipboardW = 0;
    int clipboardH = 0;
    int lineAnchorX = -1;
    int lineAnchorY = -1;
    int lineAnchorSet = -1;
    int lineAnchorTile = -1;

    Palette palette;
    char paletteName[128] = {};
    char palettePath[512] = {};
    char tilePngPath[512] = {};
    char spritePngPath[512] = {};
    bool paletteDirty = false;
    int selectedSwatch = -1;
    bool recolorModalPending = false;
    int recolorWholeSet = 0;
    std::vector<std::string> paletteFiles;

    std::vector<std::string> issues;
    std::string status = "Готово";
    bool helpOpen = false;
};

std::string pathText(const std::filesystem::path& path) {
    const std::u8string u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

void copyBuffer(char* dst, std::size_t cap, const std::string& text) {
    if (!dst || cap == 0) return;
    std::snprintf(dst, cap, "%s", text.c_str());
}

ImTextureRef texRef(SDL_Texture* tex) {
    return ImTextureRef(static_cast<ImTextureID>(
        reinterpret_cast<std::uintptr_t>(tex)));
}

Color currentColor(const AppState& state) {
    return Color{
        std::uint8_t(std::clamp(state.color[0], 0.0f, 1.0f) * 255.0f + 0.5f),
        std::uint8_t(std::clamp(state.color[1], 0.0f, 1.0f) * 255.0f + 0.5f),
        std::uint8_t(std::clamp(state.color[2], 0.0f, 1.0f) * 255.0f + 0.5f),
        std::uint8_t(std::clamp(state.color[3], 0.0f, 1.0f) * 255.0f + 0.5f),
    };
}

void setCurrentColor(AppState& state, Color color) {
    state.color[0] = float(color.r) / 255.0f;
    state.color[1] = float(color.g) / 255.0f;
    state.color[2] = float(color.b) / 255.0f;
    state.color[3] = float(color.a) / 255.0f;
}

const std::optional<TileRect>* selectedRect(const AppState& state) {
    if (state.setIndex < 0 ||
        state.setIndex >= int(state.doc.sets.size()))
        return nullptr;
    const TileSetData& set = state.doc.sets[std::size_t(state.setIndex)];
    if (state.tileIndex < 0 ||
        state.tileIndex >= int(set.rects.size()))
        return nullptr;
    return &set.rects[std::size_t(state.tileIndex)];
}

void syncRectDraft(AppState& state) {
    const auto* rect = selectedRect(state);
    if (!rect || !*rect) return;
    state.rectDraft[0] = (*rect)->x;
    state.rectDraft[1] = (*rect)->y;
    state.rectDraft[2] = (*rect)->w;
    state.rectDraft[3] = (*rect)->h;
    state.rectDraftSet = state.setIndex;
    state.rectDraftTile = state.tileIndex;
}

void chooseFirstTile(AppState& state) {
    state.tileIndex = -1;
    if (state.setIndex < 0 ||
        state.setIndex >= int(state.doc.sets.size()))
        return;
    const TileSetData& set = state.doc.sets[std::size_t(state.setIndex)];
    for (std::size_t i = 0; i < set.rects.size(); ++i)
        if (set.rects[i]) {
            state.tileIndex = int(i);
            break;
        }
    syncRectDraft(state);
}

void destroyTextures(AppState& state) {
    for (SDL_Texture*& texture : state.textures)
        if (texture) SDL_DestroyTexture(texture);
    state.textures.clear();
}

bool createTextures(AppState& state) {
    destroyTextures(state);
    state.textures.assign(state.doc.sets.size(), nullptr);
    for (std::size_t i = 0; i < state.doc.sets.size(); ++i) {
        const RgbaImage& image = state.doc.sets[i].image;
        SDL_Texture* texture = SDL_CreateTexture(
            state.renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
            image.width, image.height);
        if (!texture) {
            destroyTextures(state);
            return false;
        }
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        state.textures[i] = texture;
    }
    return true;
}

void uploadTexture(AppState& state, int setIndex) {
    if (setIndex < 0 || setIndex >= int(state.textures.size()) ||
        setIndex >= int(state.doc.sets.size()) ||
        !state.textures[std::size_t(setIndex)])
        return;
    const RgbaImage& image = state.doc.sets[std::size_t(setIndex)].image;
    if (!image.valid()) return;
    SDL_UpdateTexture(state.textures[std::size_t(setIndex)], nullptr,
                      image.pixels.data(), image.width * 4);
}

void destroySpriteTextures(AppState& state) {
    for (SDL_Texture*& texture : state.spriteTextures)
        if (texture) SDL_DestroyTexture(texture);
    state.spriteTextures.clear();
}

bool createSpriteTextures(AppState& state) {
    destroySpriteTextures(state);
    state.spriteTextures.assign(state.sprites.units.size(), nullptr);
    for (std::size_t i = 0; i < state.sprites.units.size(); ++i) {
        const RgbaImage& image = state.sprites.units[i].image;
        SDL_Texture* texture = SDL_CreateTexture(
            state.renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
            image.width, image.height);
        if (!texture) {
            destroySpriteTextures(state);
            return false;
        }
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        state.spriteTextures[i] = texture;
    }
    return true;
}

void uploadSpriteTexture(AppState& state, int unitIndex) {
    if (unitIndex < 0 || unitIndex >= int(state.spriteTextures.size()) ||
        unitIndex >= int(state.sprites.units.size()) ||
        !state.spriteTextures[std::size_t(unitIndex)])
        return;
    const RgbaImage& image =
        state.sprites.units[std::size_t(unitIndex)].image;
    if (!image.valid()) return;
    SDL_UpdateTexture(state.spriteTextures[std::size_t(unitIndex)], nullptr,
                      image.pixels.data(), image.width * 4);
}

void syncSpriteMetaDraft(AppState& state) {
    if (state.spriteIndex < 0 ||
        state.spriteIndex >= int(state.sprites.units.size()))
        return;
    state.spriteMetaDraft =
        state.sprites.units[std::size_t(state.spriteIndex)].meta;
    state.spriteMetaDraftUnit = state.spriteIndex;
}

void chooseFirstSprite(AppState& state) {
    state.spriteIndex = state.sprites.units.empty() ? -1 : 0;
    state.spriteFrame = 0;
    state.spriteDirection = 0;
    syncSpriteMetaDraft(state);
}

void syncRuleDraft(AppState& state) {
    if (state.ruleIndex < 0 ||
        state.ruleIndex >= int(state.rules.units.size()))
        return;
    state.ruleDraft = state.rules.units[std::size_t(state.ruleIndex)].data;
    state.ruleDraftIndex = state.ruleIndex;
    std::string requiredText;
    for (const std::string& value : state.ruleDraft.requiredBuildings) {
        if (!requiredText.empty()) requiredText += ", ";
        requiredText += value;
    }
    copyBuffer(state.ruleRequires, sizeof state.ruleRequires, requiredText);
    std::string impact;
    for (int value : state.ruleDraft.sounds.impact) {
        if (!impact.empty()) impact += ", ";
        impact += std::to_string(value);
    }
    copyBuffer(state.ruleImpact, sizeof state.ruleImpact, impact);
}

void chooseFirstRule(AppState& state) {
    state.ruleIndex = state.rules.units.empty() ? -1 : 0;
    state.ruleDraftIndex = -1;
    syncRuleDraft(state);
}

void syncSpellDraft(AppState& state) {
    if (state.spellIndex < 0 ||
        state.spellIndex >= int(state.spellbook.spells.size()))
        return;
    state.spellDraft =
        state.spellbook.spells[std::size_t(state.spellIndex)].data;
    state.spellDraftIndex = state.spellIndex;
}

void chooseFirstSpell(AppState& state) {
    state.spellIndex = state.spellbook.spells.empty() ? -1 : 0;
    state.spellDraftIndex = -1;
    syncSpellDraft(state);
}

void syncEffectSpriteDraft(AppState& state) {
    if (state.effectSpriteIndex < 0 ||
        state.effectSpriteIndex >= int(state.effects.sprites.size()))
        return;
    state.effectSpriteDraft =
        state.effects.sprites[std::size_t(state.effectSpriteIndex)].data;
    state.effectSpriteDraftIndex = state.effectSpriteIndex;
    copyBuffer(state.effectPngPath, sizeof state.effectPngPath,
               state.effectSpriteDraft.png);
}

void syncEffectProjectileDraft(AppState& state) {
    if (state.effectProjectileIndex < 0 ||
        state.effectProjectileIndex >= int(state.effects.projectiles.size()))
        return;
    state.effectProjectileDraft =
        state.effects.projectiles[std::size_t(state.effectProjectileIndex)].data;
    state.effectProjectileDraftIndex = state.effectProjectileIndex;
    copyBuffer(state.effectProjectileName, sizeof state.effectProjectileName,
               state.effectProjectileDraft.name);
}

void chooseFirstEffect(AppState& state) {
    state.effectSpriteIndex = state.effects.sprites.empty() ? -1 : 0;
    state.effectProjectileIndex =
        state.effects.projectiles.empty() ? -1 : 0;
    state.effectSpriteDraftIndex = -1;
    state.effectProjectileDraftIndex = -1;
    syncEffectSpriteDraft(state);
    syncEffectProjectileDraft(state);
}

bool initImGui(SDL_Window* window, SDL_Renderer* renderer) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(10.0f, 8.0f);
    style.FramePadding = ImVec2(8.0f, 5.0f);
    style.ItemSpacing = ImVec2(8.0f, 6.0f);
    style.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
    style.WindowRounding = 0.0f;
    style.ChildRounding = 4.0f;
    style.FrameRounding = 4.0f;
    style.PopupRounding = 4.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.145f, 0.157f, 0.196f, 1.0f);
    style.Colors[ImGuiCol_ChildBg] = ImVec4(0.12f, 0.13f, 0.17f, 1.0f);
    style.Colors[ImGuiCol_MenuBarBg] = ImVec4(0.09f, 0.10f, 0.13f, 1.0f);
    style.Colors[ImGuiCol_Button] = ImVec4(0.17f, 0.20f, 0.26f, 1.0f);
    style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.24f, 0.31f, 0.40f, 1.0f);
    style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.29f, 0.40f, 0.54f, 1.0f);
    style.Colors[ImGuiCol_Border] = ImVec4(0.26f, 0.29f, 0.36f, 1.0f);
    style.Colors[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.14f, 0.18f, 1.0f);
    style.Colors[ImGuiCol_Header] = ImVec4(0.25f, 0.35f, 0.50f, 1.0f);
    style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.30f, 0.42f, 0.60f, 1.0f);
    style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.34f, 0.48f, 0.68f, 1.0f);
    style.Colors[ImGuiCol_Text] = ImVec4(0.91f, 0.92f, 0.96f, 1.0f);
    style.Colors[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.58f, 0.65f, 1.0f);
    style.Colors[ImGuiCol_CheckMark] = ImVec4(0.96f, 0.82f, 0.26f, 1.0f);

    ImFontConfig config;
    config.OversampleH = 2;
    config.OversampleV = 2;
    config.PixelSnapH = true;
    const ImWchar* ranges = io.Fonts->GetGlyphRangesCyrillic();
    ImFont* regular = io.Fonts->AddFontFromFileTTF(
        "assets/fonts/PTSans-Regular.ttf", 16.0f, &config, ranges);
    if (!regular) regular = io.Fonts->AddFontDefault();
    io.FontDefault = regular;

    if (!ImGui_ImplSDL3_InitForSDLRenderer(window, renderer) ||
        !ImGui_ImplSDLRenderer3_Init(renderer)) {
        ImGui::DestroyContext();
        return false;
    }
    return true;
}

void shutdownImGui() {
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
}

void refreshPaletteFiles(AppState& state) {
    state.paletteFiles.clear();
    const std::filesystem::path dir("saves/resedit_palettes");
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) return;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file()) continue;
        const std::filesystem::path p = entry.path();
        const std::string ext = p.extension().string();
        if (ext == ".json" || ext == ".gpl")
            state.paletteFiles.push_back(pathText(p.filename()));
    }
    std::sort(state.paletteFiles.begin(), state.paletteFiles.end());
}

bool loadPaletteInto(AppState& state, const std::string& path) {
    Palette loaded;
    std::string error;
    if (!loadPaletteFile(path, loaded, error)) {
        state.status = error.empty() ? "не загрузить палитру" : error;
        return false;
    }
    state.palette = std::move(loaded);
    state.paletteDirty = false;
    state.selectedSwatch = -1;
    copyBuffer(state.paletteName, sizeof state.paletteName, state.palette.name);
    copyBuffer(state.palettePath, sizeof state.palettePath, path);
    state.status = "Палитра загружена: " + path;
    return true;
}

bool savePaletteFrom(AppState& state, const std::string& path) {
    state.palette.name = state.paletteName;
    std::error_code ec;
    const std::filesystem::path parent =
        std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);
    std::string error;
    bool alphaDropped = false;
    if (!savePaletteFile(path, state.palette, error, &alphaDropped)) {
        state.status = error.empty() ? "не сохранить палитру" : error;
        return false;
    }
    state.paletteDirty = false;
    copyBuffer(state.palettePath, sizeof state.palettePath, path);
    state.status = "Палитра сохранена: " + path;
    if (alphaDropped)
        state.status += "  ·  GPL не хранит альфу (A=255)";
    refreshPaletteFiles(state);
    return true;
}

const SDL_DialogFileFilter kPaletteFilters[] = {
    {"JSON-палитра", "json"},
    {"GIMP Palette", "gpl"},
    {"Все палитры", "json;gpl"},
};

std::mutex gPaletteDialogMutex;
bool gPaletteDialogReady = false;
int gPaletteDialogAction = 0;  // 1 — открыть, 2 — сохранить как
std::string gPaletteDialogPath;

void SDLCALL paletteDialogCallback(void*, const char* const* filelist, int) {
    std::lock_guard<std::mutex> lock(gPaletteDialogMutex);
    gPaletteDialogReady = true;
    gPaletteDialogPath.clear();
    if (filelist && filelist[0]) gPaletteDialogPath = filelist[0];
}

void openPaletteDialog(AppState& state, int action) {
    {
        std::lock_guard<std::mutex> lock(gPaletteDialogMutex);
        gPaletteDialogReady = false;
        gPaletteDialogAction = action;
        gPaletteDialogPath.clear();
    }
    const char* location =
        state.palettePath[0] != '\0' ? state.palettePath : nullptr;
    if (action == 1)
        SDL_ShowOpenFileDialog(paletteDialogCallback, nullptr, state.window,
                               kPaletteFilters, 3, location, false);
    else
        SDL_ShowSaveFileDialog(paletteDialogCallback, nullptr, state.window,
                               kPaletteFilters, 3, location);
    state.status = action == 1 ? "Выбор файла палитры…"
                               : "Сохранение палитры как…";
}

bool confirmPaletteOverwrite(AppState& state, const std::string& path) {
    if (!br::fileExistsUtf8(path)) return true;
    SDL_MessageBoxButtonData buttons[2]{};
    buttons[0].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
    buttons[0].buttonID = 0;
    buttons[0].text = "Перезаписать";
    buttons[1].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
    buttons[1].buttonID = 1;
    buttons[1].text = "Отмена";
    SDL_MessageBoxData data{};
    data.flags = SDL_MESSAGEBOX_WARNING;
    data.window = state.window;
    data.title = "Перезапись палитры";
    data.message = "Файл палитры уже существует. Перезаписать?";
    data.numbuttons = 2;
    data.buttons = buttons;
    int result = 1;
    if (!SDL_ShowMessageBox(&data, &result)) return false;
    return result == 0;
}

void savePaletteWithConfirmation(AppState& state, const std::string& path) {
    if (confirmPaletteOverwrite(state, path)) savePaletteFrom(state, path);
}

void processPaletteDialog(AppState& state) {
    std::string path;
    int action = 0;
    {
        std::lock_guard<std::mutex> lock(gPaletteDialogMutex);
        if (!gPaletteDialogReady) return;
        gPaletteDialogReady = false;
        path = gPaletteDialogPath;
        action = gPaletteDialogAction;
        gPaletteDialogPath.clear();
    }
    if (path.empty()) {
        state.status = "Выбор файла палитры отменён";
        return;
    }
    std::filesystem::path native(path);
    if (native.extension().empty()) {
        native += ".json";
        path = native.string();
    }
    copyBuffer(state.palettePath, sizeof state.palettePath, path);
    if (action == 1) {
        if (state.paletteDirty) {
            state.status = "Файл выбран, но текущая палитра изменена. "
                           "Сначала сохраните её или перезапустите редактор.";
        } else {
            loadPaletteInto(state, path);
            refreshPaletteFiles(state);
        }
    } else if (action == 2) {
        savePaletteWithConfirmation(state, path);
    }
}

bool saveAll(AppState& state);

void reloadDocument(AppState& state) {
    if (state.doc.dirty() || state.metadata.dirty() ||
        state.sprites.dirty() || state.rules.dirty() ||
        state.spellbook.dirty() || state.effects.dirty() ||
        state.jsonText.dirty() || state.corpseImages.dirty()) {
        state.status =
            "Есть несохранённые изменения: сохраните их или отмените правки";
        return;
    }
    std::string error;
    if (!state.doc.load(state.doc.assetsRoot, error)) {
        state.status = error.empty() ? "не загрузить тайлы" : error;
        return;
    }
    if (!state.metadata.load(state.doc.assetsRoot, error)) {
        state.status = error.empty() ? "не загрузить типы и анимации тайлов"
                                     : error;
        return;
    }
    if (!state.sprites.load(state.doc.assetsRoot, error)) {
        state.status = error.empty() ? "не загрузить спрайты юнитов" : error;
        return;
    }
    if (!state.rules.load(state.doc.assetsRoot, error)) {
        state.status = error.empty() ? "не загрузить правила юнитов" : error;
        return;
    }
    if (!state.spellbook.load(state.doc.assetsRoot, error)) {
        state.status = error.empty() ? "не загрузить заклинания" : error;
        return;
    }
    if (!state.effects.load(state.doc.assetsRoot, error)) {
        state.status = error.empty() ? "не загрузить эффекты и снаряды" : error;
        return;
    }
    if (!state.jsonText.load(state.doc.assetsRoot, error)) {
        state.status = error.empty() ? "не загрузить JSON-ресурсы" : error;
        return;
    }
    if (!state.corpseImages.load(state.doc.assetsRoot, error)) {
        state.status = error.empty() ? "не загрузить PNG трупов" : error;
        return;
    }
    destroyTextures(state);
    destroySpriteTextures(state);
    if (!createTextures(state) || !createSpriteTextures(state)) {
        state.status = "не создать текстуры ресурсов";
        return;
    }
    state.setIndex = 0;
    state.tileIndex = -1;
    chooseFirstTile(state);
    chooseFirstSprite(state);
    chooseFirstRule(state);
    chooseFirstSpell(state);
    chooseFirstEffect(state);
    state.rectDraftSet = -1;
    state.spriteMetaDraftUnit = -1;
    state.ruleDraftIndex = -1;
    state.spellDraftIndex = -1;
    state.effectSpriteDraftIndex = -1;
    state.effectProjectileDraftIndex = -1;
    state.issues.clear();
    state.status = "Данные перечитаны с диска";
}

void saveDocument(AppState& state) {
    if (saveAll(state))
        state.status = "Сохранено. Резервные копии — в saves/resedit_backups";
}

void undoDocument(AppState& state) {
    if (!state.doc.undo()) {
        state.status = "Нечего отменить";
        return;
    }
    if (state.doc.lastHistorySet() >= 0 &&
        state.doc.lastHistorySet() < int(state.doc.sets.size()))
        state.setIndex = state.doc.lastHistorySet();
    const TileSetData& set = state.doc.sets[std::size_t(state.setIndex)];
    if (state.tileIndex < 0 ||
        state.tileIndex >= int(set.rects.size()) ||
        !set.rects[std::size_t(state.tileIndex)])
        chooseFirstTile(state);
    state.rectDraftSet = -1;
    syncRectDraft(state);
    state.status = "Отменено";
}

void redoDocument(AppState& state) {
    if (!state.doc.redo()) {
        state.status = "Нечего повторить";
        return;
    }
    if (state.doc.lastHistorySet() >= 0 &&
        state.doc.lastHistorySet() < int(state.doc.sets.size()))
        state.setIndex = state.doc.lastHistorySet();
    state.rectDraftSet = -1;
    syncRectDraft(state);
    state.status = "Повторено";
}

void undoSprites(AppState& state) {
    if (!state.sprites.undo()) {
        state.status = "Нечего отменить";
        return;
    }
    if (state.sprites.lastHistoryUnit() >= 0 &&
        state.sprites.lastHistoryUnit() < int(state.sprites.units.size()))
        state.spriteIndex = state.sprites.lastHistoryUnit();
    const UnitSpriteData& unit =
        state.sprites.units[std::size_t(state.spriteIndex)];
    state.spriteFrame = std::clamp(state.spriteFrame, 0,
                                   std::max(0, unit.meta.frames - 1));
    state.spriteMetaDraftUnit = -1;
    syncSpriteMetaDraft(state);
    state.status = "Отменено";
}

void redoSprites(AppState& state) {
    if (!state.sprites.redo()) {
        state.status = "Нечего повторить";
        return;
    }
    if (state.sprites.lastHistoryUnit() >= 0 &&
        state.sprites.lastHistoryUnit() < int(state.sprites.units.size()))
        state.spriteIndex = state.sprites.lastHistoryUnit();
    state.spriteMetaDraftUnit = -1;
    syncSpriteMetaDraft(state);
    state.status = "Повторено";
}

void undoRules(AppState& state) {
    if (!state.rules.undo()) {
        state.status = "Нечего отменить";
        return;
    }
    if (state.rules.lastHistoryUnit() >= 0 &&
        state.rules.lastHistoryUnit() < int(state.rules.units.size()))
        state.ruleIndex = state.rules.lastHistoryUnit();
    state.ruleDraftIndex = -1;
    syncRuleDraft(state);
    state.status = "Отменено";
}

void redoRules(AppState& state) {
    if (!state.rules.redo()) {
        state.status = "Нечего повторить";
        return;
    }
    if (state.rules.lastHistoryUnit() >= 0 &&
        state.rules.lastHistoryUnit() < int(state.rules.units.size()))
        state.ruleIndex = state.rules.lastHistoryUnit();
    state.ruleDraftIndex = -1;
    syncRuleDraft(state);
    state.status = "Повторено";
}

void undoSpells(AppState& state) {
    if (!state.spellbook.undo()) {
        state.status = "Нечего отменить";
        return;
    }
    state.spellIndex = std::clamp(
        state.spellIndex, 0, std::max(0, int(state.spellbook.spells.size()) - 1));
    state.spellDraftIndex = -1;
    syncSpellDraft(state);
    state.status = "Заклинание: отменено";
}

void redoSpells(AppState& state) {
    if (!state.spellbook.redo()) {
        state.status = "Нечего повторить";
        return;
    }
    state.spellIndex = std::clamp(
        state.spellIndex, 0, std::max(0, int(state.spellbook.spells.size()) - 1));
    state.spellDraftIndex = -1;
    syncSpellDraft(state);
    state.status = "Заклинание: повторено";
}

bool canUndoCurrent(const AppState& state) {
    return state.section == 0
               ? (state.doc.canUndo() || state.metadata.canUndo())
         : state.section == 1 ? state.sprites.canUndo()
         : state.section == 2 ? state.rules.canUndo()
         : state.section == 3 ? state.spellbook.canUndo() : false;
}

bool canRedoCurrent(const AppState& state) {
    return state.section == 0
               ? (state.doc.canRedo() || state.metadata.canRedo())
         : state.section == 1 ? state.sprites.canRedo()
         : state.section == 2 ? state.rules.canRedo()
         : state.section == 3 ? state.spellbook.canRedo() : false;
}

void undoCurrent(AppState& state) {
    if (state.section == 0) {
        if (state.doc.canUndo()) {
            undoDocument(state);
        } else if (state.metadata.undo()) {
            state.rectDraftSet = -1;
            state.status = "Отменено изменение типа/анимации тайла";
        } else {
            state.status = "Нечего отменить";
        }
    }
    else if (state.section == 1) undoSprites(state);
    else if (state.section == 2) undoRules(state);
    else if (state.section == 3) undoSpells(state);
}

void redoCurrent(AppState& state) {
    if (state.section == 0) {
        if (state.doc.canRedo()) {
            redoDocument(state);
        } else if (state.metadata.redo()) {
            state.rectDraftSet = -1;
            state.status = "Повторено изменение типа/анимации тайла";
        } else {
            state.status = "Нечего повторить";
        }
    }
    else if (state.section == 1) redoSprites(state);
    else if (state.section == 2) redoRules(state);
    else if (state.section == 3) redoSpells(state);
}

bool saveAll(AppState& state) {
    if (state.doc.dirty()) {
        std::string error;
        if (!state.doc.save(error)) {
            state.status = error.empty() ? "не сохранить ресурсы" : error;
            return false;
        }
    }
    if (state.metadata.dirty()) {
        std::string error;
        if (!state.metadata.save(error, &state.doc)) {
            state.status = error.empty() ? "не сохранить типы и анимации тайлов"
                                         : error;
            return false;
        }
    }
    if (state.sprites.dirty()) {
        std::string error;
        if (!state.sprites.save(error)) {
            state.status = error.empty() ? "не сохранить спрайты" : error;
            return false;
        }
    }
    if (state.rules.dirty()) {
        std::string error;
        if (!state.rules.save(error)) {
            state.status = error.empty() ? "не сохранить характеристики"
                                         : error;
            return false;
        }
    }
    if (state.spellbook.dirty()) {
        std::string error;
        if (!state.spellbook.save(error)) {
            state.status = error.empty() ? "не сохранить заклинания" : error;
            return false;
        }
    }
    if (state.effects.dirty()) {
        std::string error;
        if (!state.effects.save(error)) {
            state.status = error.empty() ? "не сохранить эффекты и снаряды"
                                         : error;
            return false;
        }
    }
    if (state.jsonText.dirty()) {
        std::string error;
        if (!state.jsonText.save(error)) {
            state.status = error.empty() ? "не сохранить JSON-ресурсы" : error;
            return false;
        }
    }
    if (state.corpseImages.dirty()) {
        std::string error;
        if (!state.corpseImages.save(error)) {
            state.status = error.empty() ? "не сохранить PNG трупов" : error;
            return false;
        }
    }
    if (state.paletteDirty &&
        !savePaletteFrom(state, state.palettePath))
        return false;
    return true;
}

void tryExit(AppState& state) {
    if (!state.doc.dirty() && !state.metadata.dirty() &&
        !state.sprites.dirty() && !state.rules.dirty() &&
        !state.spellbook.dirty() && !state.effects.dirty() &&
        !state.jsonText.dirty() && !state.corpseImages.dirty() &&
        !state.paletteDirty) {
        state.running = false;
        return;
    }
    SDL_MessageBoxButtonData buttons[3]{};
    buttons[0].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
    buttons[0].buttonID = 0;
    buttons[0].text = "Сохранить и выйти";
    buttons[1].buttonID = 1;
    buttons[1].text = "Не сохранять";
    buttons[2].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
    buttons[2].buttonID = 2;
    buttons[2].text = "Отмена";
    SDL_MessageBoxData data{};
    data.flags = SDL_MESSAGEBOX_WARNING;
    data.window = state.window;
    data.title = "Чёрный Ворон — braresedit";
    data.message = "Есть несохранённые изменения ресурсов или палитры.";
    data.numbuttons = 3;
    data.buttons = buttons;
    int result = 2;
    if (!SDL_ShowMessageBox(&data, &result)) {
        state.status = "не удалось открыть диалог выхода";
        return;
    }
    if (result == 0) {
        if (saveAll(state)) state.running = false;
    } else if (result == 1) {
        state.running = false;
    }
}

void drawChecker(ImDrawList* drawList, const ImVec2& origin, int width,
                 int height, int cell = 8) {
    const ImU32 a = IM_COL32(49, 53, 65, 255);
    const ImU32 b = IM_COL32(37, 40, 50, 255);
    for (int y = 0; y < height; y += cell)
        for (int x = 0; x < width; x += cell)
            drawList->AddRectFilled(
                origin + ImVec2(float(x), float(y)),
                origin + ImVec2(float(std::min(x + cell, width)),
                                float(std::min(y + cell, height))),
                ((x / cell) + (y / cell)) % 2 == 0 ? a : b);
}

void drawImageRegion(ImDrawList* drawList, const ImVec2& origin,
                     const RgbaImage& image, const TileRect& rect, float scale,
                     bool grid) {
    const float w = float(rect.w) * scale;
    const float h = float(rect.h) * scale;
    drawChecker(drawList, origin, int(w), int(h), std::max(4, int(scale)));
    for (int y = 0; y < rect.h; ++y) {
        for (int x = 0; x < rect.w; ++x) {
            const Color c = pixelAt(image, rect.x + x, rect.y + y);
            if (c.a == 0) continue;
            const ImVec2 a(origin.x + x * scale, origin.y + y * scale);
            drawList->AddRectFilled(a, a + ImVec2(scale, scale),
                                    IM_COL32(c.r, c.g, c.b, c.a));
        }
    }
    if (grid && scale >= 8.0f) {
        const ImU32 line = IM_COL32(255, 255, 255, 34);
        for (int x = 0; x <= rect.w; ++x)
            drawList->AddLine(
                ImVec2(origin.x + x * scale, origin.y),
                ImVec2(origin.x + x * scale, origin.y + h), line);
        for (int y = 0; y <= rect.h; ++y)
            drawList->AddLine(
                ImVec2(origin.x, origin.y + y * scale),
                ImVec2(origin.x + w, origin.y + y * scale), line);
    }
}

float canvasZoomScale(const AppState& state, int width, int height) {
    if (state.zoomPreset == 0)
        return float(std::max(
            1, std::min(16, 304 / std::max(1, std::max(width, height)))));
    return state.zoomPreset == 1 ? 1.0f
         : state.zoomPreset == 2 ? 2.0f : 4.0f;
}

bool activeButton(const char* label, bool active, const ImVec2& size) {
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button,
                              ImVec4(0.24f, 0.35f, 0.50f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, kAccent);
    }
    const bool pressed = ImGui::Button(label, size);
    if (active) ImGui::PopStyleColor(2);
    return pressed;
}

void validateAll(AppState& state) {
    state.issues = state.doc.validate();
    const std::vector<std::string> spriteIssues = state.sprites.validate();
    state.issues.insert(state.issues.end(), spriteIssues.begin(),
                        spriteIssues.end());
    const std::vector<std::string> ruleIssues = state.rules.validate();
    state.issues.insert(state.issues.end(), ruleIssues.begin(),
                        ruleIssues.end());
    const std::vector<std::string> spellIssues = state.spellbook.validate();
    state.issues.insert(state.issues.end(), spellIssues.begin(),
                        spellIssues.end());
    const std::vector<std::string> effectIssues = state.effects.validate();
    state.issues.insert(state.issues.end(), effectIssues.begin(),
                        effectIssues.end());
    std::string jsonIssue;
    if (!state.jsonText.validate(jsonIssue))
        state.issues.push_back("Ошибка: " + jsonIssue);
    for (const UnitRuleRecord& rule : state.rules.units) {
        const int spriteIndex = state.sprites.indexById(rule.id);
        if (spriteIndex < 0) {
            state.issues.push_back(
                "Предупреждение: юнит " + std::to_string(rule.id) +
                " (" + rule.data.name + ") не имеет спрайта");
            continue;
        }
        const UnitSpriteData& sprite =
            state.sprites.units[std::size_t(spriteIndex)];
        if (sprite.name != rule.data.name)
            state.issues.push_back(
                "Предупреждение: имя юнита " + std::to_string(rule.id) +
                " в units.json и units_sprites.json различается");
        if (!sprite.role.empty() && sprite.role != rule.data.role)
            state.issues.push_back(
                "Предупреждение: роль юнита " + std::to_string(rule.id) +
                " различается в units.json и units_sprites.json");
    }
    for (const UnitSpriteData& sprite : state.sprites.units) {
        bool found = false;
        for (const UnitRuleRecord& rule : state.rules.units)
            if (rule.id == sprite.id) {
                found = true;
                break;
            }
        if (!found)
            state.issues.push_back(
                "Предупреждение: спрайт " + std::to_string(sprite.id) +
                " не имеет записи в units.json");
    }
    {
        std::string metadataError;
        if (!state.metadata.validate(state.doc, metadataError))
            state.issues.push_back("Ошибка: " + metadataError);
    }
    state.status = state.issues.empty() ? "Проблем не найдено" : "Есть замечания";
}

bool tileSelectionBounds(AppState& state, int& x, int& y, int& w, int& h) {
    if (!state.hasTileSel || state.tileSelSet != state.setIndex ||
        state.tileSelTile != state.tileIndex)
        return false;
    const auto* rect = selectedRect(state);
    if (!rect || !*rect) return false;
    x = std::clamp(std::min(state.tileSelX0, state.tileSelX1), 0,
                   (*rect)->w - 1);
    y = std::clamp(std::min(state.tileSelY0, state.tileSelY1), 0,
                   (*rect)->h - 1);
    const int x1 = std::clamp(std::max(state.tileSelX0, state.tileSelX1), 0,
                              (*rect)->w - 1);
    const int y1 = std::clamp(std::max(state.tileSelY0, state.tileSelY1), 0,
                              (*rect)->h - 1);
    w = x1 - x + 1;
    h = y1 - y + 1;
    return w > 0 && h > 0;
}

void copyTileSelection(AppState& state) {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    if (!tileSelectionBounds(state, x, y, w, h)) {
        state.status = "Сначала выделите область (Ctrl+A — весь тайл)";
        return;
    }
    const TileRect rect =
        *state.doc.sets[std::size_t(state.setIndex)]
             .rects[std::size_t(state.tileIndex)];
    const RgbaImage& image = state.doc.sets[std::size_t(state.setIndex)].image;
    state.clipboard.clear();
    state.clipboard.reserve(std::size_t(w) * std::size_t(h));
    for (int yy = 0; yy < h; ++yy)
        for (int xx = 0; xx < w; ++xx)
            state.clipboard.push_back(
                pixelAt(image, rect.x + x + xx, rect.y + y + yy));
    state.clipboardW = w;
    state.clipboardH = h;
    state.status = "Скопировано " + std::to_string(w) + "×" +
                   std::to_string(h);
}

void cutTileSelection(AppState& state) {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    if (!tileSelectionBounds(state, x, y, w, h)) {
        state.status = "Сначала выделите область";
        return;
    }
    copyTileSelection(state);
    if (state.doc.paintTileRect(state.setIndex, state.tileIndex, x, y, w, h,
                                Color{0, 0, 0, 0}))
        state.status = "Вырезано " + std::to_string(w) + "×" +
                       std::to_string(h);
    else
        state.status = "Нечего вырезать";
}

void pasteTileSelection(AppState& state) {
    if (state.clipboard.empty() || state.clipboardW <= 0 ||
        state.clipboardH <= 0) {
        state.status = "Буфер обмена пуст";
        return;
    }
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    if (tileSelectionBounds(state, x, y, w, h)) {
        const auto* rect = selectedRect(state);
        if (rect && *rect) {
            x = std::min(x, std::max(0, (*rect)->w - state.clipboardW));
            y = std::min(y, std::max(0, (*rect)->h - state.clipboardH));
        }
    }
    if (state.doc.pasteTilePixels(state.setIndex, state.tileIndex, x, y,
                                  state.clipboardW, state.clipboardH,
                                  state.clipboard)) {
        state.status = "Вставлено " + std::to_string(state.clipboardW) + "×" +
                       std::to_string(state.clipboardH);
    } else {
        state.status = "Вставка не помещается в тайл";
    }
}

void selectWholeTile(AppState& state) {
    const auto* rect = selectedRect(state);
    if (!rect || !*rect) return;
    state.hasTileSel = true;
    state.tileSelSet = state.setIndex;
    state.tileSelTile = state.tileIndex;
    state.tileSelX0 = 0;
    state.tileSelY0 = 0;
    state.tileSelX1 = (*rect)->w - 1;
    state.tileSelY1 = (*rect)->h - 1;
    state.status = "Выделен весь тайл";
}

int selectedUnitId(const AppState& state) {
    if (state.section == 1 && state.spriteIndex >= 0 &&
        state.spriteIndex < int(state.sprites.units.size()))
        return state.sprites.units[std::size_t(state.spriteIndex)].id;
    if (state.section == 2 && state.ruleIndex >= 0 &&
        state.ruleIndex < int(state.rules.units.size()))
        return state.rules.units[std::size_t(state.ruleIndex)].id;
    return -1;
}

int nextFreeUnitId(const AppState& state) {
    for (int id = 0; id < 64; ++id) {
        if (state.sprites.indexById(id) >= 0) continue;
        bool used = false;
        for (const UnitRuleRecord& rule : state.rules.units)
            if (rule.id == id) used = true;
        if (!used) return id;
    }
    return -1;
}

std::string unitReferenceReason(const AppState& state, int id) {
    for (const UnitRuleRecord& rule : state.rules.units) {
        if (rule.id == id) continue;
        if (rule.data.hasCarryWood && rule.data.carryWood == id)
            return "carry_wood юнита " + std::to_string(rule.id);
        if (rule.data.hasCarryMoney && rule.data.carryMoney == id)
            return "carry_money юнита " + std::to_string(rule.id);
    }
    br::json::Value buildings;
    std::string error;
    if (br::json::parseFile(state.rules.buildingsPath, buildings, error)) {
        if (const br::json::Value* list = buildings.find("buildings");
            list && list->isArray()) {
            for (const br::json::Value& building : list->arr) {
                if (!building.isObject()) continue;
                const br::json::Value* produces = building.find("produces");
                if (!produces || !produces->isArray()) continue;
                for (const br::json::Value& value : produces->arr)
                    if (value.asInt(-1) == id)
                        return "список produces здания";
            }
        }
    }
    br::json::Value unitMenu;
    if (br::json::parseFile(state.rules.assetsRoot + "/data/unit_menu.json",
                            unitMenu, error)) {
        if (const br::json::Value* types = unitMenu.find("types");
            types && types->isObject()) {
            for (const auto& entry : types->obj)
                if (entry.first == std::to_string(id))
                    return "меню команд unit_menu.json";
        }
    }
    return {};
}

void syncUnitName(AppState& state) {
    const int id = selectedUnitId(state);
    if (id < 0) {
        state.status = "Выберите юнита или его спрайт";
        return;
    }
    int ruleIndex = -1;
    for (std::size_t i = 0; i < state.rules.units.size(); ++i)
        if (state.rules.units[i].id == id) ruleIndex = int(i);
    const int spriteIndex = state.sprites.indexById(id);
    if (ruleIndex < 0 || spriteIndex < 0) {
        state.status = "Нет пары в units.json и units_sprites.json";
        return;
    }
    std::string error;
    const std::string& name =
        state.rules.units[std::size_t(ruleIndex)].data.name;
    if (state.sprites.setName(spriteIndex, name, error)) {
        state.status = "Имя спрайта синхронизировано с units.json";
        state.spriteMetaDraftUnit = -1;
    } else {
        state.status = error.empty() ? "не синхронизировать имя" : error;
    }
}

void cloneSelectedUnit(AppState& state) {
    const int sourceId = selectedUnitId(state);
    if (sourceId < 0) {
        state.status = "Выберите юнита или его спрайт для клонирования";
        return;
    }
    int ruleIndex = -1;
    for (std::size_t i = 0; i < state.rules.units.size(); ++i)
        if (state.rules.units[i].id == sourceId) ruleIndex = int(i);
    const int spriteIndex = state.sprites.indexById(sourceId);
    if (ruleIndex < 0 || spriteIndex < 0) {
        state.status = "Нельзя клонировать: у типа нет пары в units.json и "
                       "units_sprites.json";
        return;
    }
    const int newId = nextFreeUnitId(state);
    if (newId < 0) {
        state.status = "Нет свободного id юнита (диапазон 0..63)";
        return;
    }
    const std::string name =
        state.rules.units[std::size_t(ruleIndex)].data.name + " (копия)";
    std::string error;
    const int newRule = state.rules.cloneUnit(ruleIndex, newId, error);
    if (newRule < 0) {
        state.status = error.empty() ? "не клонировать правило юнита" : error;
        return;
    }
    const int newSprite =
        state.sprites.cloneUnit(spriteIndex, newId, name, error);
    if (newSprite < 0) {
        std::string rollbackError;
        (void)state.rules.eraseUnit(newRule, rollbackError);
        state.status = error.empty() ? "не клонировать спрайт юнита" : error;
        return;
    }
    if (!createSpriteTextures(state)) {
        state.status = "клон создан, но текстуры спрайтов не пересозданы";
    } else {
        state.status = "Юнит клонирован: id " + std::to_string(newId) +
                       ". Изменения нужно сохранить";
    }
    state.ruleIndex = newRule;
    state.spriteIndex = newSprite;
    state.spriteFrame = 0;
    state.spriteDirection = 0;
    state.spritePlay = false;
    state.spriteMetaDraftUnit = -1;
    state.ruleDraftIndex = -1;
    syncRuleDraft(state);
    syncSpriteMetaDraft(state);
}

void deleteSelectedUnit(AppState& state) {
    const int id = selectedUnitId(state);
    if (id < 0) {
        state.status = "Выберите юнита или его спрайт для удаления";
        return;
    }
    if (id < 28) {
        state.status = "Базовые типы 0..27 не удаляются: они используются "
                       "картами и таблицами игры";
        return;
    }
    const std::string reason = unitReferenceReason(state, id);
    if (!reason.empty()) {
        state.status = "Нельзя удалить юнит " + std::to_string(id) +
                       ": ссылка — " + reason;
        return;
    }
    int ruleIndex = -1;
    for (std::size_t i = 0; i < state.rules.units.size(); ++i)
        if (state.rules.units[i].id == id) ruleIndex = int(i);
    const int spriteIndex = state.sprites.indexById(id);
    if (ruleIndex < 0 || spriteIndex < 0) {
        state.status = "Нельзя удалить: нет пары в units.json и "
                       "units_sprites.json";
        return;
    }
    SDL_MessageBoxButtonData buttons[2]{};
    buttons[0].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
    buttons[0].buttonID = 0;
    buttons[0].text = "Удалить";
    buttons[1].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
    buttons[1].buttonID = 1;
    buttons[1].text = "Отмена";
    SDL_MessageBoxData data{};
    data.flags = SDL_MESSAGEBOX_WARNING;
    data.window = state.window;
    data.title = "Удаление юнита";
    data.message = "Удалить созданного юнита из units.json и "
                   "units_sprites.json? PNG останется на диске до ручной "
                   "очистки.";
    data.numbuttons = 2;
    data.buttons = buttons;
    int answer = 1;
    if (!SDL_ShowMessageBox(&data, &answer) || answer != 0) return;
    std::string error;
    if (!state.rules.eraseUnit(ruleIndex, error)) {
        state.status = error.empty() ? "не удалить правило юнита" : error;
        return;
    }
    if (!state.sprites.eraseUnit(spriteIndex, error)) {
        state.status = error.empty() ? "не удалить спрайт юнита" : error;
        return;
    }
    (void)createSpriteTextures(state);
    if (state.ruleIndex >= int(state.rules.units.size()))
        state.ruleIndex = int(state.rules.units.size()) - 1;
    if (state.spriteIndex >= int(state.sprites.units.size()))
        state.spriteIndex = int(state.sprites.units.size()) - 1;
    state.ruleDraftIndex = -1;
    state.spriteMetaDraftUnit = -1;
    syncRuleDraft(state);
    syncSpriteMetaDraft(state);
    state.status = "Клон " + std::to_string(id) +
                   " удалён из JSON; PNG оставлен на диске";
}

void drawMenuBar(AppState& state) {
    if (!ImGui::BeginMainMenuBar()) return;
    if (ImGui::BeginMenu("Файл")) {
        tooltip("Меню файла: перечитать ресурсы, сохранить изменения или "
                "выйти из braresedit.");
        if (ImGui::MenuItem("Перечитать с диска")) reloadDocument(state);
        tooltip("Загрузить assets заново, отбросив несохранённые изменения. "
                "Доступно только когда все документы сохранены.");
        ImGui::Separator();
        if (ImGui::MenuItem("Сохранить", "Ctrl+S", false,
                            state.doc.dirty() || state.metadata.dirty() ||
                                state.sprites.dirty() ||
                                state.rules.dirty() || state.spellbook.dirty() ||
                                state.effects.dirty() || state.jsonText.dirty() ||
                                state.corpseImages.dirty()))
            saveDocument(state);
        tooltip("Записать изменённые файлы: тайлы, спрайты, units.json, "
                "terrain.json и tile_animations.json; создать бэкапы. Ctrl+S.");
        ImGui::Separator();
        if (ImGui::MenuItem("Выход")) tryExit(state);
        tooltip("Выйти из braresedit. При несохранённых изменениях "
                "предложит сохранить, не сохранять или отменить выход.");
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Правка")) {
        tooltip("Отмена и повтор, буфер пикселей тайла и сброс выбранного "
                "объекта к сохранённому состоянию.");
        if (ImGui::MenuItem("Отменить", "Ctrl+Z", false,
                            canUndoCurrent(state)))
            undoCurrent(state);
        tooltip("Отменить последнее действие текущего раздела. В тайлах "
                "сначала отменяются пиксели и прямоугольники, затем "
                "изменения типа и анимации.");
        if (ImGui::MenuItem("Повторить", "Ctrl+Y", false,
                            canRedoCurrent(state)))
            redoCurrent(state);
        tooltip("Повторить отменённое действие текущего раздела; Ctrl+Y.");
        if (ImGui::MenuItem("Отменить тип/анимацию тайла", nullptr, false,
                            state.metadata.canUndo())) {
            if (state.metadata.undo()) {
                state.rectDraftSet = -1;
                state.status = "Отменено изменение типа/анимации тайла";
            }
        }
        tooltip("Отменить только последнюю правку override типа/палитры "
                "или анимации. История метаданных отделена от пикселей.");
        if (ImGui::MenuItem("Повторить тип/анимацию тайла", nullptr, false,
                            state.metadata.canRedo())) {
            if (state.metadata.redo()) {
                state.rectDraftSet = -1;
                state.status = "Повторено изменение типа/анимации тайла";
            }
        }
        tooltip("Повторить отменённую правку override типа/палитры или "
                "анимации.");
        ImGui::Separator();
        const bool tileSection = state.section == 0;
        if (ImGui::MenuItem("Выделить весь тайл", "Ctrl+A", false,
                            tileSection && selectedRect(state) != nullptr))
            selectWholeTile(state);
        tooltip("Выделить весь выбранный тайл для копирования, вырезания "
                "или вставки. Работает только в разделе тайлов; Ctrl+A.");
        if (ImGui::MenuItem("Копировать пиксели", "Ctrl+C", false,
                            tileSection && state.hasTileSel))
            copyTileSelection(state);
        tooltip("Скопировать выделенные пиксели тайла в буфер. Требуется "
                "выделение; Ctrl+C.");
        if (ImGui::MenuItem("Вырезать пиксели", "Ctrl+X", false,
                            tileSection && state.hasTileSel))
            cutTileSelection(state);
        tooltip("Скопировать выделение и стереть его в прозрачность. "
                "Требуется выделение; Ctrl+X.");
        if (ImGui::MenuItem("Вставить пиксели", "Ctrl+V", false,
                            tileSection && !state.clipboard.empty()))
            pasteTileSelection(state);
        tooltip("Вставить скопированный фрагмент в выбранный тайл от левого "
                "верхнего угла выделения; Ctrl+V. Не вправе выйти за границы.");
        ImGui::Separator();
        if (ImGui::MenuItem("Сбросить выбранный объект", nullptr, false,
                            (state.section == 0 &&
                             selectedRect(state) != nullptr) ||
                                (state.section == 1 &&
                                 state.spriteIndex >= 0) ||
                                (state.section == 2 &&
                                 state.ruleIndex >= 0))) {
            if (state.section == 0 && selectedRect(state) != nullptr &&
                state.doc.resetTile(state.setIndex, state.tileIndex)) {
                syncRectDraft(state);
                state.status = "Выбранный тайл сброшен";
            } else if (state.section == 1 &&
                       state.sprites.resetUnit(state.spriteIndex)) {
                syncSpriteMetaDraft(state);
                state.status = "Спрайт сброшен к последнему сохранённому";
            } else if (state.section == 2 &&
                       state.rules.resetUnit(state.ruleIndex)) {
                state.ruleDraftIndex = -1;
                syncRuleDraft(state);
                state.status = "Характеристики сброшены";
            }
        }
        tooltip("Сбросить выбранный объект к последнему сохранённому: "
                "прямоугольник/пиксели тайла, спрайт или поле формы юнита.");
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Вид")) {
        tooltip("Переключение вкладок правого дока и масштаба холста.");
        if (ImGui::MenuItem("Свойства", nullptr,
                            state.rightTab == RightTab::Properties))
            state.rightTab = RightTab::Properties;
        tooltip("Открыть правый док со свойствами выбранного объекта: "
                "тайл, спрайт или характеристики юнита.");
        if (ImGui::MenuItem("Палитра", nullptr,
                            state.rightTab == RightTab::Palette))
            state.rightTab = RightTab::Palette;
        tooltip("Открыть док пользовательской палитры: файлы JSON/GPL, "
                "образцы, перекраска и импорт/экспорт.");
        if (ImGui::MenuItem("Проверка", nullptr,
                            state.rightTab == RightTab::Check))
            state.rightTab = RightTab::Check;
        tooltip("Открыть вкладку результатов проверки ресурсов.");
        ImGui::Separator();
        if (ImGui::BeginMenu("Масштаб холста")) {
            tooltip("Выбрать масштаб холста: вписать, 100%, 200% или 400%. "
                    "Горячие клавиши Ctrl+0..3.");
            if (ImGui::MenuItem("Вписать", nullptr, state.zoomPreset == 0))
                state.zoomPreset = 0;
            tooltip("Масштабировать холст тайла/кадра так, чтобы он помещался "
                    "в окно (не более 16×). Ctrl+0.");
            if (ImGui::MenuItem("100%", nullptr, state.zoomPreset == 1))
                state.zoomPreset = 1;
            tooltip("Показывать пиксели холста один-к-одному (100%). Ctrl+1.");
            if (ImGui::MenuItem("200%", nullptr, state.zoomPreset == 2))
                state.zoomPreset = 2;
            tooltip("Показывать холст с двойным увеличением (200%). Ctrl+2.");
            if (ImGui::MenuItem("400%", nullptr, state.zoomPreset == 3))
                state.zoomPreset = 3;
            tooltip("Показывать холст с четырёхкратным увеличением (400%). "
                    "Ctrl+3.");
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Ресурсы")) {
        tooltip("Разделы тайлов, спрайтов и юнитов, а также команды "
                "клонирования, удаления и синхронизации имени юнита.");
        if (ImGui::MenuItem("Тайлы", nullptr, state.section == 0))
            state.section = 0;
        tooltip("Перейти в раздел тайлов: атлас, свойства тайла, тип, "
                "палитра и анимация.");
        if (ImGui::MenuItem("Спрайты юнитов", nullptr, state.section == 1)) {
            state.section = 1;
            if (state.spriteIndex < 0) chooseFirstSprite(state);
            state.status =
                "Раздел: спрайты юнитов (" +
                std::to_string(state.sprites.units.size()) + ")";
        }
        tooltip("Перейти в раздел спрайтов юнитов: полоса кадров, кадр, "
                "направление и метаданные.");
        if (ImGui::MenuItem("Юниты", nullptr, state.section == 2)) {
            state.section = 2;
            state.status = "Раздел: характеристики юнитов";
        }
        tooltip("Перейти в раздел характеристик units.json: бой, экономика, "
                "требования, звуки и прочее.");
        if (ImGui::MenuItem("Заклинания", nullptr, state.section == 3)) {
            state.section = 3;
            chooseFirstSpell(state);
            state.status = "Раздел: заклинания";
        }
        tooltip("Перейти к редактору книги заклинаний spells.json: поля "
                "заклинаний, мана и копии.");
        if (ImGui::MenuItem("Эффекты и снаряды", nullptr,
                            state.section == 4)) {
            state.section = 4;
            chooseFirstEffect(state);
            state.status = "Раздел: эффекты и снаряды";
        }
        tooltip("Перейти к редактору effects.json: PNG-полосы эффектов, "
                "стрелы, снаряды и их типы.");
        if (ImGui::MenuItem("JSON-ресурсы", nullptr, state.section == 5)) {
            state.section = 5;
            state.status = "Раздел: JSON-ресурсы";
        }
        tooltip("Открыть текстовый редактор для оставшихся JSON-ресурсов: "
                "здания, рамки, технологии, экономика, звуки, трупы, меню, "
                "роли, цвета, UI и музыка.");
        ImGui::Separator();
        const bool hasUnitSelection = selectedUnitId(state) >= 0;
        if (ImGui::MenuItem("Клонировать выбранного юнита", nullptr, false,
                            hasUnitSelection))
            cloneSelectedUnit(state);
        tooltip("Создать новый тип юнита в свободном id 0..63: копия записи "
                "units.json, units_sprites.json и PNG; имя получит «(копия)».");
        if (ImGui::MenuItem("Удалить созданного юнита", nullptr, false,
                            hasUnitSelection))
            deleteSelectedUnit(state);
        tooltip("Удалить созданный тип (id≥28) из units.json и "
                "units_sprites.json. Проверяются ссылки в buildings и "
                "unit_menu; базовые типы 0..27 защищены.");
        if (ImGui::MenuItem("Синхронизировать имя юнита из units.json",
                            nullptr, false, hasUnitSelection))
            syncUnitName(state);
        tooltip("Скопировать имя из units.json в запись units_sprites.json "
                "для выбранного типа.");
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Проверка")) {
        tooltip("Запуск проверки всех загруженных ресурсов и переход к "
                "списку замечаний.");
        if (ImGui::MenuItem("Проверить", "F8")) {
            validateAll(state);
            state.rightTab = RightTab::Check;
        }
        tooltip("Запустить все проверки тайлов, спрайтов, юнитов, типов и "
                "анимаций; F8. Результат — во вкладке «Проверка».");
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Справка")) {
        tooltip("Справка braresedit: горячие клавиши и основные операции.");
        if (ImGui::MenuItem("Горячие клавиши", "F1")) state.helpOpen = true;
        tooltip("Открыть справку: горячие клавиши, модификаторы мыши и "
                "назначение разделов; F1.");
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void drawToolbar(AppState& state, float y) {
    ImGui::SetNextWindowPos(ImVec2(0.0f, y));
    ImGui::SetNextWindowSize(ImVec2(float(kWindowW), kToolbarH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 6.0f));
    if (ImGui::Begin(
            "##toolbar", nullptr,
            kFixedWindow | ImGuiWindowFlags_NoScrollbar |
                ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::PushStyleColor(ImGuiCol_Button,
                              ImVec4(0.20f, 0.42f, 0.62f, 1.0f));
        if (ImGui::Button("Сохранить", ImVec2(116.0f, 26.0f)))
            saveDocument(state);
        tooltip("Проверить и записать только изменённые файлы. Перед заменой "
                "создаются резервные копии в saves/resedit_backups/. Ctrl+S.");
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::Button("Проверить", ImVec2(104.0f, 26.0f))) {
            validateAll(state);
            state.rightTab = RightTab::Check;
        }
        tooltip("Проверить тайлы, спрайты, юнитов, типы и анимации. "
                "Результат открывается во вкладке «Проверка»; F8.");
        ImGui::SameLine();
        if (ImGui::Button("Справка", ImVec2(92.0f, 26.0f)))
            state.helpOpen = true;
        tooltip("Открыть окно со списком горячих клавиш и разделов.");
        ImGui::SameLine();
        ImGui::TextColored(kMuted, "%s",
                           state.doc.dirty() || state.metadata.dirty() ||
                                   state.sprites.dirty() ||
                                   state.rules.dirty() || state.spellbook.dirty() ||
                                   state.effects.dirty() || state.jsonText.dirty() ||
                                   state.corpseImages.dirty()
                               ? "assets/  ·  изменено"
                               : "assets/");
        ImGui::SameLine();
        ImGui::TextColored(kMuted, "  ·  %s", state.status.c_str());
        const float rightWidth = 176.0f;
        ImGui::SameLine(ImGui::GetWindowWidth() -
                        ImGui::GetStyle().WindowPadding.x - rightWidth);
        ImGui::BeginDisabled(!canUndoCurrent(state));
        if (ImGui::Button("Отменить", ImVec2(92.0f, 26.0f)))
            undoCurrent(state);
        tooltip("Отменить последнюю операцию текущего раздела. Для тайлов "
                "сначала отменяются пиксели, затем тип/анимация; Ctrl+Z.");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!canRedoCurrent(state));
        if (ImGui::Button("Повтор.", ImVec2(74.0f, 26.0f)))
            redoCurrent(state);
        tooltip("Повторить отменённую операцию текущего раздела; Ctrl+Y.");
        ImGui::EndDisabled();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void drawLeftRail(AppState& state, float top, float height) {
    ImGui::SetNextWindowPos(ImVec2(0.0f, top));
    ImGui::SetNextWindowSize(ImVec2(kLeftW, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
    if (ImGui::Begin("##left_rail", nullptr, kFixedWindow)) {
        ImGui::TextColored(kMuted, "РАЗДЕЛ");
        static const char* const sections[] = {"Тайлы", "Спрайты", "Юниты",
                                               "Заклинания", "Эффекты",
                                               "JSON-ресурсы"};
        if (ImGui::Combo("##section", &state.section, sections, 6)) {
            if (state.section == 1 && state.spriteIndex < 0)
                chooseFirstSprite(state);
            if (state.section == 2 && state.ruleIndex < 0)
                chooseFirstRule(state);
            if (state.section == 3) chooseFirstSpell(state);
            if (state.section == 4) chooseFirstEffect(state);
            state.status = std::string("Раздел: ") + sections[state.section];
        }
        tooltip("Переключить раздел редактора: тайлы, спрайты юнитов, "
                "характеристики юнитов, заклинания, эффекты и снаряды или "
                "JSON-ресурсы.");
        ImGui::Separator();
        if (state.section == 0) {
            ImGui::TextColored(kMuted, "НАБОР ТАЙЛОВ");
            std::vector<const char*> names;
            for (const TileSetData& set : state.doc.sets)
                names.push_back(set.key.c_str());
            if (ImGui::Combo("##set", &state.setIndex, names.data(),
                             int(names.size()))) {
                state.rectDraftSet = -1;
                chooseFirstTile(state);
                state.status = "Набор: " +
                    state.doc.sets[std::size_t(state.setIndex)].key;
            }
            tooltip("Выбрать набор тайлов (w1land..w4land): его PNG-атлас, "
                    "прямоугольники и анимации.");
        } else if (state.section == 1 && state.spriteIndex >= 0 &&
                   state.spriteIndex < int(state.sprites.units.size())) {
            const UnitSpriteData& unit =
                state.sprites.units[std::size_t(state.spriteIndex)];
            ImGui::TextColored(kMuted, "ВЫБРАННЫЙ СПРАЙТ");
            ImGui::TextWrapped("%d — %s", unit.id, unit.name.c_str());
        } else if (state.section == 2 && state.ruleIndex >= 0 &&
                   state.ruleIndex < int(state.rules.units.size())) {
            const UnitRuleRecord& rule =
                state.rules.units[std::size_t(state.ruleIndex)];
            ImGui::TextColored(kMuted, "ВЫБРАННЫЙ ЮНИТ");
            ImGui::TextWrapped("%d — %s", rule.id, rule.data.name.c_str());
        } else if (state.section == 3 && state.spellIndex >= 0 &&
                   state.spellIndex < int(state.spellbook.spells.size())) {
            const SpellRecord& spell =
                state.spellbook.spells[std::size_t(state.spellIndex)];
            ImGui::TextColored(kMuted, "ВЫБРАННОЕ ЗАКЛИНАНИЕ");
            ImGui::TextWrapped("%d — %s", spell.data.id,
                               spell.data.name.c_str());
        } else if (state.section == 4 && state.effectSpriteIndex >= 0 &&
                   state.effectSpriteIndex < int(state.effects.sprites.size())) {
            const EffectSpriteRecord& sprite =
                state.effects.sprites[std::size_t(state.effectSpriteIndex)];
            ImGui::TextColored(kMuted, "ВЫБРАННЫЙ СПРАЙТ ЭФФЕКТА");
            ImGui::TextWrapped("%s — %dx%d, %d кадр(ов)", sprite.data.id.c_str(),
                               sprite.data.width, sprite.data.height,
                               sprite.data.frames);
        } else if (state.section == 5 && !state.jsonText.path.empty()) {
            ImGui::TextColored(kMuted, "JSON-ДОКУМЕНТ");
            ImGui::TextWrapped("%s", state.jsonText.path.c_str());
            if (state.jsonText.dirty())
                ImGui::TextColored(kAccent, "изменён в памяти");
        }
        ImGui::Separator();
        if (state.section == 0 || state.section == 1) {
            ImGui::TextColored(kMuted, "ИНСТРУМЕНТЫ");
            struct ToolLabel { Tool tool; const char* label; };
            const ToolLabel tools[] = {
                {Tool::Pencil, "Карандаш"}, {Tool::Eraser, "Ластик"},
                {Tool::Fill, "Заливка"}, {Tool::Pick, "Пипетка"},
                {Tool::Select, "Выделение"}};
            for (const ToolLabel& item : tools) {
                if (activeButton(item.label, state.tool == item.tool,
                                 ImVec2(-FLT_MIN, 31.0f))) {
                    state.tool = item.tool;
                    state.status = std::string("Инструмент: ") + item.label;
                }
                tooltip(item.tool == Tool::Pencil
                            ? "Карандаш: ЛКМ рисует текущим цветом; Shift+ЛКМ "
                              "проводит прямую от прошлой точки."
                            : item.tool == Tool::Eraser
                                ? "Ластик: стирает пиксели в прозрачность; "
                                  "Shift+ЛКМ проводит прямую."
                                : item.tool == Tool::Fill
                                    ? "Заливка: заменяет связную область "
                                      "цвета в кликнутой точке."
                                    : item.tool == Tool::Pick
                                        ? "Пипетка: ЛКМ или ПКМ берёт цвет "
                                          "пикселя в текущий цвет кисти."
                                        : "Выделение прямоугольной области "
                                          "тайла; затем Ctrl+C/X/V/A.");
            }
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputInt("##brush_size", &state.brushSize, 1, 1);
            tooltip("Размер кисти в пикселях, от 1 до 4. Поле зажимает "
                    "значение при вводе.");
            state.brushSize = std::clamp(state.brushSize, 1, 4);
            ImGui::TextColored(kMuted, "Кисть: %d px", state.brushSize);
            ImGui::Separator();
        }
        if (state.section == 5) {
            std::vector<const char*> names;
            for (const std::string& label : state.jsonText.labels)
                names.push_back(label.c_str());
            int selectedFile = state.jsonText.fileIndex;
            if (ImGui::Combo("##json_file", &selectedFile, names.data(),
                             int(names.size()))) {
                if (state.jsonText.dirty()) {
                    state.status = "Сохраните текущий JSON перед сменой файла";
                } else {
                    std::string error;
                    if (state.jsonText.open(selectedFile, error))
                        state.status = "Открыт " +
                                       state.jsonText.paths[
                                           std::size_t(state.jsonText.fileIndex)];
                    else
                        state.status = error;
                }
            }
            tooltip("Выбрать оставшийся JSON-ресурс: здания, рамки, "
                    "технологии, экономику, звуки, трупы, меню, роли, цвета, "
                    "UI, клавиши, иконки или треки.");
        }
        ImGui::TextColored(kMuted,
                           state.section == 0 ? "ТАЙЛЫ"
                           : state.section == 1 ? "ЮНИТЫ"
                           : state.section == 2 ? "НАСТРОЙКИ"
                           : state.section == 3 ? "ЗАКЛИНАНИЯ"
                           : state.section == 4 ? "ЭФФЕКТЫ"
                                                : "JSON-ФАЙЛ");
        if (ImGui::BeginChild(state.section == 0 ? "##tile_list"
                              : state.section == 1 ? "##unit_list"
                              : state.section == 2 ? "##rule_list"
                              : state.section == 3 ? "##spell_list"
                              : state.section == 4 ? "##effect_list"
                                                   : "##json_list",
                              ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_Borders)) {
            if (state.section == 0) {
                const TileSetData& set =
                    state.doc.sets[std::size_t(state.setIndex)];
                for (std::size_t i = 0; i < set.rects.size(); ++i) {
                    if (!set.rects[i]) continue;
                    char label[64];
                    std::snprintf(label, sizeof label, "Тайл %d", int(i));
                    const bool selected = state.tileIndex == int(i);
                    if (ImGui::Selectable(label, selected)) {
                        state.tileIndex = int(i);
                        syncRectDraft(state);
                        state.status = "Выбран тайл " + std::to_string(i);
                    }
                    tooltip("Выбрать этот тайл для редактирования. Номер — "
                            "это значение, которое хранится в карте.");
                }
            } else if (state.section == 1) {
                for (std::size_t i = 0; i < state.sprites.units.size(); ++i) {
                    const UnitSpriteData& unit = state.sprites.units[i];
                    char label[128];
                    std::snprintf(label, sizeof label, "%d — %s", unit.id,
                                  unit.name.c_str());
                    const bool selected = state.spriteIndex == int(i);
                    if (ImGui::Selectable(label, selected)) {
                        state.spriteIndex = int(i);
                        state.spriteFrame = 0;
                        state.spriteDirection = 0;
                        state.spritePlay = false;
                        state.spriteMetaDraftUnit = -1;
                        syncSpriteMetaDraft(state);
                        state.status = "Выбран спрайт " + unit.name;
                    }
                    tooltip("Выбрать спрайт этого юнита для просмотра кадров, "
                            "направлений и метаданных.");
                }
            } else if (state.section == 2) {
                for (std::size_t i = 0; i < state.rules.units.size(); ++i) {
                    const UnitRuleRecord& rule = state.rules.units[i];
                    char label[128];
                    std::snprintf(label, sizeof label, "%d — %s", rule.id,
                                  rule.data.name.c_str());
                    const bool selected = state.ruleIndex == int(i);
                    if (ImGui::Selectable(label, selected)) {
                        state.ruleIndex = int(i);
                        state.ruleDraftIndex = -1;
                        syncRuleDraft(state);
                        state.status = "Выбран юнит " + rule.data.name;
                    }
                    tooltip("Выбрать этого юнита для редактирования "
                            "характеристик units.json.");
                }
            } else if (state.section == 3) {
                for (std::size_t i = 0; i < state.spellbook.spells.size(); ++i) {
                    const SpellRecord& spell = state.spellbook.spells[i];
                    char label[160];
                    std::snprintf(label, sizeof label, "%d — %s",
                                  spell.data.id, spell.data.name.c_str());
                    const bool selected = state.spellIndex == int(i);
                    if (ImGui::Selectable(label, selected)) {
                        state.spellIndex = int(i);
                        state.spellDraftIndex = -1;
                        syncSpellDraft(state);
                        state.status = "Выбрано заклинание " + spell.data.name;
                    }
                    tooltip("Выбрать заклинание из spells.json для "
                            "редактирования. Список содержит все id, включая "
                            "созданные копии.");
                }
            } else if (state.section == 4) {
                for (std::size_t i = 0; i < state.effects.sprites.size(); ++i) {
                    const EffectSpriteRecord& sprite = state.effects.sprites[i];
                    char label[160];
                    std::snprintf(label, sizeof label, "%s — %d×%d, %d к.",
                                  sprite.data.id.c_str(), sprite.data.width,
                                  sprite.data.height, sprite.data.frames);
                    const bool selected = state.effectSpriteIndex == int(i);
                    if (ImGui::Selectable(label, selected)) {
                        state.effectSpriteIndex = int(i);
                        state.effectSpriteDraftIndex = -1;
                        syncEffectSpriteDraft(state);
                        state.status = "Выбран спрайт эффекта " +
                                       sprite.data.id;
                    }
                    tooltip("Выбрать PNG-полосу эффекта/снаряда для "
                            "редактирования полей и пикселей. Стрелы — "
                            "arrow_hum и arrow_kung.");
                }
            } else {
                ImGui::TextWrapped("Редактирование JSON выполняется в центре. "
                                   "Выберите файл сверху. Изменения проверяются "
                                   "парсером JSON при сохранении.");
                ImGui::Separator();
                ImGui::TextWrapped("Оставшиеся ресурсы: здания, рамки, "
                                   "технологии, экономика, звуки, трупы, меню, "
                                   "роли тайлов, цвета, UI, клавиши, иконки и "
                                   "музыка.");
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void drawAtlasPanel(AppState& state) {
    if (ImGui::BeginChild("##atlas_panel", ImVec2(470.0f, 0.0f),
                          ImGuiChildFlags_Borders)) {
        const TileSetData& set = state.doc.sets[std::size_t(state.setIndex)];
        ImGui::TextColored(kAccent, "АТЛАС  ·  %s", set.atlasRel.c_str());
        ImGui::SameLine();
        ImGui::TextColored(kMuted, "  ЛКМ — выбрать тайл");
        ImGui::Separator();
        if (ImGui::BeginChild("##atlas_scroll", ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_None,
                              ImGuiWindowFlags_HorizontalScrollbar)) {
            uploadTexture(state, state.setIndex);
            const float scale = 1.5f;
            const float w = float(set.image.width) * scale;
            const float h = float(set.image.height) * scale;
            ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##atlas_canvas", ImVec2(w, h),
                                   ImGuiButtonFlags_MouseButtonLeft);
            tooltip("Атлас набора. ЛКМ по тайлу выбирает его для правки. "
                    "Сетка 16×16 показывает границы пикселей; прокрутка — "
                    "если лист вырос.");
            const bool hovered = ImGui::IsItemHovered();
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            if (SDL_Texture* texture = state.textures[std::size_t(state.setIndex)])
                drawList->AddImage(texRef(texture), origin,
                                   origin + ImVec2(w, h));
            for (int gx = 0; gx <= set.image.width; gx += 16)
                drawList->AddLine(
                    ImVec2(origin.x + gx * scale, origin.y),
                    ImVec2(origin.x + gx * scale, origin.y + h),
                    IM_COL32(255, 255, 255, 22));
            for (int gy = 0; gy <= set.image.height; gy += 16)
                drawList->AddLine(
                    ImVec2(origin.x, origin.y + gy * scale),
                    ImVec2(origin.x + w, origin.y + gy * scale),
                    IM_COL32(255, 255, 255, 22));
            const int hitTile = [&]() {
                const ImVec2 mouse = ImGui::GetIO().MousePos;
                return state.doc.tileAtPixel(
                    state.setIndex, int((mouse.x - origin.x) / scale),
                    int((mouse.y - origin.y) / scale));
            }();
            if (hovered) {
                const ImVec2 mouse = ImGui::GetIO().MousePos;
                const int px = int((mouse.x - origin.x) / scale);
                const int py = int((mouse.y - origin.y) / scale);
                state.hoverTile = hitTile;
                state.status = hitTile >= 0
                    ? "Атлас: тайл " + std::to_string(hitTile) + "  ·  " +
                          std::to_string(px) + "," + std::to_string(py)
                    : "Атлас: пусто";
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
                    hitTile >= 0) {
                    state.tileIndex = hitTile;
                    state.rectDraftSet = -1;
                    syncRectDraft(state);
                    state.status = "Выбран тайл " + std::to_string(hitTile);
                }
            }
            if (const auto* rect = selectedRect(state); rect && *rect) {
                const ImVec2 a(origin.x + (*rect)->x * scale,
                               origin.y + (*rect)->y * scale);
                const ImVec2 b(a.x + (*rect)->w * scale,
                               a.y + (*rect)->h * scale);
                drawList->AddRect(a - ImVec2(1, 1), b + ImVec2(1, 1),
                                  IM_COL32(20, 20, 25, 255), 0.0f, 0, 4.0f);
                drawList->AddRect(a - ImVec2(1, 1), b + ImVec2(1, 1),
                                  IM_COL32(245, 209, 66, 255), 0.0f, 0, 2.0f);
            }
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();
}

void paintLine(AppState& state, int tile, int x0, int y0, int x1, int y1) {
    const TileSetData& set = state.doc.sets[std::size_t(state.setIndex)];
    const auto& rect = set.rects[std::size_t(tile)];
    if (!rect) return;
    const int dx = x1 - x0;
    const int dy = y1 - y0;
    const int steps = std::max(std::abs(dx), std::abs(dy));
    const Color color = state.tool == Tool::Eraser
        ? Color{0, 0, 0, 0} : currentColor(state);
    for (int i = 0; i <= steps; ++i) {
        const int x = steps == 0 ? x0 : x0 + dx * i / steps;
        const int y = steps == 0 ? y0 : y0 + dy * i / steps;
        if (x < 0 || y < 0 || x >= rect->w || y >= rect->h) continue;
        state.doc.paintBrush(state.setIndex, tile, x, y, color,
                             state.brushSize);
    }
}

void drawTilePanel(AppState& state) {
    if (ImGui::BeginChild("##tile_panel", ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_Borders)) {
        const auto* rectPtr = selectedRect(state);
        if (!rectPtr || !*rectPtr) {
            ImGui::TextWrapped("Выберите существующий тайл в атласе или списке.");
            ImGui::EndChild();
            return;
        }
        const TileRect rect = **rectPtr;
        const TileSetData& set = state.doc.sets[std::size_t(state.setIndex)];
        ImGui::TextColored(kAccent, "ТАЙЛ %d  ·  ХОЛСТ", state.tileIndex);
        ImGui::Separator();
        const float scale = canvasZoomScale(state, rect.w, rect.h);
        const float canvasW = rect.w * scale;
        const float canvasH = rect.h * scale;
        ImGui::SetCursorPosX(
            std::max(ImGui::GetCursorPosX(),
                     (ImGui::GetContentRegionAvail().x - canvasW) * 0.5f));
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##pixel_canvas", ImVec2(canvasW, canvasH),
                               ImGuiButtonFlags_MouseButtonLeft);
        tooltip("Холст тайла. ЛКМ рисует выбранным инструментом, ПКМ — "
                "пипетка; Shift+ЛКМ проводит прямую. Масштаб — в меню «Вид».");
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawImageRegion(drawList, origin, set.image, rect, scale, true);

        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const int px = int((mouse.x - origin.x) / scale);
        const int py = int((mouse.y - origin.y) / scale);
        const bool inside = px >= 0 && py >= 0 && px < rect.w && py < rect.h;
        const bool hovered = ImGui::IsItemHovered() && inside;
        const bool active = ImGui::IsItemActive();
        if (hovered) {
            state.hoverPixelX = px;
            state.hoverPixelY = py;
            drawList->AddRect(origin + ImVec2(px * scale, py * scale),
                              origin + ImVec2((px + 1) * scale,
                                              (py + 1) * scale),
                              IM_COL32(255, 235, 130, 255), 0.0f, 0, 3.0f);
        }

        const bool rightPick = hovered &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        if (rightPick || (state.tool == Tool::Pick &&
                          (ImGui::IsItemActivated() || active))) {
            const Color picked = pixelAt(set.image, rect.x + px, rect.y + py);
            setCurrentColor(state, picked);
            state.status = "Пипетка: " + colorToHex(picked);
        } else if (state.tool == Tool::Fill && ImGui::IsItemActivated() &&
                   inside) {
            int changed = 0;
            if (state.doc.floodFill(state.setIndex, state.tileIndex, px, py,
                                    currentColor(state), &changed)) {
                state.status = "Заливка: " + std::to_string(changed) + " px";
            } else {
                state.status = "Заливка: нечего менять";
            }
        } else if (state.tool == Tool::Select && inside) {
            if (ImGui::IsItemActivated()) {
                state.tileSelecting = true;
                state.hasTileSel = true;
                state.tileSelSet = state.setIndex;
                state.tileSelTile = state.tileIndex;
                state.tileSelX0 = px;
                state.tileSelY0 = py;
                state.tileSelX1 = px;
                state.tileSelY1 = py;
                state.status = "Выделение области";
            }
            if (state.tileSelecting && active) {
                state.tileSelX1 = px;
                state.tileSelY1 = py;
            }
        } else if (state.tool != Tool::Pick && state.tool != Tool::Fill &&
                   state.tool != Tool::Select) {
            if (ImGui::IsItemActivated() && inside) {
                state.doc.beginGesture(
                    state.setIndex, state.tool == Tool::Eraser
                                        ? "Ластик" : "Кисть");
                const bool shiftLine =
                    ImGui::GetIO().KeyShift &&
                    state.lineAnchorSet == state.setIndex &&
                    state.lineAnchorTile == state.tileIndex;
                if (shiftLine) {
                    paintLine(state, state.tileIndex, state.lineAnchorX,
                              state.lineAnchorY, px, py);
                    state.doc.endGesture();
                    state.lineAnchorX = px;
                    state.lineAnchorY = py;
                    state.dragging = false;
                    state.status = "Прямая линия";
                } else {
                    state.dragging = true;
                    state.dragSection = 0;
                    state.dragSet = state.setIndex;
                    state.dragTile = state.tileIndex;
                    state.lastPaintX = -1;
                    state.lastPaintY = -1;
                    state.lineAnchorX = px;
                    state.lineAnchorY = py;
                    state.lineAnchorSet = state.setIndex;
                    state.lineAnchorTile = state.tileIndex;
                }
            }
            if (state.dragging && active && state.dragSection == 0 &&
                state.dragSet == state.setIndex &&
                state.dragTile == state.tileIndex) {
                if (inside && (state.lastPaintX != px || state.lastPaintY != py)) {
                    if (state.lastPaintX < 0 || state.lastPaintY < 0)
                        paintLine(state, state.tileIndex, px, py, px, py);
                    else
                        paintLine(state, state.tileIndex, state.lastPaintX,
                                  state.lastPaintY, px, py);
                    state.lastPaintX = px;
                    state.lastPaintY = py;
                }
            }
        }
        if (state.tileSelecting && !active) {
            state.tileSelecting = false;
            const int sx0 = std::min(state.tileSelX0, state.tileSelX1);
            const int sy0 = std::min(state.tileSelY0, state.tileSelY1);
            const int sx1 = std::max(state.tileSelX0, state.tileSelX1);
            const int sy1 = std::max(state.tileSelY0, state.tileSelY1);
            state.tileSelX0 = sx0;
            state.tileSelY0 = sy0;
            state.tileSelX1 = sx1;
            state.tileSelY1 = sy1;
            state.status = "Выделено " + std::to_string(sx1 - sx0 + 1) + "×" +
                           std::to_string(sy1 - sy0 + 1);
        }
        if (state.hasTileSel && state.tileSelSet == state.setIndex &&
            state.tileSelTile == state.tileIndex) {
            const int sx0 = std::min(state.tileSelX0, state.tileSelX1);
            const int sy0 = std::min(state.tileSelY0, state.tileSelY1);
            const int sx1 = std::max(state.tileSelX0, state.tileSelX1);
            const int sy1 = std::max(state.tileSelY0, state.tileSelY1);
            drawList->AddRect(
                origin + ImVec2(sx0 * scale, sy0 * scale),
                origin + ImVec2((sx1 + 1) * scale, (sy1 + 1) * scale),
                IM_COL32(120, 210, 255, 255), 0.0f, 0, 2.0f);
        }
        if (state.dragging && !active && state.dragSection == 0) {
            state.doc.endGesture();
            if (state.lastPaintX >= 0 && state.lastPaintY >= 0) {
                state.lineAnchorX = state.lastPaintX;
                state.lineAnchorY = state.lastPaintY;
            }
            state.dragging = false;
            state.dragSection = 0;
            state.dragSet = -1;
            state.dragTile = -1;
            state.lastPaintX = -1;
            state.lastPaintY = -1;
            state.status = "Пиксели изменены";
        }

        ImGui::Spacing();
        ImGui::TextColored(kMuted, "%d × %d px  ·  масштаб %d%%",
                           rect.w, rect.h, int(scale * 100.0f));
        if (hovered)
            ImGui::TextColored(kMuted, "X: %d   Y: %d", px, py);
        else
            ImGui::TextColored(kMuted, "X: —   Y: —");
        ImGui::TextWrapped(
            "ЛКМ — рисовать · ПКМ — пипетка · Shift+ЛКМ — прямая");
        if (state.tool == Tool::Select)
            ImGui::TextColored(kAccent,
                               "Выделение: Ctrl+C/X/V, Ctrl+A");
        if (state.tool == Tool::Pick)
            ImGui::TextColored(kAccent, "Активна пипетка");
        if (state.tool == Tool::Fill)
            ImGui::TextColored(kAccent, "Активна заливка");
    }
    ImGui::EndChild();
}

void paintSpriteLine(AppState& state, int frame, int x0, int y0, int x1,
                     int y1) {
    if (state.spriteIndex < 0 ||
        state.spriteIndex >= int(state.sprites.units.size()))
        return;
    const UnitSpriteData& unit =
        state.sprites.units[std::size_t(state.spriteIndex)];
    const int fw = unit.frameWidth();
    const int h = unit.image.height;
    if (fw <= 0 || h <= 0) return;
    const int dx = x1 - x0;
    const int dy = y1 - y0;
    const int steps = std::max(std::abs(dx), std::abs(dy));
    const Color color = state.tool == Tool::Eraser
        ? Color{0, 0, 0, 0} : currentColor(state);
    for (int i = 0; i <= steps; ++i) {
        const int x = steps == 0 ? x0 : x0 + dx * i / steps;
        const int y = steps == 0 ? y0 : y0 + dy * i / steps;
        if (x < 0 || y < 0 || x >= fw || y >= h) continue;
        state.sprites.paintBrush(state.spriteIndex, frame, x, y, color,
                                 state.brushSize);
    }
}

void drawSpriteStripPanel(AppState& state) {
    if (ImGui::BeginChild("##sprite_strip_panel", ImVec2(470.0f, 0.0f),
                          ImGuiChildFlags_Borders)) {
        if (state.spriteIndex < 0 ||
            state.spriteIndex >= int(state.sprites.units.size())) {
            ImGui::TextWrapped("Выберите спрайт юнита в списке слева.");
            ImGui::EndChild();
            return;
        }
        const UnitSpriteData& unit =
            state.sprites.units[std::size_t(state.spriteIndex)];
        ImGui::TextColored(kAccent, "ПОЛОСА КАДРОВ  ·  %s",
                           unit.name.c_str());
        ImGui::SameLine();
        ImGui::TextColored(kMuted, "  ЛКМ — выбрать кадр");
        ImGui::Separator();
        ImGui::TextColored(kMuted,
                           "%d кадров  ·  PNG %d × %d  ·  кадр %d × %d",
                           unit.meta.frames, unit.image.width,
                           unit.image.height, unit.frameWidth(),
                           unit.image.height);
        if (ImGui::BeginChild("##strip_scroll", ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_None,
                              ImGuiWindowFlags_HorizontalScrollbar)) {
            uploadSpriteTexture(state, state.spriteIndex);
            const float scale = 2.0f;
            const float w = float(unit.image.width) * scale;
            const float h = float(unit.image.height) * scale;
            ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##strip_canvas", ImVec2(w, h),
                                   ImGuiButtonFlags_MouseButtonLeft);
            tooltip("Полоса кадров спрайта. ЛКМ выбирает кадр; красная "
                    "рамка показывает текущий. Ширина кадра задаётся в "
                    "метаданных справа.");
            const bool hovered = ImGui::IsItemHovered();
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            if (SDL_Texture* texture =
                    state.spriteTextures[std::size_t(state.spriteIndex)])
                drawList->AddImage(texRef(texture), origin,
                                   origin + ImVec2(w, h));
            const int fw = unit.frameWidth();
            if (fw > 0 && unit.meta.frames > 0) {
                for (int f = 0; f <= unit.meta.frames; ++f)
                    drawList->AddLine(
                        ImVec2(origin.x + f * fw * scale, origin.y),
                        ImVec2(origin.x + f * fw * scale, origin.y + h),
                        IM_COL32(255, 255, 255, 45));
                const int frame = std::clamp(state.spriteFrame, 0,
                                             unit.meta.frames - 1);
                const ImVec2 a(origin.x + frame * fw * scale, origin.y);
                drawList->AddRect(a - ImVec2(1, 1),
                                  a + ImVec2(fw * scale + 1, h + 1),
                                  IM_COL32(20, 20, 25, 255), 0.0f, 0, 4.0f);
                drawList->AddRect(a - ImVec2(1, 1),
                                  a + ImVec2(fw * scale + 1, h + 1),
                                  IM_COL32(245, 209, 66, 255), 0.0f, 0, 2.0f);
                if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    const ImVec2 mouse = ImGui::GetIO().MousePos;
                    const int hit = int((mouse.x - origin.x) /
                                        (fw * scale));
                    if (hit >= 0 && hit < unit.meta.frames) {
                        state.spriteFrame = hit;
                        state.spritePlay = false;
                        state.status = "Выбран кадр " + std::to_string(hit);
                    }
                }
            }
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();
}

void drawSpriteFramePanel(AppState& state) {
    if (ImGui::BeginChild("##sprite_frame_panel", ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_Borders)) {
        if (state.spriteIndex < 0 ||
            state.spriteIndex >= int(state.sprites.units.size())) {
            ImGui::TextWrapped("Спрайт не выбран.");
            ImGui::EndChild();
            return;
        }
        UnitSpriteData& unit =
            state.sprites.units[std::size_t(state.spriteIndex)];
        const UnitSpriteMeta& meta = unit.meta;
        const int frames = meta.frames;
        if (frames <= 0 || unit.image.width % frames != 0 ||
            unit.image.height <= 0) {
            ImGui::TextColored(kError, "Некорректная ширина полосы для frames");
            ImGui::EndChild();
            return;
        }
        state.spriteFrame = std::clamp(state.spriteFrame, 0, frames - 1);
        const int dirs = std::max(1, meta.directions);
        state.spriteDirection =
            std::clamp(state.spriteDirection, 0, dirs - 1);
        ImGui::TextColored(kAccent, "%s  ·  КАДР %d", unit.name.c_str(),
                           state.spriteFrame);
        ImGui::Separator();
        const char* directionLabels[8] = {};
        char directionBuffers[8][32] = {};
        for (int i = 0; i < dirs && i < 8; ++i) {
            std::snprintf(directionBuffers[i], sizeof directionBuffers[i],
                          "Направление %d", i);
            directionLabels[i] = directionBuffers[i];
        }
        ImGui::SetNextItemWidth(142.0f);
        if (ImGui::Combo("##direction", &state.spriteDirection,
                         directionLabels, dirs)) {
            state.spritePlay = false;
            state.spriteFrame = UnitSpriteDocument::frameFor(
                unit, state.spriteDirection, 0, false);
        }
        tooltip("Выбрать направление взгляда для просмотра/правки кадров. "
                "У типа с directions=2 доступны только два направления.");
        ImGui::SameLine();
        ImGui::Checkbox("Играть", &state.spritePlay);
        tooltip("Включить автоматический показ кадров ходьбы выбранного "
                "направления. Предпросмотр замедлен в 2 раза относительно "
                "игры: кадр держится 2 × step_ticks. Правка при этом "
                "останавливает проигрывание.");
        ImGui::TextColored(kMuted, "Предпросмотр: ×0.5 к игре");
        if (state.spritePlay) {
            const double ticks = spritePreviewStepTicks(meta.stepTicks);
            const int step = int(ImGui::GetTime() * 50.0 / ticks) %
                             std::max(1, meta.steps);
            state.spriteFrame = UnitSpriteDocument::frameFor(
                unit, state.spriteDirection, step, false);
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::SliderInt("##frame_slider", &state.spriteFrame, 0,
                         frames - 1, "Кадр %d");
        tooltip("Ползунок номера кадра в полосе спрайта: от 0 до frames−1. "
                "Красная рамка на полосе соответствует выбранному кадру.");
        if (meta.attackFrames > 0) {
            if (ImGui::Button("Кадр удара", ImVec2(112.0f, 24.0f))) {
                state.spritePlay = false;
                state.spriteFrame = UnitSpriteDocument::frameFor(
                    unit, state.spriteDirection, 0, true);
            }
            tooltip("Перейти к первому кадру фазы удара выбранного "
                    "направления. Доступно, если attack_frames больше нуля.");
            ImGui::SameLine();
            ImGui::TextColored(kMuted, "удар: %d кадр(ов)",
                               meta.attackFrames);
        }
        const TileRect rect = unit.frameRect(state.spriteFrame);
        if (rect.w <= 0 || rect.h <= 0 || rect.x < 0 ||
            rect.x + rect.w > unit.image.width ||
            rect.y + rect.h > unit.image.height) {
            ImGui::TextColored(kError, "Кадр вне изображения");
            ImGui::EndChild();
            return;
        }
        const float scale = canvasZoomScale(state, rect.w, rect.h);
        const float canvasW = rect.w * scale;
        const float canvasH = rect.h * scale;
        ImGui::SetCursorPosX(
            std::max(ImGui::GetCursorPosX(),
                     (ImGui::GetContentRegionAvail().x - canvasW) * 0.5f));
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##sprite_pixel_canvas",
                               ImVec2(canvasW, canvasH),
                               ImGuiButtonFlags_MouseButtonLeft);
        tooltip("Холст выбранного кадра спрайта. ЛКМ рисует, ПКМ — пипетка; "
                "Shift+ЛКМ проводит прямую.");
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawImageRegion(drawList, origin, unit.image, rect, scale, true);
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const int px = int((mouse.x - origin.x) / scale);
        const int py = int((mouse.y - origin.y) / scale);
        const bool inside =
            px >= 0 && py >= 0 && px < rect.w && py < rect.h;
        const bool hovered = ImGui::IsItemHovered() && inside;
        const bool active = ImGui::IsItemActive();
        if (hovered) {
            state.hoverPixelX = px;
            state.hoverPixelY = py;
            drawList->AddRect(origin + ImVec2(px * scale, py * scale),
                              origin + ImVec2((px + 1) * scale,
                                              (py + 1) * scale),
                              IM_COL32(255, 235, 130, 255), 0.0f, 0, 3.0f);
        }
        const bool rightPick =
            hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        if (rightPick || (state.tool == Tool::Pick &&
                          (ImGui::IsItemActivated() || active))) {
            const Color picked =
                pixelAt(unit.image, rect.x + px, rect.y + py);
            setCurrentColor(state, picked);
            state.status = "Пипетка: " + colorToHex(picked);
        } else if (state.tool == Tool::Fill && ImGui::IsItemActivated() &&
                   inside) {
            int changed = 0;
            if (state.sprites.floodFill(state.spriteIndex, state.spriteFrame,
                                        px, py, currentColor(state),
                                        &changed)) {
                state.status = "Заливка: " + std::to_string(changed) + " px";
            } else {
                state.status = "Заливка: нечего менять";
            }
        } else if (state.tool != Tool::Pick && state.tool != Tool::Fill &&
                   state.tool != Tool::Select) {
            if (ImGui::IsItemActivated() && inside) {
                state.sprites.beginGesture(
                    state.spriteIndex, state.tool == Tool::Eraser
                                           ? "Ластик" : "Кисть");
                state.dragging = true;
                state.dragSection = 1;
                state.dragUnit = state.spriteIndex;
                state.lastPaintX = -1;
                state.lastPaintY = -1;
            }
            if (state.dragging && active && state.dragSection == 1 &&
                state.dragUnit == state.spriteIndex) {
                if (inside &&
                    (state.lastPaintX != px || state.lastPaintY != py)) {
                    if (state.lastPaintX < 0 || state.lastPaintY < 0)
                        paintSpriteLine(state, state.spriteFrame, px, py, px,
                                        py);
                    else
                        paintSpriteLine(state, state.spriteFrame,
                                        state.lastPaintX, state.lastPaintY,
                                        px, py);
                    state.lastPaintX = px;
                    state.lastPaintY = py;
                }
            }
        }
        if (state.dragging && !active && state.dragSection == 1) {
            state.sprites.endGesture();
            state.dragging = false;
            state.dragSection = 0;
            state.dragUnit = -1;
            state.lastPaintX = -1;
            state.lastPaintY = -1;
            state.status = "Пиксели спрайта изменены";
        }
        ImGui::Spacing();
        ImGui::TextColored(kMuted, "%d × %d px  ·  масштаб %d%%",
                           rect.w, rect.h, int(scale * 100.0f));
        if (hovered)
            ImGui::TextColored(kMuted, "X: %d   Y: %d", px, py);
        else
            ImGui::TextColored(kMuted, "X: —   Y: —");
        ImGui::TextWrapped("ЛКМ — рисовать · ПКМ — пипетка");
    }
    ImGui::EndChild();
}

std::vector<std::string> splitCommaList(const char* text) {
    std::vector<std::string> result;
    if (!text) return result;
    const std::string input(text);
    std::size_t start = 0;
    while (start <= input.size()) {
        const std::size_t pos = input.find(',', start);
        std::string part = input.substr(
            start, pos == std::string::npos ? std::string::npos : pos - start);
        const std::size_t first = part.find_first_not_of(" \t\r\n");
        const std::size_t last = part.find_last_not_of(" \t\r\n");
        if (first != std::string::npos)
            result.push_back(part.substr(first, last - first + 1));
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return result;
}

bool parseImpactList(const char* text, std::vector<int>& out,
                     std::string& error) {
    out.clear();
    for (const std::string& token : splitCommaList(text)) {
        char* end = nullptr;
        const long value = std::strtol(token.c_str(), &end, 10);
        if (!end || *end != '\0' || value < 0 || value > 100000) {
            error = "sounds.impact: ожидается список неотрицательных номеров";
            return false;
        }
        out.push_back(int(value));
    }
    return true;
}

void drawUnitRulesPanel(AppState& state) {
    if (ImGui::BeginChild("##rules_panel", ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_Borders)) {
        if (state.ruleIndex < 0 ||
            state.ruleIndex >= int(state.rules.units.size())) {
            ImGui::TextWrapped("Выберите юнита в списке слева.");
            ImGui::EndChild();
            return;
        }
        const UnitRuleRecord& record =
            state.rules.units[std::size_t(state.ruleIndex)];
        const UnitRuleData& data = record.data;
        ImGui::TextColored(kAccent, "ЮНИТ %d  ·  %s", record.id,
                           data.name.c_str());
        ImGui::TextColored(kMuted, "ХАРАКТЕРИСТИКИ  ·  units.json");
        ImGui::Separator();
        const int spriteIndex = state.sprites.indexById(record.id);
        if (spriteIndex >= 0) {
            const UnitSpriteData& sprite =
                state.sprites.units[std::size_t(spriteIndex)];
            const int frame = UnitSpriteDocument::frameFor(sprite, 0, 0, false);
            const TileRect rect = sprite.frameRect(frame);
            if (rect.w > 0 && rect.h > 0 &&
                rect.x + rect.w <= sprite.image.width &&
                rect.y + rect.h <= sprite.image.height) {
                const float scale = float(std::max(
                    1, std::min(8, 160 / std::max(rect.w, rect.h))));
                const ImVec2 canvasSize(rect.w * scale, rect.h * scale);
                ImGui::SetCursorPosX(
                    std::max(ImGui::GetCursorPosX(),
                             (ImGui::GetContentRegionAvail().x - canvasSize.x) *
                                 0.5f));
                const ImVec2 origin = ImGui::GetCursorScreenPos();
                ImGui::Dummy(canvasSize);
                drawImageRegion(ImGui::GetWindowDrawList(), origin, sprite.image,
                                rect, scale, true);
            }
        }
        ImGui::Spacing();
        ImGui::Text("Здоровье: %d   Мана: %d", data.health, data.mana);
        ImGui::Text("Атака: %d   Защита: %d", data.attack, data.defense);
        ImGui::Text("Дальность: %d   Обзор: %d   Скан: %d   Охрана: %d",
                    data.attackRange, data.vision, data.scan, data.guardScan);
        ImGui::Text("Тип атаки: %s   Урон выстрела: %s",
                    data.attackType.c_str(),
                    data.hasShotDamage
                        ? std::to_string(data.shotDamage).c_str()
                        : "нет");
        ImGui::Text("Удар: strike %d / after %d", data.strikeTicks,
                    data.afterStrikeTicks);
        ImGui::Text("Найм: %d золота, %s, %d тиков", data.hireCost,
                    data.hasHireWood
                        ? (std::to_string(data.hireWood) + " дерева").c_str()
                        : "без дерева",
                    data.hireTicks);
        if (!data.requiredBuildings.empty()) {
            std::string list;
            for (const std::string& item : data.requiredBuildings) {
                if (!list.empty()) list += ", ";
                list += item;
            }
            ImGui::TextWrapped("Требует: %s", list.c_str());
        }
        ImGui::Separator();
        ImGui::TextColored(kMuted, "Форма редактирования — в правой панели.");
        ImGui::TextWrapped("Изменения копятся в памяти и записываются только "
                           "по «Сохранить».");
    }
    ImGui::EndChild();
}

void drawSpellPanel(AppState& state) {
    if (ImGui::BeginChild("##spell_panel", ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_Borders)) {
        if (state.spellIndex < 0 ||
            state.spellIndex >= int(state.spellbook.spells.size())) {
            ImGui::TextWrapped("Выберите заклинание в списке слева.");
            ImGui::EndChild();
            return;
        }
        const SpellRecord& record =
            state.spellbook.spells[std::size_t(state.spellIndex)];
        const br::SpellDef& spell = record.data;
        ImGui::TextColored(kAccent, "ЗАКЛИНАНИЕ %d", spell.id);
        ImGui::TextColored(kMuted, "%s", spell.name.c_str());
        ImGui::Separator();
        ImGui::Text("Кастер: %s", spell.caster.c_str());
        ImGui::Text("Цель: %s   дальность: %d", spell.target.c_str(),
                    spell.range);
        ImGui::Text("Мана: %d   минимум: %d", spell.mana, spell.minMana);
        if (spell.effect == br::SpellEffect::Summon)
            ImGui::Text("Призыв: тип %d, HP %d, TTL %d", spell.summonType,
                        spell.summonHp, spell.summonTtl);
        if (spell.effect == br::SpellEffect::Rain ||
            spell.effect == br::SpellEffect::Tornado)
            ImGui::Text("Радиус %d, урон %d (+%d), тиков %d, период %d",
                        spell.radius, spell.damage, spell.damageRandom,
                        spell.ticks, spell.period);
        if (spell.effect == br::SpellEffect::Heal)
            ImGui::Text("Лечение до %d HP, цена %d маны за HP", spell.healMax,
                        spell.healCostPerHp);
        if (spell.effect == br::SpellEffect::Reveal)
            ImGui::Text("Радиус раскрытия: %d", spell.revealRadius);
        if (spell.effect == br::SpellEffect::Aura)
            ImGui::Text("Аура: радиус %d, урон %d, длительность %d",
                        spell.auraRadius, spell.auraDamage, spell.duration);
        if (spell.effect == br::SpellEffect::Crystal)
            ImGui::Text("Длительность: %d тиков", spell.duration);
        if (spell.effect == br::SpellEffect::Raise)
            ImGui::Text("Поднятие: тип %d, HP %d, TTL %d, радиус %d, мана %d",
                        spell.summonType, spell.summonHp, spell.summonTtl,
                        spell.radius, spell.manaPerSkeleton);
        ImGui::Separator();
        ImGui::TextColored(kMuted, "Общие параметры маны");
        ImGui::Text("Старт: %d   максимум: %d   регенерация: %d",
                    state.spellbook.startMana, state.spellbook.maxMana,
                    state.spellbook.regenPeriod);
        ImGui::TextWrapped("Все правки — в форме справа. Перед записью "
                           "выполняется штатная проверка loadSpells, "
                           "затем создаётся резервная копия spells.json.");
    }
    ImGui::EndChild();
}

void drawSpellProperties(AppState& state) {
    if (state.spellIndex < 0 ||
        state.spellIndex >= int(state.spellbook.spells.size())) {
        ImGui::TextWrapped("Заклинание не выбрано.");
        return;
    }
    if (state.spellDraftIndex != state.spellIndex) syncSpellDraft(state);
    br::SpellDef& draft = state.spellDraft;
    const SpellRecord& record =
        state.spellbook.spells[std::size_t(state.spellIndex)];
    ImGui::TextColored(kAccent, "ЗАКЛИНАНИЕ %d", record.data.id);
    ImGui::TextColored(kMuted, "%s", draft.name.c_str());
    if (draft.id != record.data.id)
        ImGui::TextColored(kAccent, "ID менять нельзя");
    ImGui::Separator();
    ImGui::TextColored(kMuted, "КНИГА ЗАКЛИНАНИЙ");
    auto intField = [&](const char* label, const char* id, int& value,
                        const char* help) {
        ImGui::TextColored(kMuted, "%s", label);
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputInt(id, &value, 0, 0);
        tooltip(help);
    };
    int startMana = state.spellbook.startMana;
    int maxMana = state.spellbook.maxMana;
    int regen = state.spellbook.regenPeriod;
    intField("Стартовая мана", "##spell_start_mana", startMana,
             "Сколько маны у юнита в начале миссии.");
    intField("Максимум маны", "##spell_max_mana", maxMana,
             "Верхний предел маны; проверяется соответствие mana каждого "
             "заклинания этому пределу.");
    intField("Период регенерации", "##spell_regen", regen,
             "Интервал восстановления маны в тиках 50 Гц.");
    if (ImGui::Button("Применить параметры маны", ImVec2(-FLT_MIN, 26.0f))) {
        std::string error;
        if (state.spellbook.setMana(startMana, maxMana, regen, error)) {
            state.status = "Параметры маны применены";
            state.spellDraftIndex = -1;
            syncSpellDraft(state);
        } else {
            state.status = error;
        }
    }
    tooltip("Проверить и записать start_mana, max_mana и regen_period в "
            "spells.json. Корректность диапазонов проверяется до записи.");
    ImGui::Separator();
    ImGui::TextColored(kMuted, "ID (только чтение): %d", draft.id);
    char nameBuffer[160];
    copyBuffer(nameBuffer, sizeof nameBuffer, draft.name);
    ImGui::TextColored(kMuted, "Название");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##spell_name", nameBuffer, sizeof nameBuffer))
        draft.name = nameBuffer;
    tooltip("Название заклинания в книге и подсказках интерфейса.");
    char casterBuffer[96];
    copyBuffer(casterBuffer, sizeof casterBuffer, draft.caster);
    ImGui::TextColored(kMuted, "Кастер");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##spell_caster", casterBuffer,
                         sizeof casterBuffer))
        draft.caster = casterBuffer;
    tooltip("Класс/роль владельца заклинания: волшебник, варлок, священник "
            "или некромант. Строка сохраняется в поле caster.");
    char targetBuffer[32];
    copyBuffer(targetBuffer, sizeof targetBuffer, draft.target);
    ImGui::TextColored(kMuted, "Цель (self / point / unit)");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##spell_target", targetBuffer,
                         sizeof targetBuffer))
        draft.target = targetBuffer;
    tooltip("Тип цели: self — на себя, point — точка карты, unit — юнит. "
            "Неизвестное значение даст предупреждение при сохранении.");
    intField("Цена маны", "##spell_mana_cost", draft.mana,
             "Сколько маны стоит применение. Должно быть не больше max_mana.");
    intField("Минимальная мана", "##spell_min_mana", draft.minMana,
             "Минимум маны, необходимый для применения; обычно не больше цены.");
    intField("Дальность", "##spell_range", draft.range,
             "Максимальная дальность применения в клетках.");
    struct EffectChoice { br::SpellEffect effect; const char* name; };
    const EffectChoice effectChoices[] = {
        {br::SpellEffect::Summon, "summon"},
        {br::SpellEffect::Rain, "rain"},
        {br::SpellEffect::Tornado, "tornado"},
        {br::SpellEffect::Heal, "heal"},
        {br::SpellEffect::Reveal, "reveal"},
        {br::SpellEffect::Aura, "aura"},
        {br::SpellEffect::Crystal, "crystal"},
        {br::SpellEffect::Raise, "raise"}};
    const char* effectNames[8];
    int effectIndex = 0;
    for (int i = 0; i < 8; ++i) {
        effectNames[i] = effectChoices[i].name;
        if (effectChoices[i].effect == draft.effect) effectIndex = i;
    }
    ImGui::TextColored(kMuted, "Эффект");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##spell_effect", &effectIndex, effectNames, 8))
        draft.effect = effectChoices[effectIndex].effect;
    tooltip("Что делает заклинание. Набор дополнительных полей зависит от "
            "выбранного эффекта; образец raise использует summon-поля.");
    ImGui::Separator();
    switch (draft.effect) {
        case br::SpellEffect::Summon:
            intField("Тип призываемого", "##spell_summon_type", draft.summonType,
                     "id юнита из units.json, который появится при применении.");
            intField("HP призываемого", "##spell_summon_hp", draft.summonHp,
                     "Здоровье созданного существа; 0 — как у шаблона.");
            intField("TTL призываемого", "##spell_summon_ttl", draft.summonTtl,
                     "Время жизни призыва в тиках 50 Гц.");
            break;
        case br::SpellEffect::Rain:
            intField("Радиус", "##spell_radius", draft.radius,
                     "Радиус области действия в клетках.");
            intField("Урон", "##spell_damage", draft.damage,
                     "Базовый урон на цель или за тик.");
            intField("Разброс урона", "##spell_damage_random", draft.damageRandom,
                     "Случайная добавка к урону.");
            intField("Тиков", "##spell_ticks", draft.ticks,
                     "Общая длительность эффекта в тиках.");
            intField("Период", "##spell_period", draft.period,
                     "Интервал срабатывания эффекта в тиках.");
            break;
        case br::SpellEffect::Tornado:
            intField("Радиус", "##spell_radius", draft.radius,
                     "Радиус смерча в клетках.");
            intField("Урон", "##spell_damage", draft.damage,
                     "Урон за одно срабатывание.");
            intField("Тиков", "##spell_ticks", draft.ticks,
                     "Длительность смерча в тиках.");
            intField("Период", "##spell_period", draft.period,
                     "Интервал срабатывания урона в тиках.");
            break;
        case br::SpellEffect::Heal:
            intField("Максимум лечения", "##spell_heal_max", draft.healMax,
                     "Сколько здоровья можно восстановить одной целью.");
            intField("Цена за HP", "##spell_heal_cost", draft.healCostPerHp,
                     "Сколько маны тратится за единицу здоровья. Должно быть > 0.");
            break;
        case br::SpellEffect::Reveal:
            intField("Радиус раскрытия", "##spell_reveal", draft.revealRadius,
                     "Радиус раскрытия карты/обзора в клетках.");
            break;
        case br::SpellEffect::Aura:
            intField("Длительность", "##spell_duration", draft.duration,
                     "Длительность ауры в тиках 50 Гц.");
            intField("Радиус ауры", "##spell_aura_radius", draft.auraRadius,
                     "Радиус огненного пояса в клетках.");
            intField("Урон ауры", "##spell_aura_damage", draft.auraDamage,
                     "Урон по врагам внутри радиуса.");
            break;
        case br::SpellEffect::Crystal:
            intField("Длительность", "##spell_duration", draft.duration,
                     "Длительность хрустальной сферы в тиках.");
            break;
        case br::SpellEffect::Raise:
            intField("Тип призываемого", "##spell_summon_type", draft.summonType,
                     "Тип существа, появляющегося из трупов.");
            intField("HP призываемого", "##spell_summon_hp", draft.summonHp,
                     "Здоровье поднятого существа.");
            intField("TTL призываемого", "##spell_summon_ttl", draft.summonTtl,
                     "Время жизни поднятого существа в тиках.");
            intField("Радиус", "##spell_radius", draft.radius,
                     "Радиус поиска трупов в клетках.");
            intField("Мана за скелета", "##spell_mana_skeleton",
                     draft.manaPerSkeleton,
                     "Сколько маны уходит на каждого поднятого скелета.");
            break;
        default:
            break;
    }
    ImGui::Separator();
    if (ImGui::Button("Применить", ImVec2(122.0f, 30.0f))) {
        std::string error;
        if (state.spellbook.setSpell(state.spellIndex, draft, error)) {
            state.status = "Заклинание применено";
            state.spellDraftIndex = -1;
            syncSpellDraft(state);
        } else {
            state.status = error.empty() ? "не применить заклинание" : error;
        }
    }
    tooltip("Проверить поля и записать заклинание в spells.json. ID "
            "существующего заклинания не меняется; применяются только "
            "допустимые значения.");
    ImGui::SameLine();
    if (ImGui::Button("Сбросить", ImVec2(110.0f, 30.0f))) {
        state.spellDraftIndex = -1;
        syncSpellDraft(state);
        state.status = "Поля заклинания сброшены";
    }
    tooltip("Вернуть поля выбранного заклинания к последнему сохранённому "
            "или применённому состоянию.");
    if (ImGui::Button("Создать копию", ImVec2(-FLT_MIN, 28.0f))) {
        std::string error;
        const int index = state.spellbook.cloneSpell(state.spellIndex, error);
        if (index >= 0) {
            state.spellIndex = index;
            state.spellDraftIndex = -1;
            syncSpellDraft(state);
            state.status = "Создана копия заклинания: id " +
                           std::to_string(state.spellDraft.id);
        } else {
            state.status = error.empty() ? "не создать копию" : error;
        }
    }
    tooltip("Создать новое заклинание со свободным id 0..255 как копию "
            "выбранного. Оно не добавляет автоматически кнопку в unit_menu.");
    if (ImGui::Button("Удалить заклинание", ImVec2(-FLT_MIN, 28.0f))) {
        const std::string reason =
            state.spellbook.referenceReason(state.spellIndex);
        if (!reason.empty()) {
            state.status = "Нельзя удалить: " + reason;
        } else {
            SDL_MessageBoxButtonData buttons[2]{};
            buttons[0].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
            buttons[0].buttonID = 0;
            buttons[0].text = "Удалить";
            buttons[1].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
            buttons[1].buttonID = 1;
            buttons[1].text = "Отмена";
            SDL_MessageBoxData data{};
            data.flags = SDL_MESSAGEBOX_WARNING;
            data.window = state.window;
            data.title = "Удаление заклинания";
            data.message = "Удалить заклинание из spells.json? Действие "
                           "войдёт в общую историю и применится при сохранении.";
            data.numbuttons = 2;
            data.buttons = buttons;
            int answer = 1;
            if (SDL_ShowMessageBox(&data, &answer) && answer == 0) {
                std::string error;
                if (state.spellbook.eraseSpell(state.spellIndex, error)) {
                    state.spellIndex = std::clamp(
                        state.spellIndex, 0,
                        std::max(0, int(state.spellbook.spells.size()) - 1));
                    state.spellDraftIndex = -1;
                    syncSpellDraft(state);
                    state.status = "Заклинание удалено";
                } else {
                    state.status = error.empty() ? "не удалить заклинание"
                                                 : error;
                }
            }
        }
    }
    tooltip("Удалить созданное заклинание после проверки ссылок в "
            "unit_menu.json и жёстких id игровой логики. Если кнопка "
            "найдена, удаление блокируется.");
    ImGui::Separator();
    ImGui::TextWrapped("Все поля и неизвестные ключи spells.json, кроме "
                       "показанных, сохраняются как есть.");
}

void drawEffectsPanel(AppState& state) {
    if (ImGui::BeginChild("##effects_panel", ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_Borders)) {
        if (state.effectSpriteIndex < 0 ||
            state.effectSpriteIndex >= int(state.effects.sprites.size())) {
            ImGui::TextWrapped("Выберите спрайт эффекта в списке слева.");
            ImGui::EndChild();
            return;
        }
        EffectSpriteRecord& record =
            state.effects.sprites[std::size_t(state.effectSpriteIndex)];
        ImGui::TextColored(kAccent, "ЭФФЕКТ / СНАРЯД: %s",
                           record.data.id.c_str());
        ImGui::TextColored(kMuted,
                           "%d×%d, кадров: %d, направлений: %d, PNG: %s",
                           record.data.width, record.data.height,
                           record.data.frames, record.data.directions,
                           record.data.png.c_str());
        ImGui::Separator();
        if (!record.image.valid()) {
            ImGui::TextWrapped("PNG не загружен или повреждён.");
        } else {
            const RgbaImage& image = record.image;
            const float avail = ImGui::GetContentRegionAvail().x;
            float scale = std::floor(std::min(
                (avail - 24.0f) / float(image.width),
                360.0f / float(image.height)));
            scale = std::clamp(scale, 1.0f, 20.0f);
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            const ImVec2 size(float(image.width) * scale,
                              float(image.height) * scale);
            ImGui::InvisibleButton("##effect_pixels", size);
            const bool hovered = ImGui::IsItemHovered();
            const bool active = ImGui::IsItemActive();
            if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                const ImVec2 mouse = ImGui::GetMousePos();
                const int px = int((mouse.x - origin.x) / scale);
                const int py = int((mouse.y - origin.y) / scale);
                if (px >= 0 && py >= 0 && px < image.width &&
                    py < image.height) {
                    setCurrentColor(state, pixelAt(image, px, py));
                    state.status = "Пипетка эффекта: " +
                                   colorToHex(currentColor(state));
                }
            } else if (active && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                const ImVec2 mouse = ImGui::GetMousePos();
                const int px = int(std::floor((mouse.x - origin.x) / scale));
                const int py = int(std::floor((mouse.y - origin.y) / scale));
                if (state.effects.paintBrush(state.effectSpriteIndex, px, py,
                                             currentColor(state),
                                             state.brushSize))
                    state.status = "Пиксель эффекта изменён";
            }
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            drawList->AddRectFilled(origin - ImVec2(2.0f, 2.0f),
                                    origin + size + ImVec2(2.0f, 2.0f),
                                    IM_COL32(20, 22, 28, 255));
            drawImageRegion(drawList, origin, image,
                            TileRect{0, 0, image.width, image.height}, scale,
                            true);
            if (hovered) tooltip("ЛКМ — рисовать текущим цветом и кистью; "
                                 "ПКМ — пипетка. Полоса кадров целиком: "
                                 "первый кадр слева, последний справа.");
            ImGui::TextColored(kMuted,
                               "PNG %d×%d px; ожидается %d×%d (ширина = "
                               "frames × width). Масштаб %.0f×",
                               image.width, image.height,
                               record.data.width * record.data.frames,
                               record.data.height, scale);
            ImGui::TextWrapped("Пиксели сохраняются отдельно от JSON общим "
                               "«Сохранить»; перед заменой PNG создаётся "
                               "резервная копия.");
        }
    }
    ImGui::EndChild();
}

void drawEffectProperties(AppState& state) {
    if (state.effectSpriteIndex < 0 ||
        state.effectSpriteIndex >= int(state.effects.sprites.size())) {
        ImGui::TextWrapped("Спрайт эффекта не выбран.");
        return;
    }
    if (state.effectSpriteDraftIndex != state.effectSpriteIndex)
        syncEffectSpriteDraft(state);
    br::EffectSprite& draft = state.effectSpriteDraft;
    const EffectSpriteRecord& record =
        state.effects.sprites[std::size_t(state.effectSpriteIndex)];
    ImGui::TextColored(kAccent, "СПРАЙТ ЭФФЕКТА");
    ImGui::TextColored(kMuted, "%s", record.data.id.c_str());
    ImGui::Separator();
    ImGui::TextColored(kMuted, "PNG-полоса");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##effect_png_path", state.effectPngPath,
                         sizeof state.effectPngPath))
        draft.png = state.effectPngPath;
    tooltip("Путь к PNG-полосе кадров. Ширина должна быть frames × width, "
            "высота — height. Можно выбрать любой существующий файл.");
    auto intField = [&](const char* label, const char* id, int& value,
                        const char* help) {
        ImGui::TextColored(kMuted, "%s", label);
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputInt(id, &value, 0, 0);
        tooltip(help);
    };
    intField("Ширина кадра", "##effect_width", draft.width,
             "Ширина одного кадра PNG в пикселях.");
    intField("Высота кадра", "##effect_height", draft.height,
             "Высота PNG и одного кадра в пикселях.");
    intField("Кадров", "##effect_frames", draft.frames,
             "Число кадров анимации/направлений в полосе. Ширина PNG = "
             "frames × width.");
    if (ImGui::Checkbox("Направленный спрайт", &draft.directional))
        draft.directions = std::max(1, draft.directions);
    tooltip("Для стрел и снарядов: направление полёта выбирает кадр. "
            "Обычно true с directions=4 или 8.");
    intField("Направлений", "##effect_directions", draft.directions,
             "Число направлений, если спрайт направленный; 4 для стрел, "
             "8 для камня.");
    ImGui::TextColored(kMuted, "Служебные поля (не изменяются): file=%s, "
                       "offset=%d, frame_bytes=%d",
                       record.data.file.c_str(), record.data.offset,
                       record.data.frameBytes);
    ImGui::Separator();
    if (ImGui::Button("Применить спрайт", ImVec2(138.0f, 30.0f))) {
        std::string error;
        if (state.effects.setSprite(state.effectSpriteIndex, draft, error)) {
            state.status = "Спрайт эффекта применён";
            state.effectSpriteDraftIndex = -1;
            syncEffectSpriteDraft(state);
        } else {
            state.status = error.empty() ? "не применить спрайт" : error;
        }
    }
    tooltip("Проверить ширину/высоту/кадры/направления и записать поля "
            "спрайта в effects.json. Размер PNG проверяется при сохранении.");
    ImGui::SameLine();
    if (ImGui::Button("Сбросить", ImVec2(100.0f, 30.0f))) {
        state.effectSpriteDraftIndex = -1;
        syncEffectSpriteDraft(state);
        state.status = "Поля спрайта сброшены";
    }
    tooltip("Вернуть поля спрайта к последнему применённому состоянию.");
    if (ImGui::Button("Создать копию спрайта", ImVec2(-FLT_MIN, 28.0f))) {
        std::string error;
        const int next = state.effects.cloneSprite(state.effectSpriteIndex,
                                                   error);
        if (next >= 0) {
            state.effectSpriteIndex = next;
            state.effectSpriteDraftIndex = -1;
            syncEffectSpriteDraft(state);
            state.status = "Создан спрайт " + state.effectSpriteDraft.id;
        } else {
            state.status = error.empty() ? "не создать спрайт" : error;
        }
    }
    tooltip("Скопировать PNG-полосу и поля спрайта под новым id. Новый PNG "
            "получит путь assets/sprites/projectiles/<id>.png.");
    if (ImGui::Button("Удалить спрайт", ImVec2(-FLT_MIN, 28.0f))) {
        const std::string reason =
            state.effects.spriteReferenceReason(state.effectSpriteIndex);
        if (!reason.empty()) state.status = "Нельзя удалить спрайт: " + reason;
        else {
            SDL_MessageBoxButtonData buttons[2]{};
            buttons[0].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
            buttons[0].buttonID = 0;
            buttons[0].text = "Удалить";
            buttons[1].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
            buttons[1].buttonID = 1;
            buttons[1].text = "Отмена";
            SDL_MessageBoxData data{};
            data.flags = SDL_MESSAGEBOX_WARNING;
            data.window = state.window;
            data.title = "Удаление спрайта эффекта";
            data.message = "Удалить спрайт из effects.json? PNG будет "
                           "перенесён в saves/resedit_backups.";
            data.numbuttons = 2;
            data.buttons = buttons;
            int answer = 1;
            if (SDL_ShowMessageBox(&data, &answer) && answer == 0) {
                std::string error;
                if (state.effects.eraseSprite(state.effectSpriteIndex, error)) {
                    state.effectSpriteIndex = std::clamp(
                        state.effectSpriteIndex, 0,
                        std::max(0, int(state.effects.sprites.size()) - 1));
                    state.effectSpriteDraftIndex = -1;
                    syncEffectSpriteDraft(state);
                    state.status = "Спрайт эффекта удалён";
                } else {
                    state.status = error.empty() ? "не удалить спрайт" : error;
                }
            }
        }
    }
    tooltip("Удалить спрайт, если он не используется снарядами, игровым "
            "кодом и жёсткими id. PNG переносится в бэкап при сохранении.");
    ImGui::Separator();
    ImGui::TextColored(kAccent, "СНАРЯД");
    if (state.effects.projectiles.empty()) {
        ImGui::TextWrapped("Снарядов нет.");
        return;
    }
    state.effectProjectileIndex = std::clamp(
        state.effectProjectileIndex, 0,
        int(state.effects.projectiles.size()) - 1);
    if (state.effectProjectileDraftIndex != state.effectProjectileIndex)
        syncEffectProjectileDraft(state);
    br::EffectProjectile& projectile = state.effectProjectileDraft;
    const EffectProjectileRecord& currentProjectile =
        state.effects.projectiles[std::size_t(state.effectProjectileIndex)];
    std::string preview = std::to_string(currentProjectile.data.type) +
                          " — " + currentProjectile.data.name;
    if (ImGui::BeginCombo("##effect_projectile_select", preview.c_str())) {
        for (std::size_t i = 0; i < state.effects.projectiles.size(); ++i) {
            const EffectProjectileRecord& item =
                state.effects.projectiles[i];
            std::string label = std::to_string(item.data.type) + " — " +
                                item.data.name;
            if (ImGui::Selectable(label.c_str(),
                                  state.effectProjectileIndex == int(i))) {
                state.effectProjectileIndex = int(i);
                state.effectProjectileDraftIndex = -1;
                syncEffectProjectileDraft(state);
            }
        }
        ImGui::EndCombo();
    }
    tooltip("Выбрать снаряд (projectiles[]) для редактирования. Типы "
            "1 и 2 — стрелы людей и кунгов.");
    auto pInt = [&](const char* label, const char* id, int& value,
                    const char* help) {
        ImGui::TextColored(kMuted, "%s", label);
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputInt(id, &value, 0, 0);
        tooltip(help);
    };
    pInt("Тип снаряда", "##effect_projectile_type", projectile.type,
         "Положительный уникальный type 1..255, на который ссылается "
         "attack_projectile юнитов.");
    ImGui::TextColored(kMuted, "Название");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##effect_projectile_name",
                         state.effectProjectileName,
                         sizeof state.effectProjectileName))
        projectile.name = state.effectProjectileName;
    tooltip("Подпись снаряда для редактора и документации.");
    ImGui::TextColored(kMuted, "Спрайт");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##effect_projectile_sprite",
                          projectile.sprite.c_str())) {
        for (const EffectSpriteRecord& sprite : state.effects.sprites)
            if (ImGui::Selectable(sprite.data.id.c_str(),
                                  projectile.sprite == sprite.data.id))
                projectile.sprite = sprite.data.id;
        ImGui::EndCombo();
    }
    tooltip("id спрайта из списка effects.sprites. После смены спрайта "
            "нажмите «Применить снаряд».");
    if (ImGui::Button("Применить снаряд", ImVec2(-FLT_MIN, 28.0f))) {
        std::string error;
        if (state.effects.setProjectile(state.effectProjectileIndex,
                                        projectile, error)) {
            state.status = "Снаряд применён";
            state.effectProjectileDraftIndex = -1;
            syncEffectProjectileDraft(state);
        } else {
            state.status = error.empty() ? "не применить снаряд" : error;
        }
    }
    tooltip("Проверить type и sprite и записать снаряд в effects.json.");
    if (ImGui::Button("Создать копию снаряда", ImVec2(-FLT_MIN, 28.0f))) {
        std::string error;
        const int next = state.effects.cloneProjectile(
            state.effectProjectileIndex, error);
        if (next >= 0) {
            state.effectProjectileIndex = next;
            state.effectProjectileDraftIndex = -1;
            syncEffectProjectileDraft(state);
            state.status = "Создана копия снаряда type " +
                           std::to_string(projectile.type);
        } else {
            state.status = error.empty() ? "не создать снаряд" : error;
        }
    }
    tooltip("Создать снаряд со следующим свободным type; name получит "
            "пометку «(копия)».");
    if (ImGui::Button("Удалить снаряд", ImVec2(-FLT_MIN, 28.0f))) {
        const std::string reason =
            state.effects.projectileReferenceReason(state.effectProjectileIndex);
        if (!reason.empty())
            state.status = "Нельзя удалить снаряд: " + reason;
        else {
            SDL_MessageBoxButtonData buttons[2]{};
            buttons[0].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
            buttons[0].buttonID = 0;
            buttons[0].text = "Удалить";
            buttons[1].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
            buttons[1].buttonID = 1;
            buttons[1].text = "Отмена";
            SDL_MessageBoxData data{};
            data.flags = SDL_MESSAGEBOX_WARNING;
            data.window = state.window;
            data.title = "Удаление снаряда";
            data.message = "Удалить снаряд из projectiles[]? Действие "
                           "войдёт в общую историю и применится при сохранении.";
            data.numbuttons = 2;
            data.buttons = buttons;
            int answer = 1;
            if (SDL_ShowMessageBox(&data, &answer) && answer == 0) {
                std::string error;
                if (state.effects.eraseProjectile(
                        state.effectProjectileIndex, error)) {
                    state.effectProjectileIndex = std::clamp(
                        state.effectProjectileIndex, 0,
                        std::max(0, int(state.effects.projectiles.size()) - 1));
                    state.effectProjectileDraftIndex = -1;
                    syncEffectProjectileDraft(state);
                    state.status = "Снаряд удалён";
                } else {
                    state.status =
                        error.empty() ? "не удалить снаряд" : error;
                }
            }
        }
    }
    tooltip("Удалить снаряд, если на type не ссылается ни один юнит "
            "(attack_projectile).");
}

void drawCorpseImagesWindow(AppState& state) {
    if (!state.corpseImageOpen) return;
    ImGui::SetNextWindowSize(ImVec2(620.0f, 440.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(330.0f, 150.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Пиксели трупов", &state.corpseImageOpen)) {
        if (ImGui::Button("corpses.png (16×16)")) {
            state.corpseImageIndex = 0;
        }
        ImGui::SameLine();
        if (ImGui::Button("catapult.png (24×24)"))
            state.corpseImageIndex = 1;
        tooltip("Выбрать PNG трупов. corpses.png — полоса кадров 16×16; "
                "catapult.png — отдельный труп катапульты 24×24.");
        const int which = std::clamp(state.corpseImageIndex, 0, 1);
        RgbaImage& image = state.corpseImages.images[which];
        if (!image.valid()) {
            ImGui::TextWrapped("PNG не загружен.");
        } else {
            const float scale = std::clamp(
                std::min((ImGui::GetContentRegionAvail().x - 20.0f) /
                             float(image.width),
                        260.0f / float(image.height)),
                1.0f, 16.0f);
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            const ImVec2 size(float(image.width) * scale,
                              float(image.height) * scale);
            ImGui::InvisibleButton("##corpse_pixels", size);
            const bool hovered = ImGui::IsItemHovered();
            if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                const ImVec2 mouse = ImGui::GetMousePos();
                const int px = int((mouse.x - origin.x) / scale);
                const int py = int((mouse.y - origin.y) / scale);
                if (px >= 0 && py >= 0 && px < image.width && py < image.height) {
                    setCurrentColor(state, pixelAt(image, px, py));
                    state.status = "Пипетка трупа: " +
                                   colorToHex(currentColor(state));
                }
            } else if (ImGui::IsItemActive() &&
                       ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                const ImVec2 mouse = ImGui::GetMousePos();
                const int px = int(std::floor((mouse.x - origin.x) / scale));
                const int py = int(std::floor((mouse.y - origin.y) / scale));
                if (state.corpseImages.paintBrush(which, px, py,
                                                   currentColor(state),
                                                   state.brushSize))
                    state.status = "Пиксель трупа изменён";
            }
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            drawList->AddRectFilled(origin - ImVec2(2.0f, 2.0f),
                                    origin + size + ImVec2(2.0f, 2.0f),
                                    IM_COL32(20, 22, 28, 255));
            drawImageRegion(drawList, origin, image,
                            TileRect{0, 0, image.width, image.height}, scale,
                            true);
            if (hovered) tooltip("ЛКМ — рисовать цветом кисти; ПКМ — "
                                 "пипетка. Масштаб подбирается по размеру PNG.");
            ImGui::TextColored(kMuted, "%s: %d×%d px, масштаб %.0f×",
                               state.corpseImages.paths[which].c_str(),
                               image.width, image.height, scale);
            ImGui::TextWrapped("PNG сохраняются общей кнопкой «Сохранить» с "
                               "резервной копией. Формат: corpses.png — "
                               "16 кадров по 16×16, catapult.png — 24×24.");
        }
    }
    ImGui::End();
}

void drawJsonTextPanel(AppState& state) {
    if (state.jsonText.buffer.empty()) {
        ImGui::TextWrapped("JSON-документ не загружен.");
        return;
    }
    if (state.jsonText.fileIndex >= 0 &&
        state.jsonText.fileIndex < int(state.jsonText.paths.size()) &&
        state.jsonText.paths[std::size_t(state.jsonText.fileIndex)] ==
            "corpses.json") {
        if (ImGui::Button("Пиксели трупов…", ImVec2(-FLT_MIN, 28.0f)))
            state.corpseImageOpen = true;
        tooltip("Открыть пиксельный редактор PNG трупов: corpses.png и "
                "catapult.png. Кисть использует текущий цвет и размер кисти.");
    }
    ImGui::TextColored(kMuted, "%s", state.jsonText.path.c_str());
    ImGui::InputTextMultiline("##json_text", state.jsonText.buffer.data(),
                              state.jsonText.buffer.size(),
                              ImVec2(-FLT_MIN, -FLT_MIN),
                              ImGuiInputTextFlags_AllowTabInput);
    tooltip("Полный JSON-текст файла. Правьте поля, массивы и объекты; "
            "Tab вставляет табуляцию. Глобальная кнопка «Сохранить» "
            "проверит синтаксис через JSON-парсер и сделает бэкап.");
    drawCorpseImagesWindow(state);
}

void drawJsonProperties(AppState& state) {
    ImGui::TextColored(kAccent, "JSON-РЕСУРС");
    if (state.jsonText.path.empty()) {
        ImGui::TextWrapped("Файл не выбран.");
        return;
    }
    ImGui::TextWrapped("%s", state.jsonText.path.c_str());
    ImGui::Separator();
    ImGui::Text("Файл: %s",
                state.jsonText.paths[std::size_t(state.jsonText.fileIndex)]
                    .c_str());
    ImGui::TextColored(state.jsonText.dirty() ? kAccent : kMuted,
                       state.jsonText.dirty() ? "изменён в памяти"
                                             : "совпадает с диском");
    if (ImGui::Button("Проверить JSON", ImVec2(-FLT_MIN, 28.0f))) {
        std::string error;
        state.status = state.jsonText.validate(error)
                           ? "JSON синтаксически корректен"
                           : error;
    }
    tooltip("Разобрать текущий текст JSON-парсером без записи на диск.");
    if (ImGui::Button("Открыть заново", ImVec2(-FLT_MIN, 28.0f))) {
        std::string error;
        if (state.jsonText.reopenCurrent(error))
            state.status = "JSON-файл перечитан с диска";
        else
            state.status = error;
    }
    tooltip("Перечитать выбранный файл с диска. Доступно только без "
            "несохранённых изменений.");
    ImGui::Separator();
    ImGui::TextWrapped("Этот раздел покрывает оставшиеся JSON-ресурсы. "
                       "Неизвестные и новые поля доступны без ограничений; "
                       "сохранение проверяет только синтаксис JSON. Для "
                       "ссылочных полей ориентируйтесь на id из других "
                       "редакторов.");
    ImGui::TextWrapped("Перед заменой файла создаётся резервная копия в "
                       "saves/resedit_backups/.");
}

void drawCenter(AppState& state, float top, float height) {
    ImGui::SetNextWindowPos(ImVec2(kLeftW, top));
    ImGui::SetNextWindowSize(
        ImVec2(float(kWindowW) - kLeftW - kRightW, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
    if (ImGui::Begin("##center", nullptr, kFixedWindow)) {
        if (state.section == 0) {
            drawAtlasPanel(state);
            ImGui::SameLine(0.0f, 8.0f);
            drawTilePanel(state);
        } else if (state.section == 1) {
            drawSpriteStripPanel(state);
            ImGui::SameLine(0.0f, 8.0f);
            drawSpriteFramePanel(state);
        } else if (state.section == 2) {
            drawUnitRulesPanel(state);
        } else if (state.section == 3) {
            drawSpellPanel(state);
        } else if (state.section == 4) {
            drawEffectsPanel(state);
        } else {
            drawJsonTextPanel(state);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

std::string canonicalHex6(std::uint32_t value) {
    char text[8];
    std::snprintf(text, sizeof text, "#%06X",
                  unsigned(value & 0xFFFFFFu));
    return text;
}

void drawTileTypeUi(AppState& state) {
    if (state.tileIndex < 0) return;
    const int tile = state.tileIndex;
    ImGui::Separator();
    ImGui::TextColored(kMuted, "ТИП И ПАЛИТРА");
    if (state.setIndex >= 0 && state.setIndex < int(state.doc.sets.size())) {
        const std::string& setId =
            state.doc.sets[std::size_t(state.setIndex)].key;
        if (state.metadata.animations.isAnimationFrame(setId, tile)) {
            ImGui::TextWrapped(
                "Это кадр анимации. Его тип, проходимость и палитра "
                "определяются базовым тайлом; этот кадр не рисуется в карте "
                "напрямую.");
            return;
        }
        if (state.metadata.findAnimation(setId, tile)) {
            ImGui::TextWrapped(
                "Анимированный базовый тайл. Override меняет его тип, "
                "проходимость и палитру, но не список кадров.");
        }
    }
    br::TerrainRange* overrideRange = state.metadata.overrideFor(tile);
    if (!overrideRange) {
        const br::TerrainRange* current =
            br::terrainFor(state.metadata.terrain, tile);
        ImGui::TextColored(kMuted, "Тип: %s",
                           current ? current->kind.c_str() : "не задан");
        ImGui::TextColored(kMuted, "Проходим: %s",
                           current && current->passable ? "да" : "нет");
        ImGui::TextColored(kMuted, "В палитре: %s",
                           state.metadata.effectivePalette(tile) ? "да" : "нет");
        if (ImGui::Button("Задать индивидуальный тип и палитру",
                          ImVec2(-FLT_MIN, 28.0f))) {
            (void)state.metadata.ensureOverride(tile);
            state.status = "Создан override типа тайла";
        }
        tooltip("Создать личную запись terrain.json для выбранного тайла: "
                "скопировать текущие тип, проходимость, цвета и затем "
                "менять их только у него. Не меняет кадры анимации.");
        return;
    }
    bool changed = false;
    char kindBuffer[80];
    copyBuffer(kindBuffer, sizeof kindBuffer, overrideRange->kind);
    ImGui::TextColored(kMuted, "Тип (kind)");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##tile_kind", kindBuffer, sizeof kindBuffer)) {
        overrideRange->kind = kindBuffer;
        changed = true;
    }
    tooltip("Смысловой тип местности из terrain.json (например water, "
            "grass, forest). Влияет на подпись и правила для этого тайла.");
    char nameBuffer[160];
    copyBuffer(nameBuffer, sizeof nameBuffer, overrideRange->name);
    ImGui::TextColored(kMuted, "Название");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##tile_name", nameBuffer, sizeof nameBuffer)) {
        overrideRange->name = nameBuffer;
        changed = true;
    }
    tooltip("Человекочитаемое название типа тайла из terrain.json. "
            "Показывается в описаниях и подсказках браузера карты.");
    if (ImGui::Checkbox("Проходим", &overrideRange->passable)) changed = true;
    tooltip("Разрешает юнитам ходить по этому тайлу. Влияет на поиск пути "
            "и симуляцию сразу после сохранения terrain.json.");
    ImGui::SameLine();
    if (ImGui::Checkbox("В палитре", &overrideRange->palette)) changed = true;
    tooltip("Показывать ли тайл в палитре braeditor. Кадры анимаций "
            "скрываются принудительно, независимо от этого флага.");
    char groupBuffer[96];
    copyBuffer(groupBuffer, sizeof groupBuffer, overrideRange->paletteGroup);
    ImGui::TextColored(kMuted, "Группа палитры");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##tile_palette_group", groupBuffer,
                         sizeof groupBuffer)) {
        overrideRange->paletteGroup = groupBuffer;
        changed = true;
    }
    tooltip("Необязательная группа для будущей сортировки в палитре. "
            "Сейчас сохраняется в override и не влияет на карту.");
    char inkBuffer[16];
    char paperBuffer[16];
    std::snprintf(inkBuffer, sizeof inkBuffer, "%s",
                  canonicalHex6(overrideRange->ink).c_str());
    std::snprintf(paperBuffer, sizeof paperBuffer, "%s",
                  canonicalHex6(overrideRange->paper).c_str());
    ImGui::SetNextItemWidth(126.0f);
    if (ImGui::InputText("##tile_ink", inkBuffer, sizeof inkBuffer)) {
        Color color;
        if (parseHexColor(inkBuffer, color)) {
            overrideRange->ink = (std::uint32_t(color.r) << 16) |
                                 (std::uint32_t(color.g) << 8) | color.b;
            changed = true;
        }
    }
    tooltip("Цвет «чернил» в формате #RRGGBB: используется описанием типа "
            "и оформлением. Альфа-канал здесь не хранится.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##tile_paper", paperBuffer, sizeof paperBuffer)) {
        Color color;
        if (parseHexColor(paperBuffer, color)) {
            overrideRange->paper = (std::uint32_t(color.r) << 16) |
                                   (std::uint32_t(color.g) << 8) | color.b;
            changed = true;
        }
    }
    tooltip("Цвет «бумаги» в формате #RRGGBB: фоновый цвет типа для "
            "мини-карты и описания.");
    if (changed) {
        state.metadata.terrainEdited = true;
        state.status = "Override типа тайла изменён";
    }
    if (ImGui::Button("Убрать override типа", ImVec2(-FLT_MIN, 26.0f))) {
        state.metadata.removeOverride(tile);
        state.status = "Override типа удалён";
    }
    tooltip("Удалить личную запись выбранного тайла из overrides. "
            "Снова действует общий диапазон из terrain.json.");
}

void drawTileAnimationUi(AppState& state) {
    if (state.tileIndex < 0 || state.setIndex < 0 ||
        state.setIndex >= int(state.doc.sets.size()))
        return;
    TileSetData& set = state.doc.sets[std::size_t(state.setIndex)];
    const int tile = state.tileIndex;
    const std::string& setId = set.key;
    ImGui::Separator();
    ImGui::TextColored(kMuted, "АНИМАЦИЯ");
    br::TileAnimation* animation =
        state.metadata.findAnimation(setId, tile);
    if (!animation) {
        if ((tile >= 61 && tile <= 63) || (tile >= 120 && tile <= 127)) {
            ImGui::TextWrapped(
                "Этот номер занят специальной логикой карты (лес/кайма).");
            return;
        }
        if (state.metadata.animations.isAnimationFrame(setId, tile)) {
            ImGui::TextWrapped("Тайл занят как кадр другой анимации.");
            return;
        }
        if (ImGui::Button("Создать анимацию для тайла",
                          ImVec2(-FLT_MIN, 28.0f))) {
            (void)state.metadata.ensureAnimation(setId, tile);
            state.status = "Анимация создана; добавьте кадры";
        }
        tooltip("Добавить в tile_animations.json новую анимацию с этим "
                "тайлом как базовым. После создания добавьте кадры и задайте "
                "скорость; база останется номером в карте.");
        return;
    }
    ImGui::TextColored(kMuted, "База: %d", animation->base);
    int frameMs = animation->frameMs;
    if (ImGui::InputInt("мс/кадр", &frameMs, 10, 100)) {
        if (frameMs > 0) {
            animation->frameMs = frameMs;
            state.metadata.animationsEdited = true;
            state.status = "Скорость анимации изменена";
        }
    }
    tooltip("Сколько миллисекунд показывается один кадр. 200 мс — пять "
            "кадров в секунду. Значение общее для игры и braeditor, "
            "не зависит от FPS.");
    if (ImGui::Checkbox("Зациклить", &animation->loop)) {
        state.metadata.animationsEdited = true;
        state.status = "Зацикливание изменено";
    }
    tooltip("Если включено, после последнего кадра анимация снова "
            "начинается с первого. Если выключено — остаётся последний кадр.");
    ImGui::TextColored(kMuted, "Кадры (%d):", int(animation->frames.size()));
    int removeIndex = -1;
    int moveUp = -1;
    int moveDown = -1;
    for (int i = 0; i < int(animation->frames.size()); ++i) {
        ImGui::PushID(i);
        ImGui::Text("%d", animation->frames[std::size_t(i)]);
        ImGui::SameLine();
        ImGui::BeginDisabled(animation->frames[std::size_t(i)] == tile ||
                             animation->frames.size() <= 1);
        if (ImGui::SmallButton("×")) removeIndex = i;
        tooltip("Удалить этот кадр из последовательности. Базовый кадр и "
                "единственный оставшийся кадр удалить нельзя; саму "
                "анимацию удаляет кнопка ниже.");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(i == 0);
        if (ImGui::ArrowButton("##animation_up", ImGuiDir_Up)) moveUp = i;
        tooltip("Переместить кадр на одну позицию выше в порядке показа.");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(i + 1 == int(animation->frames.size()));
        if (ImGui::ArrowButton("##animation_down", ImGuiDir_Down)) moveDown = i;
        tooltip("Переместить кадр на одну позицию ниже в порядке показа.");
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    if (removeIndex >= 0 && removeIndex < int(animation->frames.size()) &&
        animation->frames[std::size_t(removeIndex)] != tile &&
        animation->frames.size() > 1) {
        animation->frames.erase(animation->frames.begin() + removeIndex);
        state.metadata.animationsEdited = true;
        state.status = "Кадр удалён";
    } else if (moveUp > 0 && moveUp < int(animation->frames.size())) {
        std::swap(animation->frames[std::size_t(moveUp)],
                  animation->frames[std::size_t(moveUp - 1)]);
        state.metadata.animationsEdited = true;
        state.status = "Порядок кадров изменён";
    } else if (moveDown >= 0 &&
               moveDown + 1 < int(animation->frames.size())) {
        std::swap(animation->frames[std::size_t(moveDown)],
                  animation->frames[std::size_t(moveDown + 1)]);
        state.metadata.animationsEdited = true;
        state.status = "Порядок кадров изменён";
    }
    ImGui::TextColored(kMuted, "ID кадра для добавления");
    ImGui::SetNextItemWidth(150.0f);
    ImGui::InputInt("##animation_add_frame", &state.animationFrameInput,
                    0, 0);
    tooltip("Номер тайла текущего набора, который нужно добавить в конец "
            "показа. Тайл должен существовать в tile_rects.");
    ImGui::SameLine();
    if (ImGui::Button("Добавить кадр", ImVec2(130.0f, 26.0f))) {
        const int frame = state.animationFrameInput;
        if (frame < 0 || frame >= int(set.rects.size()) ||
            !set.rects[std::size_t(frame)]) {
            state.status = "Нет такого тайла в текущем наборе";
        } else if (std::find(animation->frames.begin(),
                             animation->frames.end(), frame) !=
                   animation->frames.end()) {
            state.status = "Кадр уже есть в анимации";
        } else {
            animation->frames.push_back(frame);
            state.metadata.animationsEdited = true;
            state.status = "Кадр добавлен";
        }
    }
    tooltip("Добавить введённый номер тайла в конец последовательности "
            "кадров. Повторный кадр и номер вне текущего набора отклоняются.");
    const bool deleteAnimation =
        ImGui::Button("Удалить анимацию", ImVec2(-FLT_MIN, 26.0f));
    tooltip("Удалить запись анимации для этого базового тайла из "
            "tile_animations.json. Сами пиксели тайлов не удаляются; "
            "базовый тайл снова рисуется статически.");
    if (deleteAnimation) {
        state.metadata.removeAnimation(setId, tile);
        state.status = "Анимация удалена";
        return;
    }
    // Небольшой предпросмотр текущего кадра по общему времени.
    const int previewFrame = state.metadata.animations.frameFor(
        setId, tile, SDL_GetTicks());
    if (previewFrame >= 0 && previewFrame < int(set.rects.size()) &&
        set.rects[std::size_t(previewFrame)]) {
        const TileRect& r = *set.rects[std::size_t(previewFrame)];
        const float scale =
            std::max(1.0f, std::min(4.0f, 64.0f / float(std::max(r.w, r.h))));
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 size(float(r.w) * scale, float(r.h) * scale);
        ImGui::Dummy(size);
        drawImageRegion(ImGui::GetWindowDrawList(), origin, set.image, r,
                        scale, true);
    }
}

void drawTileProperties(AppState& state) {
    const auto* rect = selectedRect(state);
    if (!rect || !*rect) {
        ImGui::TextWrapped("Тайл не выбран.");
        return;
    }
    const TileMetadataSnapshot metadataBefore = state.metadata.snapshot();
    if (state.rectDraftSet != state.setIndex ||
        state.rectDraftTile != state.tileIndex)
        syncRectDraft(state);
    ImGui::TextColored(kAccent, "ТАЙЛ %d", state.tileIndex);
    ImGui::TextColored(kMuted, "%s  ·  %s",
                       state.doc.sets[std::size_t(state.setIndex)].key.c_str(),
                       state.doc.sets[std::size_t(state.setIndex)].atlasRel.c_str());
    ImGui::Separator();
    ImGui::TextColored(kMuted, "ПРЯМОУГОЛЬНИК");
    ImGui::TextColored(kMuted, "X");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputInt("##rect_x", &state.rectDraft[0], 0, 0);
    tooltip("Левый край прямоугольника тайла в пикселях атласа.");
    ImGui::TextColored(kMuted, "Y");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputInt("##rect_y", &state.rectDraft[1], 0, 0);
    tooltip("Верхний край прямоугольника тайла в пикселях атласа.");
    ImGui::TextColored(kMuted, "Ширина");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputInt("##rect_w", &state.rectDraft[2], 0, 0);
    tooltip("Ширина прямоугольника тайла в пикселях PNG.");
    ImGui::TextColored(kMuted, "Высота");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputInt("##rect_h", &state.rectDraft[3], 0, 0);
    tooltip("Высота прямоугольника тайла в пикселях PNG.");
    if (ImGui::Button("Применить", ImVec2(122.0f, 30.0f))) {
        std::string error;
        if (state.doc.setTileRect(
                state.setIndex, state.tileIndex,
                TileRect{state.rectDraft[0], state.rectDraft[1],
                         state.rectDraft[2], state.rectDraft[3]},
                error)) {
            state.status = "Прямоугольник применён";
            syncRectDraft(state);
        } else {
            state.status = error.empty() ? "не применить прямоугольник" : error;
        }
    }
    tooltip("Применить введённые X/Y/ширину/высоту к выбранному тайлу. "
            "Прямоугольник должен помещаться в PNG и не перекрывать другие "
            "тайлы; изменение входит в историю.");
    ImGui::SameLine();
    if (ImGui::Button("Сбросить", ImVec2(110.0f, 30.0f))) {
        if (state.doc.resetTile(state.setIndex, state.tileIndex)) {
            state.status = "Тайл сброшен к последнему сохранённому";
            syncRectDraft(state);
        }
    }
    tooltip("Вернуть прямоугольник и пиксели выбранного тайла к последней "
            "сохранённой версии.");

    drawTileTypeUi(state);
    drawTileAnimationUi(state);

    const TileSetData& set = state.doc.sets[std::size_t(state.setIndex)];
    const TileRect selected = **rect;
    ImGui::Separator();
    ImGui::TextColored(kMuted, "ПРЕДПРОСМОТР 4×4");
    {
        const int tw = selected.w * 4;
        const int th = selected.h * 4;
        if (tw > 0 && th > 0 && tw <= 512 && th <= 512) {
            RgbaImage tiled;
            tiled.width = tw;
            tiled.height = th;
            tiled.pixels.resize(std::size_t(tw) * std::size_t(th) * 4u);
            for (int ty = 0; ty < th; ++ty)
                for (int tx = 0; tx < tw; ++tx)
                    setPixelRgba(tiled, tx, ty,
                                 pixelAt(set.image,
                                         selected.x + tx % selected.w,
                                         selected.y + ty % selected.h));
            const float previewScale = std::max(
                1.0f, std::min(3.0f, 140.0f / float(std::max(tw, th))));
            const ImVec2 size(tw * previewScale, th * previewScale);
            ImGui::SetCursorPosX(
                std::max(ImGui::GetCursorPosX(),
                         (ImGui::GetContentRegionAvail().x - size.x) * 0.5f));
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            ImGui::Dummy(size);
            drawImageRegion(ImGui::GetWindowDrawList(), origin, tiled,
                            TileRect{0, 0, tw, th}, previewScale, false);
        }
    }
    ImGui::Separator();
    ImGui::TextColored(kMuted, "PNG ТАЙЛА");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##tile_png_path", state.tilePngPath,
                     sizeof state.tilePngPath);
    tooltip("Путь для экспорта/импорта PNG одного тайла. Относительный путь "
            "считается от текущего каталога braresedit.");
    if (ImGui::Button("Экспорт PNG", ImVec2(122.0f, 30.0f))) {
        RgbaImage cropped;
        cropped.width = selected.w;
        cropped.height = selected.h;
        cropped.pixels.resize(std::size_t(selected.w) *
                              std::size_t(selected.h) * 4u);
        for (int y = 0; y < selected.h; ++y)
            for (int x = 0; x < selected.w; ++x)
                setPixelRgba(cropped, x, y,
                             pixelAt(set.image, selected.x + x,
                                     selected.y + y));
        std::error_code ec;
        const std::filesystem::path path(state.tilePngPath);
        if (!path.parent_path().empty())
            std::filesystem::create_directories(path.parent_path(), ec);
        std::string error;
        if (saveRgbaImageAtomically(state.tilePngPath, cropped, error))
            state.status = "PNG тайла сохранён: " +
                           std::string(state.tilePngPath);
        else
            state.status = error.empty() ? "не сохранить PNG тайла" : error;
    }
    tooltip("Записать выделенный прямоугольник тайла отдельным PNG-файлом "
            "по пути выше. Атлас при этом не меняется.");
    ImGui::SameLine();
    if (ImGui::Button("Импорт PNG", ImVec2(110.0f, 30.0f))) {
        RgbaImage source;
        std::string error;
        if (!loadRgbaImage(state.tilePngPath, source, error)) {
            state.status = error;
        } else if (state.doc.setTileImage(state.setIndex, state.tileIndex,
                                          source, error)) {
            state.status = "PNG тайла импортирован";
        } else {
            state.status = error.empty() ? "не импортировать PNG тайла" : error;
        }
    }
    tooltip("Загрузить PNG по пути выше и заменить им пиксели выбранного "
            "тайла. Размер PNG должен совпадать с его прямоугольником.");
    if (ImGui::Button("Новый тайл / новый ID",
                      ImVec2(-FLT_MIN, 30.0f))) {
        int newIndex = -1;
        std::string error;
        if (state.doc.addTile(state.setIndex, newIndex, error)) {
            state.tileIndex = newIndex;
            state.rectDraftSet = -1;
            syncRectDraft(state);
            br::TerrainRange& range = state.metadata.ensureOverride(newIndex);
            range.kind = "unused";
            range.name = "Тайл " + std::to_string(newIndex);
            range.passable = false;
            range.palette = true;
            range.paletteGroup.clear();
            state.metadata.terrainEdited = true;
            state.status = "Создан тайл " + std::to_string(newIndex);
        } else {
            state.status = error.empty() ? "не создать тайл" : error;
        }
    }
    tooltip("Создать новый прозрачный тайл: сначала в свободном null-слоте, "
            "затем новым id 385+ в свободной области 16×16. Если места нет, "
            "PNG и tile_rects вырастут вниз на 16 px. Undo пикселей очищается.");

    ImGui::Separator();
    ImGui::TextColored(kMuted, "ЛИСТ  %d × %d px", set.image.width,
                       set.image.height);
    ImGui::TextColored(kMuted, "В наборе: %d тайлов",
                       int(std::count_if(set.rects.begin(), set.rects.end(),
                                         [](const auto& r) { return r.has_value(); })));
    state.metadata.recordUndo(metadataBefore);
}

void drawSpriteProperties(AppState& state) {
    if (state.spriteIndex < 0 ||
        state.spriteIndex >= int(state.sprites.units.size())) {
        ImGui::TextWrapped("Спрайт не выбран.");
        return;
    }
    if (state.spriteMetaDraftUnit != state.spriteIndex)
        syncSpriteMetaDraft(state);
    UnitSpriteData& unit =
        state.sprites.units[std::size_t(state.spriteIndex)];
    UnitSpriteMeta& draft = state.spriteMetaDraft;
    ImGui::TextColored(kAccent, "СПРАЙТ %d", unit.id);
    ImGui::TextWrapped("%s", unit.name.c_str());
    ImGui::TextColored(kMuted, "%s", unit.pngPath.c_str());
    ImGui::Separator();
    ImGui::TextColored(kMuted, "UNITS_SPRITES.JSON");
    auto field = [&](const char* label, const char* id, int& value) {
        ImGui::TextColored(kMuted, "%s", label);
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputInt(id, &value, 0, 0);
    };
    field("Ширина", "##meta_width", draft.width);
    tooltip("Ширина одного кадра PNG в пикселях (обычно 16). Ширина полосы "
            "должна делиться на frames.");
    field("Высота", "##meta_height", draft.height);
    tooltip("Высота кадра и PNG-полосы в пикселях.");
    field("Кадров (frames)", "##meta_frames", draft.frames);
    tooltip("Общее число кадров в полосе: ходьба и кадры удара. "
            "Ширина кадра = ширина PNG / frames.");
    field("Направлений", "##meta_directions", draft.directions);
    tooltip("Число направлений (обычно 8 или 2). Кадры ходьбы = steps × "
            "directions и идут перед кадрами удара.");
    field("Шагов", "##meta_steps", draft.steps);
    tooltip("Число кадров в одном шаге для каждого направления.");
    field("Кадров удара", "##meta_attack_frames", draft.attackFrames);
    tooltip("Сколько последних кадров полосы относятся к фазе удара. "
            "0 — отдельной анимации удара нет.");
    field("step_ticks", "##meta_step_ticks", draft.stepTicks);
    tooltip("Длительность одного шага в тиках 50 Гц; задаёт скорость "
            "проигрывания ходьбы.");
    field("attack_ticks", "##meta_attack_ticks", draft.attackTicks);
    tooltip("Длительность фазы удара в тиках; используется при выборе "
            "кадра удара.");
    if (ImGui::Button("Применить", ImVec2(122.0f, 30.0f))) {
        std::string error;
        if (state.sprites.setMeta(state.spriteIndex, draft, error)) {
            state.status = "Свойства спрайта применены";
            state.spriteFrame = std::clamp(
                state.spriteFrame, 0, std::max(0, draft.frames - 1));
            state.spriteMetaDraftUnit = -1;
        } else {
            state.status = error.empty() ? "не применить свойства спрайта"
                                         : error;
        }
    }
    tooltip("Проверить и применить метаданные units_sprites.json для "
            "выбранного юнита: размеры, directions, steps и attack_frames "
            "относительно PNG.");
    ImGui::SameLine();
    if (ImGui::Button("Сбросить", ImVec2(110.0f, 30.0f))) {
        if (state.sprites.resetUnit(state.spriteIndex)) {
            state.status = "Спрайт сброшен к последнему сохранённому";
            state.spriteMetaDraftUnit = -1;
            syncSpriteMetaDraft(state);
        }
    }
    tooltip("Вернуть метаданные и пиксели спрайта к последнему "
            "сохранённому состоянию.");
    ImGui::Separator();
    ImGui::TextColored(kMuted, "PNG ПОЛОСЫ");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##sprite_png_path", state.spritePngPath,
                     sizeof state.spritePngPath);
    tooltip("Путь для экспорта или импорта горизонтальной PNG-полосы "
            "выбранного спрайта.");
    if (ImGui::Button("Экспорт полосы", ImVec2(-FLT_MIN, 28.0f))) {
        std::error_code ec;
        const std::filesystem::path path(state.spritePngPath);
        if (!path.parent_path().empty())
            std::filesystem::create_directories(path.parent_path(), ec);
        std::string error;
        if (saveRgbaImageAtomically(state.spritePngPath, unit.image, error))
            state.status = "PNG полосы сохранён: " +
                           std::string(state.spritePngPath);
        else
            state.status = error.empty() ? "не сохранить PNG полосы" : error;
    }
    tooltip("Сохранить текущую полосу выбранного спрайта отдельным PNG "
            "по пути выше; размеры берутся из текущего изображения.");
    if (ImGui::Button("Импорт полосы", ImVec2(-FLT_MIN, 28.0f))) {
        RgbaImage image;
        std::string error;
        if (!loadRgbaImage(state.spritePngPath, image, error)) {
            state.status = error;
        } else if (state.sprites.setImage(state.spriteIndex, image, error)) {
            if (!createSpriteTextures(state)) {
                state.status = "полоса принята, но текстуры не пересозданы";
            } else {
                state.spriteFrame = std::clamp(
                    state.spriteFrame, 0,
                    std::max(0, unit.meta.frames - 1));
                state.status = "PNG полосы импортирован";
            }
        } else {
            state.status = error.empty() ? "не импортировать PNG полосы" : error;
        }
    }
    tooltip("Заменить пиксели выбранного спрайта PNG-полосой по пути выше. "
            "Ширина PNG должна делиться на frames, высота совпадать с height.");
    ImGui::Separator();
    ImGui::TextColored(kMuted, "PNG: %d × %d px  ·  кадр %d × %d",
                       unit.image.width, unit.image.height, unit.frameWidth(),
                       unit.image.height);
    ImGui::TextColored(kMuted, "Шаг ходьбы: %.1f FPS",
                       50.0 / std::max(1, draft.stepTicks));
    ImGui::TextWrapped("Изменение frames должно делить ширину PNG без остатка.");
}

void drawUnitRuleProperties(AppState& state) {
    if (state.ruleIndex < 0 ||
        state.ruleIndex >= int(state.rules.units.size())) {
        ImGui::TextWrapped("Юнит не выбран.");
        return;
    }
    if (state.ruleDraftIndex != state.ruleIndex) syncRuleDraft(state);
    const UnitRuleRecord& record =
        state.rules.units[std::size_t(state.ruleIndex)];
    UnitRuleData& draft = state.ruleDraft;

    ImGui::TextColored(kAccent, "ЮНИТ %d", record.id);
    ImGui::TextColored(kMuted, "%s", draft.name.c_str());
    if (!(draft == record.data))
        ImGui::TextColored(kAccent, "Есть неприменённые правки");
    ImGui::Separator();

    auto textField = [&](const char* label, const char* id,
                         std::string& value, const char* help) {
        char buffer[512];
        copyBuffer(buffer, sizeof buffer, value);
        ImGui::TextColored(kMuted, "%s", label);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText(id, buffer, sizeof buffer)) value = buffer;
        tooltip(help);
    };
    auto intField = [&](const char* label, const char* id, int& value,
                        const char* help) {
        ImGui::TextColored(kMuted, "%s", label);
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputInt(id, &value, 0, 0);
        tooltip(help);
    };
    auto optionalIntField = [&](const char* label, const char* id, bool& has,
                                int& value, const char* help) {
        ImGui::Checkbox(label, &has);
        tooltip(help);
        ImGui::SameLine();
        ImGui::BeginDisabled(!has);
        ImGui::SetNextItemWidth(92.0f);
        ImGui::InputInt(id, &value, 0, 0);
        tooltip(help);
        ImGui::EndDisabled();
    };

    ImGui::TextColored(kAccent, "ОСНОВНОЕ");
    textField("Имя", "##rule_name", draft.name,
              "Отображаемое имя юнита в units.json. После сохранения его "
              "можно синхронизировать в units_sprites.json командой меню.");
    const char* roles[] = {"worker", "warrior", "archer", "cavalry",
                           "priest", "wizard", "siege", "creature", "hero"};
    int roleIndex = 0;
    for (int i = 0; i < 9; ++i)
        if (draft.role == roles[i]) roleIndex = i;
    ImGui::TextColored(kMuted, "Роль");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##rule_role", &roleIndex, roles, 9))
        draft.role = roles[roleIndex];
    tooltip("Роль юнита (worker, warrior, archer, ...): определяет "
            "поведение ИИ, производство и часть правил.");
    const char* attackTypes[] = {"none", "melee", "bow", "siege", "spell"};
    int attackTypeIndex = 0;
    for (int i = 0; i < 5; ++i)
        if (draft.attackType == attackTypes[i]) attackTypeIndex = i;
    ImGui::TextColored(kMuted, "Тип атаки");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##rule_attack_type", &attackTypeIndex, attackTypes, 5))
        draft.attackType = attackTypes[attackTypeIndex];
    tooltip("Тип атаки: none, melee, bow, siege или spell. Определяет, как "
            "юнит применяет оружие и какой код боя используется.");

    ImGui::Separator();
    ImGui::TextColored(kAccent, "БОЙ");
    intField("Здоровье", "##rule_health", draft.health,
             "Максимальное здоровье юнита.");
    intField("Мана", "##rule_mana", draft.mana,
             "Максимальная мана; 0 — у юнита нет магического ресурса.");
    intField("Атака", "##rule_attack", draft.attack,
             "Урон ближнего удара; 0 — юнит не атакует вблизи.");
    intField("Защита (0..4)", "##rule_defense", draft.defense,
             "Защита 0..4; уменьшает входящий урон по правилам движка.");
    intField("Дальность атаки", "##rule_attack_range", draft.attackRange,
             "Дальность атаки в клетках карты.");
    intField("strike_ticks (−1 = нет)", "##rule_strike", draft.strikeTicks,
             "Задержка до удара в тиках 50 Гц. −1 — у типа нет ближней "
             "фазы удара (например, стрелок бьёт снарядом).");
    intField("after_strike_ticks", "##rule_after_strike",
             draft.afterStrikeTicks,
             "Задержка после удара до следующего действия, тики 50 Гц. "
             "Вместе со strike_ticks образует цикл атаки.");
    optionalIntField("shot_damage", "##rule_shot_damage", draft.hasShotDamage,
                     draft.shotDamage,
                     "Включите и задайте урон выстрела/снаряда. Нужно "
                     "лукам, катапультам и магическим стрелкам.");
    optionalIntField("attack_projectile", "##rule_projectile",
                     draft.hasAttackProjectile, draft.attackProjectile,
                     "Включите и задайте тип снаряда из effects.json "
                     "(projectiles[].type) для дальнобойной атаки.");

    ImGui::Separator();
    ImGui::TextColored(kAccent, "ОБЗОР И НАЙМ");
    intField("sight", "##rule_sight", draft.sight,
             "Базовый радиус обзора в клетках.");
    intField("scan", "##rule_scan", draft.scan,
             "Радиус сканирования целей для атаки/ИИ.");
    intField("guard_scan", "##rule_guard_scan", draft.guardScan,
             "Радиус реакции в режиме охраны.");
    intField("vision", "##rule_vision", draft.vision,
             "Радиус видимости: что раскрывает туман войны.");
    intField("hire_cost", "##rule_hire_cost", draft.hireCost,
             "Цена найма в золоте.");
    intField("hire_ticks", "##rule_hire_ticks", draft.hireTicks,
             "Длительность найма в тиках 50 Гц.");
    optionalIntField("hire_wood", "##rule_hire_wood", draft.hasHireWood,
                     draft.hireWood,
                     "Включите, если для найма дополнительно нужно дерево; "
                     "рядом укажите количество.");
    ImGui::TextColored(kMuted, "requires (ключи через запятую)");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##rule_requires", state.ruleRequires,
                     sizeof state.ruleRequires);
    tooltip("Ключи зданий/условий для найма через запятую (requiredBuildings). "
            "Пусто — дополнительных требований нет.");
    ImGui::Checkbox("hire_cost_source", &draft.hasHireCostSource);
    tooltip("Включить дополнительный источник цены найма (hire_cost_source). "
            "В форме этот ключ только сохраняется в data.");
    if (draft.hasHireCostSource) {
        textField("Источник цены", "##rule_hire_source",
                  draft.hireCostSource,
                  "Необязательный строковый ключ источника цены найма; "
                  "хранится в units.json как есть.");
    }

    ImGui::Separator();
    ImGui::TextColored(kAccent, "ТРУП И ГРУЗ");
    intField("corpse_view", "##rule_corpse_view", draft.corpseView,
             "Вид трупа из corpses.json; проверка предупреждает, если вид "
             "не существует или не совпадает с type_to_view.");
    intField("corpse_rot_ticks", "##rule_corpse_rot", draft.corpseRotTicks,
             "Через сколько тиков 50 Гц труп полностью сгнивает.");
    ImGui::Checkbox("leaves_corpse", &draft.leavesCorpse);
    tooltip("Оставляет ли юнит труп после смерти. Выключите для "
            "исчезающих/призываемых существ.");
    optionalIntField("carry_wood", "##rule_carry_wood", draft.hasCarryWood,
                     draft.carryWood,
                     "Включите и укажите id типа юнита, в которого "
                     "превращается носитель после доставки дерева.");
    optionalIntField("carry_money", "##rule_carry_money", draft.hasCarryMoney,
                     draft.carryMoney,
                     "Включите и укажите id типа юнита, в которого "
                     "превращается носитель после доставки золота.");

    ImGui::Separator();
    ImGui::TextColored(kAccent, "ЗВУКИ");
    ImGui::Checkbox("sounds.attack", &draft.sounds.hasAttack);
    tooltip("Включить звук обычной атаки; рядом задаётся id эффекта "
            "из sounds.json.");
    ImGui::SameLine();
    ImGui::BeginDisabled(!draft.sounds.hasAttack);
    ImGui::SetNextItemWidth(92.0f);
    ImGui::InputInt("##rule_sound_attack", &draft.sounds.attack, 0, 0);
    tooltip("id звука attacks/sounds.json для обычного удара. Доступно "
            "после включения sounds.attack.");
    ImGui::EndDisabled();
    ImGui::Checkbox("sounds.shot", &draft.sounds.hasShot);
    tooltip("Включить звук выстрела; рядом задаётся id эффекта из "
            "sounds.json.");
    ImGui::SameLine();
    ImGui::BeginDisabled(!draft.sounds.hasShot);
    ImGui::SetNextItemWidth(92.0f);
    ImGui::InputInt("##rule_sound_shot", &draft.sounds.shot, 0, 0);
    tooltip("id звука выстрела из sounds.json. Доступно после включения "
            "sounds.shot.");
    ImGui::EndDisabled();
    ImGui::TextColored(kMuted, "sounds.impact (номера через запятую)");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##rule_impact", state.ruleImpact, sizeof state.ruleImpact);
    tooltip("Список id impact-эффектов из sounds.json через запятую. "
            "Проверяется при «Применить»; неизвестные id дают предупреждение.");

    ImGui::Separator();
    ImGui::TextColored(kAccent, "ОЖИВЛЕНИЕ");
    ImGui::Checkbox("raise_dead", &draft.hasRaiseDead);
    tooltip("Разрешает этому типу поднимать скелета из ближнего трупа. "
            "Параметры — мана и дальность ниже.");
    ImGui::BeginDisabled(!draft.hasRaiseDead);
    ImGui::SetNextItemWidth(92.0f);
    ImGui::InputInt("мана", &draft.raiseMana, 0, 0);
    tooltip("Сколько маны тратит поднятие скелета.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(92.0f);
    ImGui::InputInt("дальность", &draft.raiseRange, 0, 0);
    tooltip("С какого расстояния в клетках юнит может поднять скелета.");
    ImGui::EndDisabled();

    ImGui::Separator();
    ImGui::TextColored(kAccent, "ПРИМЕЧАНИЕ");
    {
        char note[1024];
        copyBuffer(note, sizeof note, draft.note);
        if (ImGui::InputTextMultiline("##rule_note", note, sizeof note,
                                      ImVec2(-FLT_MIN, 70.0f)))
            draft.note = note;
    }
    tooltip("Свободное примечание к типу юнита; сохраняется в note "
            "в units.json.");
    ImGui::TextWrapped("Поле cost сохраняется как есть: загрузчик его не "
                       "использует.");

    if (ImGui::Button("Применить", ImVec2(122.0f, 30.0f))) {
        UnitRuleData candidate = draft;
        candidate.requiredBuildings = splitCommaList(state.ruleRequires);
        std::string impactError;
        if (!parseImpactList(state.ruleImpact, candidate.sounds.impact,
                             impactError)) {
            state.status = impactError;
        } else {
            std::string error;
            if (state.rules.setData(state.ruleIndex, candidate, error)) {
                state.status = "Характеристики юнита применены";
                state.ruleDraftIndex = -1;
            } else {
                state.status =
                    error.empty() ? "не применить характеристики" : error;
            }
        }
    }
    tooltip("Проверить и применить форму к units.json. Ошибки диапазонов "
            "и ссылок показываются в статусе; изменения входят в Undo.");
    ImGui::SameLine();
    if (ImGui::Button("Сбросить", ImVec2(110.0f, 30.0f))) {
        if (state.rules.resetUnit(state.ruleIndex)) {
            state.status = "Характеристики сброшены";
            state.ruleDraftIndex = -1;
            syncRuleDraft(state);
        }
    }
    tooltip("Сбросить поля выбранного юнита к последнему сохранённому "
            "состоянию units.json.");

    ImGui::Separator();
    ImGui::TextColored(kMuted, "Цикл атаки: strike %d + after %d",
                       draft.strikeTicks, draft.afterStrikeTicks);
    ImGui::TextWrapped("Официальный загрузчик правил проверяется при записи.");
}

void drawProperties(AppState& state) {
    if (state.section == 0) drawTileProperties(state);
    else if (state.section == 1) drawSpriteProperties(state);
    else if (state.section == 2) drawUnitRuleProperties(state);
    else if (state.section == 3) drawSpellProperties(state);
    else if (state.section == 4) drawEffectProperties(state);
    else drawJsonProperties(state);
}

void drawValidation(AppState& state) {
    if (ImGui::Button("Проверить", ImVec2(-FLT_MIN, 30.0f))) {
        validateAll(state);
    }
    tooltip("Повторно выполнить проверки и обновить список ошибок и "
            "предупреждений.");
    ImGui::Separator();
    if (state.issues.empty()) {
        ImGui::TextWrapped("Нажмите «Проверить», чтобы проверить границы "
                           "тайлов, геометрию спрайтов и пересечения.");
        return;
    }
    for (const std::string& issue : state.issues) {
        if (issue.rfind("Ошибка:", 0) == 0)
            ImGui::TextColored(kError, "%s", issue.c_str());
        else
            ImGui::TextWrapped("%s", issue.c_str());
    }
}

void drawPalettePanel(AppState& state) {
    ImGui::TextColored(kAccent, "ЦВЕТА И ПЕРЕКРАСКА");
    ImGui::TextColored(kMuted, "JSON и GIMP Palette (.gpl)");
    if (state.section >= 2)
        ImGui::TextWrapped("Палитра применяется к тайлам и спрайтам. "
                           "В разделах «Юниты» и «Заклинания» доступны "
                           "только её файлы.");
    ImGui::Separator();

    ImGui::TextColored(kMuted, "НАЗВАНИЕ");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##palette_name", state.paletteName,
                         sizeof state.paletteName)) {
        state.palette.name = state.paletteName;
        state.paletteDirty = true;
    }
    tooltip("Название пользовательской палитры. Попадает в JSON/GPL и "
            "используется только как подпись.");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::ColorEdit4("##brush_color", state.color,
                          ImGuiColorEditFlags_AlphaBar |
                              ImGuiColorEditFlags_AlphaPreviewHalf |
                              ImGuiColorEditFlags_NoInputs))
        state.status = "Цвет кисти: " + colorToHex(currentColor(state));
    tooltip("Текущий цвет кисти RGBA: нажмите, чтобы выбрать цвет или "
            "изменить альфа-канал. Этим цветом рисуют карандаш/заливка.");
    ImGui::TextColored(kMuted, "Текущий цвет: %s", colorToHex(currentColor(state)).c_str());
    ImGui::Separator();
    ImGui::TextColored(kMuted, "ОБРАЗЦЫ");
    if (state.palette.colors.empty()) ImGui::TextWrapped("Палитра пуста.");
    if (ImGui::BeginChild("##palette_swatches", ImVec2(0.0f, 122.0f),
                          ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_HorizontalScrollbar)) {
        const float cell = 26.0f;
        const int columns = std::max(1, int((ImGui::GetContentRegionAvail().x +
                                             ImGui::GetStyle().ItemSpacing.x) /
                                            (cell + ImGui::GetStyle().ItemSpacing.x)));
        for (std::size_t i = 0; i < state.palette.colors.size(); ++i) {
            if (int(i) % columns != 0) ImGui::SameLine();
            ImGui::PushID(int(i));
            const Color c = state.palette.colors[i];
            const ImVec4 color(float(c.r) / 255.0f, float(c.g) / 255.0f,
                               float(c.b) / 255.0f, float(c.a) / 255.0f);
            if (ImGui::ColorButton("##swatch", color,
                                   ImGuiColorEditFlags_NoTooltip |
                                       ImGuiColorEditFlags_NoDragDrop,
                                   ImVec2(cell, cell))) {
                state.selectedSwatch = int(i);
                setCurrentColor(state, c);
                state.status = "Цвет: " + colorToHex(c);
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Образец палитры: %s. Нажмите, чтобы "
                                  "сделать цвет текущим.",
                                  colorToHex(c).c_str());
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    if (ImGui::Button("Добавить цвет", ImVec2(-FLT_MIN, 28.0f))) {
        state.palette.name = state.paletteName;
        if (addUniquePaletteColor(state.palette, currentColor(state))) {
            state.paletteDirty = true;
            state.status = "Цвет добавлен в палитру";
        } else {
            state.status = "Такой цвет уже есть (или достигнут лимит 256)";
        }
    }
    tooltip("Добавить текущий цвет кисти в палитру, если его ещё нет. "
            "Максимум 256 уникальных образцов.");
    ImGui::BeginDisabled(state.section >= 2);
    if (ImGui::Button(state.section == 0 ? "Собрать цвета тайла"
                      : state.section == 1 ? "Собрать цвета кадра"
                                           : "Собрать цвета (недоступно здесь)",
                      ImVec2(-FLT_MIN, 28.0f))) {
        const auto colors = state.section == 0
            ? state.doc.collectTileColors(state.setIndex, state.tileIndex)
            : state.sprites.collectFrameColors(state.spriteIndex,
                                               state.spriteFrame);
        bool changed = false;
        for (Color c : colors)
            if (addUniquePaletteColor(state.palette, c)) changed = true;
        if (changed) {
            state.paletteDirty = true;
            state.status = "Цвета выбранного объекта добавлены";
        } else {
            state.status = "Новых цветов нет";
        }
    }
    ImGui::EndDisabled();
    tooltip("Собрать уникальные цвета выбранного тайла/кадра и добавить "
            "их в палитру. В разделах юнитов и заклинаний недоступно.");
    ImGui::BeginDisabled(state.selectedSwatch < 0 ||
                         state.selectedSwatch >= int(state.palette.colors.size()));
    if (ImGui::Button("Удалить образец", ImVec2(-FLT_MIN, 28.0f))) {
        if (state.selectedSwatch >= 0 &&
            state.selectedSwatch < int(state.palette.colors.size())) {
            state.palette.colors.erase(
                state.palette.colors.begin() + state.selectedSwatch);
            state.paletteDirty = true;
            state.selectedSwatch = -1;
        }
    }
    ImGui::EndDisabled();
    tooltip("Удалить выделенный образец из палитры. Сначала выберите "
            "образец нажатием; сам цвет кисти не меняется.");
    ImGui::Separator();
    ImGui::BeginDisabled(state.palette.colors.empty() || state.section >= 2);
    if (ImGui::Button("Перекрасить…", ImVec2(-FLT_MIN, 32.0f)))
        state.recolorModalPending = true;
    ImGui::EndDisabled();
    tooltip("Открыть перекраску: каждый пиксель с A>0 заменяется ближайшим "
            "цветом палитры, альфа сохраняется; отмена — Ctrl+Z. В "
            "разделах юнитов и заклинаний путь недоступен.");
    if (state.recolorModalPending) {
        ImGui::OpenPopup("Перекрасить…");
        state.recolorModalPending = false;
    }
    ImGui::Separator();
    ImGui::TextColored(kMuted, "ФАЙЛ ПАЛИТРЫ");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##palette_path", state.palettePath,
                     sizeof state.palettePath);
    tooltip("Путь к файлу палитры (.json или .gpl). Формат определяется "
            "расширением; можно ввести вручную или выбрать диалогом.");
    ImGui::TextColored(kMuted, "Формат определяется расширением");
    if (ImGui::Button("Выбрать файл…", ImVec2(134.0f, 28.0f)))
        openPaletteDialog(state, 1);
    tooltip("Открыть системный диалог выбора JSON/GPL-палитры.");
    ImGui::SameLine();
    if (ImGui::Button("Сохранить как…", ImVec2(134.0f, 28.0f)))
        openPaletteDialog(state, 2);
    tooltip("Открыть системный диалог сохранения палитры как JSON/GPL; "
            "при существующем файле спросит перезапись.");
    if (ImGui::Button("Загрузить по пути", ImVec2(-FLT_MIN, 28.0f))) {
        const std::string path = state.palettePath;
        if (state.paletteDirty) {
            state.status = "Палитра изменена. Сохраните её перед загрузкой "
                           "(или нажмите «Сохранить»).";
        } else {
            loadPaletteInto(state, path);
            refreshPaletteFiles(state);
        }
    }
    tooltip("Загрузить палитру из файла по введённому пути. Если палитра "
            "изменена, сначала сохраните её.");
    if (ImGui::Button("Сохранить палитру", ImVec2(-FLT_MIN, 28.0f)))
        savePaletteWithConfirmation(state, state.palettePath);
    tooltip("Сохранить палитру по введённому пути. При перезаписи "
            "существующего файла появится подтверждение.");
    if (!state.paletteFiles.empty()) {
        ImGui::TextColored(kMuted, "В saves/resedit_palettes:");
        if (ImGui::BeginChild("##palette_files", ImVec2(0.0f, 76.0f),
                              ImGuiChildFlags_Borders)) {
            for (const std::string& file : state.paletteFiles)
                if (ImGui::Selectable(file.c_str())) {
                    copyBuffer(state.palettePath, sizeof state.palettePath,
                               "saves/resedit_palettes/" + file);
                    state.status = "Выбран файл: " + file;
                }
            tooltip("Выбрать файл палитры из каталога saves/resedit_palettes "
                    "и подставить его путь.");
        }
        ImGui::EndChild();
    }

    if (ImGui::BeginPopupModal("Перекрасить…", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped(
            "Каждый пиксель с A>0 заменяется на ближайший цвет палитры. "
            "Альфа сохраняется; исходные цвета сливаются без возврата. "
            "Отменить можно одной командой Ctrl+Z.");
        if (state.section == 0) {
            ImGui::RadioButton("Только выбранный тайл",
                               &state.recolorWholeSet, 0);
            tooltip("Перекрасить только текущий выбранный тайл. Остальные "
                    "тайлы набора не меняются.");
            ImGui::RadioButton("Весь набор тайлов",
                               &state.recolorWholeSet, 1);
            tooltip("Перекрасить все тайлы текущего набора w?land по "
                    "выбранной палитре; операция входит в историю.");
        } else {
            ImGui::RadioButton("Только выбранный кадр",
                               &state.recolorWholeSet, 0);
            tooltip("Перекрасить только текущий кадр выбранного спрайта.");
            ImGui::RadioButton("Весь спрайт (все кадры)",
                               &state.recolorWholeSet, 1);
            tooltip("Перекрасить все кадры и направления выбранного спрайта.");
        }
        int changed = 0;
        RgbaImage preview;
        TileRect rect;
        bool havePreview = false;
        if (state.section == 0) {
            const auto* rectPtr = selectedRect(state);
            if (rectPtr && *rectPtr) {
                rect = **rectPtr;
                preview = state.doc.recoloredTilePreview(
                    state.setIndex, state.tileIndex, state.palette, &changed);
                havePreview = true;
            }
        } else if (state.spriteIndex >= 0 &&
                   state.spriteIndex < int(state.sprites.units.size())) {
            const UnitSpriteData& unit =
                state.sprites.units[std::size_t(state.spriteIndex)];
            if (state.spriteFrame >= 0 &&
                state.spriteFrame < unit.meta.frames &&
                unit.meta.frames > 0) {
                rect = unit.frameRect(state.spriteFrame);
                preview = state.sprites.recoloredFramePreview(
                    state.spriteIndex, state.spriteFrame, state.palette,
                    &changed);
                havePreview = rect.w > 0 && rect.h > 0;
            }
        }
        if (havePreview) {
            ImGui::TextColored(kMuted,
                               "Предпросмотр выбранного кадра/тайла: %d px изменится",
                               changed);
            ImGui::SetCursorPosX(
                (ImGui::GetWindowWidth() -
                 std::min(180.0f, float(rect.w) * 8.0f)) * 0.5f);
            const float scale = float(std::max(
                1, std::min(8, 180 / std::max(1, std::max(rect.w, rect.h)))));
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            const ImVec2 canvasSize(rect.w * scale, rect.h * scale);
            ImGui::Dummy(canvasSize);
            drawList->AddRectFilled(origin - ImVec2(1, 1),
                                    origin + canvasSize + ImVec2(1, 1),
                                    IM_COL32(20, 22, 28, 255));
            drawImageRegion(drawList, origin, preview, rect, scale, true);
            state.recolorWholeSet
                ? ImGui::TextColored(kMuted,
                                     "Итог для всего объекта будет показан в статусе.")
                : ImGui::TextColored(kMuted, "После «Применить» — одна команда истории.");
        }
        if (ImGui::Button("Применить", ImVec2(118.0f, 30.0f))) {
            int changedCount = 0;
            if (state.section == 0) {
                changedCount = state.recolorWholeSet
                    ? state.doc.recolorSet(state.setIndex, state.palette)
                    : state.doc.recolorTile(state.setIndex, state.tileIndex,
                                            state.palette);
            } else {
                changedCount = state.recolorWholeSet
                    ? state.sprites.recolorUnit(state.spriteIndex,
                                                state.palette)
                    : state.sprites.recolorFrame(state.spriteIndex,
                                                 state.spriteFrame,
                                                 state.palette);
            }
            state.status = changedCount > 0
                ? "Перекрашено пикселей: " + std::to_string(changedCount)
                : "Перекраска не изменила ни одного пикселя";
            ImGui::CloseCurrentPopup();
        }
        tooltip("Выполнить перекраску выбранной области по палитре. "
                "Каждый пиксель с A>0 заменяется ближайшим цветом; "
                "отменить можно одной командой Ctrl+Z.");
        ImGui::SameLine();
        if (ImGui::Button("Отмена", ImVec2(98.0f, 30.0f)))
            ImGui::CloseCurrentPopup();
        tooltip("Закрыть перекраску без изменения пикселей.");
        ImGui::EndPopup();
    }
}

void drawRightDock(AppState& state, float top, float height) {
    ImGui::SetNextWindowPos(ImVec2(float(kWindowW) - kRightW, top));
    ImGui::SetNextWindowSize(ImVec2(kRightW, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
    if (ImGui::Begin("##right_dock", nullptr, kFixedWindow)) {
        struct Tab { RightTab tab; const char* label; float width; };
        const Tab tabs[] = {
            {RightTab::Properties, "Свойства", 88.0f},
            {RightTab::Palette, "Палитра", 76.0f},
            {RightTab::Check, "Проверка", 88.0f}};
        for (int i = 0; i < 3; ++i) {
            const bool active = state.rightTab == tabs[i].tab;
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button,
                                      ImVec4(0.25f, 0.30f, 0.40f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_Border, kAccent);
            }
            if (ImGui::Button(tabs[i].label, ImVec2(tabs[i].width, 28.0f)))
                state.rightTab = tabs[i].tab;
            tooltip(i == 0
                        ? "Свойства выбранного объекта и элементы его правки."
                        : i == 1
                            ? "Панель пользовательской палитры: файлы, цвета, "
                              "перекраска."
                            : "Результаты проверок тайлов, спрайтов, юнитов, "
                              "типов и анимаций.");
            if (active) ImGui::PopStyleColor(2);
            if (i < 2) ImGui::SameLine();
        }
        ImGui::Separator();
        if (ImGui::BeginChild("##right_content", ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_None,
                              ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
            switch (state.rightTab) {
                case RightTab::Properties: drawProperties(state); break;
                case RightTab::Palette: drawPalettePanel(state); break;
                case RightTab::Check: drawValidation(state); break;
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void drawStatusBar(AppState& state, float y) {
    ImGui::SetNextWindowPos(ImVec2(0.0f, y));
    ImGui::SetNextWindowSize(ImVec2(float(kWindowW), kStatusH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 4.0f));
    if (ImGui::Begin(
            "##status_bar", nullptr,
            kFixedWindow | ImGuiWindowFlags_NoScrollbar |
                ImGuiWindowFlags_NoScrollWithMouse)) {
        const char* toolName = state.tool == Tool::Pencil ? "Карандаш"
            : state.tool == Tool::Eraser ? "Ластик"
            : state.tool == Tool::Fill ? "Заливка" : "Пипетка";
        if (state.section == 0)
            ImGui::Text("Набор: %s   |   Тайл: %d   |   Инструмент: %s   |   "
                        "Кисть: %d px",
                        state.doc.sets[std::size_t(state.setIndex)].key.c_str(),
                        state.tileIndex, toolName, state.brushSize);
        else if (state.section == 1) {
            const int unitId =
                state.spriteIndex >= 0 &&
                        state.spriteIndex < int(state.sprites.units.size())
                    ? state.sprites.units[std::size_t(state.spriteIndex)].id
                    : -1;
            ImGui::Text("Спрайт: %d   |   Кадр: %d   |   Инструмент: %s   |   "
                        "Кисть: %d px",
                        unitId, state.spriteFrame, toolName, state.brushSize);
        } else if (state.section == 2) {
            const int unitId =
                state.ruleIndex >= 0 &&
                        state.ruleIndex < int(state.rules.units.size())
                    ? state.rules.units[std::size_t(state.ruleIndex)].id
                    : -1;
            ImGui::Text("Юнит: %d   |   Раздел: характеристики   |   "
                        "Правка — в форме справа",
                        unitId);
        } else if (state.section == 3) {
            const int spellId =
                state.spellIndex >= 0 &&
                        state.spellIndex < int(state.spellbook.spells.size())
                    ? state.spellbook.spells[std::size_t(state.spellIndex)]
                          .data.id
                    : -1;
            ImGui::Text("Заклинание: %d   |   Раздел: заклинания   |   "
                        "Правка — в форме справа",
                        spellId);
        } else if (state.section == 4) {
            const char* spriteId =
                state.effectSpriteIndex >= 0 &&
                        state.effectSpriteIndex <
                            int(state.effects.sprites.size())
                    ? state.effects.sprites[std::size_t(state.effectSpriteIndex)]
                          .data.id.c_str()
                    : "—";
            const int projectileType =
                state.effectProjectileIndex >= 0 &&
                        state.effectProjectileIndex <
                            int(state.effects.projectiles.size())
                    ? state.effects.projectiles[std::size_t(
                                                        state.effectProjectileIndex)]
                          .data.type
                    : -1;
            ImGui::Text("Эффект: %s   |   Снаряд: %d   |   Пиксели — в "
                        "центре, поля — справа",
                        spriteId, projectileType);
        } else {
            const char* jsonName =
                state.jsonText.fileIndex >= 0 &&
                        state.jsonText.fileIndex <
                            int(state.jsonText.paths.size())
                    ? state.jsonText.paths[std::size_t(
                                                  state.jsonText.fileIndex)]
                          .c_str()
                    : "—";
            ImGui::Text("JSON: %s   |   Редактирование текста — в центре",
                        jsonName);
        }
        ImGui::SameLine();
        const bool anyDirty =
            state.doc.dirty() || state.metadata.dirty() ||
            state.sprites.dirty() || state.rules.dirty() ||
            state.spellbook.dirty() || state.effects.dirty() ||
            state.jsonText.dirty() || state.corpseImages.dirty();
        ImGui::TextColored(anyDirty ? kAccent : kMuted, "   |   %s%s",
                           state.status.c_str(),
                           anyDirty ? "   • не сохранено" : "");
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void drawHelp(AppState& state) {
    if (!state.helpOpen) return;
    ImGui::SetNextWindowSize(ImVec2(560.0f, 360.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(360.0f, 170.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Справка — braresedit", &state.helpOpen)) {
        ImGui::TextWrapped(
            "Редактор тайлов, спрайтов и характеристик юнитов. Изменения копятся в памяти; "
            "запись в assets/ происходит только по «Сохранить».");
        ImGui::Separator();
        ImGui::Text("Ctrl+S — сохранить изменённые файлы");
        ImGui::Text("Ctrl+Z / Ctrl+Y — отменить / повторить");
        ImGui::Text("Ctrl+0..3 — масштаб холста: вписать / 100 / 200 / 400%%");
        ImGui::Text("F8 — проверить тайлы, спрайты, юнитов, типы и анимации");
        ImGui::Text("ЛКМ — активный инструмент; ПКМ — пипетка");
        ImGui::Text("Shift+ЛКМ — прямая");
        ImGui::Text("Задержите курсор над элементом — появится подсказка");
        ImGui::Separator();
        ImGui::TextWrapped(
            "Палитра: вкладка «Палитра» справа. Файлы .json и .gpl читаются и "
            "пишутся по расширению. По умолчанию предлагается "
            "saves/resedit_palettes/palette.json.");
        ImGui::TextWrapped(
            "Перекраска: заменить RGB на ближайшие цвета палитры; альфа "
            "сохраняется. Область — тайл/кадр или весь набор/спрайт.");
        ImGui::TextWrapped(
            "Вкладка «Юниты»: выберите юнита слева, меняйте поля справа и "
            "нажмите «Применить». Неизвестные поля JSON сохраняются.");
        ImGui::Separator();
        ImGui::TextWrapped("Перед записью создаётся резервная копия каждого "
                           "заменяемого файла в saves/resedit_backups/.");
    }
    ImGui::End();
}

void handleShortcuts(AppState& state) {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput) return;
    if (state.section == 0 || state.section == 1) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_0))
            state.zoomPreset = 0;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_1))
            state.zoomPreset = 1;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_2))
            state.zoomPreset = 2;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_3))
            state.zoomPreset = 3;
    }
    if (state.section == 0) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A))
            selectWholeTile(state);
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C))
            copyTileSelection(state);
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_X))
            cutTileSelection(state);
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V))
            pasteTileSelection(state);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            state.hasTileSel = false;
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
        saveDocument(state);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z))
        undoCurrent(state);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) ||
        ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z))
        redoCurrent(state);
    if (ImGui::IsKeyPressed(ImGuiKey_F8, false)) {
        validateAll(state);
        state.rightTab = RightTab::Check;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F1, false)) state.helpOpen = true;
}

bool saveScreenshot(SDL_Renderer* renderer, const std::string& path) {
    SDL_Surface* surface = SDL_RenderReadPixels(renderer, nullptr);
    if (!surface) return false;
    const bool ok = SDL_SavePNG(surface, path.c_str());
    SDL_DestroySurface(surface);
    return ok;
}

}  // namespace

int main(int argc, char** argv) {
    std::string assets = "assets";
    std::string shotPath;
    int initialTile = -1;
    int initialTab = 1;
    int initialSection = 1;
    int initialUnit = -1;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--resedit-test") == 0)
            return runReseditTests();
        if (std::strcmp(argv[i], "--assets") == 0 && i + 1 < argc)
            assets = argv[++i];
        else if (std::strcmp(argv[i], "--shot") == 0 && i + 1 < argc)
            shotPath = argv[++i];
        else if (std::strcmp(argv[i], "--tile") == 0 && i + 1 < argc)
            initialTile = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--ui-tab") == 0 && i + 1 < argc)
            initialTab = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--section") == 0 && i + 1 < argc)
            initialSection = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--unit") == 0 && i + 1 < argc)
            initialUnit = std::atoi(argv[++i]);
    }

    AppState state;
    std::string error;
    if (!state.doc.load(assets, error)) {
        std::fprintf(stderr, "braresedit: %s\n",
                     error.empty() ? "не загрузить assets" : error.c_str());
        return 2;
    }
    if (!state.metadata.load(assets, error)) {
        std::fprintf(stderr, "braresedit: %s\n",
                     error.empty() ? "не загрузить типы и анимации тайлов"
                                   : error.c_str());
        return 2;
    }
    if (!state.sprites.load(assets, error)) {
        std::fprintf(stderr, "braresedit: %s\n",
                     error.empty() ? "не загрузить спрайты юнитов"
                                   : error.c_str());
        return 2;
    }
    if (!state.rules.load(assets, error)) {
        std::fprintf(stderr, "braresedit: %s\n",
                     error.empty() ? "не загрузить правила юнитов"
                                   : error.c_str());
        return 2;
    }
    if (!state.spellbook.load(assets, error)) {
        std::fprintf(stderr, "braresedit: %s\n",
                     error.empty() ? "не загрузить заклинания"
                                   : error.c_str());
        return 2;
    }
    if (!state.effects.load(assets, error)) {
        std::fprintf(stderr, "braresedit: %s\n",
                     error.empty() ? "не загрузить эффекты и снаряды"
                                   : error.c_str());
        return 2;
    }
    if (!state.jsonText.load(assets, error)) {
        std::fprintf(stderr, "braresedit: %s\n",
                     error.empty() ? "не загрузить JSON-ресурсы"
                                   : error.c_str());
        return 2;
    }
    if (!state.corpseImages.load(assets, error)) {
        std::fprintf(stderr, "braresedit: %s\n",
                     error.empty() ? "не загрузить PNG трупов"
                                   : error.c_str());
        return 2;
    }
    state.setIndex = 0;
    chooseFirstTile(state);
    chooseFirstSprite(state);
    chooseFirstRule(state);
    chooseFirstSpell(state);
    chooseFirstEffect(state);
    if (initialTile >= 0 &&
        initialTile < int(state.doc.sets[0].rects.size()) &&
        state.doc.sets[0].rects[std::size_t(initialTile)]) {
        state.tileIndex = initialTile;
        syncRectDraft(state);
    }
    if (initialSection == 2) state.section = 1;
    else if (initialSection == 3) state.section = 2;
    else if (initialSection == 4) state.section = 3;
    else if (initialSection == 5) state.section = 4;
    else if (initialSection == 6) state.section = 5;
    if (initialUnit >= 0) {
        const int found = state.sprites.indexById(initialUnit);
        if (found >= 0) {
            state.spriteIndex = found;
            state.spriteMetaDraftUnit = -1;
            syncSpriteMetaDraft(state);
        }
        for (std::size_t i = 0; i < state.rules.units.size(); ++i)
            if (state.rules.units[i].id == initialUnit) {
                state.ruleIndex = int(i);
                state.ruleDraftIndex = -1;
                syncRuleDraft(state);
                break;
            }
    }
    if (initialTab >= 1 && initialTab <= 3)
        state.rightTab = static_cast<RightTab>(initialTab - 1);
    state.palette = defaultPalette();
    copyBuffer(state.paletteName, sizeof state.paletteName, state.palette.name);
    copyBuffer(state.palettePath, sizeof state.palettePath,
               "saves/resedit_palettes/palette.json");
    copyBuffer(state.tilePngPath, sizeof state.tilePngPath,
               "build/tile.png");
    copyBuffer(state.spritePngPath, sizeof state.spritePngPath,
               "build/unit_sprite.png");
    if (br::fileExistsUtf8(state.palettePath))
        loadPaletteInto(state, state.palettePath);
    refreshPaletteFiles(state);

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 2;
    }
    state.window = SDL_CreateWindow(
        "Чёрный Ворон — braresedit", kWindowW, kWindowH,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!state.window) {
        SDL_Quit();
        return 2;
    }
    state.renderer = SDL_CreateRenderer(state.window, nullptr);
    if (!state.renderer) {
        SDL_DestroyWindow(state.window);
        SDL_Quit();
        return 2;
    }
    SDL_SetRenderLogicalPresentation(state.renderer, kWindowW, kWindowH,
                                     SDL_LOGICAL_PRESENTATION_LETTERBOX);
    if (!createTextures(state) || !createSpriteTextures(state) ||
        !initImGui(state.window, state.renderer)) {
        std::fprintf(stderr, "braresedit: не создать текстуры или ImGui\n");
        destroyTextures(state);
        destroySpriteTextures(state);
        SDL_DestroyRenderer(state.renderer);
        SDL_DestroyWindow(state.window);
        SDL_Quit();
        return 2;
    }

    bool shotDone = false;
    while (state.running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            SDL_ConvertEventToRenderCoordinates(state.renderer, &event);
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT) {
                tryExit(state);
            }
        }
        processPaletteDialog(state);

        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::GetIO().DisplaySize = ImVec2(float(kWindowW), float(kWindowH));
        ImGui::NewFrame();

        handleShortcuts(state);
        drawMenuBar(state);
        const float menuH = ImGui::GetFrameHeight();
        const float top = menuH + kToolbarH;
        const float bodyH = float(kWindowH) - top - kStatusH;
        drawToolbar(state, menuH);
        drawLeftRail(state, top, bodyH);
        drawCenter(state, top, bodyH);
        drawRightDock(state, top, bodyH);
        drawStatusBar(state, float(kWindowH) - kStatusH);
        drawHelp(state);

        ImGui::Render();
        SDL_SetRenderDrawColor(state.renderer, 15, 17, 23, 255);
        SDL_RenderClear(state.renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(),
                                              state.renderer);
        SDL_RenderPresent(state.renderer);

        if (!shotPath.empty() && !shotDone) {
            saveScreenshot(state.renderer, shotPath);
            shotDone = true;
            state.running = false;
        }
    }

    destroyTextures(state);
    destroySpriteTextures(state);
    shutdownImGui();
    SDL_DestroyRenderer(state.renderer);
    SDL_DestroyWindow(state.window);
    SDL_Quit();
    return 0;
}
