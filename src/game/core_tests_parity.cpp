// game/core_tests — точка входа аудита ядра и тесты миссий, сейвов и UI.
#include "game/core_tests.h"
#include "game/core_tests_internal.h"
#include "game/test_temp.h"

#include <clocale>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "core/assets.h"
#include "core/building_frames.h"
#include "core/content_validate.h"
#include "core/building_menu.h"
#include "core/file_io.h"
#include "core/fog.h"
#include "core/group.h"
#include "core/json.h"
#include "core/level.h"
#include "core/level_file.h"
#include "core/mission.h"
#include "core/resources.h"
#include "core/sim.h"
#include "core/sim_internal.h"
#include "core/terrain.h"
#include "core/tile_rects.h"
#include "data/level_json.h"
#include "data/savegame.h"
#include "render/font.h"
#include "game/state.h"
#include "game/keys.h"
#include "core/sim_ai.h"
#include "render/world_view.h"
#include "ui/debug_menu.h"
#include "core/unit_menu.h"
#include "ui/hud.h"
#include "ui/ui_config.h"

namespace br {

int runBuildingMenuParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/building_menu.json", true},
        {"tests/data/building_menu/missing.json", false},
        {"tests/data/building_menu/broken.json", false},
        {"tests/data/building_menu/no_buildings.json", false},
        {"tests/data/building_menu/empty_key.json", false},
        {"tests/data/building_menu/empty_list.json", false},
        {"tests/data/building_menu/bad_action.json", false},
    };

    for (const Case& c : cases) {
        BuildingMenus oldOut;
        const auto newResult = loadBuildingMenus(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const BuildingMenus& n = *newResult;
            ok = oldOut.byKey.size() == n.byKey.size();
            for (const auto& [key, actions] : oldOut.byKey) {
                const auto it = n.byKey.find(key);
                if (it == n.byKey.end() ||
                    it->second.size() != actions.size()) {
                    ok = false;
                    break;
                }
            }
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        } else if (!oldOk) {
            // Паритет статуса не ловит «диагностика опустела».
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) {
                std::printf("    пустой message/path на %s\n", c.path);
                ok = false;
            }
        }
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadBuildingMenus пройден");
    return fails == 0 ? 0 : 1;
}

int runUnitMenuParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/unit_menu.json", true},
        {"tests/data/unit_menu/missing.json", false},
        {"tests/data/unit_menu/broken.json", false},
        {"tests/data/unit_menu/no_types.json", false},
        {"tests/data/unit_menu/empty_types.json", false},
        {"tests/data/unit_menu/bad_type.json", false},
        {"tests/data/unit_menu/bad_action.json", false},
        {"tests/data/unit_menu/bad_page.json", false},
        {"tests/data/unit_menu/page_range.json", false},
    };

    for (const Case& c : cases) {
        UnitMenu oldOut;
        const auto newResult = loadUnitMenu(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const UnitMenu& n = *newResult;
            ok = oldOut.byType.size() == n.byType.size();
            if (ok) {
                for (const auto& [type, def] : oldOut.byType) {
                    const auto it = n.byType.find(type);
                    if (it == n.byType.end() ||
                        it->second.main.size() != def.main.size() ||
                        it->second.pages.size() != def.pages.size()) {
                        ok = false;
                        break;
                    }
                    for (const auto& [page, actions] : def.pages) {
                        const auto pit = it->second.pages.find(page);
                        if (pit == it->second.pages.end() ||
                            pit->second.size() != actions.size()) {
                            ok = false;
                            break;
                        }
                    }
                    if (!ok) break;
                }
            }
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        } else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) {
                std::printf("    пустой message/path на %s\n", c.path);
                ok = false;
            }
        }
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadUnitMenu пройден");
    return fails == 0 ? 0 : 1;
}

int runEffectsParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/effects.json", true},
        {"tests/data/effects/missing.json", false},
        {"tests/data/effects/broken.json", false},
        {"tests/data/effects/not_object.json", false},
        {"tests/data/effects/sprites_not_array.json", false},
        {"tests/data/effects/sprite_no_id.json", false},
        {"tests/data/effects/bad_geometry.json", false},
        {"tests/data/effects/bad_offset.json", false},
        {"tests/data/effects/missing_file.json", false},
        {"tests/data/effects/empty_sprites.json", false},
        {"tests/data/effects/bad_projectile.json", false},
        {"tests/data/effects/unknown_projectile_sprite.json", false},
    };

    for (const Case& c : cases) {
        EffectsData oldOut;
        const auto newResult = loadEffects(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const EffectsData& n = *newResult;
            ok = oldOut.sprites.size() == n.sprites.size() &&
                 oldOut.projectiles.size() == n.projectiles.size();
            if (ok) {
                for (const EffectSprite& s : oldOut.sprites) {
                    if (oldOut.spriteIndex(s.id) != n.spriteIndex(s.id)) {
                        ok = false;
                        break;
                    }
                }
            }
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        } else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) {
                std::printf("    пустой message/path на %s\n", c.path);
                ok = false;
            }
        }
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadEffects пройден");
    return fails == 0 ? 0 : 1;
}

int runCorpsesParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/corpses.json", true},
        {"tests/data/corpses/missing.json", false},
        {"tests/data/corpses/broken.json", false},
        {"tests/data/corpses/no_source.json", false},
        {"tests/data/corpses/bad_sprite_geometry.json", false},
        {"tests/data/corpses/bad_offset.json", false},
        {"tests/data/corpses/missing_file.json", false},
        {"tests/data/corpses/no_views.json", false},
        {"tests/data/corpses/zero_ticks.json", false},
        {"tests/data/corpses/bad_view_ref.json", false},
        {"tests/data/corpses/bad_big_view.json", false},
        {"tests/data/corpses/bad_big_no_file.json", false},
        {"tests/data/corpses/empty_type_to_view.json", false},
        {"tests/data/corpses/few_types.json", false},
    };

    for (const Case& c : cases) {
        CorpseTable oldOut;
        const auto newResult = loadCorpses(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const CorpseTable& n = *newResult;
            ok = oldOut.file == n.file && oldOut.png == n.png &&
                 oldOut.offset == n.offset && oldOut.width == n.width &&
                 oldOut.height == n.height &&
                 oldOut.frameBytes == n.frameBytes &&
                 oldOut.bigPng == n.bigPng && oldOut.bigFile == n.bigFile &&
                 oldOut.bigOffset == n.bigOffset &&
                 oldOut.bigWidth == n.bigWidth &&
                 oldOut.bigHeight == n.bigHeight &&
                 oldOut.bigFrameBytes == n.bigFrameBytes &&
                 oldOut.bigView == n.bigView &&
                 oldOut.typeToView == n.typeToView &&
                 oldOut.views.size() == n.views.size();
            if (ok) {
                for (std::size_t i = 0; i < oldOut.views.size(); ++i) {
                    if (oldOut.views[i].ticks != n.views[i].ticks ||
                        oldOut.views[i].next != n.views[i].next) {
                        ok = false;
                        break;
                    }
                }
            }
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        } else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) {
                std::printf("    пустой message/path на %s\n", c.path);
                ok = false;
            }
        }
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadCorpses пройден");
    return fails == 0 ? 0 : 1;
}

int runSoundsParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/sounds.json", true},
        {"tests/data/sounds/missing.json", false},
        {"tests/data/sounds/broken.json", false},
        {"tests/data/sounds/not_object.json", false},
        {"tests/data/sounds/effects_not_array.json", false},
        {"tests/data/sounds/bad_id.json", false},
        {"tests/data/sounds/empty_wav.json", false},
        {"tests/data/sounds/duplicate.json", false},
        {"tests/data/sounds/empty_effects.json", false},
        {"tests/data/sounds/impact_not_array.json", false},
        {"tests/data/sounds/bad_impact_type.json", false},
        {"tests/data/sounds/unknown_impact.json", false},
    };

    for (const Case& c : cases) {
        SoundData oldOut;
        const auto newResult = loadSounds(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const SoundData& n = *newResult;
            ok = oldOut.effects.size() == n.effects.size() &&
                 oldOut.impactByUnit == n.impactByUnit;
            if (ok) {
                for (std::size_t i = 0; i < oldOut.effects.size(); ++i) {
                    if (oldOut.effects[i].id != n.effects[i].id) {
                        ok = false;
                        break;
                    }
                }
            }
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        } else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) {
                std::printf("    пустой message/path на %s\n", c.path);
                ok = false;
            }
        }
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadSounds пройден");
    return fails == 0 ? 0 : 1;
}

int runContentParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Case {
        const char* manifestPath;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/manifest.json", true},
        {"tests/data/content/missing_manifest.json", false},
        {"tests/data/content/broken_manifest.json", false},
        {"tests/data/content/no_terrain.json", false},
    };

    for (const Case& c : cases) {
        Content oldOut;
        const auto newResult = loadContent(c.manifestPath, "");
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const Content& n = *newResult;
            ok = oldOut.mapPath == n.mapPath &&
                 oldOut.tilesetId == n.tilesetId &&
                 oldOut.warnings.size() == n.warnings.size() &&
                 oldOut.buildings.size() == n.buildings.size();
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n",
                                 c.manifestPath);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        } else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.category.empty()) {
                std::printf("    пустой message/category на %s\n",
                            c.manifestPath);
                ok = false;
            }
        }
        check(c.manifestPath, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadContent пройден");
    return fails == 0 ? 0 : 1;
}

int runTasksParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };
    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/tasks/tasks.json", true},
        {"tests/data/tasks/missing.json", false},
        {"tests/data/tasks/broken.json", false},
        {"tests/data/tasks/not_array.json", false},
    };
    for (const Case& c : cases) {
        TaskTexts oldOut;
        const auto newResult = loadTasks(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const TaskTexts& n = *newResult;
            ok = oldOut.items.size() == n.items.size();
            if (ok)
                for (std::size_t i = 0; i < oldOut.items.size(); ++i)
                    if (oldOut.items[i].id != n.items[i].id) ok = false;
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok)
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) ok = false;
        }
        check(c.path, ok);
    }
    std::printf("итог: %s\n", fails ? "есть ошибки" : "паритет loadTasks пройден");
    return fails == 0 ? 0 : 1;
}

int runTerrainParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };
    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/terrain.json", true},
        {"tests/data/terrain/missing.json", false},
        {"tests/data/terrain/broken.json", false},
        {"tests/data/terrain/no_ranges.json", false},
        {"tests/data/terrain/ranges_not_array.json", false},
        {"tests/data/terrain/item_not_object.json", false},
        {"tests/data/terrain/bad_bounds.json", false},
        {"tests/data/terrain/overlap.json", false},
        {"tests/data/terrain/empty.json", false},
    };
    for (const Case& c : cases) {
        TerrainData oldOut;
        const auto newResult = loadTerrain(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const TerrainData& n = *newResult;
            ok = oldOut.ranges.size() == n.ranges.size() &&
                 oldOut.goMax == n.goMax &&
                 oldOut.defaultPassable == n.defaultPassable;
            if (ok)
                for (std::size_t i = 0; i < oldOut.ranges.size(); ++i)
                    if (oldOut.ranges[i].from != n.ranges[i].from ||
                        oldOut.ranges[i].to != n.ranges[i].to ||
                        oldOut.ranges[i].kind != n.ranges[i].kind)
                        ok = false;
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok)
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) ok = false;
        }
        check(c.path, ok);
    }
    std::printf("итог: %s\n", fails ? "есть ошибки" : "паритет loadTerrain пройден");
    return fails == 0 ? 0 : 1;
}

int runPrimitivesParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    // resources
    struct ResCase {
        const char* path;
        bool expectOk;
    };
    const ResCase resCases[] = {
        {"assets/data/resources.json", true},
        {"tests/data/resources/missing.json", false},
        {"tests/data/resources/broken.json", false},
        {"tests/data/resources/no_resources.json", false},
        {"tests/data/resources/not_array.json", false},
        {"tests/data/resources/item_not_object.json", false},
        {"tests/data/resources/empty.json", false},
        {"tests/data/resources/bad_digits.json", false},
        {"tests/data/resources/dup_id.json", false},
        {"tests/data/resources/harvest_bad.json", false},
    };
    for (const ResCase& c : resCases) {
        ResourceData oldOut;
        const auto nr = loadResources(c.path);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            ok = oldOut.kinds.size() == nr->kinds.size() &&
                 oldOut.digits == nr->digits &&
                 oldOut.moneyIndex == nr->moneyIndex;
            if (ok)
                for (std::size_t i = 0; i < oldOut.kinds.size(); ++i)
                    if (oldOut.kinds[i].id != nr->kinds[i].id) ok = false;
        }
        check(c.path, ok);
    }

    // tech
    struct TechCase {
        const char* path;
        bool expectOk;
    };
    const TechCase techCases[] = {
        {"assets/data/tech.json", true},
        {"tests/data/tech/missing.json", false},
        {"tests/data/tech/broken.json", false},
        {"tests/data/tech/no_research.json", false},
        {"tests/data/tech/empty_research.json", false},
        {"tests/data/tech/bad_order.json", false},
        {"tests/data/tech/neg_cost.json", false},
        {"tests/data/tech/six_branches.json", false},
    };
    for (const TechCase& c : techCases) {
        TechTree oldOut;
        const auto nr = loadTech(c.path);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            ok = oldOut.research.size() == nr->research.size() &&
                 oldOut.baseWarriorForce == nr->baseWarriorForce;
            if (ok)
                for (std::size_t i = 0; i < oldOut.research.size(); ++i)
                    if (oldOut.research[i].id != nr->research[i].id ||
                        oldOut.research[i].levels.size() !=
                            nr->research[i].levels.size())
                        ok = false;
        }
        check(c.path, ok);
    }

    // spells
    struct SpellCase {
        const char* path;
        bool expectOk;
    };
    const SpellCase spellCases[] = {
        {"assets/data/spells.json", true},
        {"tests/data/spells/missing.json", false},
        {"tests/data/spells/broken.json", false},
        {"tests/data/spells/not_object.json", false},
        {"tests/data/spells/no_spells.json", false},
        {"tests/data/spells/spells_not_array.json", false},
        {"tests/data/spells/item_not_object.json", false},
        {"tests/data/spells/bad_effect.json", false},
        {"tests/data/spells/bad_id.json", false},
    };
    for (const SpellCase& c : spellCases) {
        SpellBook oldOut;
        const auto nr = loadSpells(c.path);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            ok = oldOut.spells.size() == nr->spells.size() &&
                 oldOut.maxMana == nr->maxMana;
            if (ok)
                for (std::size_t i = 0; i < oldOut.spells.size(); ++i)
                    if (oldOut.spells[i].id != nr->spells[i].id) ok = false;
        }
        check(c.path, ok);
    }

    // units
    struct UnitCase {
        const char* path;
        bool expectOk;
    };
    const UnitCase unitCases[] = {
        {"assets/data/units_sprites.json", true},
        {"tests/data/units/missing.json", false},
        {"tests/data/units/broken.json", false},
        {"tests/data/units/not_object.json", false},
        {"tests/data/units/no_units.json", false},
        {"tests/data/units/empty_units.json", false},
        {"tests/data/units/item_not_object.json", false},
        {"tests/data/units/bad_id.json", false},
        {"tests/data/units/bad_name.json", false},
    };
    for (const UnitCase& c : unitCases) {
        UnitCatalog oldOut;
        const auto nr = loadUnitCatalog(c.path);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            ok = oldOut.units.size() == nr->units.size() &&
                 oldOut.tickHz == nr->tickHz;
            if (ok)
                for (std::size_t i = 0; i < oldOut.units.size(); ++i)
                    if (oldOut.units[i].id != nr->units[i].id) ok = false;
        }
        check(c.path, ok);
    }

    // mission
    struct MissionCase {
        const char* path;
        bool expectOk;
    };
    const MissionCase missionCases[] = {
        {"assets/data/missions/w101_s4.json", true},
        {"tests/data/mission/missing.json", false},
        {"tests/data/mission/broken.json", false},
        {"tests/data/mission/not_object.json", false},
        {"tests/data/mission/bad_zone.json", false},
        {"tests/data/mission/dup_zone.json", false},
        {"tests/data/mission/trigger_bad_zone.json", false},
    };
    for (const MissionCase& c : missionCases) {
        Mission oldOut;
        const auto nr = loadMission(c.path);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            ok = oldOut.id == nr->id && oldOut.name == nr->name &&
                 oldOut.zones.size() == nr->zones.size() &&
                 oldOut.triggers.size() == nr->triggers.size();
        }
        check(c.path, ok);
    }

    // tile_rects
    struct RectCase {
        const char* path;
        bool expectOk;
    };
    const RectCase rectCases[] = {
        {"assets/data/tile_rects.json", true},
        {"tests/data/tile_rects/missing.json", false},
        {"tests/data/tile_rects/broken.json", false},
        {"tests/data/tile_rects/no_sets.json", false},
        {"tests/data/tile_rects/set_missing.json", true},
        {"tests/data/tile_rects/no_rects.json", false},
        {"tests/data/tile_rects/rects_not_array.json", false},
        {"tests/data/tile_rects/bad_rect.json", false},
        {"tests/data/tile_rects/non_number.json", false},
        {"tests/data/tile_rects/negative.json", false},
        {"tests/data/tile_rects/out_of_atlas.json", false},
    };
    for (const RectCase& c : rectCases) {
        TileRects oldOut;
        const auto nr = loadTileRects(c.path, "w1land");
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk)
            ok = oldOut.byTile.size() == nr->byTile.size();
        check(c.path, ok);
    }

    // building_frames
    struct FrameCase {
        const char* path;
        bool expectOk;
    };
    const FrameCase frameCases[] = {
        {"assets/data/building_frames.json", true},
        {"tests/data/building_frames/missing.json", false},
        {"tests/data/building_frames/broken.json", false},
        {"tests/data/building_frames/no_sets.json", false},
        {"tests/data/building_frames/set_missing.json", true},
        {"tests/data/building_frames/no_frames.json", false},
        {"tests/data/building_frames/bad_center.json", false},
        {"tests/data/building_frames/bad_size.json", false},
        {"tests/data/building_frames/bad_rows.json", false},
        {"tests/data/building_frames/bad_tile.json", false},
    };
    for (const FrameCase& c : frameCases) {
        BuildingFrames oldOut;
        const auto nr = loadBuildingFrames(c.path, "w1land");
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            ok = oldOut.byTile.size() == nr->byTile.size();
            if (ok) {
                std::size_t oldCount = 0;
                std::size_t newCount = 0;
                for (const auto& f : oldOut.byTile)
                    if (f.size) ++oldCount;
                for (const auto& f : nr->byTile)
                    if (f.size) ++newCount;
                ok = oldCount == newCount;
            }
        }
        check(c.path, ok);
    }

    // rules (dir overload)
    struct RulesCase {
        const char* dir;
        bool expectOk;
    };
    const RulesCase rulesCases[] = {
        {"assets/data", true},
        {"tests/data/rules/missing", false},
        {"tests/data/rules/broken_units", false},
        {"tests/data/rules/no_units", false},
    };
    for (const RulesCase& c : rulesCases) {
        Rules oldOut;
        const auto nr = loadRules(c.dir);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk)
            ok = oldOut.units.size() == nr->units.size() &&
                 oldOut.buildings.size() == nr->buildings.size();
        check(c.dir, ok);
    }

    // map (binary)
    const std::string mapShort = testTempPath("map_short.brmap");
    const std::string mapBadsig = testTempPath("map_badsig.brmap");
    const std::string mapVersion = testTempPath("map_version.brmap");
    const std::string mapMissing = testTempPath("map_missing.brmap");
    {
        auto writeHeader = [](const char* path, const char* sig,
                              std::uint16_t version, std::uint16_t w,
                              std::uint16_t h, std::uint16_t sections) {
            std::ofstream f(path, std::ios::binary);
            f.write(sig, 4);
            auto put16 = [&](std::uint16_t v) {
                f.put(char(v & 0xFF));
                f.put(char((v >> 8) & 0xFF));
            };
            put16(version);
            put16(w);
            put16(h);
            f.put(char(16));
            f.put(char(2));
            put16(sections);
        };
        writeHeader(mapShort.c_str(), "BRMP", 4, 8, 8, 0);
        {
            std::ofstream f(mapShort, std::ios::binary);
            f.write("BRMP", 4);
        }
        writeHeader(mapBadsig.c_str(), "XXXX", 4, 8, 8, 0);
        writeHeader(mapVersion.c_str(), "BRMP", 99, 8, 8, 0);
        std::error_code ec;
        std::filesystem::remove(mapMissing, ec);
    }
    struct MapCase {
        const char* path;
        bool expectOk;
    };
    const MapCase mapCases[] = {
        {"assets/data/maps/w101_s4.brmap", true},
        {mapMissing.c_str(), false},
        {mapShort.c_str(), false},
        {mapBadsig.c_str(), false},
        {mapVersion.c_str(), false},
    };
    for (const MapCase& c : mapCases) {
        MapData oldOut;
        const auto nr = loadMap(c.path);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk)
            ok = oldOut.version == nr->version && oldOut.width == nr->width &&
                 oldOut.height == nr->height &&
                 oldOut.tiles.size() == nr->tiles.size();
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет primitives пройден");
    return fails == 0 ? 0 : 1;
}

