// game/cli_tests — автономные проверки: реализация.
//
// Подробное описание — в game/cli_tests.h.
//
// Зависимости: core, game/keys, game/selection.
#include "game/cli_tests.h"
#include "game/test_temp.h"

#include <array>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/group.h"
#include "core/fog.h"
#include "core/resources.h"
#include "core/sim.h"
#include "core/assets.h"
#include "data/game_content.h"
#include "game/menu_demo.h"
#include "render/sound.h"
#include "render/audio.h"
#include "ui/menu.h"
#include "ui/settings.h"
#include "ui/research.h"
#include "ui/missions.h"
#include "ui/debug_menu.h"
#include "ui/hud.h"
#include "ui/intro.h"
#include "render/world_view.h"
#include "core/tech.h"
#include "core/map.h"
#include "game/keys.h"
#include "game/selection.h"
#include "game/cli_tests_internal.h"

// Звук: загрузить WAV из sounds.json и проиграть первый эффект.
//
// Устройства вывода может не быть — тогда проверка пропускается.
int run_sound(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    br::SoundPlayer p;
    if (!p.init(4)) {
        std::printf("звук: нет устройства — пропуск\n");
        return 0;
    }
    const bool ok = p.load(content.sounds);
    if (ok) p.play(0);
    p.shutdown();
    std::printf("звук: %s\n", ok ? "ок" : "не загружено");
    return ok ? 0 : 1;
}

