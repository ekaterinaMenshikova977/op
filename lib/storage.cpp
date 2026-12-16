#include "storage.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <istream>
#include <limits>
#include <ostream>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>

#include "arg_parser.h"
#include "hamming.h"

namespace hamarc {
namespace {

namespace fs = std::filesystem;

const int kBufferSize = 8192;
const unsigned kMaxName = 255;
const char kMagic[] = "HAF1";

struct Entry {
  std::string name_;
  std::uint64_t size_ = 0;
  bool high_first_ = false;
};

class PendingFile {
 public:
  explicit PendingFile(const fs::path& target)
      : target_(target), directory_(target.string() + ".hamarc-tmp") {
    if (!fs::create_directory(directory_)) {
      throw std::runtime_error("Временная папка уже существует: " +
                               directory_.string());
    }
  }

  PendingFile(const PendingFile&) = delete;
  PendingFile& operator=(const PendingFile&) = delete;

  ~PendingFile() {
    std::error_code error;

    fs::remove(directory_ / "data", error);
    fs::remove(directory_, error);
  }

  fs::path Path() const { return directory_ / "data"; }

  void Commit() { fs::rename(Path(), target_); }

 private:
  fs::path target_;
  fs::path directory_;
};

std::ifstream OpenInput(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);

  if (!input) {
    throw std::runtime_error("Не удалось открыть: " + path.string());
  }

  input.exceptions(std::ios::badbit | std::ios::failbit);

