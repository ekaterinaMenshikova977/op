#include "arg_parser.h"

#include <stdexcept>
#include <string>

namespace hamarc {

Action GetAction(const std::string& arg) {
  if (arg == "-c" || arg == "--create") {
    return Action::kCreate;
  }

  if (arg == "-l" || arg == "--list") {
    return Action::kList;
  }

  if (arg == "-x" || arg == "--extract") {
    return Action::kExtract;
  }

  if (arg == "-a" || arg == "--append") {
    return Action::kAppend;
  }

  if (arg == "-d" || arg == "--delete") {
    return Action::kDelete;
  }

  if (arg == "-A" || arg == "--concatenate") {
    return Action::kConcatenate;
  }

  throw std::runtime_error("Неизвестная команда: " + arg);
}

void CheckOptions(const Options& options, bool has_order) {
  if (options.archive_.empty() || options.action_ == Action::kNone) {
    throw std::runtime_error("Укажите операцию и имя архива через -f");
  }

  if (options.action_ == Action::kList && !options.files_.empty()) {
    throw std::runtime_error("Для списка не нужно указывать имена файлов");
  }

  if (options.action_ == Action::kConcatenate && options.files_.size() < 2) {
    throw std::runtime_error("Для объединения нужны хотя бы два архива");
  }

  if (options.action_ != Action::kList && options.action_ != Action::kExtract &&
      options.files_.empty()) {
    throw std::runtime_error("Укажите хотя бы один файл");
  }

  if (has_order && options.action_ != Action::kCreate &&
      options.action_ != Action::kAppend) {
    throw std::runtime_error(
        "--order допускается только при создании и добавлении");
  }

  if (options.strict_ && options.action_ != Action::kExtract) {
    throw std::runtime_error("--strict допускается только при извлечении");
  }
}

void SetArchive(Options& options, const std::string& path) {
  if (!options.archive_.empty()) {
    throw std::runtime_error("Имя архива указано несколько раз");
  }

  if (path.empty()) {
    throw std::runtime_error("Не указано имя архива");
  }

  options.archive_ = path;
}

Options ParseArgs(int argc, char** argv) {
  Options options;
  bool has_order = false;
  bool names_only = false;

  for (int i = 1; i < argc; i++) {
    std::string arg = argv[i];

    if (names_only || arg[0] != '-') {
      options.files_.push_back(arg);
    } else if (arg == "--") {
      names_only = true;
    } else if (arg == "-f" || arg == "--file") {
      i++;

      if (i >= argc) {
        throw std::runtime_error("Не указано имя архива");
      }

      SetArchive(options, argv[i]);
    } else if (arg.substr(0, 7) == "--file=") {
      SetArchive(options, arg.substr(7));
    } else if (arg == "--order=high" || arg == "--order=low") {
      if (has_order) {
        throw std::runtime_error("Порядок кодирования указан несколько раз");
      }

      has_order = true;
      options.high_first_ = (arg == "--order=high");
    } else if (arg == "--strict") {
      options.strict_ = true;
    } else {
      Action action = GetAction(arg);

      if (options.action_ != Action::kNone) {
        throw std::runtime_error("Можно указать только одну операцию");
      }

      options.action_ = action;
    }
  }

  CheckOptions(options, has_order);

  return options;
}

}  // namespace hamarc
