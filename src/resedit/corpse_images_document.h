#pragma once

#include <string>

#include "resedit/palette.h"
#include "resedit/tile_document.h"

namespace re {

class CorpseImagesDocument {
public:
    bool load(const std::string& assetsRoot, std::string& error);
    bool save(std::string& error);
    bool dirty() const;
    bool paintBrush(int imageIndex, int px, int py, Color color, int size);

    RgbaImage images[2];
    std::string paths[2];
    bool imageDirty[2] = {false, false};
    std::string assetsRoot;

private:
    bool loaded = false;
};

}  // namespace re