  return input;
}

std::ofstream OpenOutput(const fs::path& path) {
  std::ofstream output(path, std::ios::binary);

  if (!output) {
    throw std::runtime_error("Не удалось записать: " + path.string());
  }

  output.exceptions(std::ios::badbit | std::ios::failbit);

  return output;
}

void WriteByte(std::ostream& output, std::uint8_t value) {
  output.put(static_cast<char>(EncodeNibble(value)));
  output.put(static_cast<char>(EncodeNibble(value >> 4)));
}

std::uint8_t JoinWords(std::uint8_t first, std::uint8_t second, bool strict) {
  std::uint8_t low = DecodeNibble(first, strict);
  std::uint8_t high = DecodeNibble(second, strict);

  return static_cast<std::uint8_t>((high << 4) | low);
}

std::uint8_t ReadByte(std::istream& input, bool strict) {
  std::uint8_t first = static_cast<std::uint8_t>(input.get());
  std::uint8_t second = static_cast<std::uint8_t>(input.get());

  return JoinWords(first, second, strict);
}

void CheckName(const std::string& name) {
  if (name.empty() || name.size() > kMaxName || name == "." || name == ".." ||
      name.find_first_of("/\\:") != std::string::npos ||
      name.find('\0') != std::string::npos) {
    throw std::runtime_error("Недопустимое имя файла в архиве");
  }
}

void WriteSize(std::ostream& output, std::uint64_t size) {
  for (int i = 0; i < 8; i++) {
    WriteByte(output, static_cast<std::uint8_t>(size % 256));
    size /= 256;
  }
}

void WriteHeader(std::ostream& output, const Entry& entry) {
  WriteByte(output, entry.high_first_ ? 2 : 1);
  WriteByte(output, static_cast<std::uint8_t>(entry.name_.size()));

  for (char letter : entry.name_) {
    WriteByte(output, letter);
  }

  WriteSize(output, entry.size_);
}

bool ReadHeader(std::istream& input, Entry& entry, bool strict) {
  int tag = ReadByte(input, strict);

  if (tag == 0) {
    if (input.peek() != std::istream::traits_type::eof()) {
      throw std::runtime_error("Лишние байты после конца архива");
    }

    return false;
  }

  if (tag > 2) {
    throw std::runtime_error("Недопустимый тип записи");
  }

  entry.high_first_ = (tag == 2);
  entry.name_.clear();

  int length = ReadByte(input, strict);

  for (int i = 0; i < length; i++) {
    entry.name_.push_back(static_cast<char>(ReadByte(input, strict)));
  }

  CheckName(entry.name_);

  entry.size_ = 0;

  for (int i = 0; i < 8; i++) {
    std::uint64_t part = ReadByte(input, strict);
    entry.size_ = entry.size_ | (part << (8 * i));
  }

  return true;
}

void CheckMagic(std::istream& input, bool strict) {
  for (char letter : std::string(kMagic)) {
    if (ReadByte(input, strict) != letter) {
      throw std::runtime_error("Ожидался архив формата HAF1");
    }
  }
}

void EncodeFile(std::istream& input, std::ostream& output, const Entry& entry) {
  char plain[kBufferSize];
  char coded[kBufferSize * 2];

  std::uint64_t remaining = entry.size_;

  while (remaining > 0) {
    int count = kBufferSize;

    if (remaining < kBufferSize) {
      count = static_cast<int>(remaining);
    }

    input.read(plain, count);

    for (int i = 0; i < count; i++) {
      std::uint8_t byte = static_cast<std::uint8_t>(plain[i]);

      char low = static_cast<char>(EncodeNibble(byte));
      char high = static_cast<char>(EncodeNibble(byte >> 4));

      if (entry.high_first_) {
        coded[2 * i] = high;
        coded[2 * i + 1] = low;
      } else {
        coded[2 * i] = low;
        coded[2 * i + 1] = high;
      }
    }

    output.write(coded, 2 * count);
    remaining -= count;
  }
}

void DecodeFile(std::istream& input, std::ostream& output, const Entry& entry,
                bool strict) {
  char plain[kBufferSize];
  char coded[kBufferSize * 2];

  std::uint64_t remaining = entry.size_;

  while (remaining > 0) {
    int count = kBufferSize;

    if (remaining < kBufferSize) {
      count = static_cast<int>(remaining);
    }

    input.read(coded, 2 * count);

    for (int i = 0; i < count; i++) {
      std::uint8_t first = static_cast<std::uint8_t>(coded[2 * i]);
      std::uint8_t second = static_cast<std::uint8_t>(coded[2 * i + 1]);

      if (entry.high_first_) {
        std::uint8_t temp = first;
        first = second;
        second = temp;
      }

      plain[i] = static_cast<char>(JoinWords(first, second, strict));
    }

    output.write(plain, count);
    remaining -= count;
  }
}

void SkipData(std::istream& input, std::uint64_t size) {
  if (size > std::numeric_limits<std::streamoff>::max() / 2) {
    throw std::runtime_error("Недопустимый размер записи");
  }

  char buffer[kBufferSize * 2];

  while (size > 0) {
    int count = kBufferSize;

    if (size < kBufferSize) {
      count = static_cast<int>(size);
    }

    input.read(buffer, count * 2);
    size -= count;
  }
}

void CopyData(std::istream& input, std::ostream& output, std::uint64_t size) {
  char buffer[kBufferSize * 2];

  while (size > 0) {
    int count = kBufferSize;

    if (size < kBufferSize) {
      count = static_cast<int>(size);
    }

    input.read(buffer, count * 2);
    output.write(buffer, count * 2);

    size -= count;
  }
}

void CheckDifferent(const fs::path& first, const fs::path& second) {
  if (fs::exists(first) && fs::exists(second) &&
      fs::equivalent(first, second)) {
    throw std::runtime_error("Исходный и целевой файлы совпадают: " +
                             first.string());
  }
}

void Remember(std::set<std::string>& names, const std::string& name) {
  if (!names.insert(name).second) {
    throw std::runtime_error("Файл повторяется: " + name);
  }
}

void AddFiles(const Options& options, std::ostream& output,
              std::set<std::string>& names) {
  for (int i = 0; i < static_cast<int>(options.files_.size()); i++) {
    fs::path path = options.files_[i];

    CheckDifferent(path, options.archive_);

    Entry entry;
    entry.name_ = path.filename().string();
    entry.size_ = fs::file_size(path);
    entry.high_first_ = options.high_first_;

    CheckName(entry.name_);
    Remember(names, entry.name_);

    std::ifstream input = OpenInput(path);

    WriteHeader(output, entry);
    EncodeFile(input, output, entry);
  }
}

void CopyEntries(const fs::path& path, std::ostream& output,
                 std::set<std::string>& names, std::set<std::string>& remove) {
  std::ifstream input = OpenInput(path);
  CheckMagic(input, false);

  Entry entry;

  while (ReadHeader(input, entry, false)) {
    Remember(names, entry.name_);

    if (remove.erase(entry.name_) > 0) {
      SkipData(input, entry.size_);
    } else {
      WriteHeader(output, entry);
      CopyData(input, output, entry.size_);
    }
  }
}

void CheckFound(const std::set<std::string>& missing) {
  if (!missing.empty()) {
    throw std::runtime_error("Файл отсутствует в архиве: " + *missing.begin());
  }
}

void WriteArchive(const Options& options) {
  PendingFile pending(options.archive_);
  std::ofstream output = OpenOutput(pending.Path());

  for (char letter : std::string(kMagic)) {
    WriteByte(output, letter);
  }

  std::set<std::string> names;
  std::set<std::string> remove;

  if (options.action_ == Action::kDelete) {
    remove.insert(options.files_.begin(), options.files_.end());
  }

  if (options.action_ == Action::kAppend ||
      options.action_ == Action::kDelete) {
    CopyEntries(options.archive_, output, names, remove);
    CheckFound(remove);
  }

  if (options.action_ == Action::kConcatenate) {
    for (int i = 0; i < static_cast<int>(options.files_.size()); i++) {
      std::string path = options.files_[i];

      CheckDifferent(path, options.archive_);
      CopyEntries(path, output, names, remove);
    }
  }

  if (options.action_ == Action::kCreate ||
      options.action_ == Action::kAppend) {
    AddFiles(options, output, names);
  }

  WriteByte(output, 0);

  output.close();
  pending.Commit();
}

void ReadArchive(const Options& options, std::ostream& output) {
  std::ifstream input = OpenInput(options.archive_);
  CheckMagic(input, options.strict_);

  std::set<std::string> missing(options.files_.begin(), options.files_.end());

  Entry entry;

  while (ReadHeader(input, entry, options.strict_)) {
    if (options.action_ == Action::kList) {
      output << entry.name_ << '\n';
      SkipData(input, entry.size_);
    } else if (options.files_.empty() || missing.erase(entry.name_) > 0) {
      CheckDifferent(entry.name_, options.archive_);

      PendingFile pending(entry.name_);
      std::ofstream file = OpenOutput(pending.Path());

      DecodeFile(input, file, entry, options.strict_);

      file.close();
      pending.Commit();
    } else {
      SkipData(input, entry.size_);
    }
  }

  CheckFound(missing);
}

}  // namespace

void Run(const Options& options, std::ostream& output) {
  if (options.action_ == Action::kList || options.action_ == Action::kExtract) {
    ReadArchive(options, output);
  } else {
    WriteArchive(options);
  }
}

}  // namespace hamarc