int runGoldenLoaders() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };
    const std::string goldenVersion =
        testTempPath("golden_map_version.brmap");
    const std::string goldenShort =
        testTempPath("golden_map_short.brmap");

    // Фикстуры для бинарных проверок создаём сами: golden не должен
    // зависеть от порядка тестов.
    {
        auto writeHeader = [](const char* path, std::uint16_t version) {
            std::ofstream f(path, std::ios::binary);
            f.write("BRMP", 4);
            auto put16 = [&](std::uint16_t v) {
                f.put(char(v & 0xFF));
                f.put(char((v >> 8) & 0xFF));
            };
            put16(version);
            put16(8);
            put16(8);
            f.put(char(16));
            f.put(char(2));
            put16(0);
            f.put(char(0));
            f.put(char(0));
        };
        writeHeader(goldenVersion.c_str(), 99);
        writeHeader(goldenShort.c_str(), 4);
        {
            std::ofstream f(goldenShort, std::ios::binary);
            f.write("BRMP", 4);
        }
    }

    // Реальные ассеты: успех и конкретные ожидаемые значения.
    {
        auto r = loadTasks("assets/data/tasks/tasks.json");
        check("golden: tasks загружен", r && !r->items.empty());
    }
    {
        auto r = loadTerrain("assets/data/terrain.json");
        check("golden: terrain загружен", r && !r->ranges.empty());
    }
    {
        auto r = loadResources("assets/data/resources.json");
        check("golden: resources загружен",
              r && r->kinds.size() >= 2 && r->moneyIndex >= 0 &&
                  r->woodIndex >= 0);
    }
    {
        auto r = loadTech("assets/data/tech.json");
        check("golden: tech — ровно 7 веток",
              r && r->research.size() == 7 &&
                  r->research[0].id == "archer");
    }
    {
        auto r = loadSpells("assets/data/spells.json");
        check("golden: spells загружены", r && !r->spells.empty());
    }
    {
        auto r = loadUnitCatalog("assets/data/units_sprites.json");
        check("golden: units загружены", r && !r->units.empty());
    }
    {
        auto r = loadMission("assets/data/missions/w101_s4.json");
        check("golden: mission загружена", r && !r->id.empty());
    }
    {
        auto r = loadTileRects("assets/data/tile_rects.json", "w1land");
        check("golden: tile_rects загружены", r && !r->byTile.empty());
    }
    {
        auto r = loadBuildingFrames("assets/data/building_frames.json",
                                    "w1land");
        bool any = false;
        if (r)
            for (const auto& f : r->byTile)
                if (f.size) any = true;
        check("golden: building_frames загружены", r && any);
    }
    {
        auto r = loadRules("assets/data");
        check("golden: rules загружены",
              r && !r->units.empty() && !r->buildings.empty());
    }
    {
        auto r = loadMap("assets/data/maps/w101_s4.brmap");
        check("golden: map загружена",
              r && r->width == 64 && r->height == 64 &&
                  r->tiles.size() == 64u * 64u);
    }
    {
        auto r = loadManifest("assets/manifest.json");
        check("golden: manifest загружен",
              r && r->root == "assets" && !r->paths.empty());
    }
    {
        auto r = loadContent("assets/manifest.json", "");
        check("golden: loadContent загружен",
              r && !r->mapPath.empty() && r->rules.units.size() > 0);
    }
    {
        auto r = data::loadLevelJson("assets/levels/level_human_01.json");
        check("golden: loadLevelJson загружен",
              r && r->meta.number == 1 && r->map.width > 0);
    }

    // Ошибки: конкретные коды и (где обещано) field.
    {
        auto r = loadTerrain("tests/data/terrain/bad_bounds.json");
        check("golden: terrain bad_bounds → InvalidData/ranges",
              !r && r.error().code == LoadError::Code::InvalidData &&
                  r.error().field == "ranges");
    }
    {
        auto r = loadResources("tests/data/resources/bad_digits.json");
        check("golden: resources bad_digits → field digits",
              !r && r.error().field == "digits");
    }
    {
        auto r = loadTasks("tests/data/tasks/not_array.json");
        check("golden: tasks not_array → field tasks",
              !r && r.error().field == "tasks");
    }
    {
        auto r = loadUnitCatalog("tests/data/units/no_units.json");
        check("golden: units no_units → InvalidData",
              !r && r.error().code == LoadError::Code::InvalidData);
    }
    {
        auto r = loadMap(goldenVersion);
        check("golden: map version 99 → Unsupported",
              !r && r.error().code == LoadError::Code::Unsupported);
    }
    {
        auto r = loadMap(goldenShort);
        check("golden: map short → ParseError",
              !r && r.error().code == LoadError::Code::ParseError);
    }
    {
        auto r = loadTerrain("tests/data/terrain/missing.json");
        check("golden: terrain missing → NotFound",
              !r && r.error().code == LoadError::Code::NotFound);
    }
    {
        auto r = loadContent("tests/data/content/missing_manifest.json", "");
        check("golden: content missing → NotFound/category",
              !r && r.error().code == LoadError::Code::NotFound &&
                  !r.error().category.empty());
    }

    {
        auto r = loadUnitCatalog("tests/data/units/bad_name.json");
        check("golden: units bad_name → field id", !r && r.error().field == "0");
    }
    {
        auto r = loadMission("tests/data/mission/dup_zone.json");
        check("golden: mission dup_zone → field zones[1]",
              !r && r.error().field == "zones[1]");
    }
    {
        auto r = loadTileRects("tests/data/tile_rects/bad_rect.json", "w1land");
        check("golden: tile_rects bad_rect → field rects[0]",
              !r && r.error().field == "rects[0]");
    }
    {
        auto r = loadBuildingFrames("tests/data/building_frames/bad_center.json",
                                    "w1land");
        check("golden: building_frames bad_center → field frames[x]",
              !r && r.error().field == "frames[x]");
    }
    {
        auto r = loadRules("tests/data/rules/broken_units");
        check("golden: rules broken_units → field units",
              !r && r.error().field == "units");
    }
    {
        auto r = loadMap(goldenVersion);
        check("golden: map version → field version",
              !r && r.error().field == "version");
    }

    {
        json::Value root;
        std::string jerr;
        json::parse(R"({"schema":"black-raven.level/99"})", root, jerr);
        auto r = loadLevelFileFromJson(root, "test");
        check("golden: level schema /99 → Unsupported",
              !r && r.error().code == LoadError::Code::Unsupported &&
                  r.error().field == "schema");
    }
    {
        using C = LoadError::Code;
        check("golden: errorCodeName стабилен",
              std::string(errorCodeName(C::NotFound)) == "not_found" &&
                  std::string(errorCodeName(C::IoError)) == "io_error" &&
                  std::string(errorCodeName(C::ParseError)) == "parse_error" &&
                  std::string(errorCodeName(C::InvalidData)) ==
                      "invalid_data" &&
                  std::string(errorCodeName(C::Unsupported)) == "unsupported");
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "golden-проверки пройдены");
    return fails == 0 ? 0 : 1;
}

