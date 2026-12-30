/// @file tmci18n.h
/// @brief Язык пояснений к ошибкам — общий выбор языка консольного ядра (`--lang`).
#pragma once

#include "../qtlite.h"
#include "tmc_about.h"

namespace tmci18n {

inline QString tr(const char *ru, const char *en) { return QString(TmcRussian() ? ru : en); }

} // namespace tmci18n
