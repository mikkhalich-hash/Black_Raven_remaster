// game/cli_options — разбор аргументов командной строки.
//
// Собирает все ~40 флагов запуска в структуру LaunchOptions, чтобы main()
// не содержал «портянку» из объявлений и if/else if. Пары координат вида
// X,Y разбирает общий помощник parsePair вместо пяти копий val.find(',').
//
// Зависимости: только стандартная библиотека (без SDL).
// Потокобезопасность: не требуется.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Все параметры запуска игры.
struct LaunchOptions {
    std::string mapPath = "assets/data/maps/w101_s4.brmap";
    std::string levelPath;      // --level PATH: JSON-уровень кампании
    std::string campaign = "human";  // --campaign human|kung (для --level N)
    int levelNumber = 0;        // --level N: номер миссии 1..16
    bool listLevels = false;    // --list-levels: напечатать каталог и выйти
    bool help = false;          // --help: краткая справка и выход
    std::string cliTest;        // --*-test: имя автономной проверки (cli_tests)
    std::string shotPath;       // --shot FILE
    std::string savePath;       // --save FILE: сохранить состояние
    std::string loadPath;       // --load FILE: загрузить состояние
    std::string dumpPath;       // --dump FILE
    std::string exportMission;  // --export-mission DIR
    std::string menuShot;       // --menu-shot FILE
    std::string pauseShot;      // --pause-shot FILE
    std::string settingsShot;   // --settings-shot FILE
    std::string researchShot;   // --research-shot FILE
    std::string endShot;        // --end-shot FILE
    std::string missionsShot;   // --missions-shot FILE
    std::vector<std::string> modsList;  // --mods a,b
    std::uint32_t simSeed = 0;  // --seed S
    // Выбранная в отладочном меню миссия: приоритетнее текущего уровня
    // при перезапуске. Не CLI-флаг, заполняется из GameSession.
    std::string restartMapPath;

    bool flipUnits = false;     // --flip-units
    bool debugCells = false;    // --debug-cells
    bool noMusic = false;       // --no-music
    bool musicTest = false;     // --music-test
    bool simTest = false;       // --sim-test
    bool moveTest = false;      // --move-test
    bool raiseDemo = false;     // --raise-demo
    bool showFog = true;        // туман войны включён по умолчанию
    bool noFog = false;         // --no-fog
    bool noBriefing = false;    // --no-briefing: не рисовать брифинг в кадре
    bool fxGrid = false;        // --fx-grid: сетка эффектов для проверки
    bool cameraGiven = false;   // --camera
    bool validateData = false;  // --validate-data: проверить данные
    bool fxDemo = false;        // --fx-demo: показать снаряд

    int fxTest = -1;            // --fx N
    int fxUnit = -1;            // --fx-unit T
    int headlessTicks = -1;     // --headless N
    int attackId = -1;          // --attack N
    int dirTest = -1;           // --dir-test N
    int corpseDemo = -1;        // --corpse-demo T: убить юнита типа T
    int groupNum = 0;           // --group-num N
    int selectId = -1;          // --select N
    int cmdPage = 0;            // --cmd-page N (страница кнопок)
    int buildingId = -1;        // --select-building N (id здания)
    int debugPlace = 0;         // --debug-place N (1 — юнит, 2 — здание)
    int warmupTicks = 0;        // --warmup N
    int dbgWater = -1;          // --water-phase N
    int dbgStep = -1;           // --unit-step N
    int coreTestShard = -1;     // --core-test-shard N: часть core-тестов
    int zoom = 4;               // --zoom N

    int orderAllX = -1, orderAllY = -1;   // --order-all X,Y
    int harvestX = -1, harvestY = -1;     // --harvest-demo X,Y
    int buildX = -1, buildY = -1;         // --build-demo X,Y
    int giveMoney = 0, giveWood = 0;      // --give M,W
    int placeX = -1, placeY = -1;         // --place-demo X,Y
    int boxSimX0 = -1, boxSimY0 = -1;     // --box-sim X0 Y0 X1 Y1
    int boxSimX1 = -1, boxSimY1 = -1;
    int clickX = -1, clickY = -1;         // --click-test X Y
    int boxX0 = -1, boxY0 = -1;           // --box-test X0 Y0 X1 Y1
    int boxX1 = -1, boxY1 = -1;
    int orderX = -1, orderY = -1;         // --order X,Y
    float camX = 0.0f, camY = 0.0f;       // --camera X Y
};

// Разбирает аргументы командной строки.
//
// Вход: argc, argv — как в main.
// Выход: заполненная структура. Неизвестные флаги игнорируются (совместимо
//   с прежним поведением).
LaunchOptions parseArgs(int argc, char** argv);
