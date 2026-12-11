// core/expected.h — единая точка включения tl::expected.
//
// Зачем отдельный заголовок: если vendored tl::expected когда-нибудь
// начнёт генерировать предупреждения (новая версия компилятора,
// -Wpedantic и т.п.), подавляем их здесь одним pragma, а не размазываем
// по коду. Также это явное место, где мы «принимаем» зависимость.
//
// Зависимости: third_party/tl/expected.hpp.
// Потокобезопасность: не применимо (только типы).
#pragma once

#if defined(__GNUC__) || defined(__clang__)
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Wpedantic"
#  pragma GCC diagnostic ignored "-Wsign-compare"
#endif

#include "tl/expected.hpp"

#if defined(__GNUC__) || defined(__clang__)
#  pragma GCC diagnostic pop
#endif
