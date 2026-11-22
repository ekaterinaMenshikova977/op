#pragma once

#include <string>
#include <vector>

namespace hamarc {

enum class Action {
  kNone,
  kCreate,
  kList,
  kExtract,
  kAppend,
  kDelete,
  kConcatenate
};

struct Options {
  Action action_ = Action::kNone;
  std::string archive_;
  std::vector<std::string> files_;
  bool high_first_ = false;
  bool strict_ = false;
};

// Разбирает аргументы и возвращает настройки.
// При неправильных аргументах выбрасывает исключение.
Options ParseArgs(int argc, char** argv);

}  // namespace hamarc