// Меню: клавиатура и мышь доходят до выбора пункта.
//
// События подкладываются в очередь SDL, поэтому проверка не требует окна.
int run_menu(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        std::printf("меню: нет видео — пропуск\n");
        return 0;
    }
    SDL_Window* w = SDL_CreateWindow("menu-test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* ren = w ? SDL_CreateRenderer(w, nullptr) : nullptr;
    if (!ren) {
        std::printf("меню: нет рендерера — пропуск\n");
        if (w) SDL_DestroyWindow(w);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return 0;
    }
    int ok = 0;
    int total = 0;
    {
        br::FontAtlas font;
        if (!font.load(ren, "assets/data/wfont.png")) {
            std::printf("меню: шрифт не загружен — пропуск\n");
        } else {
            // 1. Enter выбирает первый пункт.
            SDL_Event ev{};
            ev.type = SDL_EVENT_KEY_DOWN;
            ev.key.scancode = SDL_SCANCODE_RETURN;
            SDL_PushEvent(&ev);
            ++total;
            if (br::runMenu(ren, font, "Т", "", {{"А"}}, true) == 0) ++ok;

            // 3. Пункт «Миссии» в меню (второй).
            {
                const std::vector<br::MenuItem> items = {
                    {"Новая игра"}, {"Миссии"}, {"Настройки"}, {"Выход"}};
                const std::vector<SDL_FRect> rs = br::menuRects(4);
                SDL_Event mev2{};
                mev2.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                mev2.button.button = SDL_BUTTON_LEFT;
                mev2.button.x = rs[1].x + 2.0f;
                mev2.button.y = rs[1].y + 2.0f;
                SDL_PushEvent(&mev2);
                ++total;
                if (br::runMenu(ren, font, "Т", "", items, true) == 1) ++ok;
            }

            // 4. Экран миссий: клик по первой строке.
            {
                const std::vector<br::MissionEntry> list = br::listMissions();
                if (!list.empty()) {
                    const std::vector<SDL_FRect> rs =
                        br::missionRowRects(list.size());
                    SDL_Event mev3{};
                    mev3.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                    mev3.button.button = SDL_BUTTON_LEFT;
                    mev3.button.x = rs[0].x + 2.0f;
                    mev3.button.y = rs[0].y + 2.0f;
                    SDL_PushEvent(&mev3);
                    ++total;
                    if (br::runMissionSelect(ren, font, list, -1) == 0) ++ok;
                }
            }

            // 2. Клик мышью по первому пункту.
            const std::vector<SDL_FRect> rects = br::menuRects(1);
            SDL_Event mev{};
            mev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            mev.button.button = SDL_BUTTON_LEFT;
            mev.button.x = rects[0].x + 2.0f;
            mev.button.y = rects[0].y + 2.0f;
            SDL_PushEvent(&mev);
            ++total;
            if (br::runMenu(ren, font, "Т", "", {{"А"}}, true) == 0) ++ok;

            // 5. Меню паузы: сохранение, блокировка загрузки и навигация.
            {
                const std::vector<SDL_FRect> pauseRects = br::menuRects(10);
                br::PauseMenu pm;
                pm.open(false);

                SDL_Event saveClick{};
                saveClick.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                saveClick.button.button = SDL_BUTTON_LEFT;
                saveClick.button.x = pauseRects[2].x + 4.0f;
                saveClick.button.y = pauseRects[2].y + 4.0f;
                ++total;
                if (pm.handleEvent(saveClick) == br::PauseResult::SaveGame)
                    ++ok;

                SDL_Event behaviorClick{};
                behaviorClick.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                behaviorClick.button.button = SDL_BUTTON_LEFT;
                behaviorClick.button.x = pauseRects[7].x + 4.0f;
                behaviorClick.button.y = pauseRects[7].y + 4.0f;
                ++total;
                if (pm.handleEvent(behaviorClick) ==
                    br::PauseResult::PeasantSettings)
                    ++ok;

                // Возвращаем выбор на «Сохранить» для проверки навигации.
                pm.open(false);
                pm.handleEvent(saveClick);

                SDL_Event disabledLoadClick{};
                disabledLoadClick.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                disabledLoadClick.button.button = SDL_BUTTON_LEFT;
                disabledLoadClick.button.x = pauseRects[3].x + 4.0f;
                disabledLoadClick.button.y = pauseRects[3].y + 4.0f;
                ++total;
                if (pm.handleEvent(disabledLoadClick) ==
                    br::PauseResult::None)
                    ++ok;

                SDL_Event downKey{};
                downKey.type = SDL_EVENT_KEY_DOWN;
                downKey.key.scancode = SDL_SCANCODE_DOWN;
                pm.handleEvent(downKey);
                SDL_Event enterKey{};
                enterKey.type = SDL_EVENT_KEY_DOWN;
                enterKey.key.scancode = SDL_SCANCODE_RETURN;
                ++total;
                if (pm.handleEvent(enterKey) == br::PauseResult::Briefing)
                    ++ok;

                pm.open(true);
                SDL_Event enabledLoadClick{};
                enabledLoadClick.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                enabledLoadClick.button.button = SDL_BUTTON_LEFT;
                enabledLoadClick.button.x = pauseRects[3].x + 4.0f;
                enabledLoadClick.button.y = pauseRects[3].y + 4.0f;
                ++total;
                if (pm.handleEvent(enabledLoadClick) ==
                    br::PauseResult::LoadGame)
                    ++ok;

                // «Начать с начала»: подтверждение, отмена по Esc и выбор «Да».
                SDL_Event restartClick{};
                restartClick.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                restartClick.button.button = SDL_BUTTON_LEFT;
                restartClick.button.x = pauseRects[1].x + 4.0f;
                restartClick.button.y = pauseRects[1].y + 4.0f;
                pm.open(true);
                ++total;
                if (pm.handleEvent(restartClick) == br::PauseResult::None &&
                    pm.visible())
                    ++ok;

                SDL_Event escKey{};
                escKey.type = SDL_EVENT_KEY_DOWN;
                escKey.key.scancode = SDL_SCANCODE_ESCAPE;
                ++total;
                if (pm.handleEvent(escKey) == br::PauseResult::None &&
                    pm.visible())
                    ++ok;

                pm.handleEvent(restartClick);
                SDL_Event upKey{};
                upKey.type = SDL_EVENT_KEY_DOWN;
                upKey.key.scancode = SDL_SCANCODE_UP;
                pm.handleEvent(upKey);
                ++total;
                if (pm.handleEvent(enterKey) == br::PauseResult::Restart)
                    ++ok;
            }

            // 6. Экран титров: прокрутка колесом и возврат по Esc/Enter/ЛКМ.
            {
                auto pushKey = [](SDL_Scancode sc) {
                    SDL_Event e{};
                    e.type = SDL_EVENT_KEY_DOWN;
                    e.key.scancode = sc;
                    SDL_PushEvent(&e);
                };
                auto pushClick = []() {
                    SDL_Event e{};
                    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                    e.button.button = SDL_BUTTON_LEFT;
                    e.button.x = 1.0f;
                    e.button.y = 1.0f;
                    SDL_PushEvent(&e);
                };

                SDL_Event wheel{};
                wheel.type = SDL_EVENT_MOUSE_WHEEL;
                wheel.wheel.y = -2.0f;
                SDL_PushEvent(&wheel);
                pushKey(SDL_SCANCODE_ESCAPE);
                ++total;
                br::runCredits(ren, font, "assets/data/credits.txt");
                ++ok;

                pushKey(SDL_SCANCODE_RETURN);
                ++total;
                br::runCredits(ren, font, "assets/data/credits.txt");
                ++ok;

                pushClick();
                ++total;
                br::runCredits(ren, font, "assets/data/credits.txt");
                ++ok;

                pushKey(SDL_SCANCODE_ESCAPE);
                ++total;
                br::runCredits(ren, font,
                               "assets/data/no_such_credits.txt");
                ++ok;
            }

            // 6a. Титры: маркеры задают стили, абзац склеивается и переносится.
            {
                const std::vector<std::string> raw = {
                    "! Заголовок", ". Подзаголовок", "# Раздел",
                    "> Роль", "@ Имя", "", "Первая строка",
                    "вторая строка"};
                const std::vector<br::CreditLine> lines =
                    br::layoutCredits(raw, font, 800.0f);
                ++total;
                const bool kindsOk =
                    lines.size() == 7 &&
                    lines[0].kind == br::CreditLineKind::Title &&
                    lines[0].text == "Заголовок" &&
                    lines[1].kind == br::CreditLineKind::Subtitle &&
                    lines[2].kind == br::CreditLineKind::Section &&
                    lines[3].kind == br::CreditLineKind::Role &&
                    lines[4].kind == br::CreditLineKind::Name &&
                    lines[5].kind == br::CreditLineKind::Gap &&
                    lines[6].kind == br::CreditLineKind::Body &&
                    lines[6].text == "Первая строка вторая строка";
                if (kindsOk) ++ok;
                else
                    std::printf("меню: разметка титров разобрана неверно\n");

                ++total;
                const std::vector<br::CreditLine> narrowed =
                    br::layoutCredits(
                        {"Очень длинный абзац титров должен переноситься "
                         "по словам на несколько строк"},
                        font, 160.0f);
                int bodyLines = 0;
                bool widthOk = true;
                for (const br::CreditLine& line : narrowed) {
                    if (line.kind != br::CreditLineKind::Body) continue;
                    ++bodyLines;
                    if (font.textWidth(line.text, 2) > 160)
                        widthOk = false;
                }
                if (widthOk && bodyLines > 1) ++ok;
                else
                    std::printf("меню: абзац титров не переносится "
                                "по ширине\n");
            }

            // 6b. Рабочий credits.txt: стили на месте, маркеров в тексте нет.
            {
                std::ifstream in("assets/data/credits.txt");
                std::vector<std::string> raw;
                std::string line;
                while (std::getline(in, line)) {
                    if (!line.empty() && line.back() == '\r')
                        line.pop_back();
                    raw.push_back(line);
                }
                const std::vector<br::CreditLine> lines =
                    br::layoutCredits(raw, font, 800.0f);
                int titles = 0;
                int sections = 0;
                int names = 0;
                int bodies = 0;
                bool markersClean = true;
                bool bodyWidthOk = true;
                bool firstParagraphReflowed = false;
                for (const br::CreditLine& l : lines) {
                    if (l.kind == br::CreditLineKind::Title) ++titles;
                    else if (l.kind == br::CreditLineKind::Section)
                        ++sections;
                    else if (l.kind == br::CreditLineKind::Name) ++names;
                    else if (l.kind == br::CreditLineKind::Body) {
                        ++bodies;
                        if (font.textWidth(l.text, 2) > 800)
                            bodyWidthOk = false;
                        if (l.text.find(
                                "Чёрный Ворон» (1997) — игра студии") !=
                            std::string::npos)
                            firstParagraphReflowed = true;
                    }
                    if (!l.text.empty() &&
                        (l.text.rfind("! ", 0) == 0 ||
                         l.text.rfind(". ", 0) == 0 ||
                         l.text.rfind("# ", 0) == 0 ||
                         l.text.rfind("> ", 0) == 0 ||
                         l.text.rfind("@ ", 0) == 0))
                        markersClean = false;
                }
                ++total;
                if (titles == 1 && sections == 2 && names >= 5 &&
                    bodies >= 10 && markersClean && bodyWidthOk &&
                    firstParagraphReflowed)
                    ++ok;
                else
                    std::printf("меню: оформление credits.txt неверно "
                                "(t%d s%d n%d b%d)\n",
                                titles, sections, names, bodies);
            }

            // 7. Фоновая битва меню стартует на W0_S1 с одиннадцатью людьми.
            {
                br::Content w0;
                const std::string w0Path = br::resolveRelativeAsset(
                    content.manifest, kMenuDemoMapRelPath);
                const std::string loadError = br::data::loadGameContent(
                    "assets/manifest.json", w0Path, w0, {});
                ++total;
                if (loadError.empty() && w0.mapPath.find("w0_s1.brmap") !=
                                             std::string::npos &&
                    w0.map.units.size() == 11)
                    ++ok;
                else
                    std::printf("меню: W0_S1 не загружен (%s)\n",
                                loadError.c_str());

                MenuDemoBattle demo;
                LaunchOptions opts;
                demo.init(ren, "assets/manifest.json", content, opts);
                ++total;
                if (demo.valid())
                    ++ok;
                else
                    std::printf("меню: фоновая битва W0_S1 не инициализирована\n");
                ++total;
                if (!kMenuDemoShowUnitSpellEffects)
                    ++ok;
                else
                    std::printf("меню: фон показывает служебные сферы юнитов\n");
            }
        }
    }
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(w);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    std::printf("меню: %d из %d\n", ok, total);
    return ok == total ? 0 : 1;
}

