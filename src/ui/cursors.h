#pragma once

#include "core/assets.h"

namespace br {

enum class CursorKind {
    Default = 0,
    Select = 1,
    Attack = 2,
    Move = 3,
    Harvest = 4,
    Repair = 5,
    Spell = 6,
    Invalid = 7,
    Count = 8
};

// Загружает набор пиксель-арт курсоров из assets/sprites/cursors/*.png
// и сразу активирует CursorKind::Default.
void initCursors(const AssetManifest* manifest = nullptr);

// Переключает активный курсор (с откатом на Default, если файл не загружен).
void setCursor(CursorKind kind);

// Возвращает системный курсор и освобождает память.
void shutdownCursors();

}  // namespace br
