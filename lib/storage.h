#pragma once

#include <iosfwd>

#include "arg_parser.h"

namespace hamarc {

// Выполняет выбранную операцию с архивом.
// Выводит результат в output, при ошибке выбрасывает исключение.
void Run(const Options& options, std::ostream& output);

}  // namespace hamarc