// Настройки: сохранение/чтение и мышь на экране (кнопка «>» и «Готово»).
int run_settings(br::Content& content, std::uint32_t simSeed) {
    (void)content;
    (void)simSeed;

    // 1. Файл: записали — прочитали то же.
    br::GameSettings a;
    a.musicVolume = 30;
    a.soundVolume = 70;
    a.gameSpeed = 200;
    a.musicMode = 2;
    a.musicTrack = 4;
    a.musicAutoNext = true;
    a.musicShuffle = true;
    a.musicLoop = false;
    a.commandKeys = {"Q", "E", "R", "T", "F", "G"};
    a.showUnitStanceBadges = false;
    a.showUnselectedStanceBadges = false;
    a.unitSpriteOffsetY = 15;
    a.cameraKeys = {"I", "K", "J", "L", "F7", "F8"};
    a.mouseSelect = "MIDDLE";
    a.mouseOrder = "RIGHT";
    a.fullscreen = true;
    a.resolution = 4;
    a.uiScale = 125;
    a.fogOfWar = false;
    a.peasantMineSearch = 2;
    a.peasantWaitTicks = 200;
    a.peasantPassWaiting = true;
    a.mageBehavior = 2;
    a.groupAllowDetour = false;
    a.groupMaxDetour = 7;
    a.groupWaitTicks = 200;
    a.siegeBehavior = 2;
    a.siegeRepositionLimit = 4;
    a.attackerLimitAutoChase = false;
    a.attackerAutoChaseLimit = 35;
    a.autoAttackBuildings = false;
    a.peasantAutoRepair = true;
    a.peasantRepairRadius = 17;
    a.peasantAutoWood = true;
    a.peasantWoodRadius = 23;
    const std::string settingsPath = br::testTempPath("settings_test.json");
    if (!br::saveSettings(settingsPath, a)) return 1;
    br::GameSettings b;
    const std::string err = br::loadSettings(settingsPath, b);
    if (!err.empty()) {
        std::printf("настройки: %s\n", err.c_str());
        return 1;
    }
    if (br::GameSettings{}.mageBehavior != 1) {
        std::printf("настройки: mageBehavior по умолчанию не 1\n");
        return 1;
    }
    if (!br::GameSettings{}.fogOfWar) {
        std::printf("настройки: fogOfWar по умолчанию не включён\n");
        return 1;
    }
    if (!br::GameSettings{}.groupAllowDetour ||
        br::GameSettings{}.groupMaxDetour != 12 ||
        br::GameSettings{}.groupWaitTicks != 150 ||
        br::GameSettings{}.unitSpriteOffsetY != 0 ||
        !br::GameSettings{}.autoAttackBuildings ||
        br::GameSettings{}.siegeBehavior != 0 ||
        br::GameSettings{}.siegeRepositionLimit != 5) {
        std::printf("настройки: значения группы/катапульты по умолчанию\n");
        return 1;
    }
    if (b.musicVolume != 30 || b.soundVolume != 70 || b.gameSpeed != 200 ||
        b.musicMode != 2 || b.musicTrack != 4 ||
        !b.musicAutoNext || !b.musicShuffle || b.musicLoop ||
        b.commandKeys != a.commandKeys || b.cameraKeys != a.cameraKeys ||
        b.mouseSelect != a.mouseSelect || b.mouseOrder != a.mouseOrder ||
        b.showUnitStanceBadges != a.showUnitStanceBadges ||
        b.showUnselectedStanceBadges != a.showUnselectedStanceBadges ||
        b.unitSpriteOffsetY != a.unitSpriteOffsetY ||
        b.fullscreen != a.fullscreen || b.resolution != a.resolution ||
        b.uiScale != a.uiScale ||
        b.fogOfWar != a.fogOfWar ||
        b.peasantMineSearch != a.peasantMineSearch ||
        b.peasantWaitTicks != a.peasantWaitTicks ||
        b.peasantPassWaiting != a.peasantPassWaiting ||
        b.mageBehavior != a.mageBehavior ||
        b.groupAllowDetour != a.groupAllowDetour ||
        b.groupMaxDetour != a.groupMaxDetour ||
        b.groupWaitTicks != a.groupWaitTicks ||
        b.siegeBehavior != a.siegeBehavior ||
        b.siegeRepositionLimit != a.siegeRepositionLimit ||
        b.attackerLimitAutoChase != a.attackerLimitAutoChase ||
        b.attackerAutoChaseLimit != a.attackerAutoChaseLimit ||
        b.autoAttackBuildings != a.autoAttackBuildings ||
        b.peasantAutoRepair != a.peasantAutoRepair ||
        b.peasantRepairRadius != a.peasantRepairRadius ||
        b.peasantAutoWood != a.peasantAutoWood ||
        b.peasantWoodRadius != a.peasantWoodRadius) {
        std::printf("настройки: файл не совпал\n");
        return 1;
    }
    {
        br::GameSettings over;
        over.unitSpriteOffsetY = 99;
        const std::string clampPath =
            br::testTempPath("settings_offset_clamp.json");
        if (!br::saveSettings(clampPath, over)) return 1;
        br::GameSettings clamped;
        if (!br::loadSettings(clampPath, clamped).empty() ||
            clamped.unitSpriteOffsetY != 25) {
            std::printf("настройки: смещение юнитов не ограничилось\n");
            return 1;
        }
    }

    // 2. Экран: клик по «>» первой строки и по «Готово».
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        std::printf("настройки: нет видео — пропуск\n");
        return 0;
    }
    SDL_Window* w = SDL_CreateWindow("settings-test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* ren = w ? SDL_CreateRenderer(w, nullptr) : nullptr;
    if (!ren) {
        std::printf("настройки: нет рендерера — пропуск\n");
        if (w) SDL_DestroyWindow(w);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return 0;
    }
    bool ok = false;
    {
        br::FontAtlas font;
        if (font.load(ren, "assets/data/wfont.png")) {
            const int savedW = kWidth;
            const int savedH = kHeight;
            br::GameSettings g;
            g.musicVolume = 50;
            g.fullscreen = false;
            g.resolution = 2;
            g.uiScale = 100;
            const std::vector<br::SettingsRowRect> rows = br::settingsLayout();
            SDL_Event plus{};
            plus.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            plus.button.button = SDL_BUTTON_LEFT;
            plus.button.x = rows[0].plus.x + 2.0f;
            plus.button.y = rows[0].plus.y + 2.0f;
            SDL_PushEvent(&plus);
            SDL_Event fogToggle{};
            fogToggle.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            fogToggle.button.button = SDL_BUTTON_LEFT;
            fogToggle.button.x = rows[15].plus.x + 2.0f;
            fogToggle.button.y = rows[15].plus.y + 2.0f;
            SDL_PushEvent(&fogToggle);
            const SDL_FRect done = br::settingsDoneRect();
            SDL_Event back{};
            back.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            back.button.button = SDL_BUTTON_LEFT;
            back.button.x = done.x + 2.0f;
            back.button.y = done.y + 2.0f;
            SDL_PushEvent(&back);
            br::runSettings(ren, font, g, nullptr, nullptr);
            ok = (g.musicVolume == 55 && !g.fogOfWar);
            kWidth = savedW;
            kHeight = savedH;

            // 2b. Отдельный экран «Настройки поведения»: RIGHT меняет
            // профиль, Esc возвращает.
            {
                br::GameSettings pg;
                SDL_Event right{};
                right.type = SDL_EVENT_KEY_DOWN;
                right.key.scancode = SDL_SCANCODE_RIGHT;
                SDL_PushEvent(&right);
                SDL_Event esc{};
                esc.type = SDL_EVENT_KEY_DOWN;
                esc.key.scancode = SDL_SCANCODE_ESCAPE;
                SDL_PushEvent(&esc);
                br::runPeasantSettings(ren, font, pg);
                ok = ok && pg.peasantMineSearch == 2 &&
                     pg.peasantWaitTicks == 15;
            }

            // 2c. Раздел «Маги»: последний пункт переключает режим.
            {
                br::GameSettings mg;
                for (int i = 0; i < 10; ++i) {
                    SDL_Event down{};
                    down.type = SDL_EVENT_KEY_DOWN;
                    down.key.scancode = SDL_SCANCODE_DOWN;
                    SDL_PushEvent(&down);
                }
                SDL_Event right{};
                right.type = SDL_EVENT_KEY_DOWN;
                right.key.scancode = SDL_SCANCODE_RIGHT;
                SDL_PushEvent(&right);
                SDL_Event esc{};
                esc.type = SDL_EVENT_KEY_DOWN;
                esc.key.scancode = SDL_SCANCODE_ESCAPE;
                SDL_PushEvent(&esc);
                br::runPeasantSettings(ren, font, mg);
                ok = ok && mg.mageBehavior == 2;
            }

            // 2d. Раздел «Атакующие»: автоатака зданий по умолчанию включена
            // и переключается RIGHT.
            {
                br::GameSettings ag;
                for (int i = 0; i < 9; ++i) {
                    SDL_Event down{};
                    down.type = SDL_EVENT_KEY_DOWN;
                    down.key.scancode = SDL_SCANCODE_DOWN;
                    SDL_PushEvent(&down);
                }
                SDL_Event right{};
                right.type = SDL_EVENT_KEY_DOWN;
                right.key.scancode = SDL_SCANCODE_RIGHT;
                SDL_PushEvent(&right);
                SDL_Event esc{};
                esc.type = SDL_EVENT_KEY_DOWN;
                esc.key.scancode = SDL_SCANCODE_ESCAPE;
                SDL_PushEvent(&esc);
                br::runPeasantSettings(ren, font, ag);
                ok = ok && !ag.autoAttackBuildings;
            }

            // 3. Экран выбора мелодии: клики по галочкам и 2-му треку.
            const std::vector<br::MusicTrackInfo> testTracks = {
                {"Тема 1", "assets/music/01.wav"},
                {"Тема 2", "assets/music/02.wav"},
            };
            g.musicAutoNext = false;
            g.musicShuffle = false;
            g.musicLoop = true;

            constexpr float kListW = 540.0f;
            const float listX = (float(kWidth) - kListW) / 2.0f;
            const float cbY = float(kHeight) * 0.17f;
            const float cbW = (kListW - 20.0f) / 3.0f;
            for (int c = 0; c < 3; ++c) {
                SDL_Event clickCb{};
                clickCb.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickCb.button.button = SDL_BUTTON_LEFT;
                clickCb.button.x = listX + float(c) * (cbW + 10.0f) + 8.0f;
                clickCb.button.y = cbY + 8.0f;
                SDL_PushEvent(&clickCb);
            }

            // Нажатие клавиши '2' возвращает musicShuffle обратно в false.
            SDL_Event keyToggle2{};
            keyToggle2.type = SDL_EVENT_KEY_DOWN;
            keyToggle2.key.scancode = SDL_SCANCODE_2;
            SDL_PushEvent(&keyToggle2);

            const float y0 = cbY + 26.0f + 14.0f;
            const float secondRowY = y0 + 26.0f + 5.0f;
            SDL_Event pickTrack{};
            pickTrack.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            pickTrack.button.button = SDL_BUTTON_LEFT;
            pickTrack.button.x = listX + 10.0f;
            pickTrack.button.y = secondRowY + 10.0f;
            SDL_PushEvent(&pickTrack);

            SDL_Event finishTrack{};
            finishTrack.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            finishTrack.button.button = SDL_BUTTON_LEFT;
            finishTrack.button.x = (float(kWidth) - 160.0f) / 2.0f + 10.0f;
            finishTrack.button.y = float(kHeight) * 0.84f + 10.0f;
            SDL_PushEvent(&finishTrack);

            const bool trackChanged =
                br::runTrackSelect(ren, font, g, nullptr, testTracks);
            if (!trackChanged || g.musicTrack != 1 || g.musicMode != 1 ||
                !g.musicAutoNext || g.musicShuffle || g.musicLoop) {
                std::printf(
                    "настройки: runTrackSelect не применил трек или галочки\n");
                ok = false;
            }

            {
                g.commandKeys = {"R", "T", "Y", "U", "I", "O"};
                constexpr float kListW = 520.0f;
                constexpr float kItemH = 30.0f;
                constexpr float kItemGap = 6.0f;
                const float x0 = (float(kWidth) - kListW) / 2.0f;
                const float y0 = float(kHeight) * 0.25f;

                SDL_Event clickSlot0{};
                clickSlot0.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickSlot0.button.button = SDL_BUTTON_LEFT;
                clickSlot0.button.x = x0 + 20.0f;
                clickSlot0.button.y = y0 + 10.0f;
                SDL_PushEvent(&clickSlot0);

                SDL_Event keyT{};
                keyT.type = SDL_EVENT_KEY_DOWN;
                keyT.key.scancode = SDL_SCANCODE_T;
                SDL_PushEvent(&keyT);

                SDL_Event clickSlot2{};
                clickSlot2.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickSlot2.button.button = SDL_BUTTON_LEFT;
                clickSlot2.button.x = x0 + 20.0f;
                clickSlot2.button.y =
                    y0 + 2.0f * (kItemH + kItemGap) + 10.0f;
                SDL_PushEvent(&clickSlot2);

                SDL_Event keyZ{};
                keyZ.type = SDL_EVENT_KEY_DOWN;
                keyZ.key.scancode = SDL_SCANCODE_Z;
                SDL_PushEvent(&keyZ);

                const float btnW = 190.0f;
                const float btnGap = 24.0f;
                const float btnsX =
                    (float(kWidth) - (btnW * 2.0f + btnGap)) / 2.0f;
                const float btnsY = float(kHeight) * 0.78f;
                SDL_Event clickDone{};
                clickDone.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickDone.button.button = SDL_BUTTON_LEFT;
                clickDone.button.x = btnsX + btnW + btnGap + 20.0f;
                clickDone.button.y = btnsY + 10.0f;
                SDL_PushEvent(&clickDone);

                const bool keysChanged =
                    br::runCommandKeys(ren, font, g);
                const std::array<std::string, 6> expectedSwap = {
                    "T", "R", "Z", "U", "I", "O"};
                if (!keysChanged || g.commandKeys != expectedSwap) {
                    std::printf("настройки: runCommandKeys swap не совпал\n");
                    ok = false;
                }

                SDL_Event clickReset{};
                clickReset.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickReset.button.button = SDL_BUTTON_LEFT;
                clickReset.button.x = btnsX + 20.0f;
                clickReset.button.y = btnsY + 10.0f;
                SDL_PushEvent(&clickReset);
                SDL_PushEvent(&clickDone);
                br::runCommandKeys(ren, font, g);
                const std::array<std::string, 6> expectedDefault = {
                    "R", "T", "Y", "U", "I", "O"};
                if (g.commandKeys != expectedDefault) {
                    std::printf(
                        "настройки: сброс по умолчанию не сработал\n");
                    ok = false;
                }

                // Камера/скорость/мышь: I в «вверх», F8 в «быстрее»,
                // СКМ как кнопка выбора.
                g.cameraKeys = {"W", "S", "A", "D", "PageDown", "PageUp"};
                g.mouseSelect = "LEFT";
                g.mouseOrder = "RIGHT";
                constexpr float kCamListW = 560.0f;
                const float cx0 = (float(kWidth) - kCamListW) / 2.0f;
                const float cy0 = float(kHeight) * 0.20f;
                constexpr float kCtrlItemH = 26.0f;
                constexpr float kCtrlItemGap = 5.0f;
                SDL_Event camSlot0{};
                camSlot0.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                camSlot0.button.button = SDL_BUTTON_LEFT;
                camSlot0.button.x = cx0 + 20.0f;
                camSlot0.button.y = cy0 + 10.0f;
                SDL_PushEvent(&camSlot0);
                SDL_Event keyI{};
                keyI.type = SDL_EVENT_KEY_DOWN;
                keyI.key.scancode = SDL_SCANCODE_I;
                SDL_PushEvent(&keyI);

                SDL_Event speedUpRow{};
                speedUpRow.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                speedUpRow.button.button = SDL_BUTTON_LEFT;
                speedUpRow.button.x = cx0 + 20.0f;
                speedUpRow.button.y =
                    cy0 + 5.0f * (kCtrlItemH + kCtrlItemGap) + 10.0f;
                SDL_PushEvent(&speedUpRow);
                SDL_Event keyF8{};
                keyF8.type = SDL_EVENT_KEY_DOWN;
                keyF8.key.scancode = SDL_SCANCODE_F8;
                SDL_PushEvent(&keyF8);

                SDL_Event mouseRow{};
                mouseRow.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                mouseRow.button.button = SDL_BUTTON_LEFT;
                mouseRow.button.x = cx0 + 20.0f;
                mouseRow.button.y =
                    cy0 + 6.0f * (kCtrlItemH + kCtrlItemGap) + 10.0f;
                SDL_PushEvent(&mouseRow);
                SDL_Event midBtn{};
                midBtn.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                midBtn.button.button = SDL_BUTTON_MIDDLE;
                SDL_PushEvent(&midBtn);
                const float ctrlBtnsY = float(kHeight) * 0.80f;
                SDL_Event clickCtrlDone{};
                clickCtrlDone.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickCtrlDone.button.button = SDL_BUTTON_LEFT;
                clickCtrlDone.button.x = btnsX + btnW + btnGap + 20.0f;
                clickCtrlDone.button.y = ctrlBtnsY + 10.0f;
                SDL_PushEvent(&clickCtrlDone);

                const bool controlsChanged =
                    br::runControlKeys(ren, font, g);
                const std::array<std::string, 6> expectedCam = {
                    "I", "S", "A", "D", "PageDown", "F8"};
                if (!controlsChanged || g.cameraKeys != expectedCam ||
                    g.mouseSelect != "MIDDLE" ||
                    g.mouseOrder != "RIGHT") {
                    std::printf(
                        "настройки: камера/скорость/мышь не применились\n");
                    ok = false;
                }

                SDL_Event camReset{};
                camReset.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                camReset.button.button = SDL_BUTTON_LEFT;
                camReset.button.x = btnsX + 20.0f;
                camReset.button.y = ctrlBtnsY + 10.0f;
                SDL_PushEvent(&camReset);
                SDL_PushEvent(&clickCtrlDone);
                br::runControlKeys(ren, font, g);
                if (g.cameraKeys != std::array<std::string, 6>{
                                        "W", "S", "A", "D", "PageDown",
                                        "PageUp"} ||
                    g.mouseSelect != "LEFT" ||
                    g.mouseOrder != "RIGHT") {
                    std::printf(
                        "настройки: сброс камеры/скорости/мыши не сработал\n");
                    ok = false;
                }
            }

            // 4. Панель WBAR не растёт вместе с разрешением: меняется только
            // обзор карты (логические kWidth/kHeight выставляются напрямую).
            {
                kWidth = 1280;
                kHeight = 720;
                const PanelFrame pf720 = panelFrame(kWidth, kHeight);
                const SDL_FRect vp720 = gameViewportRect(kWidth, kHeight);
                kWidth = 1920;
                kHeight = 1080;
                const PanelFrame pf1080 = panelFrame(kWidth, kHeight);
                const SDL_FRect vp1080 = gameViewportRect(kWidth, kHeight);
                kWidth = 640;
                kHeight = 480;
                const PanelFrame pfLow = panelFrame(kWidth, kHeight);
                kWidth = savedW;
                kHeight = savedH;
                if (pf720.scale != 3.0f || pf1080.scale != 3.0f ||
                    pfLow.scale != 2.0f || pf720.w != pf1080.w ||
                    vp1080.w <= vp720.w || vp1080.h <= vp720.h) {
                    std::printf(
                        "настройки: масштаб панели зависит от разрешения\n");
                    ok = false;
                }
            }

            // 5. applyDisplaySettings: логический экран сжимается от uiScale,
            // а презентация и размеры окна настраиваются согласованно.
            {
                SDL_Window* dw = SDL_CreateWindow("display-test", 1280, 720,
                                                  SDL_WINDOW_HIDDEN);
                SDL_Renderer* dren =
                    dw ? SDL_CreateRenderer(dw, nullptr) : nullptr;
                if (!dw || !dren) {
                    std::printf("настройки: нет окна для проверки экрана\n");
                    ok = false;
                } else {
                    br::GameSettings dg;
                    dg.fullscreen = false;
                    dg.resolution = 2;
                    dg.uiScale = 100;
                    br::applyDisplaySettings(dw, dren, dg, true);
                    const int lw100 = kWidth;
                    const int lh100 = kHeight;
                    int pw = 0;
                    int ph = 0;
                    SDL_RendererLogicalPresentation mode =
                        SDL_LOGICAL_PRESENTATION_DISABLED;
                    SDL_GetRenderLogicalPresentation(dren, &pw, &ph, &mode);
                    const float want100 = (lh100 >= 600) ? 3.0f : 2.0f;
                    if (lw100 < 640 || lh100 < 480 ||
                        panelFrame(kWidth, kHeight).scale != want100 || pw != lw100 ||
                        ph != lh100 ||
                        mode != SDL_LOGICAL_PRESENTATION_LETTERBOX) {
                        std::printf("настройки: applyDisplaySettings 100%%\n");
                        ok = false;
                    }
                    dg.uiScale = 150;
                    br::applyDisplaySettings(dw, dren, dg, false);
                    const float want150 = (kHeight >= 600) ? 3.0f : 2.0f;
                    if (kWidth >= lw100 || kHeight >= lh100 ||
                        panelFrame(kWidth, kHeight).scale != want150) {
                        std::printf("настройки: applyDisplaySettings 150%%\n");
                        ok = false;
                    }

                    // 6. Нецелый масштаб (125 %): текст рисуется в физических
                    // пикселях. «P_» даёт bbox 19×9 (P: 7×7 логических,
                    // «_»: 8×1), а не 16×8, как при логическом NEAREST.
                    dg.uiScale = 125;
                    br::applyDisplaySettings(dw, dren, dg, false);
                    br::FontAtlas testFont;
                    if (!testFont.load(dren, "assets/data/wfont.png")) {
                        std::printf("настройки: шрифт 125%% не загружен\n");
                        ok = false;
                    } else {
                        SDL_SetRenderDrawColor(dren, 0, 0, 0, 255);
                        SDL_RenderClear(dren);
                        testFont.draw(dren, 10.0f, 10.0f, 1, "P_",
                                      SDL_Color{255, 255, 255, 255});
                        SDL_Surface* shot = SDL_RenderReadPixels(dren, nullptr);
                        int x0 = 1 << 20, y0 = 1 << 20, x1 = -1, y1 = -1;
                        if (shot && (!SDL_MUSTLOCK(shot) ||
                                     SDL_LockSurface(shot))) {
                            const SDL_PixelFormatDetails* fmt =
                                SDL_GetPixelFormatDetails(shot->format);
                            for (int y = 0; y < shot->h; ++y) {
                                const Uint8* row =
                                    static_cast<const Uint8*>(shot->pixels) +
                                    std::size_t(y) * std::size_t(shot->pitch);
                                for (int x = 0; x < shot->w; ++x) {
                                    Uint32 px = 0;
                                    std::memcpy(
                                        &px,
                                        row + std::size_t(x) *
                                                  fmt->bytes_per_pixel,
                                        fmt->bytes_per_pixel);
                                    Uint8 r = 0, g = 0, b = 0, a = 0;
                                    SDL_GetRGBA(px, fmt, nullptr, &r, &g, &b, &a);
                                    if (int(r) + int(g) + int(b) > 30) {
                                        x0 = std::min(x0, x);
                                        y0 = std::min(y0, y);
                                        x1 = std::max(x1, x);
                                        y1 = std::max(y1, y);
                                    }
                                }
                            }
                            if (SDL_MUSTLOCK(shot)) SDL_UnlockSurface(shot);
                        }
                        if (shot) SDL_DestroySurface(shot);
                        const int bw = (x1 >= x0) ? (x1 - x0 + 1) : 0;
                        const int bh = (y1 >= y0) ? (y1 - y0 + 1) : 0;
                        if (bw != 19 || bh != 9) {
                            std::printf(
                                "настройки: текст 125%% — bbox %dx%d, ждали 19x9\n",
                                bw, bh);
                            ok = false;
                        }
                    }
                    SDL_DestroyRenderer(dren);
                    SDL_DestroyWindow(dw);
                }
                kWidth = savedW;
                kHeight = savedH;
            }

            // 6. Строки 8/9: переключатели значков получили кнопки «<»/«>».
            {
                br::GameSettings t;
                t.showUnitStanceBadges = true;
                t.showUnselectedStanceBadges = true;
                const std::vector<br::SettingsRowRect> rws =
                    br::settingsLayout();
                auto clickPlus = [&](int row) {
                    SDL_Event e{};
                    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                    e.button.button = SDL_BUTTON_LEFT;
                    e.button.x = rws[std::size_t(row)].plus.x + 2.0f;
                    e.button.y = rws[std::size_t(row)].plus.y + 2.0f;
                    SDL_PushEvent(&e);
                };
                clickPlus(8);  // значки режимов -> выкл
                clickPlus(8);  // значки режимов -> вкл
                clickPlus(9);  // значки невыделенных -> выкл
                clickPlus(10); // смещение юнитов: 0 -> +5 %
                const SDL_FRect doneR = br::settingsDoneRect();
                SDL_Event doneEv{};
                doneEv.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                doneEv.button.button = SDL_BUTTON_LEFT;
                doneEv.button.x = doneR.x + 2.0f;
                doneEv.button.y = doneR.y + 2.0f;
                SDL_PushEvent(&doneEv);
                br::runSettings(ren, font, t, nullptr, nullptr);
                if (!t.showUnitStanceBadges || t.showUnselectedStanceBadges ||
                    t.unitSpriteOffsetY != 5) {
                    std::printf("настройки: кнопки значков 8/9 не сработали\n");
                    ok = false;
                }
            }
        }
    }
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(w);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    std::printf("настройки: %s\n", ok ? "ок" : "мышь не сработала");
    return ok ? 0 : 1;
}

