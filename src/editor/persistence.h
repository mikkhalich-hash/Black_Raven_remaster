// editor/persistence — атомарное сохранение карты и действующей миссии.
#pragma once

#include <string>

#include "core/content.h"
#include "editor/document.h"

namespace ed {

bool hasMapExtension(const std::string& path);
std::string ensureMapExtension(const std::string& path);

// Проверяет документ, пишет .brmap и, если миссия изменялась и открыта
// в этом же файле, обновляет внешний missions/<id>.json. При ошибке
// документ остаётся dirty, прежние файлы сохраняются атомарной записью.
bool saveDocument(EditorDocument& doc, const br::Content& content,
                  const std::string& rawPath, std::string* error = nullptr);

// Синхронизирует изменённые зоны/триггеры с сырыми секциями 7/8 карты.
void syncMissionSections(EditorDocument& doc);

// Пишет действующее описание миссии (имя, сторона, брифинг, зоны,
// триггеры) в DIR/<mission.id>.json. Формат совместим с core/mission.
bool exportMission(const EditorDocument& doc, const std::string& directory,
                   std::string* outPath = nullptr,
                   std::string* error = nullptr);

// Экспортирует JSON-уровень штатной схемы black-raven.level/1. Номер и
// кампания берутся из Content.levelFile (для .brmap — 1/human или kung).
bool exportLevelJson(const EditorDocument& doc, const br::Content& content,
                     const std::string& directory,
                     std::string* outPath = nullptr,
                     std::string* error = nullptr);

// Пишет комплект для переноса в assets/: maps/<id>.brmap,
// missions/<id>.json, levels/level_<campaign>_<NN>.json.
bool exportCampaignBundle(EditorDocument& doc, const br::Content& content,
                          const std::string& directory,
                          std::string* error = nullptr);

}  // namespace ed
