// ui/hud_overlays — модальные экраны, брифинг и справка.
#include "ui/hud.h"
#include "ui/hud_internal.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "render/scene.h"
#include "ui/ui_config.h"

// Иллюстрация брифинга кэшируется между кадрами.
SDL_Texture* gBriefingScreenTex = nullptr;
std::string gBriefingScreenPath;
// Поколение рендерера, при котором создана текстура (render/scene.h):
// одного пути к файлу как ключа кэша недостаточно.
unsigned gBriefingScreenGen = 0;

namespace br {
namespace ui {

void destroyBriefingTexture() {
    if (gBriefingScreenTex) SDL_DestroyTexture(gBriefingScreenTex);
    gBriefingScreenTex = nullptr;
    gBriefingScreenPath.clear();
    gBriefingScreenGen = 0;
}

}  // namespace ui
}  // namespace br

void drawMissionBanner(SDL_Renderer* ren, br::FontAtlas& font,
                       br::MissionOutcome outcome, int viewW, int viewH) {
    if (outcome == br::MissionOutcome::None) return;
    const char* text = outcome == br::MissionOutcome::Win
                           ? "МИССИЯ ВЫПОЛНЕНА"
                           : "МИССИЯ ПРОВАЛЕНА";
    const int w = font.textWidth(text, 3);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 180);
    const SDL_FRect band{float(viewW / 2 - w / 2 - 16), float(viewH / 2 - 28),
                         float(w + 32), 56.0f};
    SDL_RenderFillRect(ren, &band);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    font.draw(ren, float(viewW / 2 - w / 2), float(viewH / 2 - 12), 3, text,
              outcome == br::MissionOutcome::Win ? SDL_Color{120, 255, 120, 255}
                                                : SDL_Color{255, 120, 120, 255});
}

void drawSelectionBox(SDL_Renderer* ren, const UiContext& ctx) {
    if (!ctx.boxActive || !ctx.boxDragging) return;
    const SDL_FRect box{SDL_min(ctx.boxX0, ctx.boxX1),
                        SDL_min(ctx.boxY0, ctx.boxY1),
                        SDL_max(ctx.boxX0, ctx.boxX1) - SDL_min(ctx.boxX0, ctx.boxX1),
                        SDL_max(ctx.boxY0, ctx.boxY1) - SDL_min(ctx.boxY0, ctx.boxY1)};
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 255, 255, 255, 40);
    SDL_RenderFillRect(ren, &box);
    SDL_SetRenderDrawColor(ren, 255, 230, 60, 255);
    SDL_RenderRect(ren, &box);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

std::string briefingScreenFor(const std::string& campaign, int number) {
    if (number <= 0) return {};
    const std::vector<std::string>& list =
        (campaign == "kung") ? gUi.screens.briefingKung
                             : gUi.screens.briefingHuman;
    if (list.empty()) return {};
    const int idx = std::clamp(number - 1, 0, int(list.size()) - 1);
    return gUi.screens.resolve(list[std::size_t(idx)]);
}