// Экран исследований: клик по «Изучить» запускает исследование.
int run_research_screen(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    br::SimState sim = br::initSim(content);
    if (!sim.valid) {
        std::printf("исследования: состояние не собрано\n");
        return 1;
    }
    const int side = content.mission.human;
    sim.pools[std::size_t(side)].add(side, content.resources.moneyIndex, 5000);

    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        std::printf("исследования: нет видео — пропуск\n");
        return 0;
    }
    SDL_Window* w = SDL_CreateWindow("research-test", 320, 240,
                                     SDL_WINDOW_HIDDEN);
    SDL_Renderer* ren = w ? SDL_CreateRenderer(w, nullptr) : nullptr;
    if (!ren) {
        if (w) SDL_DestroyWindow(w);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return 0;
    }
    bool ok = false;
    {
        br::FontAtlas font;
        if (font.load(ren, "assets/data/wfont.png")) {
            const SDL_FRect study = br::researchStudyRect();
            SDL_Event a{};
            a.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            a.button.button = SDL_BUTTON_LEFT;
            a.button.x = study.x + 4.0f;
            a.button.y = study.y + 4.0f;
            SDL_PushEvent(&a);
            const SDL_FRect close = br::researchCloseRect();
            SDL_Event b{};
            b.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            b.button.button = SDL_BUTTON_LEFT;
            b.button.x = close.x + 4.0f;
            b.button.y = close.y + 4.0f;
            SDL_PushEvent(&b);
            br::runResearch(ren, font, sim, content, side);
            const std::size_t idx = std::size_t(side * 7);
            ok = idx < sim.researchTicks.size() && sim.researchTicks[idx] > 0;
        }
    }
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(w);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    std::printf("исследования: %s\n", ok ? "ок" : "не запустилось");
    return ok ? 0 : 1;
}

