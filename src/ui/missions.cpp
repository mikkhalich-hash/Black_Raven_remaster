// ui/missions — выбор миссии: реализация.
//
// Подробное описание — в ui/missions.h.
#include "ui/ui_config.h"
#include "ui/missions.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>

#include "core/mission.h"
#include "data/level_json.h"

namespace br {

namespace {

constexpr const char* kMissionsDir = "assets/data/missions";
constexpr const char* kMapsDir = "assets/data/maps";
constexpr float kRowW = 520.0f;
constexpr float kRowH = 26.0f;
constexpr float kRowGap = 5.0f;

int campaignRank(const MissionEntry& e) {
    if (e.campaign == "human") return 0;
    if (e.campaign == "kung") return 1;
    return 2;
}

bool missionLess(const MissionEntry& a, const MissionEntry& b) {
    const int ra = campaignRank(a);
    const int rb = campaignRank(b);
    if (ra != rb) return ra < rb;
    if (ra < 2) {
        if (a.number != b.number) return a.number < b.number;
    }
    return a.id < b.id;
}

bool inside(const SDL_FRect& r, float x, float y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

// Подпись для показа: в оригинальном шрифте нет «w» и «_», поэтому
// w101_s4 показываем как 101-4.
std::string sanitize(std::string s) {
    if (!s.empty() && (s[0] == 'w' || s[0] == 'W')) s.erase(0, 1);
    for (char& c : s)
        if (c == '_') c = '-';
    return s;
}

// Первая видимая строка, чтобы выбранная помещалась на экране.
std::size_t scrollFor(int sel, std::size_t count) {
    const int visible = kMissionVisibleRows;
    if (int(count) <= visible) return 0;
    int s = 0;
    if (sel >= visible) s = sel - visible + 1;
    const int maxScroll = int(count) - visible;
    return std::size_t(SDL_clamp(s, 0, maxScroll));
}

}  // namespace

std::vector<MissionEntry> listMissions(const AssetManifest* manifest) {
    std::vector<MissionEntry> out;

    // Сначала кампания ремастера: JSON-уровни (с учётом модов).
    {
        std::vector<LevelFile> levels;
        const std::string err =
            manifest ? data::scanLevels(*manifest, levels)
                     : data::scanLevels("assets/levels", levels);
        if (err.empty()) {
            for (const LevelFile& lf : levels) {
                MissionEntry entry;
                entry.id = std::string(lf.campaign) + "_" +
                           std::to_string(lf.number);
                const std::string who =
                    lf.campaign == "human" ? "люди" : "кунги";
                const std::string num =
                    (lf.number < 10 ? "0" : "") + std::to_string(lf.number);
                entry.name = who + " " + num + ": " + sanitize(lf.name);
                entry.mapPath = lf.path;
                entry.campaign = lf.campaign;
                entry.number = lf.number;
                out.push_back(std::move(entry));
            }
        }
    }

    std::error_code ec;
    const std::vector<std::string> missionDirs =
        manifest ? resolveAssetDirs(*manifest, "data/missions")
                 : std::vector<std::string>{kMissionsDir};
    for (const std::string& dir : missionDirs) {
        if (!std::filesystem::is_directory(dir, ec)) continue;
        for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
            if (!e.is_regular_file()) continue;
            const std::string path(reinterpret_cast<const char*>(
                e.path().u8string().c_str()));
            if (path.size() < 5 ||
                path.substr(path.size() - 5) != ".json")
                continue;
            auto missionR = loadMission(path);
            if (!missionR) continue;
            const Mission& m = *missionR;
            if (m.id.empty()) continue;
            MissionEntry entry;
            entry.id = m.id;
            entry.name = m.name.empty() ? m.id : m.name;
            entry.mapPath =
                manifest
                    ? resolveRelativeAsset(*manifest,
                                           "data/maps/" + m.id + ".brmap")
                    : (std::string(kMapsDir) + "/" + m.id + ".brmap");
            bool replaced = false;
            for (MissionEntry& ex : out) {
                if (ex.id == entry.id) {
                    ex = std::move(entry);
                    replaced = true;
                    break;
                }
            }
            if (!replaced) out.push_back(std::move(entry));
        }
    }
    std::sort(out.begin(), out.end(), missionLess);
    return out;
}

std::vector<MissionEntry> listCampaignMissions(const AssetManifest* manifest) {
    std::vector<MissionEntry> out = listMissions(manifest);
    out.erase(std::remove_if(out.begin(), out.end(),
                             [](const MissionEntry& e) {
                                 return e.campaign.empty();
                             }),
              out.end());
    return out;
}

std::vector<SDL_FRect> missionRowRects(std::size_t count, std::size_t scroll) {
    std::vector<SDL_FRect> rects;
    const float x0 = (float(kWidth) - kRowW) / 2.0f;
    float y = float(kHeight) * 0.20f;
    for (std::size_t i = scroll;
         i < count && rects.size() < std::size_t(kMissionVisibleRows); ++i) {
        rects.push_back(SDL_FRect{x0, y, kRowW, kRowH});
        y += kRowH + kRowGap;
    }
    return rects;
}

void drawMissionSelect(SDL_Renderer* ren, br::FontAtlas& font,
                       const std::vector<MissionEntry>& list, int sel,
                       std::size_t scroll) {
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    const int titleScale = 2;
    const std::string title = "МИССИИ";
    const int tw = font.textWidth(title, titleScale);
    font.draw(ren, (float(kWidth) - float(tw)) / 2.0f, kHeight * 0.08f,
              titleScale, title, SDL_Color{255, 220, 60, 255});

    const std::vector<SDL_FRect> rows = missionRowRects(list.size(), scroll);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const std::size_t idx = scroll + i;
        if (idx >= list.size()) break;
        const SDL_FRect& row = rows[i];
        const bool cur = int(idx) == sel;
        if (cur) {
            SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
            SDL_RenderFillRect(ren, &row);
        }
        const SDL_Color c = cur ? SDL_Color{0, 0, 0, 255}
                                : SDL_Color{230, 230, 230, 255};
        const std::string id = sanitize(list[idx].id);
        const int iw = font.textWidth(id, 1);
        const float maxNameW =
            (row.x + row.w - 8.0f - float(iw) - 10.0f) - (row.x + 8.0f);
        const std::string name =
            font.fitText(sanitize(list[idx].name), maxNameW, 1, 4);
        font.draw(ren, row.x + 8.0f, row.y + 9.0f, 1, name, c);
        font.draw(ren, row.x + row.w - 8.0f - float(iw), row.y + 9.0f, 1, id,
                  c);
    }