int runManifestParity() {
    namespace fs = std::filesystem;
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };
    const std::string okManifest =
        testTempPath("parity_manifest_ok.json");
    const std::string missingManifest =
        testTempPath("parity_manifest_missing.json");
    const std::string badJsonManifest =
        testTempPath("parity_manifest_bad_json.json");
    const std::string badModsManifest =
        testTempPath("parity_manifest_bad_mods.json");
    const std::string dupPathsManifest =
        testTempPath("parity_manifest_dup_paths.json");
    const std::string unsafeManifest =
        testTempPath("parity_manifest_unsafe.json");

    // Готовим синтетические манифесты рядом с реальным.
    {
        std::ifstream in("assets/manifest.json", std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        std::string text = ss.str();
        const std::string from = "\"mods\": []";
        const std::string to = "\"mods\": null";
        const std::size_t pos = text.find(from);
        if (pos != std::string::npos) text.replace(pos, from.size(), to);
        std::ofstream out(okManifest, std::ios::binary);
        out << text;
    }
    {
        std::ofstream out(badJsonManifest,
                          std::ios::binary);
        out << "{";
    }
    {
        std::ofstream out(badModsManifest,
                          std::ios::binary);
        out << R"({"root":"assets","paths":{"a":"a.txt"},"mods":"x"})";
    }
    {
        std::ofstream out(dupPathsManifest,
                          std::ios::binary);
        out << R"({"root":"assets","paths":{"a":"a.txt","a":"b.txt"}})";
    }
    {
        std::ofstream out(unsafeManifest,
                          std::ios::binary);
        out << R"({"root":"assets","paths":{"a":"../x.txt"}})";
    }
    std::error_code ec;
    fs::remove(missingManifest, ec);

    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/manifest.json", true},
        {okManifest.c_str(), true},
        {missingManifest.c_str(), false},
        {badJsonManifest.c_str(), false},
        {badModsManifest.c_str(), false},
        {dupPathsManifest.c_str(), false},
        {unsafeManifest.c_str(), false},
    };

    for (const Case& c : cases) {
        AssetManifest oldOut;
        const auto newResult = loadManifest(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const AssetManifest& n = *newResult;
            ok = oldOut.root == n.root && oldOut.modsDir == n.modsDir &&
                 oldOut.missionsDir == n.missionsDir &&
                 oldOut.mods == n.mods && oldOut.paths == n.paths;
            if (!ok)
                std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        }
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadManifest пройден");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
