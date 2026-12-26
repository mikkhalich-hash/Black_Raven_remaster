#pragma once

#include <string>
#include <vector>

namespace re {

// Полный текстовый редактор любых оставшихся JSON-ресурсов. Файл
// проверяется синтаксическим JSON-парсером; после записи сохраняются
// исходные отступы и порядок ключей, поскольку редактируется сам текст.
class JsonTextDocument {
public:
    bool load(const std::string& assetsRoot, std::string& error);
    bool open(int index, std::string& error);
    bool reopenCurrent(std::string& error);
    bool save(std::string& error);
    bool dirty() const;
    bool validate(std::string& error) const;
    std::string text() const;

    int fileIndex = 0;
    std::vector<std::string> paths;
    std::vector<std::string> labels;
    std::string assetsRoot;
    std::string path;
    std::string savedText;
    std::vector<char> buffer;

};

}  // namespace re