void drawBriefing(SDL_Renderer* ren, br::FontAtlas& font,
                  const std::vector<std::string>& lines,
                  const std::string& title,
                  const std::string& levelLabel, int difficult,
                  int elapsedSeconds, const std::string& screenPath,
                  float scrollY, float* outMaxScroll,
                  int viewW, int viewH) {
    auto fmtTime = [](int sec) {
        if (sec < 0) sec = 0;
        const int m = sec / 60;
        const int s = sec % 60;
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%03d:%02d", m, s);
        return std::string(buf);
    };

    const unsigned gen = br::rendererGeneration();
    if (gBriefingScreenPath != screenPath || gBriefingScreenGen != gen) {
        // Текстуру прошлого поколения не освобождаем: её уже удалил SDL
        // вместе со старым рендерером.
        if (gBriefingScreenTex && gBriefingScreenGen == gen) {
            SDL_DestroyTexture(gBriefingScreenTex);
        }
        gBriefingScreenTex = nullptr;
        gBriefingScreenPath = screenPath;
        gBriefingScreenGen = gen;
        if (!screenPath.empty()) {
            if (SDL_Surface* surf = SDL_LoadPNG(screenPath.c_str())) {
                gBriefingScreenTex = SDL_CreateTextureFromSurface(ren, surf);
                SDL_DestroySurface(surf);
                if (gBriefingScreenTex)
                    SDL_SetTextureScaleMode(gBriefingScreenTex,
                                            SDL_SCALEMODE_NEAREST);
            }
        }
    }

    const float gameW = panelFrame(viewW, viewH).x;
    const float maxPw = std::max(280.0f, gameW - 16.0f);
    const float maxPh = std::max(240.0f, float(viewH) - 16.0f);

    const std::string lvlVal = levelLabel.empty() ? title : levelLabel;
    const std::vector<std::string> metaLines = {
        "Уровень   : " + lvlVal,
        std::string("Сложность : ") + (difficult ? "HARD" : "NORM"),
        "Время     : " + fmtTime(elapsedSeconds),
    };

    auto calcLayout = [&](int sc, float artScale, float& outLineStep,
                          float& outArtW, float& outArtH, float& outPadX,
                          float& outPadY, float& outPw, float& outPh) {
        outLineStep =
            float(br::FontAtlas::textHeight(sc)) + (sc > 1 ? 8.0f : 4.0f);
        outArtW = gBriefingScreenTex ? (256.0f * artScale) : 0.0f;
        outArtH = gBriefingScreenTex ? (192.0f * artScale) : 0.0f;
        outPadX = (sc > 1) ? 28.0f : 16.0f;
        outPadY = (sc > 1) ? 20.0f : 12.0f;

        int maxW = font.textWidth("Задание:", sc);
        for (const std::string& m : metaLines)
            maxW = std::max(maxW, font.textWidth(m, sc));
        for (const std::string& l : lines)
            maxW = std::max(maxW, font.textWidth(l, sc));

        const float desiredPw =
            std::max({(sc > 1 ? 460.0f : 320.0f),
                      float(maxW) + outPadX * 2.0f,
                      outArtW + outPadX * 2.0f});
        outPw = std::min(maxPw, desiredPw);
        outPh = outPadY * 2.0f +
                (gBriefingScreenTex
                     ? (outArtH + (sc > 1 ? 12.0f : 8.0f))
                     : 0.0f) +
                float(metaLines.size()) * outLineStep +
                (sc > 1 ? 14.0f : 8.0f) + outLineStep +
                float(lines.size()) * outLineStep + 22.0f;
    };

    int textScale = 2;
    float lineStep = 0.0f, artW = 0.0f, artH = 0.0f;
    float padX = 0.0f, padY = 0.0f, pw = 0.0f, ph = 0.0f;
    calcLayout(2, 1.0f, lineStep, artW, artH, padX, padY, pw, ph);
    if (ph > maxPh || pw >= maxPw) {
        textScale = 1;
        calcLayout(1, 0.75f, lineStep, artW, artH, padX, padY, pw, ph);
        if (ph > maxPh) {
            calcLayout(1, 0.5f, lineStep, artW, artH, padX, padY, pw, ph);
        }
    }
    ph = std::min(maxPh, ph);
    const float px = std::max(8.0f, (viewW - pw) * 0.5f);
    const float py = (float(viewH) - ph) * 0.5f;

    // Лёгкое затемнение игровой области (правая панель остаётся видимой).
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 165);
    const SDL_FRect full{0.0f, 0.0f, gameW, float(viewH)};
    SDL_RenderFillRect(ren, &full);

    const SDL_FRect panel{px, py, pw, ph};
    SDL_SetRenderDrawColor(ren, 12, 14, 20, 242);
    SDL_RenderFillRect(ren, &panel);

    SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
    SDL_RenderRect(ren, &panel);
    const SDL_FRect inner{px + 3.0f, py + 3.0f, pw - 6.0f, ph - 6.0f};
    SDL_RenderRect(ren, &inner);

    float y = py + padY;
    const float maxInnerW = pw - padX * 2.0f - 10.0f;
    if (gBriefingScreenTex) {
        const SDL_FRect artDst{px + (pw - artW) * 0.5f, y, artW, artH};
        SDL_RenderTexture(ren, gBriefingScreenTex, nullptr, &artDst);
        SDL_SetRenderDrawColor(ren, 225, 185, 60, 255);
        SDL_RenderRect(ren, &artDst);
        y += artH + (textScale > 1 ? 12.0f : 8.0f);
    }
    for (const std::string& m : metaLines) {
        const std::string fitM =
            font.fitText(m, maxInnerW, textScale, 4);
        font.draw(ren, px + padX, y, textScale, fitM,
                  SDL_Color{235, 235, 235, 255});
        y += lineStep;
    }

    y += (textScale > 1 ? 10.0f : 6.0f);
    const std::string hdr = "Задание:";
    const int hdrW = font.textWidth(hdr, textScale);
    font.draw(ren, px + (pw - float(hdrW)) * 0.5f, y, textScale, hdr,
              SDL_Color{255, 230, 60, 255});
    y += lineStep + 4.0f;

    // Прокручиваемая область строк задания.
    const float textTop = y;
    const float textBottom = py + ph - 22.0f;
    const float textViewH = std::max(lineStep, textBottom - textTop);
    const float totalTextH = float(lines.size()) * lineStep;
    const float maxScroll = std::max(0.0f, totalTextH - textViewH);
    if (outMaxScroll) *outMaxScroll = maxScroll;
    const float clampedScroll = SDL_clamp(scrollY, 0.0f, maxScroll);

    const SDL_Rect textClip{int(px + 6.0f), int(textTop),
                            int(pw - 12.0f), int(textViewH)};
    SDL_SetRenderClipRect(ren, &textClip);

    float lineY = textTop - clampedScroll;
    for (const std::string& l : lines) {
        if (lineY + lineStep >= textTop && lineY <= textBottom) {
            const std::string fitL =
                font.fitText(l, maxInnerW, textScale, 4);
            const int lw = font.textWidth(fitL, textScale);
            font.draw(ren, px + (pw - float(lw)) * 0.5f, lineY,
                      textScale, fitL, SDL_Color{255, 255, 255, 255});
        }
        lineY += lineStep;
    }
    SDL_SetRenderClipRect(ren, nullptr);

    if (maxScroll > 0.0f) {
        const float barX = px + pw - 11.0f;
        const float barW = 4.0f;
        const SDL_FRect track{barX, textTop, barW, textViewH};
        SDL_SetRenderDrawColor(ren, 35, 38, 48, 255);
        SDL_RenderFillRect(ren, &track);

        const float thumbH =
            std::max(16.0f, textViewH * (textViewH / totalTextH));
        const float thumbY =
            textTop + (textViewH - thumbH) *
                          (clampedScroll / maxScroll);
        const SDL_FRect thumb{barX, thumbY, barW, thumbH};
        SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
        SDL_RenderFillRect(ren, &thumb);
    }

    const std::string footer =
        (maxScroll > 0.0f)
            ? "колесо/стрелки: прокрутка, Space/Esc/ЛКМ — продолжить"
            : "нажмите любую клавишу";
    const std::string fitFooter =
        font.fitText(footer, pw - 12.0f, 1, 4);
    const int fw = font.textWidth(fitFooter, 1);
    font.draw(ren, px + (pw - float(fw)) * 0.5f, py + ph - 18.0f, 1,
              fitFooter, SDL_Color{150, 150, 150, 255});
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

