// editor/autosave — черновик несохранённой работы в отдельном каталоге.
#pragma once

#include <string>

#include "editor/document.h"

namespace ed {

struct AutosaveInfo {
    bool exists = false;
    std::string mapPath;
    std::string outPath;
    std::string missionPath;
};

std::string defaultAutosaveDirectory();
bool hasAutosave(const std::string& directory, AutosaveInfo* info = nullptr);
bool writeAutosave(const EditorDocument& doc, const std::string& directory,
                   std::string* error = nullptr);
bool readAutosave(EditorDocument& doc, const std::string& directory,
                  std::string* error = nullptr);
void clearAutosave(const std::string& directory);

}  // namespace ed