// Экран итога: клик по «Заново» и «В главное меню».
int run_end(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    const std::vector<SDL_FRect> rects = br::menuRects(3);
    int ok = 0;
    int total = 0;
    {
        br::EndMenu m;
        m.open(true);
        SDL_Event ev{};
        ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        ev.button.button = SDL_BUTTON_LEFT;
        ev.button.x = rects[0].x + 4.0f;
        ev.button.y = rects[0].y + 4.0f;
        ++total;
        if (m.handleEvent(ev) == br::EndResult::Restart) ++ok;
    }
    {
        br::EndMenu m;
        m.open(false);
        SDL_Event ev{};
        ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        ev.button.button = SDL_BUTTON_LEFT;
        ev.button.x = rects[1].x + 4.0f;
        ev.button.y = rects[1].y + 4.0f;
        ++total;
        if (m.handleEvent(ev) == br::EndResult::MainMenu) ++ok;
    }
    // Финал кампании: победа в 16-й миссии любой кампании, но не в
    // предыдущих и не при поражении.
    {
        br::LevelFile saved = content.levelFile;
        content.levelFile.fromJson = true;
        content.levelFile.campaign = "human";
        content.levelFile.number = 16;
        ++total;
        if (br::finalCampaignVictory(content, br::MissionOutcome::Win)) ++ok;

        content.levelFile.campaign = "kung";
        ++total;
        if (br::finalCampaignVictory(content, br::MissionOutcome::Win)) ++ok;

        content.levelFile.number = 15;
        ++total;
        if (!br::finalCampaignVictory(content, br::MissionOutcome::Win)) ++ok;

        content.levelFile.number = 16;
        ++total;
        if (!br::finalCampaignVictory(content, br::MissionOutcome::Lose)) ++ok;
        content.levelFile = saved;
    }
    // Победа в 16-й миссии кунгов: это общий обработчик завершения сессии,
    // в том числе после «Продолжить/Загрузить». Он обязан открыть 17-ю
    // миссию, запомнить место и сохранить прогресс.
    {
        br::CampaignProgress progress;
        progress.humanUnlocked = 17;
        progress.kungUnlocked = 16;
        progress.lastCampaign = "human";
        progress.lastLevel = 16;
        br::applyCampaignWin(progress, "kung", 16);
        ++total;
        if (progress.kungUnlocked == 17 && progress.humanUnlocked == 17 &&
            progress.lastCampaign == "kung" && progress.lastLevel == 17)
            ++ok;
        const std::string progressPath =
            br::testTempPath("end_progress.json");
        const bool saved = br::saveProgress(progressPath, progress);
        br::CampaignProgress loaded;
        br::loadProgress(progressPath, loaded);
        ++total;
        if (saved && loaded.kungUnlocked == 17 &&
            loaded.humanUnlocked == 17 && loaded.lastCampaign == "kung" &&
            loaded.lastLevel == 17)
            ++ok;
    }
    // Финал: остаточные клики во время загрузки и в начале титров не
    // должны закрывать заставку. Кадры титров здесь не нужны: пустой
    // манифест заставляет runFinale идти резервной отрисовкой.
    if (SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        SDL_Window* w =
            SDL_CreateWindow("end-test", 320, 240, SDL_WINDOW_HIDDEN);
        SDL_Renderer* ren = w ? SDL_CreateRenderer(w, nullptr) : nullptr;
        if (ren) {
            br::FontAtlas font;
            if (font.load(ren, "assets/data/wfont.png")) {
                SDL_Event stale;
                while (SDL_PollEvent(&stale)) {}
                br::MusicPlayer music;
                br::AssetManifest missing;
                missing.root = "tmp/end-test-no-assets";
                auto pushLeftClick =
                    [](void*, SDL_TimerID, Uint32) -> Uint32 {
                        SDL_Event ev{};
                        ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                        ev.button.button = SDL_BUTTON_LEFT;
                        ev.button.x = 4.0f;
                        ev.button.y = 4.0f;
                        SDL_PushEvent(&ev);
                        return 0;
                    };
                auto pushQuit = [](void*, SDL_TimerID, Uint32) -> Uint32 {
                    SDL_Event ev{};
                    ev.type = SDL_EVENT_QUIT;
                    SDL_PushEvent(&ev);
                    return 0;
                };
                const Uint64 started = SDL_GetTicks();
                const SDL_TimerID t1 =
                    SDL_AddTimer(100, pushLeftClick, nullptr);
                const SDL_TimerID t2 =
                    SDL_AddTimer(300, pushLeftClick, nullptr);
                const SDL_TimerID t3 = SDL_AddTimer(900, pushQuit, nullptr);
                br::runFinale(ren, font, music, false, false, &missing);
                const Uint64 elapsed = SDL_GetTicks() - started;
                if (t1) SDL_RemoveTimer(t1);
                if (t2) SDL_RemoveTimer(t2);
                if (t3) SDL_RemoveTimer(t3);
                ++total;
                if (elapsed >= 700) ++ok;
                SDL_Event leftover;
                while (SDL_PollEvent(&leftover)) {}
            }
        }
        if (ren) SDL_DestroyRenderer(ren);
        if (w) SDL_DestroyWindow(w);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
    std::printf("экран итога: %d из %d\n", ok, total);
    return ok == total ? 0 : 1;
}

// Миссии: каталог читается, кампания отсортирована по номерам.
int run_missions(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    const std::vector<br::MissionEntry> list =
        br::listCampaignMissions(&content.manifest);
    std::printf("миссии: найдено %zu\n", list.size());
    if (list.size() != 32) {
        std::printf("миссии: ожидали 32 уровня кампании\n");
        return 1;
    }
    int expectedNumber = 1;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const std::string wantCampaign = i < 16 ? "human" : "kung";
        const int wantNumber = expectedNumber;
        if (list[i].campaign != wantCampaign ||
            list[i].number != wantNumber) {
            std::printf("миссии: нарушен порядок на %zu: %s %d\n", i,
                        list[i].campaign.c_str(), list[i].number);
            return 1;
        }
        if (++expectedNumber > 16) expectedNumber = 1;
    }
    const std::vector<br::MissionEntry> all = br::listMissions();
    if (all.size() <= list.size()) {
        std::printf("миссии: полный список не содержит legacy\n");
        return 1;
    }
    for (const br::MissionEntry& m : list)
        std::printf("  %s %s\n", m.id.c_str(), m.name.c_str());
    return 0;
}