namespace {

std::string primaryKeyName(const br::KeyBinding& b, const char* fallback) {
    if (b.keys.empty()) return fallback;
    const SDL_Scancode sc = static_cast<SDL_Scancode>(b.keys.front());
    if (sc == SDL_SCANCODE_GRAVE) return "~";
    const char* name = SDL_GetScancodeName(sc);
    return (name && *name) ? std::string(name) : std::string(fallback);
}

std::string modName(SDL_Keymod mod) {
    if (mod & SDL_KMOD_CTRL) return "Ctrl";
    if (mod & SDL_KMOD_SHIFT) return "Shift";
    if (mod & SDL_KMOD_ALT) return "Alt";
    return "";
}

// Рисует пиксельную иконку мыши с подсветкой кнопки (0 — ЛКМ, 1 — ПКМ, 2 — СКМ, 3 — колесо).
void drawMouseIcon(SDL_Renderer* ren, float x, float y, int part) {
    // Корпус мыши 11x15 px
    const SDL_FRect body{x, y, 11.0f, 15.0f};
    SDL_SetRenderDrawColor(ren, 55, 60, 82, 255);
    SDL_RenderFillRect(ren, &body);

    // Левая кнопка
    const SDL_FRect lmb{x + 1.0f, y + 1.0f, 4.0f, 5.0f};
    if (part == 0) SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
    else SDL_SetRenderDrawColor(ren, 85, 92, 120, 255);
    SDL_RenderFillRect(ren, &lmb);

    // Правая кнопка
    const SDL_FRect rmb{x + 6.0f, y + 1.0f, 4.0f, 5.0f};
    if (part == 1) SDL_SetRenderDrawColor(ren, 255, 130, 70, 255);
    else SDL_SetRenderDrawColor(ren, 85, 92, 120, 255);
    SDL_RenderFillRect(ren, &rmb);

    // Колёсико посередине
    const SDL_FRect wheel{x + 4.5f, y + 2.0f, 2.0f, 4.0f};
    if (part == 2 || part == 3) SDL_SetRenderDrawColor(ren, 110, 225, 255, 255);
    else SDL_SetRenderDrawColor(ren, 30, 34, 48, 255);
    SDL_RenderFillRect(ren, &wheel);

    // Разделитель и внешний контур
    SDL_SetRenderDrawColor(ren, 220, 185, 50, 255);
    SDL_RenderRect(ren, &body);
    SDL_RenderLine(ren, x + 1.0f, y + 6.5f, x + 9.0f, y + 6.5f);
}

// Рисует пиксельную крестовину из 4 клавиш со стрелками (15x15 px).
void drawArrowsIcon(SDL_Renderer* ren, float x, float y) {
    auto drawMiniCap = [&](float kx, float ky, int dir) {
        const SDL_FRect cap{kx, ky, 5.0f, 5.0f};
        SDL_SetRenderDrawColor(ren, 75, 82, 110, 255);
        SDL_RenderFillRect(ren, &cap);
        SDL_SetRenderDrawColor(ren, 220, 185, 50, 255);
        SDL_RenderRect(ren, &cap);
        // Стрелка-точка/штрих в центре мини-клавиши
        SDL_SetRenderDrawColor(ren, 255, 240, 145, 255);
        if (dir == 0) {
            // Вверх
            SDL_RenderPoint(ren, kx + 2.0f, ky + 1.0f);
            SDL_RenderLine(ren, kx + 1.0f, ky + 2.0f, kx + 3.0f, ky + 2.0f);
        } else if (dir == 1) {
            // Вниз
            SDL_RenderLine(ren, kx + 1.0f, ky + 2.0f, kx + 3.0f, ky + 2.0f);
            SDL_RenderPoint(ren, kx + 2.0f, ky + 3.0f);
        } else if (dir == 2) {
            // Влево
            SDL_RenderPoint(ren, kx + 1.0f, ky + 2.0f);
            SDL_RenderLine(ren, kx + 2.0f, ky + 1.0f, kx + 2.0f, ky + 3.0f);
        } else {
            // Вправо
            SDL_RenderLine(ren, kx + 2.0f, ky + 1.0f, kx + 2.0f, ky + 3.0f);
            SDL_RenderPoint(ren, kx + 3.0f, ky + 2.0f);
        }
    };
    drawMiniCap(x + 5.0f, y + 2.0f, 0);   // верх
    drawMiniCap(x + 5.0f, y + 8.0f, 1);   // низ
    drawMiniCap(x + 0.0f, y + 8.0f, 2);   // лево
    drawMiniCap(x + 10.0f, y + 8.0f, 3);  // право
}

// Возвращает ширину одного бейджа клавиши или кнопки мыши.
float keyBadgeWidth(br::FontAtlas& font, const std::string& k) {
    if (k.empty()) return 0.0f;
    const bool isMouse = (k == "ЛКМ" || k == "ПКМ" || k == "СКМ" || k == "Колесо");
    const bool isArrows = (k == "Стрелки");
    const float iconW = isMouse ? 14.0f : (isArrows ? 18.0f : 0.0f);
    const float padX = 6.0f;
    return float(font.textWidth(k, 1)) + padX * 2.0f + iconW;
}

// Рисует набор объёмных кейкапов и иконок мыши и возвращает общую ширину.
float drawKeyBadges(SDL_Renderer* ren, br::FontAtlas& font, float x, float y,
                    const std::vector<std::string>& keys) {
    const float padX = 6.0f;
    const float badgeH = 16.0f;
    const float gap = 5.0f;
    float curX = x;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const std::string& k = keys[i];
        if (k.empty()) continue;

        int mousePart = -1;
        if (k == "ЛКМ") mousePart = 0;
        else if (k == "ПКМ") mousePart = 1;
        else if (k == "СКМ") mousePart = 2;
        else if (k == "Колесо") mousePart = 3;

        const float bw = keyBadgeWidth(font, k);
        const float topY = y - 4.0f;

        // 1. Нижняя объёмная грань клавиши (3D-цоколь кейкапа)
        const SDL_FRect base{curX, topY + 2.0f, bw, badgeH};
        SDL_SetRenderDrawColor(ren, 22, 24, 34, 255);
        SDL_RenderFillRect(ren, &base);
        SDL_SetRenderDrawColor(ren, 150, 120, 35, 255);
        SDL_RenderRect(ren, &base);

        // 2. Верхняя крышка клавиши
        const SDL_FRect cap{curX, topY, bw, badgeH - 1.0f};
        SDL_SetRenderDrawColor(ren, 48, 53, 74, 255);
        SDL_RenderFillRect(ren, &cap);

        // 3. Светлый блик по верхнему и левому краю крышки
        SDL_SetRenderDrawColor(ren, 92, 102, 138, 255);
        SDL_RenderLine(ren, cap.x + 1.0f, cap.y + 1.0f,
                       cap.x + cap.w - 2.0f, cap.y + 1.0f);
        SDL_RenderLine(ren, cap.x + 1.0f, cap.y + 1.0f,
                       cap.x + 1.0f, cap.y + cap.h - 2.0f);

        // 4. Золотистая рамка крышки
        SDL_SetRenderDrawColor(ren, 235, 195, 65, 255);
        SDL_RenderRect(ren, &cap);

        // 5. Иконка мыши (если это кнопка мыши) + подпись клавиши
        float textX = curX + padX;
        if (mousePart >= 0) {
            drawMouseIcon(ren, curX + padX - 1.0f, topY, mousePart);
            textX += 14.0f;
        } else if (k == "Стрелки") {
            drawArrowsIcon(ren, curX + padX - 1.0f, topY);
            textX += 18.0f;
        }
        font.draw(ren, textX, y, 1, k, SDL_Color{255, 240, 145, 255});
        curX += bw + gap;
    }
    return curX - x;
}

}  // namespace