    // Полоса прокрутки: номер первой строки и подсказка.
    font.draw(ren, float(kWidth) / 2.0f - 200.0f, float(kHeight) * 0.90f, 1,
              "стрелки/колесо: выбор, пробел: начать",
              SDL_Color{150, 150, 150, 255});
    if (list.size() > std::size_t(kMissionVisibleRows)) {
        const std::string pos = std::to_string(int(scroll) + 1) + "/" +
                                std::to_string(list.size());
        const int pw = font.textWidth(pos, 1);
        font.draw(ren, float(kWidth) / 2.0f - float(pw) / 2.0f,
                  float(kHeight) * 0.94f, 1, pos, SDL_Color{120, 120, 120, 255});
    }
}

int runMissionSelect(SDL_Renderer* ren, br::FontAtlas& font,
                     const std::vector<MissionEntry>& list, int current) {
    if (list.empty()) {
        std::printf("миссии: список пуст\n");
        bool wait = true;
        while (wait) {
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) {
                SDL_ConvertEventToRenderCoordinates(ren, &ev);
                if (ev.type == SDL_EVENT_QUIT) return -1;
                if (ev.type == SDL_EVENT_KEY_DOWN ||
                    ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
                    wait = false;
            }
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_RenderClear(ren);
            const std::string t = "МИССИИ";
            const int tw2 = font.textWidth(t, 2);
            font.draw(ren, (float(kWidth) - float(tw2)) / 2.0f,
                      kHeight * 0.30f, 2, t, SDL_Color{255, 220, 60, 255});
            const std::string msg = "нет миссий в data/missions";
            const int mw = font.textWidth(msg, 1);
            font.draw(ren, (float(kWidth) - float(mw)) / 2.0f,
                      kHeight * 0.45f, 1, msg, SDL_Color{230, 230, 230, 255});
            SDL_RenderPresent(ren);
            SDL_Delay(16);
        }
        return -1;
    }

    std::printf("миссии: экран, найдено %zu\n", list.size());
    int sel = (current >= 0 && current < int(list.size())) ? current : 0;
    std::size_t scroll = scrollFor(sel, list.size());
    bool running = true;

    while (running) {
        const std::vector<SDL_FRect> rows = missionRowRects(list.size(), scroll);

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            SDL_ConvertEventToRenderCoordinates(ren, &ev);
            if (ev.type == SDL_EVENT_QUIT) return -1;
            if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
                int s = int(scroll) - int(ev.wheel.y);
                const int maxScroll = std::max(0, int(list.size()) -
                                                      kMissionVisibleRows);
                scroll = std::size_t(SDL_clamp(s, 0, maxScroll));
                const int first = int(scroll);
                const int last = std::min(int(list.size()) - 1,
                                          first + kMissionVisibleRows - 1);
                sel = std::max(first, std::min(sel, last));
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                for (std::size_t i = 0; i < rows.size(); ++i)
                    if (inside(rows[i], ev.motion.x, ev.motion.y))
                        sel = int(scroll + i);
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                for (std::size_t i = 0; i < rows.size(); ++i)
                    if (inside(rows[i], ev.button.x, ev.button.y))
                        return int(scroll + i);
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                const SDL_Scancode sc = ev.key.scancode;
                const int n = int(list.size());
                if (sc == SDL_SCANCODE_ESCAPE) {
                    running = false;
                } else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                    sel = (sel + n - 1) % n;
                    scroll = scrollFor(sel, list.size());
                } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                    sel = (sel + 1) % n;
                    scroll = scrollFor(sel, list.size());
                } else if (sc == SDL_SCANCODE_RETURN ||
                           sc == SDL_SCANCODE_KP_ENTER ||
                           sc == SDL_SCANCODE_SPACE) {
                    return sel;
                }
            }
        }

        drawMissionSelect(ren, font, list, sel, scroll);
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    return -1;
}

}  // namespace br
