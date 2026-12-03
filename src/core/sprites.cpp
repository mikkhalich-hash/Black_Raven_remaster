// core/sprites — загрузка листов и выборка пикселей спрайтов юнитов.
//
// Подробное описание формата — в core/sprites.h.
//
// Зависимости: <cstdio>, core/units.h.
// Потокобезопасность: только чтение.
#include "core/sprites.h"
#include "core/assets.h"
#include "core/file_io.h"

#include <cstdio>

namespace br {

std::string loadUnitSheets(const std::string& dir, UnitSheets& out) {
    struct Item {
        const char* name;
        std::vector<std::uint8_t>* dst;
    };
    const Item items[] = {
        {"wshum.dat", &out.hum},
        {"wsorc.dat", &out.orc},
        {"wscreat1.dat", &out.creat1},
        {"wscreat2.dat", &out.creat2},
        {"wgrizold.dat", &out.grizold},
    };

    for (const Item& it : items) {
        const std::string path = dir + "/" + it.name;
        FILE* f = openFileUtf8(path, "rb");
        if (!f) return std::string("не открыть лист спрайтов: ") + path;

        it.dst->clear();
        std::uint8_t chunk[4096];
        std::size_t n;
        while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
            it.dst->insert(it.dst->end(), chunk, chunk + n);
        std::fclose(f);

        if (it.dst->empty())
            return std::string("лист спрайтов пуст: ") + path;
    }
    return {};
}

std::string loadUnitSheets(const AssetManifest& manifest, UnitSheets& out) {
    struct Item {
        const char* asset;
        std::vector<std::uint8_t>* dst;
    };
    const Item items[] = {
        {"units_hum", &out.hum},
        {"units_orc", &out.orc},
        {"units_creat1", &out.creat1},
        {"units_creat2", &out.creat2},
        {"units_grizold", &out.grizold},
    };

    for (const Item& it : items) {
        const std::string path = resolveAsset(manifest, it.asset);
        FILE* f = openFileUtf8(path, "rb");
        if (!f) return std::string("не открыть лист спрайтов: ") + path;

        it.dst->clear();
        std::uint8_t chunk[4096];
        std::size_t n;
        while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
            it.dst->insert(it.dst->end(), chunk, chunk + n);
        std::fclose(f);

        if (it.dst->empty())
            return std::string("лист спрайтов пуст: ") + path;
    }
    return {};
}

const std::vector<std::uint8_t>* sheetByName(const UnitSheets& sheets,
                                             const std::string& name) {
    if (name == "hum") return &sheets.hum;
    if (name == "orc") return &sheets.orc;
    if (name == "creat1") return &sheets.creat1;
    if (name == "creat2") return &sheets.creat2;
    if (name == "grizold") return &sheets.grizold;
    return nullptr;
}

bool unitPixel(const UnitSheets& sheets, const UnitSprite& u, int frame, int x,
               int y) {
    const std::vector<std::uint8_t>* sheet = sheetByName(sheets, u.sheet);
    if (!sheet || sheet->empty()) return false;
    if (x < 0 || x >= u.width || y < 0 || y >= u.height) return false;
    if (frame < 0) frame = 0;
    if (u.frames > 0 && frame >= u.frames) frame %= u.frames;

    const std::size_t base =
        std::size_t(u.offset) + std::size_t(frame) * std::size_t(u.frameBytes);

    // Колонка идёт первой: все её строки, по два байта на строку.
    const int col = x / 8;
    const int bit = x % 8;
    const std::size_t off = base + std::size_t(col) * std::size_t(u.rows * 2) +
                            std::size_t(y) * 2;
    if (off + 1 >= sheet->size()) return false;

    // Пиксели = (маска ^ данные) ^ 0xFF — как в конвертере автора.
    const std::uint8_t v =
        std::uint8_t(((*sheet)[off] ^ (*sheet)[off + 1]) ^ 0xFF);
    return (v & (0x80 >> bit)) != 0;
}

}  // namespace br