void drawHelpOverlay(SDL_Renderer* ren, br::FontAtlas& font,
                     const br::KeyConfig& keys, int viewW, int viewH) {
    auto mouseButtonLabel = [](Uint8 btn, const char* fallback) {
        if (btn == SDL_BUTTON_LEFT) return std::string("ЛКМ");
        if (btn == SDL_BUTTON_RIGHT) return std::string("ПКМ");
        if (btn == SDL_BUTTON_MIDDLE) return std::string("СКМ");
        return std::string(fallback);
    };
    const std::string btnSelect = mouseButtonLabel(keys.mouseSelect, "ЛКМ");
    const std::string btnOrder = mouseButtonLabel(keys.mouseOrder, "ПКМ");
    const std::string btnPan =
        mouseButtonLabel(Uint8(gUi.camera.panButton), "СКМ");

    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 185);
    const SDL_FRect full{0.0f, 0.0f, float(viewW), float(viewH)};
    SDL_RenderFillRect(ren, &full);

    struct Row {
        std::vector<std::string> badges;
        std::string desc;
    };

    const std::string mod = modName(keys.groupModifier);
    std::vector<std::string> groupAssignBadges;
    if (!mod.empty()) groupAssignBadges.push_back(mod);
    groupAssignBadges.push_back("1..9, 0");

    const std::vector<Row> left = {
        {{btnSelect, "Рамка"}, "Выделить юнита / отряд"},
        {{"Shift", btnSelect}, "Добавить / убрать из отряда"},
        {{btnOrder}, "Приказ / точка сбора (по зданию — сброс)"},
        {{"Ctrl", btnOrder}, "Цепочка точек (отряду / зданию)"},
        {{"Shift", btnSelect}, "Заказать сразу 5 юнитов"},
        {{btnOrder}, "Отменить последний заказ найма"},
        {{btnPan}, "Панорамирование камеры"},
        {{"Колесо", primaryKeyName(keys.zoomIn, "+"),
          primaryKeyName(keys.zoomOut, "-")}, "Масштаб (зум)"},
        {{primaryKeyName(keys.camUp, "W"), primaryKeyName(keys.camLeft, "A"),
          primaryKeyName(keys.camDown, "S"), primaryKeyName(keys.camRight, "D"),
          "Стрелки"}, "Прокрутка карты"},
    };
    const std::string cmdRange =
        primaryKeyName(keys.commandSlots[0], "R") + ".." +
        primaryKeyName(keys.commandSlots[5], "O");
    auto shortKeyLabel = [](const std::string& name) {
        if (name == "PageUp") return std::string("PgUp");
        if (name == "PageDown") return std::string("PgDn");
        return name;
    };
    const std::string spdDownLabel =
        shortKeyLabel(primaryKeyName(keys.speedDown, "PageDown"));
    const std::string spdUpLabel =
        shortKeyLabel(primaryKeyName(keys.speedUp, "PageUp"));
    const std::vector<Row> right = {
        {groupAssignBadges, "Записать отряд в группу"},
        {{"1..9", "0"}, "Выбрать группу"},
        {{primaryKeyName(keys.stop, "X")}, "Остановить выделенных"},
        {{primaryKeyName(keys.harvestWood, "H"),
          primaryKeyName(keys.harvestMine, "G")}, "Отправить в лес / на шахту"},
        {{primaryKeyName(keys.build, "B")}, "Построить избу / амбар"},
        {{cmdRange}, "Кнопки панели команд (1..6)"},
        {{primaryKeyName(keys.researchScreen, "Tab")}, "Экран исследований"},
        {{spdDownLabel, spdUpLabel}, "Скорость игры (25..200%)"},
        {{primaryKeyName(keys.nextTrack, "M"),
          primaryKeyName(keys.musicStop, "N")}, "Следующий трек / стоп"},
        {{primaryKeyName(keys.saveGame, "F5"),
          primaryKeyName(keys.loadGame, "F6")}, "Сохранение / загрузка"},
        {{primaryKeyName(keys.quit, "Esc"),
          primaryKeyName(keys.briefing, "F2"),
          primaryKeyName(keys.debugMenu, "`"),
          primaryKeyName(keys.help, "F1")},
         "Пауза / задание / отладка / справка"},
    };

    auto calcColWidth = [&](const std::vector<Row>& rows, float& outBadgeColW) {
        outBadgeColW = 0.0f;
        float maxTotal = 0.0f;
        for (const Row& r : rows) {
            float bw = 0.0f;
            for (const std::string& b : r.badges)
                if (!b.empty()) bw += keyBadgeWidth(font, b) + 5.0f;
            if (bw > outBadgeColW) outBadgeColW = bw;
        }
        outBadgeColW += 6.0f;
        for (const Row& r : rows) {
            const float w = outBadgeColW + float(font.textWidth(r.desc, 1));
            if (w > maxTotal) maxTotal = w;
        }
        return maxTotal;
    };

    float leftBadgeW = 0.0f;
    float rightBadgeW = 0.0f;
    const float leftW = calcColWidth(left, leftBadgeW);
    const float rightW = calcColWidth(right, rightBadgeW);
    const float colGap = (viewW < 900) ? 14.0f : 28.0f;
    const float padSide = (viewW < 900) ? 12.0f : 22.0f;
    const float maxPw = float(viewW) - 8.0f;
    const float desiredPw =
        std::max(float(viewW) * 0.82f,
                 leftW + rightW + colGap + padSide * 2.0f);
    const float pw = std::min(maxPw, desiredPw);
    const float ph = std::min(410.0f, float(viewH) - 12.0f);
    const float px = (float(viewW) - pw) * 0.5f;
    const float py = (float(viewH) - ph) * 0.5f;
    const SDL_FRect panel{px, py, pw, ph};

    SDL_SetRenderDrawColor(ren, 24, 26, 36, 245);
    SDL_RenderFillRect(ren, &panel);
    SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
    SDL_RenderRect(ren, &panel);

    const SDL_Rect clip{int(px + 2.0f), int(py + 2.0f),
                        int(pw - 4.0f), int(ph - 4.0f)};
    SDL_SetRenderClipRect(ren, &clip);

    const std::string title = "УПРАВЛЕНИЕ И ГОРЯЧИЕ КЛАВИШИ";
    const int titleScale =
        (float(font.textWidth(title, 2)) > pw - 20.0f) ? 1 : 2;
    const int tw = font.textWidth(title, titleScale);
    font.draw(ren, px + (pw - float(tw)) * 0.5f, py + 16.0f,
              titleScale, title, SDL_Color{255, 230, 60, 255});

    const float innerW = pw - padSide * 2.0f - colGap;
    const float col1W = std::min(leftW, innerW * 0.52f);
    const float col2W = innerW - col1W;
    const float col1X = px + padSide;
    const float col2X = col1X + col1W + colGap;
    float y = py + 52.0f;

    font.draw(ren, col1X, y, 1, "Мышь и камера", SDL_Color{120, 200, 255, 255});
    font.draw(ren, col2X, y, 1, "Клавиатура", SDL_Color{120, 200, 255, 255});
    y += 20.0f;

    for (const Row& r : left) {
        float badgeW = 0.0f;
        for (const std::string& b : r.badges)
            if (!b.empty()) badgeW += keyBadgeWidth(font, b) + 5.0f;
        drawKeyBadges(ren, font, col1X, y, r.badges);
        const std::string desc = font.fitText(
            r.desc, std::max(40.0f, col1W - badgeW - 4.0f), 1, 4);
        font.draw(ren, col1X + badgeW, y, 1, desc,
                  SDL_Color{230, 230, 230, 255});
        y += 24.0f;
    }

    y = py + 72.0f;
    for (const Row& r : right) {
        float badgeW = 0.0f;
        for (const std::string& b : r.badges)
            if (!b.empty()) badgeW += keyBadgeWidth(font, b) + 5.0f;
        drawKeyBadges(ren, font, col2X, y, r.badges);
        const std::string desc = font.fitText(
            r.desc, std::max(40.0f, col2W - badgeW - 4.0f), 1, 4);
        font.draw(ren, col2X + badgeW, y, 1, desc,
                  SDL_Color{230, 230, 230, 255});
        y += 24.0f;
    }

    const std::string footer = primaryKeyName(keys.help, "F1") + ", " +
                               primaryKeyName(keys.quit, "Esc") +
                               " или клик — закрыть справку";
    const int fw = font.textWidth(footer, 1);
    font.draw(ren, px + (pw - float(fw)) * 0.5f, py + ph - 20.0f, 1, footer,
              SDL_Color{160, 160, 160, 255});
    SDL_SetRenderClipRect(ren, nullptr);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}
